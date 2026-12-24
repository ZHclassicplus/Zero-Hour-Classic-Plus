/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2025 Electronic Arts Inc.
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/
// Modified 2026 by İlyas Akın for the macOS/Linux port; see NOTICE.md and the git history.
// Modified for Zero Hour Classic +, December 2026, by Criteria with Claude (AI by Anthropic)

/*
** The Direct3D 11 device, its swap chain and the two views that hang off it.
**
** This is the bottom of the Direct3D 11 backend and it knows nothing about the game: a
** device, a back buffer, a depth buffer, a clear and a present.  Everything above it - the state
** translation, the combiner programs -ffshader generates, the two .vso rewrites - is built on this
** and can be written against a device that already exists rather than one being designed at the
** same time.
**
** It creates on hardware and falls back to WARP, and it can be created with no window at all,
** which is what lets a test run it: a device with no swap chain has no back buffer and cannot
** present, and Create_Offscreen says so by refusing both.  ZH_DX11_DRIVER (warp or null) forces the
** driver for measuring; the NULL driver's back buffer is a texture and its present does nothing.
**
** Nothing here is bound to D3D9's rules.  A D3D11 device is not lost by an alt-tab, so there is no
** TestCooperativeLevel and no Reset_Device; a resize is DXGI's ResizeBuffers and the views are
** rebuilt around it.  A device is removed rather than lost, which is a driver reset or a removed
** adapter, and Device_Removed_Reason reports it.
*/

#ifndef DX11DEVICE_H
#define DX11DEVICE_H

#include <d3d11.h>

class DX11DeviceClass
{
public:
	DX11DeviceClass();
	~DX11DeviceClass();

	// Ask for the validation layer on the next Create.  It reports every misuse D3D11 otherwise
	// answers by drawing nothing - a vertex buffer bound at the wrong stride, an input layout that
	// does not match the shader's signature, a constant buffer too small for what the shader
	// declares - and there is no other way to be told about any of them.  It needs the graphics
	// tools feature installed; without it the create is refused and this falls back to a device
	// without it, so asking is always safe.
	void Request_Debug_Layer() { DebugLayerRequested = true; }
	bool Has_Debug_Layer() const { return DebugLayerPresent; }

	// Multisampling for the scene, asked for before Create: 0 or 1 is none, otherwise 2, 4, 8 or 16.
	// The swap chain keeps one sample, because a flip chain refuses more; the scene is drawn into
	// the post chain's multisampled target over a multisampled depth buffer, and resolved on its way
	// to the screen.  Create_Views grants the most the device offers at or under the request for the
	// scene's colour formats and its depth together, so an unsupported count degrades rather than
	// failing the device.
	void Request_Sample_Count(unsigned samples) { RequestedSamples = samples; }
	// What Create_Views granted: one when the scene is not multisampled.
	unsigned Get_Sample_Count() const { return SampleCount; }
	/* (G304) Of a picture drawn bigger than the screen several pixels go into each of the screen's, every one with samples of its own.
		 From 150% on four samples a pixel are more to a pixel of the screen (nine at 150%, sixteen at 200%) than eight are without the
		 scale, and there is half as much to write, to test, to shade the shadows by and to bring down to the screen. */
	void Set_Scene_Percent(unsigned percent) { ScenePercent = percent; }
	unsigned Get_Scene_Sample_Count() const
	{
		return (ScenePercent >= 150 && SampleCount > ScaledSamplesMost) ? ScaledSamplesMost : SampleCount;
	}
	static unsigned ScaledSamplesMost;		///< 4; a test run may ask for another (DX11Post_Set_Scaled_Samples)
	// One sample for the rest of the run, resizes included: the backend could not make the pass
	// that resolves the multisampled depth.
	void Drop_Multisampling();

	// A device with a window: swap chain, back buffer, depth buffer, the lot.  Width and height
	// are the back buffer's, not the window's, so a borderless window and a fullscreen mode ask
	// for the same thing.
	bool Create(HWND window, unsigned width, unsigned height);

	// A device with no window.  It draws into whatever render target is given to it and cannot
	// present.  Tests use it, and so does anything that wants a device before there is a window.
	bool Create_Offscreen();

	void Release();

	bool Is_Created() const { return Device != NULL; }
	bool Has_Swap_Chain() const { return SwapChain != NULL; }

	// True when the adapter was created by WARP rather than by a driver.  The picture is the same
	// and the speed is not, so anything measuring frame time has to know which one it got.
	bool Is_Software() const { return Software; }

