// Modified for Zero Hour Classic +, December 2026, by Criteria with Claude (AI by Anthropic)
/*
 * Bink 1.x surface, implemented on FFmpeg and XAudio2 (and off Windows on FFmpeg and C4's mix, V1).
 *
 * BINKW32.DLL is a 32-bit binary, so the x64 build cannot bind to the movie player the game ships
 * with.  FFmpeg decodes both of Bink's codecs natively (binkvideo, binkaudio), so the .bik files
 * on disk play unchanged; this file is the same API in front of them.
 *
 * The struct handed back is a BINK with the decoder hanging off the end of it, so BinkVideoStream's
 * reads of Width/Height/Frames/FrameNum keep working.
 */

#if defined(_WIN32)
#include <windows.h>
#include "Lib/Clock.h"
#include <xaudio2.h>
#include <wincodec.h>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#pragma comment(lib, "ole32.lib")
#else
// Off Windows the movie's sound is a voice in C4's mix (mss_ex_pcm.h), not an audio engine of its own,
// and its path is the engine's spelling ("Data\\Movies\\x.bik"), resolved as every file open is.
#include "Lib/Clock.h"
#include "MSS/mss_ex_pcm.h"
#include "posixpath.h"
#include <string>
#endif
#include <deque>
#include <stdlib.h>
#include <string.h>
#include <vector>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/imgutils.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}

#include "bink.h"

namespace {

const int AUDIO_BUFFERS_AHEAD = 4;

struct FrameMovie;
const int MAX_BINK_VOLUME = 32768;

struct Movie
{
	BINK pub;

	AVFormatContext *format;
	AVCodecContext *videoDecoder;
	AVCodecContext *audioDecoder;
	SwsContext *scaler;
	SwrContext *resampler;
	int videoStream;
	int audioStream;

	AVFrame *frame;
	int scaledFormat;
	int scaledWidth;
	int scaledHeight;

#if defined(_WIN32)
	IXAudio2 *xaudio;
	IXAudio2MasteringVoice *master;
	IXAudio2SourceVoice *voice;
	WAVEFORMATEX audioFormat;
	std::deque<std::vector<unsigned char> > audioQueued;
#else
	HEXPCM pcm;
	int audioChannels;
#endif
	bool audioEnabled;
	float volume;
	FrameMovie *pictures;	// 2026-11-24: a movie made of picture files, not a .bik (NULL: a .bik)

