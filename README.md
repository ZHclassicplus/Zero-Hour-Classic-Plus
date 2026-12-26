EA has not endorsed and does not support this product.

# Zero Hour Classic +

**In one minute.** Zero Hour Classic + is a free mod for Command & Conquer Generals Zero Hour, the strategy game from 2003. You play the armies you know. Most of what is new is the program under them. A match can have 100 armies, many processor cores share the work, and the picture has the full size of your screen. You need your own copy of Zero Hour, and the mod never changes that copy. This is the first beta, December 2026. Things can go wrong. Until now the game has run on two computers only.

**[Watch the film](https://youtu.be/JGtBgrfBrnc)** on YouTube, four minutes: three generals show you around, and they make fun of the noob who asked for all this.

New: **[10,000 Raptors against 10,000 MiGs, and one nuke](https://youtube.com/shorts/JIVR3ZeqaDY)**. One minute, on YouTube. In-game footage from the next update, version 2. It is not out yet.

![Dead Man's Tide: an island in the shape of a skull, with many small islands around it, seen from above](<pictures/Dead Mans Tide from above.jpg>)

*Dead Man's Tide, a new map with 108 start places. The sea falls and rises. This picture is drawn from the map itself.*

![Copenhagen Fortification in winter: a fort in the shape of a star, with snow on its walls and a base in each round place](<pictures/Copenhagen Fortification in winter.jpg>)

*Copenhagen Fortification in winter, a new map with 100 start places, in a match with 100 computer players. Picture from the game.*

![The same fort in summer, from the same spot](<pictures/Copenhagen Fortification in summer.jpg>)

*The same fort in summer, from the same spot. Picture from the game.*

## What is in this beta

- **Twin Turbo, the engine.** Its type is called parallel deterministic lockstep, and it has two speeds. In plain words: in a network match every PC works out the whole battle by itself, only the players' orders travel, and many processor cores share each step of the rules. Small maps run at 60 steps a second, maps with 32 start places or more at 30. [CHANGES.md](CHANGES.md) explains it.
- **Big matches.** A skirmish has room for 100 armies: you and up to 99 computer players. Or up to 8 people in a home network, with computer players on all the other places.
- **New maps for big matches:** Dead Man's Tide and Copenhagen Fortification, which also comes in winter.
- **Mirror Madness.** The challenges against the generals, many times harder. Eight generals, three levels each. You stand in the middle of a mirrored map, between two, three or four enemy bases, and a timer runs. Each general has a film of his own.
- **Three command bars** to choose from. In the edit mode you put every piece of the screen where you like it.
- **Take command and conquer.** Stop your replay at any moment, take your army back, and play the battle on from there. It works with your matches against the computer. The replay also jumps: click on the timeline, and it goes there, forwards or back.
- **Ready to play.** The keys, the places on the screen and the look start the way we play the game ourselves. You can change all of it in the options.
- **The generals count down.** When a computer player aims a superweapon at you, its general counts the last seconds. You hear only what is aimed at you.
- **A new main menu** with a city behind it.
- **Voice controls**, off until you switch them on in the main menu. A small helper program then listens to your microphone while you hold the space bar. Windows works out the words on your own computer, and nothing you say is sent anywhere. The commands are in English, so Windows needs its English speech recognition.

[CHANGES.md](CHANGES.md) says what we changed and why. It also has the list of everything that is not exactly as EA made it.

## What is not in it

- There is no online service. You can play together in your home network.
- Big maps are not sent to other players. Everybody in the match needs the same map folder.
- There is no music and no original game file from EA in the download. The game takes them from your own copy.
- It is for Windows only. Zero Hour Reforged, the source we started from, also runs on Mac and Linux. Our version does not, for now: our changes use parts of Windows.

## What you need

- your own Command & Conquer Generals Zero Hour, for example from Steam
- Windows 10 or 11, 64-bit
- a graphics card with Direct3D 11 (this is the part of Windows through which a game talks to the card; nearly every card since 2010 has it)
- about 9 GB of free space while you install; after that the game and its maps take about 5 GB. On another drive than your Zero Hour, it needs 2.7 GB more
- for the biggest matches a fast computer with a lot of memory. In our test with 100 computer players the game alone used 5.4 GB. Both our computers have 32 GB or more. We have not tried less.

## How to install

1. Download both zip files, part 1 and part 2: https://github.com/ZHclassicplus/Zero-Hour-Classic-Plus/releases/tag/beta-1
2. Right-click **part 1** and choose "Extract All". Leave part 2 as it is. The installer finds it by itself.
3. Open the new folder and double-click "Install Zero Hour Classic +.bat".
4. Windows may ask first, because it does not know this game yet. Click "More info", then "Run anyway".
5. The installer finds your Zero Hour and shows where the new game will go. Press Enter.

The game is then on your desktop and in the start menu. To remove it: Windows Settings > Apps > "Zero Hour Classic +". Your settings, saves and replays stay until you delete them yourself.

The file README.txt in the download tells you more, also what to do when your antivirus program says something.

## If something goes wrong

Tell us here: https://github.com/ZHclassicplus/Zero-Hour-Classic-Plus/issues

Please write what you did, what happened, and what you expected. If you want to help us test, read the [Beta test guide](<Beta test guide.md>). It says which files help us and where they are.

## The source code and the licence

The program is a changed version of the source code of Zero Hour, which Electronic Arts Inc. released in 2025. We changed it in November and December 2026. Its licence is the GNU GPL, version 3 or later, with additional terms from EA: [LICENSE.md](LICENSE.md). You may use the code, change it and share it under the same licence. There is no warranty.

You find the complete source code of this version here: https://github.com/ZHclassicplus/Zero-Hour-Classic-Plus/tree/beta-1. [BUILDING.md](BUILDING.md) says how to make the program from it.

Everything we made ourselves, the maps, models and pictures, is free for all. Use it, change it, make it better. You don't have to ask. If you build something good from it, we are happy.

The art is the work of a human and an AI together. Some of it began as Criteria's own sketches, the AI did a big part of the work, and both went back and forth until it looked right. The voices are made with AI, not by the original actors. We do not claim to own any of it. Some pictures began as pictures from others, and those keep their own terms: see [CREDITS.md](CREDITS.md), "Mirror Madness".

What belongs to EA stays EA's. "Command & Conquer" is a trademark of Electronic Arts Inc. We name it only to say which game this mod is for.

## Thanks

We did not start from zero. Electronic Arts gave the source code to everybody. Olcay Seygan and the contributors of Zero Hour Reforged made a modern game of it, and we started from their version 4.0.0. TheSuperHackers repair EA's old code for everybody, and many of their repairs are in this program. From the makers of Beyond All Reason and Recoil we learned how big battles are done. FAS and xezon made one of our command bars. [CREDITS.md](CREDITS.md) names everybody and says what we thank them for.

None of them has endorsed this mod.