	ID3D11Device * Get_Device() const { return Device; }
	ID3D11DeviceContext * Get_Context() const { return Context; }
	ID3D11RenderTargetView * Get_Back_Buffer_View() const { return BackBufferView; }
	// The single-sample depth buffer: the swap chain's, a same-size render target's, and with
	// multisampling the scene's depth resolved (DX11BackendClass::Resolve_Scene_Depth).  Always the
	// back buffer's size: with the render scale up it is what the interface tests against, and the
	// scene's depth is filtered down into it once the world is finished (Downsample_Scene_Depth).
	ID3D11DepthStencilView * Get_Depth_Stencil_View() const { return DepthStencilView; }
	// The scene's depth read as a texture, for the passes that want the frame's own depth: the
	// surface above, or with the render scale up the scene's own at the scene's size.
	ID3D11ShaderResourceView * Get_Depth_Texture() const
	{
		if (Scene_Is_Scaled()) {
			return (ScaledResolveTexture != NULL) ? ScaledResolveTexture : ScaledDepthTexture;
		}
		return DepthTexture;
	}
	// Where the multisampled depth is resolved to for those passes: the surface above, or the
	// scaled scene's own single-sample depth.
	ID3D11DepthStencilView * Get_Resolved_Depth_View() const
	{
		return Scene_Is_Scaled() ? ScaledResolveView : DepthStencilView;
	}
	// The multisampled depth the scene is tested against while it goes into the post chain's
	// multisampled target, and the same surface as a texture for the resolve.  Null at one sample.
	ID3D11ShaderResourceView * Get_Multisampled_Depth_Texture() const
	{
		if (Scene_Is_Scaled()) {
			return (ScaledResolveView != NULL) ? ScaledDepthTexture : NULL;
		}
		return SceneDepthTexture;
	}
	// True while the scene view is the multisampled one.
	bool Scene_Is_Multisampled() const
	{
		if (Scene_Is_Scaled()) {
			return ScaledResolveView != NULL;
		}
		return SceneView != NULL && SceneDepthView != NULL;
	}
	// The depth that goes with Get_Scene_View.
	ID3D11DepthStencilView * Get_Scene_Depth_View() const
	{
		if (Scene_Is_Scaled()) {
			return ScaledDepthView;
		}
		return Scene_Is_Multisampled() ? SceneDepthView : DepthStencilView;
	}

	// 2026-11-23: the render scale.  The scene is drawn bigger than the back buffer, into the
	// post chain's scene target at that size over a depth buffer of the same size made here, and
	// filtered down to the back buffer's size before the chain runs (DX11PostProcessClass).  The
	// interface is drawn at the back buffer's own size over the scene, as it always was.  Made by the
	// post chain whenever it makes its targets at a size other than the back buffer's, at the scene's
	// sample count; a refusal leaves nothing made and the scene at the back buffer's size.
	bool Make_Scaled_Depth(unsigned width, unsigned height);
	void Release_Scaled_Depth();
	bool Has_Scaled_Depth(unsigned width, unsigned height) const
	{
		return ScaledDepthView != NULL && ScaledWidth == width && ScaledHeight == height
			&& ScaledSamples == Get_Scene_Sample_Count();
	}
	// True from the frame's Begin_Scene, which hands over a scene view at the scaled size, until the
	// frame is taken to the screen (Set_Scene_View(NULL)).
	bool Scene_Is_Scaled() const { return SceneView != NULL && SceneScaled; }
	unsigned Get_Scene_Width() const { return Scene_Is_Scaled() ? ScaledWidth : Width; }
	unsigned Get_Scene_Height() const { return Scene_Is_Scaled() ? ScaledHeight : Height; }
	// The scene's pixels to one of the back buffer's, across and down.  One without the scale.
	float Scene_Scale_X() const { return Scene_Is_Scaled() ? static_cast<float>(ScaledWidth) / static_cast<float>(Width) : 1.0f; }
	float Scene_Scale_Y() const { return Scene_Is_Scaled() ? static_cast<float>(ScaledHeight) / static_cast<float>(Height) : 1.0f; }