	long long startTicks;			// Clock_Ticks() when the movie started playing
	long long ticksPerSecond;		// Clock_Ticks_Per_Second() as it was then
	bool started;
	bool frameDecoded;
	bool endOfFile;
};

bool soundEnabled = true;

//-------------------------------------------------------------------------------------------------
/* 2026-11-24: a movie made of picture files.  Beside a movie's .bik there can be a folder of the
	 same name ending in .frames (Data/English/Movies/EA_LOGO.frames) holding movie.txt, the pictures it
	 lists (any format Windows reads: JPEG, PNG, ...) and the sound as a .wav.  The game may turn such movies
	 off (BinkAllowFrameMovies); then, and whenever the folder is not whole (a picture missing or of another size than movie.txt says), the
	 .bik plays as it always did.  Helper threads decode the pictures ahead into a ring; the one on the screen
	 is handed to the game straight (BinkFramePixels) or copied like a .bik's (BinkCopyToBuffer).  A picture
	 that does not decode ends the movie on the one before. */
//-------------------------------------------------------------------------------------------------
#if defined(_WIN32)
bool allowFrameMovies = false;

const GUID ZH_CLSID_WICImagingFactory = {0xcacaf262,0x9370,0x4615,{0xa1,0x3b,0x9f,0x55,0x39,0xda,0x4c,0x0a}};
const GUID ZH_IID_IWICImagingFactory = {0xec5ec8a9,0xc395,0x4314,{0x9c,0x77,0x54,0xd7,0xa9,0x35,0xff,0x70}};
const GUID ZH_GUID_WICPixelFormat32bppBGRA = {0x6fddc324,0x4e03,0x4bfe,{0xb1,0x85,0x3d,0x77,0x76,0x8d,0xc9,0x0f}};

struct FrameMovie
{
	std::string folder;
	unsigned width, height, rateNum, rateDen;
	std::vector<std::string> files;
	std::vector<unsigned long long> sizes;
	std::string sound;
	int helpers;		// decoding threads (G31b: 12 on a machine of 24 hardware threads or more)
	int ringSize;
	std::vector<std::vector<unsigned char> > ring;	// decoded pictures, 32-bit BGRA, top row first
	std::vector<int> ringFrame;						// the frame in each slot, -1 none
	std::vector<char> ringState;					// 0 free, 1 being decoded, 2 ready, 3 failed
	std::mutex lock;
	std::condition_variable changed;
	std::vector<std::thread> workers;
	bool stop;
	int next;			// the next frame a helper decodes
	int shown;			// the frame the game is at
	int current;		// the slot of the picture on the screen, -1 none
	bool failed;		// a picture did not decode: the movie ends on the one before
	std::vector<unsigned char> pcm;
	WAVEFORMATEX pcmFormat;
	// for the log
	unsigned decoded, waits, skipped;
	double waitedMs;
};

bool fileSize(const std::string &path, unsigned long long &size)
{
	WIN32_FILE_ATTRIBUTE_DATA data;
	if (!GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &data) || (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
		return false;
	}
	size = ((unsigned long long)data.nFileSizeHigh << 32) | data.nFileSizeLow;
	return true;
}

bool readWholeFile(const std::string &path, std::vector<unsigned char> &data, unsigned long long expected)
{
	HANDLE file = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
	if (file == INVALID_HANDLE_VALUE) {
		return false;
	}
	LARGE_INTEGER size;
	bool ok = GetFileSizeEx(file, &size) && (unsigned long long)size.QuadPart == expected && expected > 0 && expected < (1ULL << 31);
	if (ok) {
		data.resize((size_t)expected);
		size_t have = 0;
		while (ok && have < data.size()) {
			DWORD got = 0;
			const DWORD want = (DWORD)((data.size() - have) < (size_t)(16u << 20) ? (data.size() - have) : (size_t)(16u << 20));
			ok = ReadFile(file, &data[have], want, &got, NULL) && got > 0;
			have += got;
		}
	}
	CloseHandle(file);
	return ok;
}

// movie.txt: Width, Height, Rate (num/den), Sound, then one "Frame = file bytes" line per picture
FrameMovie *openFrameMovie(const char *name)
{
	if (!allowFrameMovies || name == NULL) {
		return NULL;
	}
	std::string folder(name);
	const size_t dot = folder.find_last_of('.');
	const size_t slash = folder.find_last_of("/\\");
	if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) {
		return NULL;
	}
	folder = folder.substr(0, dot) + ".frames\\";
	FILE *list = fopen((folder + "movie.txt").c_str(), "r");
	if (list == NULL) {
		return NULL;
	}
	FrameMovie *fm = new FrameMovie;
	fm->folder = folder;
	fm->width = fm->height = 0; fm->rateNum = 0; fm->rateDen = 1;
	char line[512];
	bool ok = true;
	while (ok && fgets(line, sizeof(line), list) != NULL) {
		char file[260];
		unsigned long long bytes = 0;
		unsigned a = 0, b = 0;
		if (sscanf(line, " Width = %u", &a) == 1) fm->width = a;
		else if (sscanf(line, " Height = %u", &a) == 1) fm->height = a;
		else if (sscanf(line, " Rate = %u / %u", &a, &b) == 2) { fm->rateNum = a; fm->rateDen = b; }
		else if (sscanf(line, " Sound = %259s", file) == 1) fm->sound = folder + file;
		else if (sscanf(line, " Frame = %259s %llu", file, &bytes) == 2) {
			unsigned long long have = 0;
			ok = fileSize(folder + file, have) && have == bytes;		// every picture there, as it was made
			fm->files.push_back(folder + file);
			fm->sizes.push_back(bytes);
		}
	}
	fclose(list);
	ok = ok && fm->width >= 16 && fm->width <= 16384 && fm->height >= 16 && fm->height <= 16384
		&& fm->rateNum >= 1 && fm->rateNum <= 240 && fm->rateDen >= 1 && !fm->files.empty();
	if (!ok) {
		delete fm;
		return NULL;
	}
	// the sound: a plain 16-bit PCM .wav, or none
	std::vector<unsigned char> wav;
	unsigned long long wavBytes = 0;
	memset(&fm->pcmFormat, 0, sizeof(fm->pcmFormat));
	if (!fm->sound.empty() && fileSize(fm->sound, wavBytes) && readWholeFile(fm->sound, wav, wavBytes) && wav.size() > 44
		&& memcmp(&wav[0], "RIFF", 4) == 0 && memcmp(&wav[8], "WAVE", 4) == 0) {
		size_t at = 12;
		bool haveFormat = false;
		while (at + 8 <= wav.size()) {
			unsigned chunk = 0;
			memcpy(&chunk, &wav[at + 4], 4);
			if (at + 8 + chunk > wav.size()) break;
			if (memcmp(&wav[at], "fmt ", 4) == 0 && chunk >= 16) {
				WORD tag, channels, align, bits; DWORD rate, perSecond;
				memcpy(&tag, &wav[at + 8], 2); memcpy(&channels, &wav[at + 10], 2); memcpy(&rate, &wav[at + 12], 4);
				memcpy(&perSecond, &wav[at + 16], 4); memcpy(&align, &wav[at + 20], 2); memcpy(&bits, &wav[at + 22], 2);
				if (tag == WAVE_FORMAT_PCM && bits == 16 && (channels == 1 || channels == 2) && rate >= 8000 && rate <= 192000) {
					fm->pcmFormat.wFormatTag = WAVE_FORMAT_PCM; fm->pcmFormat.nChannels = channels; fm->pcmFormat.nSamplesPerSec = rate;
					fm->pcmFormat.wBitsPerSample = 16; fm->pcmFormat.nBlockAlign = (WORD)(channels * 2);
					fm->pcmFormat.nAvgBytesPerSec = rate * channels * 2;
					haveFormat = true;
				}
			} else if (memcmp(&wav[at], "data", 4) == 0 && haveFormat) {
				fm->pcm.assign(wav.begin() + at + 8, wav.begin() + at + 8 + (chunk / fm->pcmFormat.nBlockAlign) * fm->pcmFormat.nBlockAlign);
			}
			at += 8 + chunk + (chunk & 1);
		}
	}
	// (G31b) 144 pictures a second of 5120x1440 is about 55 ms of decoding each on one core: 8 helpers
	// had no room to spare, so a machine of 24 threads or more gets 12, and the ring 8 pictures beyond
	// the ones being decoded (590 MB at that size) to ride out a slow frame
	unsigned cores = std::thread::hardware_concurrency();
	fm->helpers = cores >= 24 ? 12 : (cores >= 16 ? 8 : (cores >= 6 ? (int)cores / 2 : 2));
	fm->ringSize = fm->helpers + 8;
	fm->ring.resize(fm->ringSize);
	for (int i = 0; i < fm->ringSize; ++i) fm->ring[i].resize((size_t)fm->width * fm->height * 4);
	fm->ringFrame.assign(fm->ringSize, -1);
	fm->ringState.assign(fm->ringSize, 0);
	fm->stop = false; fm->next = 0; fm->shown = 0; fm->current = -1; fm->failed = false;
	fm->decoded = fm->waits = fm->skipped = 0; fm->waitedMs = 0.0;
	return fm;
}

