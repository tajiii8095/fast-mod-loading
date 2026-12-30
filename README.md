# Fast Mod Loading

A plugin for Euro Truck Simulator 2 (64-bit Windows) that makes the game load much faster when some of your Workshop mods are unpacked folders.

Measured on one PC with 160 active mods, including ProMods and other maps:

| | Without | With the plugin |
|---|---|---|
| Loading the profile | 304 s and 310 s | 66 s |
| Of that, "Loading company cargo assignment" | 210 s and 222 s | 16 s |

Your result depends on your mods. If none of them is an unpacked folder, the plugin has nothing to speed up.

## Install

1. Close the game.
2. Download [fast_mod_loading.dll](download/fast_mod_loading.dll) and copy it to `Steam\steamapps\common\Euro Truck Simulator 2\bin\win_x64\plugins`. Create the `plugins` folder if it is not there.
3. Start the game. `game.log.txt` should have the line `[fastload] Fast Mod Loading 0.1 is on`.

To remove the plugin, delete the file. No game file and no mod is changed.

## How it works

The game has a fast index of the files in all mods. One mod mounted as a plain folder turns that index off for every mod:

    [ufs] disabling pool lookup - sysfs device type not supported

After that, the game looks for each file in every mod in turn, and for every folder mod it asks Windows whether the file exists. The plugin keeps a list of the files in the folder mods and answers "not here" from that list. Files that do exist are read by the game's own code.

## Limits

- Made for and tested on game version 1.62.4.2. The plugin recognises the game's code by its pattern. If an update changes it, the plugin stays off and says so in the log.
- It stays off in TruckersMP.
- If you change files inside an unpacked mod while the game runs, new files may be seen only after the mods are loaded again.
- American Truck Simulator has not been tested.

## Build

`./build.sh` with MinGW-w64 makes `fast_mod_loading.dll`. `test/run.sh path/to/eurotrucks2.exe` runs the test in Wine with your own copy of the game program.

The `scs_sdk` folder is the SCS Telemetry SDK, see `scs_sdk/LICENSE.txt`.
