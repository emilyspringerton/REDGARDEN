# Apocalypse City: BIG_O as a 10v10 REDGARDEN map

*2026-12-22. Status: SUPERSEDED the same day, no code. The founder wants the shooter ("your horder fights my
horde"), so it is being built in SHANKPIT: `SHANKPIT/docs/BIGO_WAR_NORTHSTAR.md`. Kept for what it found out about both codebases.*

Founder: "basically we want to make the BIG_O game mode (the megabonkification of shankpit) and bring it to redgarden 10v10
parity im not sure what that looks like exactly ... shankpit bigo as it stands right now is not multiplayer so what if redgarden
was set in this crazy apocalypse city?" A pasted AI answer proposed the reverse (REDGARDEN's rules inside SHANKPIT). It was
checked against both codebases; what survived is below.

## The mode in one paragraph

Two teams of ten fight over a ruined city, and the city fights both. Streets are the lanes. A shared horde is the third team.
Kill coloured zombies, bank their DNA, and **your lane waves come out as that strain**: that is how a team farms, and how it wins.
First team to 2000 from holding the five points wins, twelve minutes at most, exactly as today.

## Which game: REDGARDEN (recommended)

| | Build it in REDGARDEN | Build it in SHANKPIT |
|---|---|---|
| 10v10, matchmaking, bots that fill it | live today | team modes exist, not at this size with objectives |
| Lanes, towers, points, shop, 31 heroes | live today | none |
| BIG_O's rules | port the good ones | exist, but for one local player: `players[0]` appears 37 times across the run, the cars and the AI, and the server never runs them |
| Room for the bodies | the horde gets its own list | everything shares 70 player slots; BIG_O's own caps already exceed what is left after 20 heroes |
| The city | must be built: the sim is flat and only knows 32 round obstacles | exists |
| First person, guns, cars, rooftops | no | yes |

REDGARDEN needs a map. SHANKPIT needs a multiplayer MOBA. The map is the smaller job. The cost is real: this is the city seen from
above with heroes, not BIG_O's shooter with nineteen other people. If the shooter is the point, the answer is SHANKPIT, and the
first job there is making BIG_O work for two players, not a MOBA.

## What the city changes

- **Map.** One fixed city, 3 x 3 blocks, about 1.5 times today's width. The four inner crossings and the plaza in the middle block are
  the five points. Buildings are solid boxes that stop heroes, creeps and shots. Flat: no rooftops in the first version.
- **The horde, team three.** Up to about 60 zombies, thickest in the middle, hostile to everyone. They need their own small packet
  (about 6 bytes each): the main snapshot is 1244 bytes and a hero chunk 1460, so neither has room.
- **DNA is the farm.** Last-hit a strain and your team banks a strand. Enough of one colour and your next waves are that strain:
  FROST slows, ROT burns, JITTER runs past towers, TITAN breaks them, CLIMBER cuts straight over buildings. The enemy sees what is
  coming and can deny it by taking the same colour first.
- **Cards without the pause.** REDGARDEN counts XP but spends it on nothing. Levels offer a card, picked with one key while the
  match runs (waiting out a respawn is the natural moment). Three or four a match, only cards that make sense here
  (BORROWED TIME, BREAKER, GRAVEDIGGER, BUTCHER to start).
- **Heat is the comeback.** The team that is ahead draws The Men. It replaces nothing: synergy decay stays.

## What the paste got wrong, or that we leave out

- **Living blocks that convert by adjacency.** That grid is not in the arena. It belongs to the card game, which the founder
  cancelled as boring (NORTHSTAR 13). The five points already do this job.
- **"Both games compile their core rules from PARENA."** Mostly not here: `arena_game.c` is 7,576 hand-written lines beside about 600
  generated ones. New rules for this mode go in PARENA; the old ones are not rewritten first.
- **Nexus and "hold 60 %".** Two more ways to win, on top of one that works. Not now.
- **Moving the RL league to SHANKPIT.** The team environment already runs here. It cannot see walls or a horde, so the first city
  bots are the hand-written ones; retraining comes after the mode is fun.
- **Already here:** the four Kings, base shops, fountains, Gae Bolg, Masamune, synergy decay.

## Order of work

Each step is playable, sits behind a map switch so the live 10v10 is untouched, and ends with twenty bots finishing matches.

1. **The city.** Boxes, streets, collision, bots and waves that walk streets instead of into walls. *Is it a good map?*
2. **The horde.** Third team, own packet. *Is the middle scary and worth it?*
3. **DNA waves.** *Do teams fight over colours?* This is the step that decides whether the mode is good.
4. **Cards**, then **The Men**.

Riskiest: step 1. Twenty heroes and every wave must find their way round buildings, and today they walk in straight lines.