bool decodePicture(IWICImagingFactory *factory, FrameMovie *fm, int frame, unsigned char *pixels)
{
	std::vector<unsigned char> data;
	if (!readWholeFile(fm->files[frame], data, fm->sizes[frame])) {
		return false;
	}
	bool ok = false;
	IWICStream *stream = NULL;
	IWICBitmapDecoder *decoder = NULL;
	IWICBitmapFrameDecode *picture = NULL;
	IWICFormatConverter *converter = NULL;
	UINT w = 0, h = 0;
	if (SUCCEEDED(factory->CreateStream(&stream))
		&& SUCCEEDED(stream->InitializeFromMemory(&data[0], (DWORD)data.size()))
		&& SUCCEEDED(factory->CreateDecoderFromStream(stream, NULL, WICDecodeMetadataCacheOnDemand, &decoder))
		&& SUCCEEDED(decoder->GetFrame(0, &picture))
		&& SUCCEEDED(picture->GetSize(&w, &h)) && w == fm->width && h == fm->height
		&& SUCCEEDED(factory->CreateFormatConverter(&converter))
		&& SUCCEEDED(converter->Initialize(picture, ZH_GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, NULL, 0.0, WICBitmapPaletteTypeCustom))
		&& SUCCEEDED(converter->CopyPixels(NULL, fm->width * 4, fm->width * fm->height * 4, pixels))) {
		ok = true;
		// opaque, whatever the file said: the game draws the movie's texture with blending on
		unsigned char *alpha = pixels + 3;
		for (size_t i = 0, n = (size_t)fm->width * fm->height; i < n; ++i, alpha += 4) *alpha = 255;
	}
	if (converter) converter->Release();
	if (picture) picture->Release();
	if (decoder) decoder->Release();
	if (stream) stream->Release();
	return ok;
}

void pictureHelper(FrameMovie *fm)
{
	CoInitializeEx(NULL, COINIT_MULTITHREADED);
	IWICImagingFactory *factory = NULL;
	if (FAILED(CoCreateInstance(ZH_CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, ZH_IID_IWICImagingFactory, (void **)&factory))) {
		factory = NULL;
	}
	for (;;) {
		int frame = -1, slot = -1;
		{
			std::unique_lock<std::mutex> hold(fm->lock);
			while (!fm->stop) {
				if (fm->next < fm->shown) fm->next = fm->shown;		// frames the game has passed are not made
				if (fm->next < (int)fm->files.size()) {
					const int s = fm->next % fm->ringSize;
					const bool passed = fm->ringFrame[s] < fm->shown && s != fm->current && fm->ringState[s] != 1;
					if (fm->ringFrame[s] == -1 || passed) {
						frame = fm->next++;
						slot = s;
						fm->ringFrame[s] = frame;
						fm->ringState[s] = 1;
						break;
					}
				}
				fm->changed.wait(hold);
			}
			if (fm->stop) break;
		}
		const bool ok = factory != NULL && decodePicture(factory, fm, frame, &fm->ring[slot][0]);
		{
			std::lock_guard<std::mutex> hold(fm->lock);
			fm->ringState[slot] = ok ? 2 : 3;
			if (ok) ++fm->decoded;
		}
		fm->changed.notify_all();
	}
	if (factory != NULL) factory->Release();
	CoUninitialize();
}

void startPictureHelpers(FrameMovie *fm)
{
	for (int i = 0; i < fm->helpers; ++i) {
		fm->workers.push_back(std::thread(pictureHelper, fm));
		SetThreadPriority((HANDLE)fm->workers.back().native_handle(), THREAD_PRIORITY_ABOVE_NORMAL);
	}
}

void stopPictureHelpers(FrameMovie *fm)
{
	{
		std::lock_guard<std::mutex> hold(fm->lock);
		fm->stop = true;
	}
	fm->changed.notify_all();
	for (size_t i = 0; i < fm->workers.size(); ++i) fm->workers[i].join();
	fm->workers.clear();
}

// the picture for the game's frame (0-based), waited for if a helper is still on it
bool showPicture(FrameMovie *fm, int frame)
{
	std::unique_lock<std::mutex> hold(fm->lock);
	if (fm->failed) return false;
	// (G31b) the picture on the screen went into the texture when it was shown (BinkFramePixels or
	// BinkCopyToBuffer, both before this); held on to, its slot could never take the picture asked for
	// when the game had moved on by exactly the ring's size - nothing decoded it, the wait below ran
	// out after 3 seconds and the movie ended there ("a picture did not decode")
	fm->current = -1;
	if (frame > fm->shown + 1) fm->skipped += (unsigned)(frame - fm->shown - 1);
	fm->shown = frame;
	fm->changed.notify_all();
	const int slot = frame % fm->ringSize;
	const std::chrono::steady_clock::time_point from = std::chrono::steady_clock::now();
	bool waited = false;
	while (!(fm->ringFrame[slot] == frame && fm->ringState[slot] >= 2)) {
		waited = true;
		if (fm->changed.wait_until(hold, from + std::chrono::seconds(3)) == std::cv_status::timeout) {
			fm->failed = true;
			return false;
		}
	}
	if (waited) {
		++fm->waits;
		fm->waitedMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count();
	}
	if (fm->ringState[slot] == 3) {
		fm->failed = true;
		return false;
	}
	fm->current = slot;
	fm->changed.notify_all();
	return true;
}
#endif

