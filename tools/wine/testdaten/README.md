# Test data without EA files

`generate.py` writes a complete, minimal data folder with which `GZHNeoZH.exe` starts without
EA archives and plays through an AI-against-AI game (skirmish). Everything is computed from the
script at call time (standard library only, the same bytes on every run): INI values, texts,
window layouts, textures, W3D models, maps (`TestWasser` has beach, sea, lake and river for the water shaders, `TestWasserNacht` is the same at night with fires at the water). Nothing comes from EA files
or was rebuilt after them; names and numbers are invented (two sides "TestAlpha" and "TestBravo").
The output does not belong in the repository.

    python3 tools/wine/testdaten/generate.py <target folder> [--polyhaven [1k|2k|4k]]
    python3 tools/wine/testdaten/pruefen.py [data folder]      engine parsers without the exe (fuzz harness)

`--polyhaven` replaces the noise textures of the terrain and the single-color models with CC0 photo textures from Poly
Haven (terrain 256 pixels per tile, models 512 x 512), rock and supply piles with Poly Haven models; with Blender buildings, vehicles and the rifleman are built
(textures from Poly Haven). Needs Pillow and, on the first run, a network; afterwards everything comes
from the cache. Game logic and maps stay the same, without the switch the output is unchanged.

`--partikel` lets the structures emit every kind of particle system without end: a streak longer than one chunk of the
streak renderer, heat haze, volume, additive, multiplied and alpha tested particles, smoke moved by drift and wind only,
a system of some 900 turning particles from a hollow box.

`--suspension` gives the vehicles bones: a tank with treads, a turret that looks around and a barrel with recoil, a
collector with four sprung wheels; they pitch, roll and bounce. These three vehicles are box models then, the rest stays detailed.
Each side starts with a tank, so games run differently.

`--attached` includes `--suspension` and hangs effects on these vehicles: glows of short-lived particles, streaks and
smoke at bones, a rotating light on the collectors, and a laser from the barrel of the tanks.

`--sound` adds tones generated at call time, each with a pitch of its own, and the events that play them: a menu click,
a looping sound at the headquarters, weapon shots, music (MP3) and speech on the shell map and a short intro video with
a sound track (needs the `ffmpeg` program). `tools/linuxnativ/audio_check.py` finds the tones in a recording. Without
the switch the data set has only a silent music file, and the game logic computes the same with both.

The target folder is the game folder (next to `GZHNeoZH.exe`). The engine reads loose files before archives,
the data set needs no archives.

## Models

The objects of both sides and of the town are modelled in Python (`gen_models.py`) and use what the model code of the
engine can do, so that a run under Linux covers it:

| What | Where |
|---|---|
| state models: damaged, badly damaged, rubble, night (lit windows, lamps), snow, garrisoned (flag) | buildings and houses |
| scaffold while under construction, gate that opens, crane, radar dish, fans, flags (looping and one-shot animations) | buildings |
| turrets, elevating and recoiling barrels, muzzle flashes, scrolling treads, wheels that turn and steer, track marks, shrinking cargo | vehicles (`W3DTankDraw`, `W3DTruckDraw`, `W3DSupplyDraw`) |
| skins on one shared skeleton with stand, walk, fire and death animations, weapon as a rigid mesh, fading in stealth | soldiers |
| rotors, afterburner, missiles, tracers, laser beam, ballistic shells | aircraft, towers, artillery |
| damage smoke and fire on bones, debris, slow death, collapse, toppling | all |
| alpha test, translucent and additive meshes, highlights, vertex colours, team colour as material (`HOUSECOLOR`) and as texture (`ZHCA`), normal maps (BC7), tree buffer | materials |

Six more kinds of objects than in the simple set: rocketeer, scout car, artillery, armored transport, laboratory
(armor upgrade with extra plates on the tank) and bunker. The team scripts of the computer players board transports, occupy the
nearest building and order the upgrade. `TestTown`, `TestTownNight` and `TestTownSnow` are one map by day, at night and
in snow: two starts and a town with crossing streets, houses that infantry can occupy and that collapse, lamps, fences, wrecks
and trees in the middle.

`--simple` writes box models and only the first eight kinds of objects: smaller and faster, for
software rendering and for looking at one thing without the rest. `--all` switches on all additional objects and effects
that go together. `--rund` and `--teamfarbe` replace the units by their simple test shapes, `--polyhaven` also the parts
that it builds itself.

## Files

| File | Content |
|---|---|
| `generate.py` | entry point, writes all files |
| `gen_logic.py` | game logic: `GameData`, sides (`PlayerTemplate`), objects, weapons, armor, locomotors, AI data, command buttons, command sets, texts (`Generals.str`) |
| `gen_ui.py` | user interface and the rest: look of the control bar per side, credits, audio INIs (with a silent music file), mouse, language, detail levels, terrain, water, roads |
| `gen_wnd.py` | window layouts (`.wnd`): main menu, skirmish, map selection, options, key bindings, game menu, dialogs, save/load, replays, credits, LAN lobby and settings, direct connection, control bar, loading screens, ... |
| `gen_assets.py` | textures (terrain, water, user interface atlas), simple box models, image definitions |
| `gen_w3d.py` | modelling kit: shapes, bones, materials, skins and animations as W3D chunks |
| `gen_models.py` | the detailed models of all objects and their states |
| `gen_model_textures.py` | textures of the detailed models |
| `gen_draw.py` | the W3D files of all states and the matching draw modules, particle systems, effects and debris lists |
| `gen_portrait.py` | software renderer for the button images of the models |
| `gen_ui_paint.py` | painter of the interface: buttons, panels, gadget parts, control bar, symbols, logo, marks the engine asks for by name |
| `gen_scene.py` | the picture of the loading, title and score screens: a base at dusk, rendered in software from the models |
| `gen_ui_art.py` | puts the interface pictures, unit images and the loading image into textures, `MappedImage` entries |
| `gen_sound.py` | tones, music, video and their INI entries (`--sound`) |
| `gen_polyhaven.py` | Poly Haven (`--polyhaven`): fetching, cache, shrinking textures seamlessly, glTF models to W3D |
| `blender_modelle.py` | Blender script (`--polyhaven`): buildings, vehicles and rifleman from basic shapes, textures baked per side |
| `gen_map.py` | maps in the chunk format of the `.map` files and `Maps\MapCache.ini` |
| `gen_util.py` | helpers: writing, TGA, W3D, chunk container, CRC |
| `pruefen.py` | loads the generated INI files and maps with the real parsers (fuzz harness, directly under Wine) |