	// Where the scene goes, which is not always the swap chain.  The post-process chain hands its
	// own texture's view over here at the top of every frame and the backend binds whatever it
	// finds, so nothing between the two knows the frame is being drawn somewhere else first.  NULL
	// puts it back on the swap chain, which is what an absent or a failed chain leaves behind.
	//
	// The view is borrowed, not owned: whoever handed it over releases it, and hands it over again
	// on the next frame if it is still there to hand over.  `scaled` says it is at the render scale's
	// size (Make_Scaled_Depth), so the scene's depth is the scaled one until the next hand over.
	void Set_Scene_View(ID3D11RenderTargetView * view, bool scaled = false)
	{
		SceneView = view;
		SceneScaled = scaled && view != NULL && ScaledDepthView != NULL;
	}
	ID3D11RenderTargetView * Get_Scene_View() const
	{
		return (SceneView != NULL) ? SceneView : BackBufferView;
	}

	unsigned Get_Width() const { return Width; }
	unsigned Get_Height() const { return Height; }

	// Rebuilds the swap chain's buffers and the two views around them.  DXGI refuses to resize
	// while a view still holds a back buffer, so both views go first.
	bool Resize(unsigned width, unsigned height);

	void Clear(float red, float green, float blue, float alpha, bool clear_depth);

	// present_interval is DXGI's sync interval: 0 for no wait, 1 for the next vertical blank.
	bool Present(unsigned present_interval);

	// True when the swap chain is the flip model with tearing allowed, which is the only kind the
	// compositor lets a window present faster than the monitor refreshes.
	bool Can_Tear() const { return Tearing; }

	// Wait, before a frame is built, until the waitable flip chain has room for it in its queue
	// (MAXIMUM_FRAME_LATENCY in the .cpp).  Once a presented frame and no more, or the count the wait
	// keeps drifts.  Returns at once on a chain without the wait (the blt model, an older Windows) and
	// after an occluded present; false only when the limit ran out first.
	bool Wait_For_Frame(unsigned timeout_milliseconds);
	bool Has_Frame_Wait() const { return FrameLatencyWaitable != NULL; }

	// What the last Present returned, for the one log line a refused present is worth.
	HRESULT Last_Present_Result() const { return LastPresentResult; }

	// D3DERR_DEVICELOST's replacement.  S_OK while the device is usable; anything else is a driver
	// reset or a removed adapter and the device has to be built again from scratch.
	HRESULT Device_Removed_Reason() const;

private:
	DX11DeviceClass(const DX11DeviceClass &);
	DX11DeviceClass & operator=(const DX11DeviceClass &);

	bool Create_Device(bool with_swap_chain, HWND window, unsigned width, unsigned height);
	HRESULT Create_Device_Guarded(bool with_swap_chain, D3D_DRIVER_TYPE driver_type, UINT flags,
		const DXGI_SWAP_CHAIN_DESC * swap_chain);
	bool Create_Views();
	void Release_Views();
	unsigned Granted_Sample_Count() const;

	ID3D11Device * Device;
	ID3D11DeviceContext * Context;
	IDXGISwapChain * SwapChain;
	ID3D11RenderTargetView * BackBufferView;
	ID3D11RenderTargetView * SceneView;
	ID3D11DepthStencilView * DepthStencilView;
	ID3D11Texture2D * DepthStencilTexture;
	ID3D11ShaderResourceView * DepthTexture;
	ID3D11Texture2D * SceneDepthSurface;
	ID3D11DepthStencilView * SceneDepthView;
	ID3D11ShaderResourceView * SceneDepthTexture;
	// the render scale's: the scene's depth at its size and sample count, and with samples the same
	// resolved to one for the passes that read it
	ID3D11Texture2D * ScaledDepthSurface;
	ID3D11DepthStencilView * ScaledDepthView;
	ID3D11ShaderResourceView * ScaledDepthTexture;
	ID3D11Texture2D * ScaledResolveSurface;
	ID3D11DepthStencilView * ScaledResolveView;
	ID3D11ShaderResourceView * ScaledResolveTexture;
	unsigned ScaledWidth;
	unsigned ScaledHeight;
	unsigned ScaledSamples;
	unsigned ScenePercent;			///< (G304) the render scale the scene is drawn at
	bool SceneScaled;

	D3D_FEATURE_LEVEL FeatureLevel;
	unsigned RequestedSamples;
	unsigned SampleCount;
	unsigned Width;
	unsigned Height;
	bool Software;
	bool DebugLayerRequested;
	bool DebugLayerPresent;
	bool Tearing;
	UINT ChainFlags;					// what the chain was made with, which ResizeBuffers must repeat
	HANDLE FrameLatencyWaitable;		// the waitable chain's handle, closed by Release
	HRESULT LastPresentResult;
};

#endif // DX11DEVICE_H