void startClock(Movie *movie)
{
	movie->ticksPerSecond = Clock_Ticks_Per_Second();
	movie->startTicks = Clock_Ticks();
	movie->started = true;
}

double elapsedSeconds(Movie *movie)
{
	if (movie->ticksPerSecond == 0) return 0.0;
	const long long now = Clock_Ticks();
	return (double)(now - movie->startTicks) / (double)movie->ticksPerSecond;
}

double frameDueSeconds(Movie *movie, unsigned int frameNumber)
{
	if (movie->pub.FrameRate == 0) {
		return 0.0;
	}
	const double divisor = movie->pub.FrameRateDiv != 0 ? (double)movie->pub.FrameRateDiv : 1.0;
	return (double)(frameNumber - 1) * divisor / (double)movie->pub.FrameRate;
}

#if defined(_WIN32)
// A voice nothing has played.  BinkGoto takes a new one rather than flushing this one and feeding it
// on: xaudio2_9.dll's resampler can carry its place in the flushed audio over as frame -1 of the next
// buffer and read it as an unsigned index, gigabytes past the buffer (miles_xaudio2.cpp's freshVoice).
bool openVoice(Movie *movie)
{
	if (FAILED(movie->xaudio->CreateSourceVoice(&movie->voice, &movie->audioFormat))) {
		movie->voice = NULL;
		return false;
	}
	movie->voice->SetVolume(movie->volume);
	movie->voice->Start(0);
	return true;
}
#endif

void openAudio(Movie *movie)
{
	if (!soundEnabled || movie->audioStream < 0 || movie->audioDecoder == NULL) {
		return;
	}
#if defined(_WIN32)
	if (FAILED(XAudio2Create(&movie->xaudio, 0, XAUDIO2_DEFAULT_PROCESSOR))) {
		return;
	}
	if (FAILED(movie->xaudio->CreateMasteringVoice(&movie->master))) {
		movie->xaudio->Release();
		movie->xaudio = NULL;
		return;
	}
#endif

	const int channels = movie->audioDecoder->ch_layout.nb_channels >= 2 ? 2 : 1;
	AVChannelLayout outLayout;
	av_channel_layout_default(&outLayout, channels);
	const int result = swr_alloc_set_opts2(&movie->resampler, &outLayout, AV_SAMPLE_FMT_S16,
		movie->audioDecoder->sample_rate, &movie->audioDecoder->ch_layout, movie->audioDecoder->sample_fmt,
		movie->audioDecoder->sample_rate, 0, NULL);
	av_channel_layout_uninit(&outLayout);
	if (result < 0 || swr_init(movie->resampler) < 0) {
		return;
	}

#if !defined(_WIN32)
	movie->audioChannels = channels;
	movie->pcm = AIL_ex_open_pcm(movie->audioDecoder->sample_rate, channels);
	if (movie->pcm != NULL) {
		AIL_ex_set_pcm_volume(movie->pcm, movie->volume);
		movie->audioEnabled = true;
	}
#else
	memset(&movie->audioFormat, 0, sizeof(movie->audioFormat));
	movie->audioFormat.wFormatTag = WAVE_FORMAT_PCM;
	movie->audioFormat.nChannels = (WORD)channels;
	movie->audioFormat.nSamplesPerSec = movie->audioDecoder->sample_rate;
	movie->audioFormat.wBitsPerSample = 16;
	movie->audioFormat.nBlockAlign = (WORD)(channels * 2);
	movie->audioFormat.nAvgBytesPerSec = movie->audioFormat.nSamplesPerSec * movie->audioFormat.nBlockAlign;

	movie->audioEnabled = openVoice(movie);
#endif
}

#if !defined(_WIN32)
// The same conversion as below, handed to the movie's voice in C4's mix.
void queueAudioFrame(Movie *movie, AVFrame *frame)
{
	if (!movie->audioEnabled || movie->pcm == NULL) {
		return;
	}
	const int blockAlign = movie->audioChannels * 2;
	const int maxOutSamples = (int)swr_get_out_samples(movie->resampler, frame->nb_samples);
	std::vector<unsigned char> chunk((size_t)maxOutSamples * blockAlign);
	if (chunk.empty()) {
		return;
	}
	uint8_t *destination = &chunk[0];
	const int converted = swr_convert(movie->resampler, &destination, maxOutSamples,
		(const uint8_t **)frame->extended_data, frame->nb_samples);
	if (converted <= 0) {
		return;
	}
	AIL_ex_queue_pcm(movie->pcm, (const S16 *)&chunk[0], converted);
}
#else
void queueAudioFrame(Movie *movie, AVFrame *frame)
{
	if (!movie->audioEnabled || movie->voice == NULL) {
		return;
	}

	const int maxOutSamples = (int)swr_get_out_samples(movie->resampler, frame->nb_samples);
	std::vector<unsigned char> chunk((size_t)maxOutSamples * movie->audioFormat.nBlockAlign);
	if (chunk.empty()) {
		return;
	}

	uint8_t *destination = &chunk[0];
	const int converted = swr_convert(movie->resampler, &destination, maxOutSamples,
		(const uint8_t **)frame->extended_data, frame->nb_samples);
	if (converted <= 0) {
		return;
	}
	chunk.resize((size_t)converted * movie->audioFormat.nBlockAlign);

	XAUDIO2_VOICE_STATE state;
	movie->voice->GetState(&state);
	while (movie->audioQueued.size() > state.BuffersQueued) {
		movie->audioQueued.pop_front();
	}

	movie->audioQueued.push_back(chunk);
	const std::vector<unsigned char> &stored = movie->audioQueued.back();
	XAUDIO2_BUFFER buffer;
	memset(&buffer, 0, sizeof(buffer));
	buffer.AudioBytes = (UINT32)stored.size();
	buffer.pAudioData = &stored[0];
	movie->voice->SubmitSourceBuffer(&buffer);
}
#endif

