# Portal64 DS (first playable build)

A Nintendo DS version of the ten Portal64 test chambers (00-09) for DS, DS Lite and DSi.
The chamber layouts are converted from the Portal64 v0.14 .blend files.
The renderer and physics are new C code written for the DS; the N64 code was not carried over.

## Run it
Copy portal64ds.nds to the R4's microSD card and launch it. It needs no extra files.

## Controls
D-pad move, stylus drag or A/B/X/Y look, L blue portal, R orange portal,
SELECT jump (or pick up / drop a crate you are aiming at), double tap jump, START pause.

## Menus
Title, Load Game (opens any chamber), pause, and the Options tabs from Portal64.
D-pad chooses and adjusts, A selects, B goes back, L/R switch tabs.
Greyed options (audio, captions, language, moving portals) are not ported.
Settings and progress are not saved after power off.

## Screens and art
The bottom screen shows art/bottom_title.png, bottom_game.png or bottom_pause.png.
art/portalgun.png is drawn over the view while playing.
After changing a PNG, run: python3 tools/makeart.py, then ./build.sh

## Performance mode (Options > Video)
Caps at 60 fps instead of 30, draws flat full-bright surfaces and turns off see-through
portals (they show as solid discs and still teleport).

## Frame rate
Capped at 30 fps. Each portal view is captured at 128x128 on its own hardware frame.
With two portals on screen they take turns, so each view refreshes at 15 Hz.
Tested only in the DeSmuME emulator, which does not reproduce real DS CPU timing.

## Differences from Portal64
- Working: walking, jumping, both portals with momentum, see-through views, crates, buttons,
  doors, fizzlers, exit elevators.
- You have both portals in every chamber from the start (no scripted gun progression).
- Not ported: moving platforms, energy balls, turrets and other hazards beyond goo and falling,
  cutscenes, dialogue, sound, saving, animated models.
  Use Load Game to skip a chamber that needs one of these.
- Doors that relied on unported triggers open when you walk up to them.
- No Valve textures or sounds are included. Surfaces use simple generated textures
  (light = takes portals, dark = does not).

## Build
    BLOCKSDS=/path/to/blocksds ./build.sh
To regenerate the chamber data (needs Blender):
    blender -b --python tools/convert.py -- /path/to/portal64 arm9/levels_data.c
The included ROM was built with a BlocksDS libnds compiled using Ubuntu's ARM GCC.
build.sh has not been tried against an official BlocksDS install.
