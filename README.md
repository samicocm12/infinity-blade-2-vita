# Infinity Blade II – PS Vita

*[Version française](README.fr.md)*

![The title screen](docs/images/title.jpg)

A port of **Infinity Blade II** to the PS Vita. The engine of the Android version runs directly on the console: a loader puts it in memory, gives it the Android functions it expects, and translates its graphics with [vitaGL](https://github.com/Rinnegatamante/vitaGL).

The port of the first game is here: [infinity-blade-vita](https://github.com/samicocm12/infinity-blade-vita).

> **The game files are not included.** You need your own copy of the Android version.

| | |
|---|---|
| ![A fight](docs/images/fight.jpg) | ![Lightning spell](docs/images/magic.jpg) |
| ![The courtyard](docs/images/courtyard.jpg) | ![Character screen](docs/images/character.jpg) |

*These four pictures and the one at the top come from a test on a PC, with the same program and the same files. Those taken on a real Vita are further down.*

## What it offers

- The whole story, with its places, magic, gems, equipment and treasures.
- **Touch screen and buttons**, together or as you prefer.
- A **CONTROLS** menu added to the game: give any button the action you want.
- An **ANTIALIASING** button in the options, for smoother edges.
- The game follows the console's language, or the one chosen in its options (menus and texts, the CONTROLS menu too).
- Music, sound effects and movies.

## Installation

### 1. Prepare the console

You need a modified Vita or PS TV (HENkaku / Ensō, see [vita.hacks.guide](https://vita.hacks.guide)), with about **2.4 GB free** on the memory card.

#### A. Install kubridge

Download `kubridge.skprx` from [its page](https://github.com/bythos14/kubridge/releases) and copy it to `ur0:tai/`.

Then add this line under `*KERNEL` in `ur0:tai/config.txt`:

```
ur0:tai/kubridge.skprx
```

#### B. Extract libshacccg.suprx

Install and run [ShaRKBR33D](https://github.com/Rinnegatamante/ShaRKBR33D/releases), which extracts it from your console.

The file must end up in `ur0:data/`.

#### C. Restart the console

*Optional:* [PSVshell](https://github.com/Electry/PSVshell) can raise the CPU to 500 MHz. The game runs more smoothly that way.

---

### 2. Get the game files

You need the Android APK of Infinity Blade II, version **1.1.1**, and only that one:

| | |
|---|---|
| Application id | `com.chair.infinityblade2` |
| Size | 1,556,112,952 bytes |
| SHA-256 | `E7516E98CAEE866E8F5395E22D89EDC258B474E9B6C5A1980E308CD74833358D` |

The iPhone `.ipa` will not do. You do not have to check the file yourself: the program of the next step does it before it starts.

---

### 3. Prepare the files for the Vita (Windows PC)

The Vita cannot read the textures of the phone version. A small program converts them and puts everything in the right place.

It does not change your APK and downloads nothing. You need **5 GB free** on the PC.

#### A. Download this repository

Green **Code** button at the top of the page, then **Download ZIP**.

#### B. Unzip it

Right-click the ZIP, then **Extract All**.

Choose a short place, for example `C:\Games\ib2`.

#### C. Put your APK in the `apk` folder

Open the unzipped folder until you see this:

```
infinity-blade-2-vita-main/
├── apk/         <- your APK goes here
├── tools/
├── README.md
└── ...
```

The name of the APK does not matter.

#### D. Open PowerShell in that folder

PowerShell is the command window that comes with Windows.

1. Go back to `infinity-blade-2-vita-main`, the folder that contains `apk`.

2. Click in the **address bar**, at the top of the window.

3. Type only the word `powershell`, then press **Enter**.

A blue or black window opens. Its last line ends with `infinity-blade-2-vita-main>`.

#### E. Paste the command

Copy this line, paste it **in that window** (right-click, or Ctrl + V), then press **Enter**. There is nothing to change in it:

```powershell
powershell -ExecutionPolicy Bypass -File .\tools\prepare.ps1
```

- `prepare.ps1` is the program that does the work.

- `-ExecutionPolicy Bypass` lets Windows run it this one time, without changing any setting of your PC.

#### F. Let it run

Allow **one to three hours**, depending on the PC. You can leave it running and do something else.

The window goes through five steps, from `1/5` to `5/5`. The third one is the longest; a line shows its progress every 15 seconds.

If you close the window, do D and E again: the program goes on from there.

#### G. It is over

When you see `Done`, the folder `for-the-vita` opens by itself.

In it is the **`ib2`** folder: that is the one to copy to the Vita.

#### The movies (optional)

The four movies of the game are too large for the Vita: they must be made smaller, with the free program [ffmpeg](https://ffmpeg.org/download.html).

Put `ffmpeg.exe` in the `tools` folder, then run the command (again). It keeps what is already done.

Without it, the game skips the movies. Everything else works.

#### If it does not work

| What you see | What to do |
|---|---|
| `there is no APK in the folder` | Put the APK in `apk`, then run the command again. |
| `This is not the version this port was made for` | Wrong APK, see step 2. |
| `Not enough free space` | Free 5 GB on that drive. |
| The file `prepare.ps1` does not exist | PowerShell is not open in the right folder: do D again. |
| The window closes at once | Do not double-click `prepare.ps1`. Open PowerShell first (D), then paste the command in it (E). |

*To choose the folders yourself*, add this at the end of the command:

```
-Apk "C:\Games\InfinityBlade2.apk" -Out "C:\Games\ib2-vita"
```

---

### 4. Copy to the Vita

#### A. Copy the game files

With VitaShell (USB or FTP), copy the folder `ib2` (from `for-the-vita`) to `ux0:data/`.

You must have:

```
ux0:data/ib2/
├── libIB2.so
├── ib2.dat
└── files/
    ├── textures.bin
    ├── textures.tbl
    └── films/        (only if you made the movies)
```

#### B. Install the port

Copy `InfinityBlade2.vpk` (from this repository's **Releases** page) to the console and install it with VitaShell.

It has its own place: the first game, if you have it, is not touched.

#### C. Start the game

**The first start is long**: the screen stays black for about two minutes. The console is building the game's effects, and keeps them. During the first fights, short stops come from the same work. Later starts are much faster.

## Controls

The touch screen always works, exactly as on a phone. Default buttons:

| Button | In a fight | Exploring |
|---|---|---|
| △ | strike up | equipment |
| ○ | strike right | speed up the scene (hold) |
| ✕ | strike down | – |
| □ | strike left | potion |
| Sticks | strike in one of 12 directions | right stick: camera |
| L / R | dodge left / right | speed up the scene (hold) |
| ↓ | shield (hold) | – |
| ← | super attack | – |
| → | magic | – |
| SELECT | enemy details | show or hide the details |
| START | pause | pause / speed up |

**Casting a spell:** press →, then draw the sign with a finger or a stick.

**Sword clash:** press △ ○ ✕ □ quickly, several times.

**End of a fight:** ✕, or a button that speeds up, ends the count of the rewards, then goes on.

### Changing the buttons

In the game: the icon at the top (or START), the gear, then **CONTROLS**.

![The CONTROLS menu, in French](docs/images/controls.jpg)

1. Choose the **IN A FIGHT** or **EXPLORING** tab.
2. Touch a button in the list, or move to it with the arrows and press ✕.
3. Choose its action.

**DEFAULTS** brings the first settings back, **BUTTONS: ON / OFF** turns all the buttons off. Your choices are kept in `ux0:data/ib2/controls.cfg`.

In the game's own menus, and to walk to a marker, you have to touch the screen: there is no cursor for the buttons.

## Performance

![The game on a real Vita](docs/images/game-vita.jpg)

*On a real Vita. The counter at the top left is PSVshell's, not the game's.*

Measured while playing on a real Vita, in slices of 10 seconds:

- a whole fight: between 58 and 60 fps;
- a game of 21 minutes: 55 to 59 fps almost everywhere, with stops of a few seconds when the place changes.

These measures come from versions slightly older than 1.00. If you prefer speed to smooth edges, turn **ANTIALIASING** off in the options.

## Known limits

- No ClashMob, no online features, no purchases.
- The characters have no shadow on the ground: with this graphics library, it is either their shadows or the glow of the sky, and the glow was kept.
- Recompressed textures: slightly different from the original, mostly on gradients.
- The game stops for a few seconds when it loads the next place.
- The whole story was played through on a PC, by an automatic player. On a real Vita, only part of it has been played.
- Not checked yet on a real Vita: standby and resume, coming back after the PS button, very long sessions, PS TV.

## Troubleshooting

| What you see | What to check |
|---|---|
| The game closes at once | `kubridge.skprx` is under `*KERNEL` and the console was restarted; `ux0:data/ib2/libIB2.so` and `ib2.dat` exist |
| It closes or stays black | `libshacccg.suprx` is in `ur0:data/`; the first time, wait three full minutes |
| Missing pictures, or a crash while loading | the copy was incomplete: copy the `ib2` folder again |
| "This is not the version this port was made for" | wrong APK, see step 2 |

If the game stops on an error, it writes it to `ux0:data/ib2/error.txt`. To report a problem, create an empty file `ux0:data/ib2/debug.txt`, play until it happens again, and attach `ux0:data/ib2/log.txt`. Then delete `debug.txt`: the game is faster without it.

**Save files:** the folder `ux0:data/ib2/files/UnrealEngine3/SwordGame/Cloud`. Copy it before an update. Deleting the game from the home screen does not erase it.

## Building

You need the **[softfp](https://github.com/vitasdk-softfp)** build of [VitaSDK](https://vitasdk.org) with its packages (vitaShaRK, SceShaccCgExt, taihen, kubridge, mathneon, opensles, libsndfile, lame, mpg123, opus, libvorbis, libogg, flac, zlib), plus git, make and cmake. Tried on Windows with MSYS2.

```bash
export VITASDK=/path/to/vitasdk
bash build.sh
```

`build.sh` downloads the so-loader base at the exact version used, applies the changes in `patches/`, builds vitaGL, then the port. Result: `build/InfinityBlade2.vpk`.

| Folder | Contents |
|---|---|
| `source/` | the loader: start-up, textures, sound, movies, buttons, CONTROLS menu |
| `tools/` | preparation of the game files |
| `apk/` | empty: the place for your APK |
| `patches/` | our changes to vitaGL and FalsoNDK |
| `assets/` | the menu's pictures and letters, the launch page |

## Credits

- **Chair Entertainment** and **Epic Games**, for the game.
- **Andy "TheFloW" Nguyen**, for the so-loader method.
- **Volodymyr Atamanenko**, for [soloader-boilerplate](https://github.com/v-atamanenko/soloader-boilerplate) and [FalsoJNI](https://github.com/v-atamanenko/FalsoJNI).
- **Rinnegatamante**, for [vitaGL](https://github.com/Rinnegatamante/vitaGL), vitaShaRK, [so_util](https://github.com/Rinnegatamante/so_util) and ShaRKBR33D.
- **elliencode**, for [FalsoNDK](https://github.com/elliencode/FalsoNDK).
- **bythos14**, for [kubridge](https://github.com/bythos14/kubridge).
- The **VitaSDK** team.
- **Tokyoship**, for the [drawing of the Vita](https://commons.wikimedia.org/wiki/File:PlayStation_Vita_illustration.svg) in the menu, [CC BY 3.0](https://creativecommons.org/licenses/by/3.0/), resized.

## License

The code in this repository is under the MIT license, see [LICENSE](LICENSE). The libraries keep their own (vitaGL: LGPL 3).

Infinity Blade II, its name, logo and pictures belong to Epic Games. This is a fan project, not linked to Epic Games, Chair Entertainment or Sony, and not commercial.