// Reads packets until the next video frame is decoded, queueing any audio met along the way.
bool decodeNextVideoFrame(Movie *movie)
{
	AVPacket *packet = av_packet_alloc();
	if (packet == NULL) {
		return false;
	}

	bool decoded = false;
	while (!decoded) {
		const int readResult = av_read_frame(movie->format, packet);
		if (readResult < 0) {
			movie->endOfFile = true;
			avcodec_send_packet(movie->videoDecoder, NULL);
			if (avcodec_receive_frame(movie->videoDecoder, movie->frame) == 0) {
				decoded = true;
			}
			break;
		}

		AVCodecContext *decoder = NULL;
		if (packet->stream_index == movie->videoStream) {
			decoder = movie->videoDecoder;
		} else if (packet->stream_index == movie->audioStream && movie->audioEnabled) {
			decoder = movie->audioDecoder;
		}

		if (decoder != NULL && avcodec_send_packet(decoder, packet) == 0) {
			if (decoder == movie->videoDecoder) {
				if (avcodec_receive_frame(movie->videoDecoder, movie->frame) == 0) {
					decoded = true;
				}
			} else {
				AVFrame *audioFrame = av_frame_alloc();
				while (audioFrame != NULL && avcodec_receive_frame(movie->audioDecoder, audioFrame) == 0) {
					queueAudioFrame(movie, audioFrame);
					av_frame_unref(audioFrame);
				}
				if (audioFrame != NULL) {
					av_frame_free(&audioFrame);
				}
			}
		}
		av_packet_unref(packet);
	}

	av_packet_free(&packet);
	return decoded;
}

AVPixelFormat pixelFormatForSurface(unsigned int surfaceType)
{
	switch (surfaceType & 0xff) {
		case BINKSURFACE24:   return AV_PIX_FMT_BGR24;
		case BINKSURFACE24R:  return AV_PIX_FMT_RGB24;
		case BINKSURFACE32:
		case BINKSURFACE32A:  return AV_PIX_FMT_BGRA;
		case BINKSURFACE32R:
		case BINKSURFACE32RA: return AV_PIX_FMT_RGBA;
		case BINKSURFACE565:  return AV_PIX_FMT_RGB565LE;
		case BINKSURFACE555:  return AV_PIX_FMT_RGB555LE;
		default:              return AV_PIX_FMT_BGRA;
	}
}

#if defined(_WIN32)
// 2026-11-24: a picture movie's sound, the whole .wav handed to its own voice at once
void openPictureSound(Movie *movie)
{
	FrameMovie *fm = movie->pictures;
	if (!soundEnabled || fm->pcm.empty()) {
		return;
	}
	if (FAILED(XAudio2Create(&movie->xaudio, 0, XAUDIO2_DEFAULT_PROCESSOR))) {
		movie->xaudio = NULL;
		return;
	}
	if (FAILED(movie->xaudio->CreateMasteringVoice(&movie->master))) {
		movie->xaudio->Release();
		movie->xaudio = NULL;
		return;
	}
	movie->audioFormat = fm->pcmFormat;
	movie->audioEnabled = openVoice(movie);
	if (movie->audioEnabled) {
		movie->voice->Stop(0);		// (G31b) silent until BinkWait starts the movie's clock
		XAUDIO2_BUFFER buffer;
		memset(&buffer, 0, sizeof(buffer));
		buffer.AudioBytes = (UINT32)fm->pcm.size();
		buffer.pAudioData = &fm->pcm[0];
		buffer.Flags = XAUDIO2_END_OF_STREAM;
		movie->voice->SubmitSourceBuffer(&buffer);
	}
}
#endif

} // namespace

// =================================================================================================

