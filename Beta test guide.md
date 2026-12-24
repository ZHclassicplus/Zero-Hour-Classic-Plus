# Beta test guide

**In one minute.** You are one of the first ten people who play Zero Hour Classic +. Until now it has run on two computers only. We do not know what it does on yours, and that is what we ask you to find out. Install it, try the eleven things below, and tell us what goes wrong. Small things count too. Your own Zero Hour stays as it is. EA has not endorsed and does not support this product.

## Install in five steps

1. Have Command & Conquer Generals Zero Hour on your PC, for example from Steam.
2. Download the zip file: https://github.com/ZHclassicplus/Zero-Hour-Classic-Plus/releases/tag/beta-1. Right-click it and choose "Extract All".
3. Open the new folder and double-click "Install Zero Hour Classic +.bat".
4. The installer finds your Zero Hour and shows where the new game goes. Press Enter.
5. Start the game from the desktop. The first start takes longer than the later ones.

## What Windows may ask

- **A blue window, "Windows protected your PC".** Windows does not know this game yet. Click "More info", then "Run anyway".
- **The firewall**, when you open Multiplayer > Network. Click "Allow" for private networks, or others do not see your game.
- **Your antivirus program takes a file away.** Please do not switch it off for us. Tell us what it said.
- **Smart App Control** (Windows 11). While it is on, the game cannot start. The installer tells you. Whether you switch it off is your decision. It is fine to say no.

## Eleven things to try

1. **The first picture.** Is it sharp? Does it fill the screen? Does the camera fly through the city?
2. **Options.** Change something, leave the game, start it again. Is it kept?
3. **A small skirmish.** You against one Easy computer player on a small map, for ten minutes.
4. **The command bar.** In the match press Esc, then Edit Mode. Try the three bars. Move the small map and save.
5. **Save and load.** Save a match, leave it, load it again. Alt+S saves at once.
6. **A replay.** Open your last match in the list of replays. Click on the timeline, once forwards and once back.
7. **A full map of the old kind.** 8 players, all seats full, for twenty minutes.
8. **Dead Man's Tide with 10 computer players.** Click on the number of a seat to add one. After two minutes the water runs out. Send some soldiers and a tank onto the sea floor. What happens when the water comes back?
9. **Copenhagen Fortification with 30 computer players.** The window closes and opens again when the match starts. That is normal. Play for twenty minutes or longer. Does it stay smooth?
10. **Take command and conquer.** Open a replay of your own match against the computer. Stop it where it went wrong, take your army back, and play on from there.
11. **What you like best.** A mission, a general's challenge, or a match with a friend in your home network who has this beta too.

Do you have a microphone? Then try the voice controls too: main menu > Voice Controls > SWITCH ON. The game first tells you what it will do. After that hold the space bar in a match and say "prepare to strike". If it says that the English speech recognition is missing: Windows Settings > Time & language > Language, and add English (United States).

If your PC is not a fast one, take fewer computer players and tell us. We want to know where it gets slow.

## What we want to know

- **Your computer:** processor, graphics card, memory, screen size, Windows 10 or 11
- **What happened**, and what you expected
- **When:** the map, the number of players, the minute of the match, the time on your clock
- **Again?** Does it happen each time?

## Where the files are

In the game's folder (right-click the icon on your desktop > "Open file location"):

- `DebugLogFile.txt`: the game's diary of the last start
- `DebugLogFile30.txt`: the same for big maps
- the same two names with `Prev`: the start before that. Older ones are gone, so copy them soon after a fault.

In Documents > "Zero Hour Classic + Data":

- `ReleaseCrashInfo.txt`: only there when the game has crashed
- `Replays`: each match has a file ending in `.rep` and one ending in `.saves`
- `Save`: your saved matches
- `sshot` files: pictures you made in the game with the key F12

## How to send them

Put the diary files, `ReleaseCrashInfo.txt` and the `.rep` file into one zip file and send it to https://github.com/ZHclassicplus/Zero-Hour-Classic-Plus/issues. Keep the `.saves` file, but send it only if we ask. It can have hundreds of MB. The diary files are plain text. Your Windows user name can stand in them as a part of folder names, so look into them first.

## Known not to work yet

- More than 8 people in a network game. Computer players can fill a big map up to 100 players. We tested that with two PCs and 98 computer players.
- Big maps are not sent to other players. Copy the map's folder to every PC. The room says who does not have it.
- The Online button only says that there is no online service yet.
- Mirror Madness is not in this beta.
- The first explosions of the first match can stop the picture for a moment.

## How to remove it

Windows Settings > Apps > "Zero Hour Classic +" > Uninstall. Your settings, saves and replays stay until you delete the folder "Zero Hour Classic + Data" yourself. Your own Zero Hour is not touched.

Thank you for your time.
