# How to build the program from the source

**In one minute.** This version builds on Windows only. You need Windows, Visual Studio 2022 (the free Community edition is enough), Git and an internet connection. Then one command does the work: `build.bat`. It fetches what is missing, builds the program and puts it into the folder `GeneralsMD\Run`. You build twice, because the game has two programs: one for small maps and one for big maps. The easiest way to try your own program is to put it into a copy of the installed beta. EA's game files are not in the source. They come from your own Zero Hour.

> We built both programs of the beta this way on 24 December 2026, out of this source, on our own PC. Nobody has followed this page on a fresh PC yet. If something is missing, please tell us.

## 1. What you need

- Windows 10 or 11, 64-bit.
- **Visual Studio 2022** with the workload "Desktop development with C++". One part must be in it: "C++ ATL" for the x64 tools. If you use only the Build Tools, add the component `Microsoft.VisualStudio.Component.VC.ATL`.
- **Git**, so that the command `git` works in a command window. The build uses it to put one small change into a library.
- The program CMake prepares the build. It comes with Visual Studio 2022, and `build.bat` finds it there.
- Free space: about 6 GB for each of the two programs, so 12 GB for both. Visual Studio itself needs more.

Only 64-bit works. A 32-bit build stops at once with a message.

## 2. Get the source

```
git clone https://github.com/ZHclassicplus/Zero-Hour-Classic-Plus.git
```

Keep the path of the folder short, for example `C:\src\zerohour`.

## 3. Build

Open a command window in the source folder:

```
set ZHR_NO_ADDONS=1
build.bat Release generals
```

The first line is important. Without it, the script also downloads the big picture packs of the source we started from. They are several gigabytes, and our game does not need them.

What `build.bat` does, in this order:

1. It looks for CMake.
2. It downloads the parts that are not in the source: zlib 1.1.4, LZH-Light 1.0, headers for DirectX 8, the GameSpy SDK, miniaudio 0.11.25 and Mbed TLS 3.6.7. This happens only once.
3. It prepares the build in the folder `build64`.
4. It builds the program.
5. It copies `generals.exe`, the five FFmpeg files and the settings into `GeneralsMD\Run`.

On our PC with 24 processor cores a build takes three to four minutes. The first one takes longer.

More commands:

| Command | What it does |
|:--|:--|
| `build.bat` | builds everything, also the test programs |
| `build.bat Debug generals` | builds the slow version for finding mistakes. We have not tried it with our changes |
| `build.bat Release test` | builds and runs the tests. We have not tried it: the tests are from the source we started from, and some may fail because of our changes |
| `build.bat clean` | deletes the build folder and starts from zero |

If your PC needs other settings, write them into a file `build.local.bat` beside `build.bat`. Git ignores this file.

## 4. The two programs

The game works out its rules in steps. The number of steps a second is fixed when the program is built. It stands in this file:

`GeneralsMD\Code\GameEngine\Include\Common\LogicRate.h`

| Program | The line in the file | Plays |
|:--|:--|:--|
| `generals.exe` | `#define CLASSICPLUS_LOGIC_HZ 60` | the menus, the missions, and matches on maps with fewer than 32 start places, alone or in the network |
| `generals30.exe` | `#define CLASSICPLUS_LOGIC_HZ 30` | matches on maps with 32 start places or more, alone or in the network |

So build once as it is. Then change 60 to 30, build again, and name the second result `generals30.exe`. Only 60 and 30 work. It is best to use two copies of the source folder, one for each number. Then you do not build everything again each time.

`CLASSICPLUS_SEATS 100` in the same file is the number of seats. Leave it as it is.

## 5. Try it

1. Install the beta.
2. Copy its whole folder to another place. The copy needs about 4 GB.
3. Put your `generals.exe` and your `generals30.exe` into the copy.
4. Start `generals.exe` there.

This way EA's files, our settings, our pictures and the maps are all in their places. Your program uses the same folder for settings, saves and replays as the installed beta.

The settings files in the source tree are older than those of the beta. For the game, use the beta's files.

In a network game all players need programs from the same source. The game compares a number that is worked out over the source files. It does not matter who built them.

## 6. Mac and Linux

This version builds on Windows only. Our changes use names that only Windows knows, for example in `InGameUI.cpp`.

The scripts `build-macos.sh` and `build-linux.sh` came with Zero Hour Reforged, the source we started from. They belong to its versions for Mac and Linux. With our changes they do not work, for now.

## 7. When it does not work

- "cmake.exe not found": Visual Studio 2022 is missing, or it has no C++ workload.
- "fetching the third-party sources failed": no internet, or `git` is not installed.
- The game starts and stops at once: EA's files are not beside it. Use a copy of the installed beta, as in part 5.
- Something else: https://github.com/ZHclassicplus/Zero-Hour-Classic-Plus/issues
