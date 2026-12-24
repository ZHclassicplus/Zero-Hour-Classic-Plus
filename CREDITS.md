# Credits: who made this possible

**In one minute.** Many people stand behind this mod, and most of them do not know us. Electronic Arts made the game and gave its source code to everybody. Olcay Seygan and others made a modern game of that code, and we started from it. The makers of Beyond All Reason and Recoil showed the world how very big battles are done, and we learned from them. Others made a command bar, fonts and small programs that everybody may use. This page names them and says what we thank them for. Nobody named here has endorsed this mod.

## The game

**Electronic Arts** made Command & Conquer Generals and Zero Hour in 2003. In February 2025 it released the source code under the GNU GPL, version 3, with additional terms. Without that there would be nothing here. Thank you.

"Command & Conquer" is a trademark of Electronic Arts Inc. EA has not endorsed and does not support this product.

## The source we started from

Our program is a changed version of **Zero Hour Reforged 4.0.0 by Olcay Seygan**: <https://github.com/olcayseygan/CnCGeneralsZH-Reforged>. Licence: GNU GPL, version 3 or later, with EA's additional terms.

It gave us a very good start: a 64-bit program, drawing with Direct3D 11, the rules running beside the picture, the timeline of the replays, the enlarged Classic bar, the texts in five more languages and many of EA's old mistakes repaired. With it came the work of these people:

- **İlyas Akın**: the versions for macOS, Linux and Windows on ARM processors
- **Andreas Berger** and **Shin-Aska**: help and a repair for the macOS and Linux versions
- **GeneralsOnline**: a program part for an online lobby: <https://www.playgenerals.online>. It is in the source code only, not in our programs

Thank you all. Mistakes in our changes are ours, not theirs.

## xezon

One man deserves more than a line in a list. **xezon** has worked on this game for many years, for free. He made GenTool, which gave Generals and Zero Hour the wide screen, better controls and a guard against cheaters. He made Control Bar Pro together with FAS. He looks after TheSuperHackers' version of the game's code, and in his videos you can watch him repair it, line by line. It looks like a full-time job, and he does it for people he has never met. Very few have given so much of their time to so many players. That this game is still alive after more than twenty years is also his work. Thank you, xezon.

## TheSuperHackers

TheSuperHackers keep EA's old code alive. They repair it, and they show every change to everybody. Many repairs in this program are theirs. Each one carries their name in the code where it is. The network part of the program builds on the GameSpy code they look after, and Control Bar Pro is at home with them too. Much of what runs well here, runs well because of them. Thank you.

- Their version of the game's code: <https://github.com/TheSuperHackers/GeneralsGameCode>
- Control Bar Pro: <https://github.com/TheSuperHackers/GeneralsControlBar>

## Thank you, Beyond All Reason and Recoil

Beyond All Reason is a free strategy game with enormous battles. Recoil is the engine under it, and it grew out of the Spring engine. The people behind them are volunteers, and they show everything they do to everybody. We read how they do it: how a battle is shared among many processor cores, how a whole army is drawn in a few strokes, and how the rules can run at 30 steps a second while the picture stays smooth. Then we wrote our own code from what we learned. You showed us that it can be done, and you left the door open for everybody who wants to learn. That is a great gift. We thank every one of you for it with all our heart.

- Beyond All Reason: <https://github.com/beyond-all-reason/Beyond-All-Reason>
- Recoil: <https://github.com/beyond-all-reason/RecoilEngine>

No code and no art of theirs is in this beta. If you like big battles, please play their game too.

## A talk that helped us

**Creative Assembly and Intel** told everybody how they did it in Total War: Warhammer III. We learned from the talk "Decoupled Workloads on Hybrid CPUs" by Steve Hughes (Intel) and Scott Pitkethly (Creative Assembly). It explains that not everything in a game must be worked out again for each picture, and how other cores of the processor can do that work in their own time. Thank you. These are the slides of their talk of March 2023 on the same subject: <https://game.intel.com/wp-content/uploads/2024/02/GameDev2023_Hybrid_WARHAMMER_III_v1.pdf>

## The command bars

- **Control Bar Pro 1.2** by **FAS and xezon**, made from EA's bar. MIT licence, Copyright (c) 2021 xezon: <https://github.com/TheSuperHackers/GeneralsControlBar>. Our Frosted Glass bar also keeps the places of its buttons.
- **The Competitive Edition** by **ExiLe**, made from Control Bar Pro 1.0.1 by FAS and xezon. The quiet colours of our bars follow its example. The bar itself is not in this download.
- **Classic**: EA's own bar, made larger by **Olcay Seygan**.
- **Frosted Glass**: ours.

## The voices of the countdowns

When a computer player aims a superweapon at you, its general counts the last seconds. We made these lines with the voice software of ElevenLabs, after the generals of the game. The actors of the game did not speak them and have nothing to do with them. If you are one of them and do not want this, tell us, and we take them out.

## The keys

