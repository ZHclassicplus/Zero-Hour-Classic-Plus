# What Zero Hour Classic + changed, and why

**In one minute.** We wanted the classic game of 2003, only with far more players. So most of our work is in the part you do not see: the engine, the program under the game. It shares its work among many processor cores. On our test computer a match with 100 computer players still has its full speed after 17 minutes. There are also new maps, new command bars, replays that jump and a new main menu. Some rules are not exactly as EA made them. The second half of this text lists them openly.

**Where we started.** In 2025 Electronic Arts gave the source code of the game to everybody. Olcay Seygan and others made Zero Hour Reforged from it, and we started from their version 4.0.0. Many good things were there before us. We say so each time. Their own list of changes is [here](https://github.com/olcayseygan/CnCGeneralsZH-Reforged/blob/v4.0.0/CHANGELOG.md).

## 1. Many players

**What.** A skirmish has up to 100 seats: you and up to 99 computer players. In EA's game it was 8. In the skirmish room, one box fills all seats, and another sets the level of all computer players at once. A network game still has 8 seats for people. On a big map the host can let computer players take all the other places, up to 100 players in all.

**Why.** We like very big battles. More seats alone were not enough. EA's game had a small notebook for the plans of its computer players. With more than about 15 of them it was full, and the later ones never attacked. Now there is room for everybody.

## 2. Twin Turbo, the engine: many processor cores

**Its type** is called parallel deterministic lockstep. *Deterministic lockstep* is how most games of this kind play over a network: every PC works out the whole battle by itself, step by step, and only the players' orders travel. So every PC must come to exactly the same result. That is why the rules normally run on one core. *Parallel* means that here several cores share each step. We are not alone with that: Recoil, the engine under Beyond All Reason, does it for parts of its rules, and we learned from it. *Twin Turbo* is our name for it, because it has two speeds (see 4).

**What.** A game has two big jobs. It works out the rules: who moves, who shoots, who dies. And it draws the picture. EA's game did one after the other. In the source we started from, the two jobs already run side by side. We gave both of them helpers, so that several cores share each job.

**Why.** One core alone is too slow for 100 armies. In our test with 100 computer players about 12 of the 32 threads of the processor were busy. (A thread is one row of work. Some cores can do two at once.) The result must be the same on every computer, or replays and network games break. We check that with recorded matches, on two different computers. We also played a network match with two PCs and 98 computer players. The PCs compared their game 900 times in five minutes, and it was the same every time.

## 3. Drawing with Direct3D 11

**What.** Direct3D 11 is the part of Windows through which a game talks to the graphics card. The source we started from draws with it already. We changed how big battles are drawn. Things that look alike go to the card together, not one by one. The helpers prepare shadows, smoke and the bars over the units.

**Why.** In a big battle the processor needed much of its time only to tell the card what to draw.

## 4. Big maps at 30 steps a second, small maps at 60

**What.** The game works out its rules in steps. EA's game made 30 steps a second. The source we started from makes 60, and small maps stay like that. A skirmish on a map with 32 start places or more plays with 30 again. For this there is a second program in the game's folder, `generals30.exe`. The game changes to it by itself when a big match starts, and back afterwards. The window closes and opens again for a moment. That is normal.

**Why.** With 30 steps, each step has about 33 ms, not 17. (1 ms is a thousandth of a second.) A big battle needs this time. The picture stays smooth, because the units are also drawn on their way between two steps.

## 5. Take command and conquer: replays that jump, and that you can play on

**What.** Stop your replay at any moment, take your army back, and play the battle on from there. The game records it as a new replay. It works with skirmishes and with the matches against the generals, not yet with network matches.

The replay also jumps. While you play, the game saves the whole match every 30 seconds, in a file beside the replay. Later you click on the timeline and the replay goes there, forwards or back. The timeline was there before us. New is that every match brings its own points to jump to.

**Why.** You find the good moments fast, and we find mistakes fast. The price is space: for 20 minutes with 100 computer players the file had 464 MB.

## 6. The city in the main menu

**What.** Behind the main menu lies a city. A camera flies through it: from the ships on the sea down into the streets, to the airport and along the coast. One round takes about two and a half minutes. We built the city ourselves, partly with EA's models.

**Why.** It is the first thing you see.

## 7. Command bars and the edit mode

**What.** There are three bars. Classic is EA's own bar, made larger by Olcay Seygan. Control Bar Pro is by FAS and xezon. Frosted Glass is ours, and new players start with it. In a match, press Esc and then Edit Mode. (Its full name is HUD Edit Mode. HUD means everything that lies over the picture.) You can move the pieces of the screen, make them larger or smaller, hide them and change their colours.

**Why.** Screens are wider and sharper than in 2003, and everybody likes the small map in another place.

## 8. New maps

**Dead Man's Tide** has 108 start places. The island in the middle has the shape of a skull. The sea is high at first. After two minutes it runs out and lays the sea floor open for half a minute, with wrecks and crates on it. Then it comes back, and so on for the whole match. After the first time, the paths between the islands stay dry. Soldiers who are caught by the water drown. A vehicle loses its driver and a fifth of its health, and whoever sends a soldier into it can have it. Colonel Burton, Black Lotus and Jarmen Kell can swim there.

**Copenhagen Fortification** has 100 start places. It is a star fort, a fortress in the shape of a star as people built them about the year 1700. It has walls, gates, ramps and bridges, water around it and a round keep in the middle. A second map shows the same fort in winter.

**Why.** EA's maps have room for 8 players at most. We made the land, the ground, the walls and the pictures with our own programs. The trees of the summer fort are EA's models with our leaves.

## 9. Voice controls

**What.** You hold the space bar and say a command, for example "prepare to strike" or "capture". The speech recognition of Windows works out the words on your own computer. Nothing you say is sent anywhere. It is off until you switch it on in the main menu under Voice Controls.

**Why.** In a big battle the mouse has enough to do.

## 10. What we measured

| Match | One step of the rules takes | It may take | Pictures a second |
|:--|--:|--:|--:|
| 64 computer players, an older test map | 13 ms | about 33 ms | about 260 |
| 100 computer players, an older test map | 17.6 ms | about 33 ms | about 200 |
| 100 computer players, Dead Man's Tide | 15.4 ms | about 33 ms | about 235 |
| 100 computer players, Copenhagen Fortification in winter | 20.7 ms | about 33 ms | about 195 |

Measured in minute 17 of a match, while the game played the recorded match again. The computer was a laptop with 24 processor cores and an NVIDIA RTX 4090 (the laptop version). The screen had 5120 x 1440 dots, with 8x smoothing of the edges. The older test map is not in this beta. A slower computer gets lower numbers. How much lower, we want to learn from this beta.

## 11. Our direction

We want the classic game. We add no new armies. The source we started from had one army more than EA's game, and we took it out. We do not want a new balance either. In many places we went back to EA:

- Jets fly and land as in 2003, only a little quicker in the turns (see our numbers below). Tanks turn at EA's speed.
- A tank shell does to a soldier what it did in EA's game.
- The Gattling Cannon, the Bunker, the Tunnel Network, the Quad Cannon, the Dragon Tank and the Rocket Buggy have EA's prices, health and range again.
- A building site stands in the way, and an enemy can see it and shoot it.

It is not all like EA's game yet. The rest is in the list that follows.

---

# What is not exactly as EA made it

We compared our game with the source code that EA published, and we read through our own settings. This list has what we know. If you find something else, please tell us. Many mistakes in EA's own settings are also repaired. That work came with the source we started from, and its list of changes names them.

## Came with the source we started from

| | In EA's game | Here |
|:--|:--|:--|
| Supply piles | stay empty when they are empty | fill up again: supplies for $600 every 40 seconds, faster with supply buildings beside them |
| Sight | you see everything in a circle | hills and buildings block sight |
| Small gaps in sight | there are none | a single hidden spot is shown when you see most of the ground around it |
| Building sites | see only themselves | see as far as the finished building, as soon as the work begins |
| Experience for a kill | all of it for the last shot | a quarter for the last shot, the rest for everybody who did damage in the last ten seconds |
| Healing and repairing | gives no experience | gives some |
| Planes that are shot down | leave no blast and no fire | explode and burn for some seconds where they fall. Their own side is spared |
| Idle hackers | wait for an order | start to work by themselves after ten seconds |
| Shots out of the fog | you do not see who shoots | you see the shooter for 2.5 seconds, but not if it is a stealth unit |
| Missiles | fly straight | sway a little on their way to targets on the ground |
| Your supply trucks and workers | look for supplies less far than those of a computer player | look just as far |
| Oil derricks, hospitals and houses that soldiers can enter | stay damaged | repair themselves slowly when nobody has shot at them for ten seconds |
| The missiles of the nuclear silo and the Scud Storm | fly lower | climb higher. They arrive at nearly the same time |
| Jets on the ground | turn on the spot | drive round the corners like a car |
| Destroyed vehicles | stop where they are hit | slide on, or are thrown up by the blast |
| Money of the computer players | on Hard they get gifts of money | they get half as much again for everything they earn, and up to three times as much while they are far behind. Prices and units are the same for all |
| Computer players on EA's maps | think as EA wrote it | think as in the source we started from. On maps in your own Maps folder, ours too, EA's computer players play, with our changes below |

## Ours: rules

| | In EA's game | Here |
|:--|:--|:--|
| Planes on maps with tall walls | keep their height over the ground right under them | climb in time before a wall, and do not dip into holes |
| Combat Bikes on maps with tall walls | drive up and down every cliff | drive down a wall, but not up |
| Computer players on maps with more than 24 start places | take the nearest enemy, but rather not one whom another computer player already attacks | always take the nearest enemy who can still build. They also build on start places that nobody uses any more |
| Computer players who have lost nearly everything | never give up | give up after 30 seconds when they have nothing left that can build or make new units |
| "Random" armies on maps with 56 start places or more | any army on any place | the outer places get American generals |
| Units whose way is blocked | ask for a new way again and again | wait a little longer each time before they ask again |

## Ours: numbers

These are changes from November 2026. They stay in this beta, because the game plays well with them.

| | EA's | Ours |
|:--|:--|:--|
| MiG, Raptor, Stealth Fighter, Aurora | turn 120 or 180 degrees a second | turn 20 percent faster, the King Raptor 25 percent |
| Chinook | speed 150 | speed 180. It also turns 20 percent faster |
| Missiles of the Comanche | fly for 1 second | fly for 3 seconds, turn three times as fast, and miss soldiers less |
| Fire Base | sees 360 far, shoots from 50 on | sees 720 far, shoots from 20 on |
| Lasers against missiles on the planes of the Air Force General | 4 shots a second | 5 shots a second |
| Spy Drone | flies by itself, nobody can shoot it | you can select it and send it, and an enemy can shoot it |

*This game is not a product of EA. EA has not endorsed and does not support it.*