extern "C" {

HBINK __stdcall BinkOpen(const char *name, unsigned int)
{
	if (name == NULL) {
		return NULL;
	}

	Movie *movie = new Movie;
	memset(&movie->pub, 0, sizeof(movie->pub));
	movie->format = NULL;
	movie->videoDecoder = NULL;
	movie->audioDecoder = NULL;
	movie->scaler = NULL;
	movie->resampler = NULL;
	movie->videoStream = -1;
	movie->audioStream = -1;
	movie->frame = av_frame_alloc();
	movie->scaledFormat = -1;
	movie->scaledWidth = 0;
	movie->scaledHeight = 0;
#if defined(_WIN32)
	movie->xaudio = NULL;
	movie->master = NULL;
	movie->voice = NULL;
#else
	movie->pcm = NULL;
	movie->audioChannels = 0;
#endif
	movie->audioEnabled = false;
	movie->volume = 1.0f;
	movie->started = false;
	movie->startTicks = 0;			// (G31b) no clock yet: elapsedSeconds reads 0 until startClock
	movie->ticksPerSecond = 0;
	movie->frameDecoded = false;
	movie->endOfFile = false;
	movie->pictures = NULL;

#if defined(_WIN32)
	// 2026-11-24: a picture movie beside the .bik, where the game allows one, plays in its place
	movie->pictures = openFrameMovie(name);
	if (movie->pictures != NULL) {
		FrameMovie *fm = movie->pictures;
		movie->pub.Width = fm->width;
		movie->pub.Height = fm->height;
		movie->pub.Frames = (unsigned int)fm->files.size();
		movie->pub.FrameNum = 1;
		movie->pub.LastFrameNum = 0;
		movie->pub.FrameRate = fm->rateNum;
		movie->pub.FrameRateDiv = fm->rateDen;
		startPictureHelpers(fm);
		openPictureSound(movie);
		// (G31b) its clock and its sound start once its first picture has been drawn (BinkWait)
		return (HBINK)movie;
	}
#endif

#if defined(_WIN32)
	if (movie->frame == NULL || avformat_open_input(&movie->format, name, NULL, NULL) < 0) {
#else
	std::string path;
	if (!PosixPath_Resolve(name, POSIX_PATH_EXISTING, path)) {
		path = name;	// FFmpeg reports the failure, as for a missing file on Windows
	}
	if (movie->frame == NULL || avformat_open_input(&movie->format, path.c_str(), NULL, NULL) < 0) {
#endif
		BinkClose((HBINK)movie);
		return NULL;
	}
	if (avformat_find_stream_info(movie->format, NULL) < 0) {
		BinkClose((HBINK)movie);
		return NULL;
	}

	movie->videoStream = av_find_best_stream(movie->format, AVMEDIA_TYPE_VIDEO, -1, -1, NULL, 0);
	if (movie->videoStream < 0) {
		BinkClose((HBINK)movie);
		return NULL;
	}
	movie->audioStream = av_find_best_stream(movie->format, AVMEDIA_TYPE_AUDIO, -1, -1, NULL, 0);

	AVStream *video = movie->format->streams[movie->videoStream];
	const AVCodec *videoCodec = avcodec_find_decoder(video->codecpar->codec_id);
	movie->videoDecoder = videoCodec != NULL ? avcodec_alloc_context3(videoCodec) : NULL;
	if (movie->videoDecoder == NULL ||
		avcodec_parameters_to_context(movie->videoDecoder, video->codecpar) < 0 ||
		avcodec_open2(movie->videoDecoder, videoCodec, NULL) < 0) {
		BinkClose((HBINK)movie);
		return NULL;
	}

	if (movie->audioStream >= 0) {
		AVStream *audio = movie->format->streams[movie->audioStream];
		const AVCodec *audioCodec = avcodec_find_decoder(audio->codecpar->codec_id);
		movie->audioDecoder = audioCodec != NULL ? avcodec_alloc_context3(audioCodec) : NULL;
		if (movie->audioDecoder != NULL &&
			(avcodec_parameters_to_context(movie->audioDecoder, audio->codecpar) < 0 ||
			 avcodec_open2(movie->audioDecoder, audioCodec, NULL) < 0)) {
			avcodec_free_context(&movie->audioDecoder);
		}
	}

	movie->pub.Width = (unsigned int)movie->videoDecoder->width;
	movie->pub.Height = (unsigned int)movie->videoDecoder->height;
	movie->pub.FrameNum = 1;
	movie->pub.LastFrameNum = 0;

	AVRational rate = video->avg_frame_rate;
	if (rate.num <= 0 || rate.den <= 0) {
		rate = video->r_frame_rate;
	}
	if (rate.num <= 0 || rate.den <= 0) {
		rate.num = 30;
		rate.den = 1;
	}
	movie->pub.FrameRate = (unsigned int)rate.num;
	movie->pub.FrameRateDiv = (unsigned int)rate.den;

	if (video->nb_frames > 0) {
		movie->pub.Frames = (unsigned int)video->nb_frames;
	} else if (movie->format->duration > 0) {
		const double seconds = (double)movie->format->duration / (double)AV_TIME_BASE;
		movie->pub.Frames = (unsigned int)(seconds * av_q2d(rate) + 0.5);
	} else {
		movie->pub.Frames = 1;
	}

	openAudio(movie);
	startClock(movie);
	return (HBINK)movie;
}

void __stdcall BinkClose(HBINK handle)
{
	Movie *movie = (Movie *)handle;
	if (movie == NULL) {
		return;
	}
#if defined(_WIN32)
	if (movie->pictures != NULL) {
		stopPictureHelpers(movie->pictures);
	}
#endif

#if defined(_WIN32)
	if (movie->voice != NULL) {
		movie->voice->Stop(0);
		movie->voice->DestroyVoice();
	}
	if (movie->master != NULL) {
		movie->master->DestroyVoice();
	}
	if (movie->xaudio != NULL) {
		movie->xaudio->Release();
	}
#else
	AIL_ex_close_pcm(movie->pcm);
#endif
	if (movie->resampler != NULL) {
		swr_free(&movie->resampler);
	}
	if (movie->scaler != NULL) {
		sws_freeContext(movie->scaler);
	}
	if (movie->frame != NULL) {
		av_frame_free(&movie->frame);
	}
	if (movie->videoDecoder != NULL) {
		avcodec_free_context(&movie->videoDecoder);
	}
	if (movie->audioDecoder != NULL) {
		avcodec_free_context(&movie->audioDecoder);
	}
	if (movie->format != NULL) {
		avformat_close_input(&movie->format);
	}
#if defined(_WIN32)
	delete movie->pictures;		// after the voice that played its sound is gone
#endif
	delete movie;
}

int __stdcall BinkWait(HBINK handle)
{
	Movie *movie = (Movie *)handle;
	if (movie == NULL) {
		return 0;
	}
	if (!movie->started) {
#if defined(_WIN32)
		if (movie->pictures != NULL) {
			// 2026-12-11 (G31b): a picture movie's first picture is drawn before its clock runs.
			// The first frame of a match after its load draws its interface for the first time and can
			// take a second; a clock started at the opening came out of that second with a second of
			// the film skipped.  So: the first picture at once, and on the call after it (the frame
			// that drew it is over) the clock starts with the second picture due and the sound with it.
			if (movie->pub.LastFrameNum == 0) {
				return 0;
			}
			startClock(movie);
			movie->startTicks -= (long long)(frameDueSeconds(movie, movie->pub.FrameNum) * (double)movie->ticksPerSecond);
			if (movie->voice != NULL && movie->audioEnabled) {
				movie->voice->Start(0);
			}
			return 0;
		}
#endif
		startClock(movie);
		return 0;
	}
	return elapsedSeconds(movie) < frameDueSeconds(movie, movie->pub.FrameNum) ? 1 : 0;
}

int __stdcall BinkDoFrame(HBINK handle)
{
	Movie *movie = (Movie *)handle;
	if (movie == NULL) {
		return 1;
	}
	if (movie->frameDecoded) {
		return 0;
	}
#if defined(_WIN32)
	if (movie->pictures != NULL) {
		movie->frameDecoded = showPicture(movie->pictures, (int)movie->pub.FrameNum - 1);
		return movie->frameDecoded ? 0 : 1;
	}
#endif

	movie->frameDecoded = decodeNextVideoFrame(movie);
	return movie->frameDecoded ? 0 : 1;
}

void __stdcall BinkNextFrame(HBINK handle)
{
	Movie *movie = (Movie *)handle;
	if (movie == NULL) {
		return;
	}

	movie->pub.LastFrameNum = movie->pub.FrameNum;
#if defined(_WIN32)
	if (movie->pictures != NULL) {
		// the picture the clock is at: a slow moment skips pictures rather than slowing the movie down
		unsigned int nextNum = movie->pub.FrameNum + 1;
		if (movie->started) {		// (G31b) before the clock runs (the first picture) it is simply the next
			const unsigned int due = (unsigned int)(elapsedSeconds(movie) * movie->pub.FrameRate / (double)movie->pub.FrameRateDiv) + 1;
			if (due > nextNum) nextNum = due;
		}
		if (nextNum > movie->pub.Frames) nextNum = movie->pub.Frames;
		movie->pub.FrameNum = nextNum;
		movie->frameDecoded = false;
		return;
	}
#endif
	if (movie->pub.FrameNum < movie->pub.Frames) {
		movie->pub.FrameNum += 1;
	}
	movie->frameDecoded = false;
}

int __stdcall BinkGoto(HBINK handle, unsigned int frame, int)
{
	Movie *movie = (Movie *)handle;
#if defined(_WIN32)
	if (movie != NULL && movie->pictures != NULL) {
		if (frame < 1) frame = 1;
		if (frame > movie->pub.Frames) frame = movie->pub.Frames;
		movie->pub.FrameNum = frame;
		movie->frameDecoded = false;
		movie->startTicks = Clock_Ticks() - (long long)(frameDueSeconds(movie, frame) * (double)movie->ticksPerSecond);
		return 1;
	}
#endif
	if (movie == NULL || movie->format == NULL) {
		return 0;
	}
	if (frame < 1) {
		frame = 1;
	}

	AVStream *video = movie->format->streams[movie->videoStream];
	const double seconds = frameDueSeconds(movie, frame);
	const int64_t timestamp = (int64_t)(seconds / av_q2d(video->time_base));
	if (av_seek_frame(movie->format, movie->videoStream, timestamp, AVSEEK_FLAG_BACKWARD) < 0) {
		return 0;
	}

	avcodec_flush_buffers(movie->videoDecoder);
	if (movie->audioDecoder != NULL) {
		avcodec_flush_buffers(movie->audioDecoder);
	}
#if defined(_WIN32)
	if (movie->voice != NULL) {
		// DestroyVoice waits out the mixer's pass, so nothing reads the queued chunks after it
		// returns.  The game's thread holds no audio lock here, and a skip is once a movie.
		movie->voice->Stop(0);
		movie->voice->DestroyVoice();
		movie->audioQueued.clear();
		movie->audioEnabled = openVoice(movie);
	}
#else
	AIL_ex_flush_pcm(movie->pcm);
#endif

	movie->pub.FrameNum = frame;
	movie->frameDecoded = false;
	movie->endOfFile = false;
	movie->startTicks = Clock_Ticks();
	movie->startTicks -= (long long)(seconds * (double)movie->ticksPerSecond);
	return 1;
}

int __stdcall BinkCopyToBuffer(HBINK handle, void *dest, int destpitch, unsigned int destheight,
                               unsigned int destx, unsigned int desty, unsigned int flags)
{
	Movie *movie = (Movie *)handle;
#if defined(_WIN32)
	if (movie != NULL && movie->pictures != NULL) {
		// a picture movie's pictures are 32-bit BGRA already; other surfaces are not made for them
		FrameMovie *fm = movie->pictures;
		const unsigned int surface = flags & 0xff;
		if (dest == NULL || !movie->frameDecoded || fm->current < 0 || (surface != BINKSURFACE32 && surface != BINKSURFACE32A)) {
			return 0;
		}
		const unsigned int rows = destheight < fm->height ? destheight : fm->height;
		const unsigned char *from = &fm->ring[fm->current][0];
		for (unsigned int y = 0; y < rows; ++y) {
			memcpy((unsigned char *)dest + (size_t)(desty + y) * destpitch + (size_t)destx * 4, from + (size_t)y * fm->width * 4, (size_t)fm->width * 4);
		}
		return 1;
	}
#endif
	if (movie == NULL || dest == NULL || !movie->frameDecoded || movie->frame->data[0] == NULL) {
		return 0;
	}

	const AVPixelFormat destinationFormat = pixelFormatForSurface(flags);
	const int width = (int)movie->pub.Width;
	const int height = (int)movie->pub.Height;
	const int copyHeight = (int)destheight < height ? (int)destheight : height;

	if (movie->scaler == NULL || movie->scaledFormat != destinationFormat ||
		movie->scaledWidth != width || movie->scaledHeight != height) {
		if (movie->scaler != NULL) {
			sws_freeContext(movie->scaler);
		}
		movie->scaler = sws_getContext(width, height, (AVPixelFormat)movie->frame->format,
			width, height, destinationFormat, SWS_BILINEAR, NULL, NULL, NULL);
		movie->scaledFormat = destinationFormat;
		movie->scaledWidth = width;
		movie->scaledHeight = height;
	}
	if (movie->scaler == NULL) {
		return 0;
	}

	const int bytesPerPixel = av_get_bits_per_pixel(av_pix_fmt_desc_get(destinationFormat)) / 8;
	unsigned char *destinationBase = (unsigned char *)dest + (size_t)desty * destpitch + (size_t)destx * bytesPerPixel;
	uint8_t *destinationPlanes[4] = { destinationBase, NULL, NULL, NULL };
	int destinationStrides[4] = { destpitch, 0, 0, 0 };

	sws_scale(movie->scaler, movie->frame->data, movie->frame->linesize, 0, copyHeight,
		destinationPlanes, destinationStrides);
	return 1;
}

int __stdcall BinkSetVolume(HBINK handle, unsigned int, int volume)
{
	Movie *movie = (Movie *)handle;
	if (movie == NULL) {
		return 0;
	}

	float level = (float)volume / (float)MAX_BINK_VOLUME;
	if (level < 0.0f) level = 0.0f;
	if (level > 1.0f) level = 1.0f;
	movie->volume = level;
#if defined(_WIN32)
	if (movie->voice != NULL) {
		movie->voice->SetVolume(level);
	}
#else
	AIL_ex_set_pcm_volume(movie->pcm, level);
#endif
	return 1;
}

void __stdcall BinkSetSoundTrack(unsigned int, unsigned int *)
{
	// The game calls this with zero tracks when Miles handed it no DirectSound object to give Bink.
	// This player owns its own output device, so there is nothing to turn off.
}

int __stdcall BinkSetSoundSystem(BINKSNDSYSOPEN, BINKSNDPARAM)
{
	soundEnabled = true;
	return 1;
}

int __stdcall BinkOpenDirectSound(BINKSNDPARAM)
{
	return 1;
}

// 2026-11-24: picture movies (see openFrameMovie)
void __stdcall BinkAllowFrameMovies(int allow)
{
#if defined(_WIN32)
	allowFrameMovies = allow != 0;
#else
	(void)allow;
#endif
}

int __stdcall BinkFramePixels(HBINK handle, const void **pixels, int *pitch)
{
#if defined(_WIN32)
	Movie *movie = (Movie *)handle;
	if (movie == NULL || movie->pictures == NULL || !movie->frameDecoded || movie->pictures->current < 0 || pixels == NULL || pitch == NULL) {
		return 0;
	}
	*pixels = &movie->pictures->ring[movie->pictures->current][0];
	*pitch = (int)movie->pictures->width * 4;
	return 1;
#else
	(void)handle; (void)pixels; (void)pitch;
	return 0;
#endif
}

int __stdcall BinkFrameMovieReport(HBINK handle, char *text, int size)
{
#if defined(_WIN32)
	Movie *movie = (Movie *)handle;
	if (movie == NULL || movie->pictures == NULL || text == NULL || size < 1) {
		return 0;
	}
	FrameMovie *fm = movie->pictures;
	std::lock_guard<std::mutex> hold(fm->lock);
	snprintf(text, (size_t)size, "%u pictures of %ux%u at %u/%u a second from %s, %d helper threads, sound %s; %u decoded, %u skipped, waited for %u (%.0f ms)%s",
		(unsigned)fm->files.size(), fm->width, fm->height, fm->rateNum, fm->rateDen, fm->folder.c_str(), (int)fm->workers.size(),
		fm->pcm.empty() ? "none" : "yes", fm->decoded, fm->skipped, fm->waits, fm->waitedMs, fm->failed ? "; a picture did not decode, the movie ended on the one before" : "");
	return 1;
#else
	(void)handle; (void)text; (void)size;
	return 0;
#endif
}

} // extern "C"