Most of the keys the game starts with come from the hotkey pack for the mod ShockWave by **Lemon, 1r0N^ and targaryen**: <https://www.moddb.com/addons/cc-shockwave-hotkeys>. Thank you. You can change every key in the options.

## Mirror Madness

The 24 maps are EA's Challenge maps, mirrored and built out by us. The land around them and the eight films show the real places the game speaks of. We made them with AI, and many of them began as pictures from above:

- **Granger, Kassad, Kwai:** Sentinel-2 cloudless 2025 by EOX IT Services GmbH, <https://s2maps.eu>, licence [CC BY-NC-SA 4.0](https://creativecommons.org/licenses/by-nc-sa/4.0/). Contains modified Copernicus Sentinel data 2025. We changed the pictures. What we made from them is under the same licence.
- **Townes, Alexander:** aerial photos (NAIP) of the US Department of Agriculture and the US Geological Survey
- **Leang, Tao:** Esri World Imagery. These pictures are the intellectual property of Esri and its licensors. The border lines in Leang's film: OpenStreetMap contributors
- **Thrax:** pictures made with AI
- **The Earth in the films:** by day Esri World Imagery (Esri, Maxar, Earthstar Geographics), the lights and the clouds from Adobe Stock

The lines the generals speak there were made with ElevenLabs too, like the countdowns. The sounds of the badge in the menu are made from EA's own.

## Parts of the program that others made

| Part | What it does here | By | Licence |
|:--|:--|:--|:--|
| [FFmpeg](https://ffmpeg.org) 8.1.2 | films and sound | the FFmpeg project | LGPL 2.1 or later |
| [LZ4](https://lz4.org) | packs data very fast | Yann Collet | BSD, 2 clauses |
| [Zstandard](https://github.com/facebook/zstd) 1.5.7 | packs the points a replay jumps to | Meta Platforms, Inc. and affiliates | BSD, 3 clauses |
| [zlib](https://zlib.net) 1.1.4 | packs and unpacks files | Jean-loup Gailly and Mark Adler | zlib licence |
| LZH-Light 1.0 | packs and unpacks files | Sergey Ignatchenko | its own, a free one |
| [miniaudio](https://miniaud.io) 0.11.25 | sound | David Reid | MIT No Attribution |
| [Mbed TLS](https://github.com/Mbed-TLS/mbedtls) 3.6.7 | safe connections. The part for an online service is still in the program, but not in use | the Mbed TLS contributors | Apache 2.0 |
| GameSpy SDK | EA's network code uses it | IGN Entertainment, Inc. | BSD, 3 clauses |
| [d3d8to9](https://github.com/crosire/d3d8to9), a small part of it | turns EA's old programs for the graphics card into a form that today's Windows takes | Patrick Mours | BSD, 2 clauses |
| [JSON for Modern C++](https://github.com/nlohmann/json) 3.11.3 | reads and writes data for the online lobby named above. In the source code only | Niels Lohmann | MIT |

This software uses libraries from the FFmpeg project under the LGPLv2.1. Its source code lies beside our download: https://github.com/ZHclassicplus/Zero-Hour-Classic-Plus/releases/download/beta-1/ffmpeg-8.1.2.tar.xz

## The fonts

All of them are free under the SIL Open Font License 1.1.

- **Inter** by the Inter Project Authors: <https://github.com/rsms/inter>
- **Philosopher** by the Philosopher Project Authors: <https://github.com/alexeiva/philosopher>
- **Montserrat Alternates** by the Montserrat Project Authors: <https://github.com/JulietaUla/Montserrat>
- **Marmelad** by the Marmelad Project Authors: <https://github.com/cyrealtype/Marmelad-Cyrillic>

The words in our new pictures are drawn with **Jost** (<https://github.com/indestructible-type/Jost>), **Barlow** (<https://github.com/jpt/barlow>) and **Cairo** (<https://github.com/Gue3bara/Cairo>), each by its Project Authors.

## Zero Hour Classic +

**Criteria** had the ideas, said what the game should be, and tested it day and night. He does not write code, and he wants everybody to know that.

**Claude**, an AI made by Anthropic, wrote the code: Claude Fable 5.2, Claude Opus 5.6 and Claude Opus 5.5, nearly always at the setting "max". The maps, models and pictures are the work of both.

What we are most proud of is the engine, Twin Turbo: 100 armies in one match.

Everything we made ourselves, the maps, models and pictures, is free for all. Use it, change it, make it better. You don't have to ask.

## Not connected, not endorsed

Zero Hour Classic + is not connected to and not endorsed by Electronic Arts, Olcay Seygan and the contributors of Zero Hour Reforged, TheSuperHackers, ExiLe, ElevenLabs, EOX, Esri, Adobe, GeneralsOnline, Beyond All Reason, Recoil, Creative Assembly, Intel, FAS, xezon, the makers of the parts and fonts above, or Anthropic. If something in this mod is bad, it is our fault and not theirs.

And thank you to everybody who still plays this game after more than twenty years.
