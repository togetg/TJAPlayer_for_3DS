[日本語](README.md)
<div align="center">
    <img src="docs/images/logo.png" alt="TJAPlayer for 3DS 2" width="480">
</div>

A rhythm game for the 3DS that plays [TJA files](https://iepiweidieng.github.io/TJAPlayer3/tja/), the chart format used by Taiko-san Jiro, TJAPlayer3, OpenTaiko and others.

- Shift_JIS and UTF-8 are detected automatically. You can copy the chart folders you use on your PC straight to the SD card, with no conversion.
- Supports Dan-i Dojo and Taiko Tower.
- Supports gimmick charts that use commands such as `#DIRECTION` and `#SPLITLANE`, as well as bombs, Kadon notes, kusudama and fuse rolls.
- Also reads `.tjf` / `.tjc` files from Taiko-san Jiro and `.tci` / `.tcm` / `.tct` files from OpenTaiko.
- The character, dancers, notes, background and drum sounds can be changed.
- Includes a practice mode and "Special" modifiers that change how you play.

# Contents

- [Screenshots](#screenshots)
- [Installation](#installation)
- [Adding Charts](#adding-charts)
- [Controls](#controls)
- [Options](#options)
- [Special](#special)
- [Practice Mode](#practice-mode)
- [Customizing Skins and Sounds](#customizing-skins-and-sounds)
- [Genre Settings](#genre-settings)
- [Saved Files](#saved-files)
- [Supported Features](#supported-features)
- [Building](#building)
- [Credits](#credits)

# Screenshots

| Song select | Gameplay | Results |
| :---: | :---: | :---: |
| <img src="docs/images/select.png" width="260"> | <img src="docs/images/play.png" width="260"> | <img src="docs/images/result.png" width="260"> |

| Dan-i Dojo | Taiko Tower | Practice mode |
| :---: | :---: | :---: |
| <img src="docs/images/dan.png" width="260"> | <img src="docs/images/tower.png" width="260"> | <img src="docs/images/practice.png" width="260"> |

# Installation

Choose either the CIA version or the 3DSX version.

- **CIA version**: Install `TJAPlayer_for_3DS_2.cia` with [FBI](https://github.com/Steveice10/FBI/releases/tag/2.6.1) or a similar tool. You can then launch it from the HOME Menu.

  You can also install the latest version directly by scanning this QR code in FBI with "Remote Install" > "Scan QR Code".

  <img src="docs/images/qr_cia.png" alt="QR code for the CIA version" width="180">

- **3DSX version**: Put `TJAPlayer_for_3DS_2.3dsx` in the `3ds` folder on the SD card and launch it from the Homebrew Launcher.

If there is no sound, run [DSP1](https://github.com/zoogie/DSP1/releases) once.

# Adding Charts

1. Create a folder named `tjafiles` in the root of the SD card.
2. Create a folder for each song and put the TJA file and the audio file in it. Folders can be nested as deeply as you like.

```
SD card
└ tjafiles
   └ Song name
      ├ Song name.tja
      └ Song name.ogg
```

- Supported audio formats are Ogg Vorbis, MP3, WAV, AIFF and FLAC.
- The first launch takes a while because the songs have to be read, but songs are added to the list as they are found and you can play while loading continues. From the second launch on, the list appears right away.
- Added or changed songs are picked up automatically at launch.

# Controls

## Song Select Screen

| Button | Action |
| --- | --- |
| D-Pad Up / Down, Circle Pad | Choose a song |
| D-Pad Left / Right, L / R | Skip 5 songs |
| A | Confirm |
| B | Back / clear the search |
| X | Add to or remove from favorites |
| Y | Search by title or subtitle |
| SELECT | Close the genre |
| START | Exit the app |

- Favorite songs are collected under "Favorites" at the top of the list.
- "Random Song" picks a song at random. The one at the bottom of the list picks from all songs, and the one inside a genre picks from that genre.
- Options are changed on the bottom screen.

## Play Screen

| Input | Don | Ka |
| --- | --- | --- |
| Touch | The drum face | Outside the drum face |
| Buttons (default) | B / Y / D-Pad Down, Right / Circle Pad Down, Right, etc. | A / X / L / R / ZL / ZR / D-Pad Up, Left, etc. |

Button assignments can be changed in the "Keys" tab of the options. Press START or SELECT to pause; from there you can continue, retry, or go back to song select.

# Options

Options are set on the bottom screen of the song select screen. Touch the tabs at the top to switch between them.

## Basic

| Item | Description |
| --- | --- |
| Auto | Plays automatically. Scores are not recorded |
| Note speed | How fast the notes scroll (x1 to x4). An exact value can be entered in the "Detail" tab |
| Inverse | Swaps Don and Ka |
| Random | Randomly swaps Don and Ka (25% / 50%) |
| Search | Searches by title or subtitle |
| Sort | Order of songs inside a genre (Folder order / Title / Subtitle / ★ High to low / ★ Low to high) |
| Language | Japanese, English, Spanish, French, German, Italian, Portuguese, Dutch, Russian, Chinese (Simplified / Traditional) and Korean. The system language is used the first time |

## Detail

| Item | Description |
| --- | --- |
| Special | Modifiers that change how you play ([Special](#special)) |
| Practice | A mode for practicing from any measure ([Practice Mode](#practice-mode)) |
| Show FPS | Shows the number of screen updates per second |
| Scoring | Normal / Shin-uchi |
| Player | Which side to play, 1P or 2P, in two-player charts (`STYLE:Double`) |
| Song speed | Playback speed of the song (x0.5 to x3.0). The pitch changes as well |
| offset | Timing of the notes relative to the song (seconds) |
| Offset calibration | Hit along with a sound that plays every 0.5 seconds; the difference is measured and set as the offset |
| Resume countdown | Whether to count down 3 seconds when resuming from pause |
| Song preview | Whether to play a preview on the song select screen |
| Button guide | Whether to show button hints on the song select screen |
| Drum sound | The sounds of Don and Ka ([Drum Sounds](#drum-sounds)) |
| Custom sound effects | Whether to use sound effects from the SD card ([Sound Effects](#sound-effects)) |
| Buffer size | Amount of memory used for music playback. You normally do not need to change it |

You can also reset the settings from this tab.

## Judge and Keys

The "Judge" tab sets the timing windows (in seconds), and the "Keys" tab sets the role of each button (Don / Ka / None).

## Display

| Item | Description |
| --- | --- |
| Character / Dancers / Notes / Background | The skin to use ([Skins](#skins)). The character and dancers can also be hidden |
| Song title / Progress bar / Judge count | Where each is shown (OFF / Bottom / Top) |
| Note text | Whether to show text such as "ドン" (Don) and "カツ" (Ka) under the notes |
| Note animation | Whether the faces on the notes change with your combo |
| Branch guide | Whether to show the next branch condition and your current value in songs with branches (not shown in auto play) |

# Special

Set these in the "Detail" tab of the options. They can be combined, but only one can be chosen within the same group.

| Group | Name | Description |
| --- | --- | --- |
| Failure conditions | Training | A BAD restarts the song from the beginning |
| | Perfect | A BAD ends the song on the spot |
| Time limit | Timed | You start with 25 seconds. GOODs and OKs add time, and the song ends when it runs out |
| | Timed (Hard) | Like Timed, but less time is added |
| Visibility | Invisible | The notes cannot be seen (the note text is still shown) |
| | Vanish | Neither the notes nor the text can be seen |
| | Hidden | Notes fade out as they approach the judge circle |
| | Flashlight | Only the area around the judge circle is visible. It gets smaller at 100 and 200 combo |
| Judgment | Just | OKs become BADs |
| | Safe | OKs become GOODs |
| No group | Avalanche | Each note scrolls at a different speed |
| | Minesweeper | 20% of the notes become bombs |
| | Dynamic Beat | The song speeds up as you play well (up to 2x) and returns toward its original speed when you miss |
| | Tight | Hitting where there is no note counts as a BAD |

- In auto play, you cannot fail because of Training, Perfect or Timed.
- Training, Perfect and Timed are disabled in practice mode.

# Practice Mode

When this is turned ON in the "Detail" tab of the options, you can choose a measure while paused and play from there. Scores are not recorded. It cannot be used in Dan-i Dojo or Taiko Tower.

The controls while paused are as follows. You can also use the panel on the bottom screen.

| Button | Action |
| --- | --- |
| D-Pad Left / Right | Move 1 measure |
| L / R | Move 5 measures |
| D-Pad Up / Down | Change the song speed (in steps of 0.1) |
| X | Add or remove a bookmark |
| SELECT / Y | Go to the previous / next bookmark |
| A / B / START | Resume from 1 second before the chosen measure |

The panel on the bottom screen also lets you lock the branch (Auto / Normal / Expert / Master) and turn auto play on or off. When the song reaches the end, it returns to the measure you resumed from and pauses.

# Customizing Skins and Sounds

Skin and sound files go in the `tjafiles/theme2` folder on the SD card.

```
sdmc:/tjafiles/theme2/
├ character/<folder>/   Characters
├ dancer/<folder>/      Dancers
├ note/<folder>/        Notes
├ bg/<folder>/          Backgrounds
├ tone/<folder>/        Drum sounds
└ se/                   Sound effects
```

## Skins

Character, dancer, note and background skins are chosen in the "Display" tab of the options. If you choose "Random", one of the checked skins is picked for each song.

Sample skins are in [skin_sample](skin_sample/). Copy the `character`, `dancer`, `note`, `bg` and `tone` folders from it into the `theme2` folder, and they will appear in the lists.

For how to make skins and details of the format, see [How to Make Skins](docs/SKIN_en.md).

## Drum Sounds

You can change the sounds of Don and Ka. Create a folder in `theme2/tone/` and put the following files in it. Select it in the "Detail" tab of the options to hear how it sounds.

| File | Description |
| --- | --- |
| `don.ogg` | Don sound |
| `ka.ogg` | Ka sound |
| `tone.txt` | Name shown in the list (optional). The format is the same as for [skin names](docs/SKIN_en.md#skin-names) |

You can use just one of `don.ogg` and `ka.ogg`; the default sound is used for the missing one. Samples are in [skin_sample/tone](skin_sample/tone/).

## Sound Effects

When "Custom sound effects" is turned ON in the "Detail" tab of the options, the following sound effects in the `theme2/se` folder are used. The default sound is used for any missing file. To change the Don and Ka sounds, use [Drum Sounds](#drum-sounds).

| File | When it plays |
| --- | --- |
| `balloonbreak.ogg` | A balloon is popped |
| `dendenbreak.ogg` | A kusudama is broken |
| `kusu_fast.ogg` / `kusu_slow.ogg` / `kusu_bad.ogg` | A kusudama is broken early / broken late / not broken |
| `bomb.ogg` | A bomb is hit |
| `failed.ogg` | Failing Dan-i Dojo, running out of lives in Taiko Tower, or failing with Perfect or Timed (there is no default sound) |
| `end_clear.ogg` / `end_fullcombo.ogg` / `end_failed.ogg` | The song ends (clear / full combo / failed) |
| `countdown.ogg` | The countdown when resuming |
| `click.ogg` | A button on the bottom screen is touched |

# Genre Settings

Put one of the following files in a song folder, and the songs in that folder are shown as one genre. If there is more than one, the priority is `genre.json`, `box.def`, then `genre.ini`. If there is none, `GENRE:` in the TJA is used.

**genre.json** (TJAPlayer for 3DS format)

```json
{
    "GenreName": "J-POP",
    "GenreColor": "#42C0D2",
    "FontColor": "#FFFFFF"
}
```

**box.def** (TJAPlayer3 / OpenTaiko format)

```
#TITLE:J-POP
#GENRE:J-POP
#BACKCOLOR:#42C0D2
#FORECOLOR:#FFFFFF
```

**genre.ini** (Taiko-san Jiro format)

```ini
[Genre]
GenreName=J-POP
GenreColor=#42C0D2
FontColor=#FFFFFF
```

- The files can be encoded in either Shift_JIS or UTF-8.
- You can also put genre folders inside a genre folder.
- For `box.def`, OpenTaiko's `#BOXCOLOR` and per-language names (`#TITLEJA`, `#TITLEEN`, etc.) are also supported.

# Saved Files

| File | Description |
| --- | --- |
| `<TJA file name>.score.ini` | High scores and crowns. Saved in the same folder as the TJA file. The format is the same as TJAPlayer3, and TJAPlayer3 records can be read too |
| `tjafiles/TJAPlayerfor3ds2_setting.json` | Option settings |
| `tjafiles/TJAPlayerfor3ds2_favorites.txt` | Favorite songs |
| `tjafiles/TJAPlayerfor3ds2_cache.txt` | Song list cache. If deleted, it is rebuilt at the next launch |

Crowns are silver for a clear, gold for a full combo, and rainbow for all GOODs.

# Supported Features


## Taiko-san Jiro

### Headers

| Feature | Supported | Notes |
| --- | :---: | --- |
| TITLE / SUBTITLE | ○ | Title and subtitle |
| BPM | ○ | BPM at the start of the song |
| WAVE | ○ | Name of the audio file |
| OFFSET | ○ | Number of seconds to shift the chart relative to the audio |
| DEMOSTART | ○ | Where the preview starts on the song select screen (seconds) |
| GENRE | ○ | Genre (used to group songs that are not in a genre folder) |
| COURSE | ○ | Difficulty (Easy / Normal / Hard / Oni / Edit, or 0 to 4) |
| LEVEL | ○ | Number of ★ for the difficulty |
| BALLOON | ○ | Number of hits needed to pop each balloon (comma-separated) |
| SCOREINIT / SCOREDIFF | ○ | Points per hit (initial value) and points added by combo (increment) |
| SCOREMODE | ○ | Scoring method (0 to 2; scoring of each game generation) |
| SONGVOL / SEVOL | ○ | Volume of the audio and sound effects (%) |
| GAUGEINCR | ○ | How fractions are handled when the soul gauge increases |
| SIDE | × | Front / back side. Songs of both sides are always shown on the song select screen |
| HIDDENBRANCH | ○ | Hides that the chart has branches until it branches |
| STYLE | ○ | Two-player charts (#START P1 / P2). One player plays the side chosen with the "Player" option |
| TOTAL | ○ | Total soul gauge gain when every note is a GOOD (full = 100) |

### Commands and Notes

| Feature | Supported | Notes |
| --- | :---: | --- |
| Notes 0 to 9 | ○ | 0 rest, 1 Don, 2 Ka, 3 big Don, 4 big Ka, 5 drumroll, 6 big drumroll, 7 balloon, 8 end of a drumroll or balloon, 9 kusudama |
| #START / #END | ○ | Start and end of the chart |
| #MEASURE | ○ | Changes the time signature |
| #BPMCHANGE | ○ | Changes the BPM |
| #SCROLL | ○ | Changes the scroll speed of the notes (multiplier) |
| #DELAY | ○ | Delays the notes that follow (seconds) |
| #GOGOSTART / #GOGOEND | ○ | Start and end of Go-Go Time |
| #BARLINEOFF / #BARLINEON | ○ | Hides / shows bar lines |
| #BRANCHSTART | ○ | Chart branching. Branches to Normal, Expert or Master by accuracy (p), drumroll hits (r) or score (s). For the conditions added by OpenTaiko, see the "OpenTaiko" table |
| #N / #E / #M / #BRANCHEND | ○ | Normal, Expert and Master charts, and the end of the branch |
| #SECTION | ○ | Resets the accuracy and drumroll hits used for branching |
| #LEVELHOLD | ○ | Locks the current branch |
| #BMSCROLL | ○ | Places notes by beat, so the chart looks the same even when the BPM changes (#SCROLL is ignored) |
| #SENOTECHANGE | ○ | Sets the text shown under the notes (ドン, ドコ, etc.) |
| .tjf (Jiro charts) | ○ | Jiro chart files (treated the same as TJA) |
| .tjc (Jiro courses) | ○ | Courses that play several charts in a row (supported as Dan courses) |

## TJAPlayer3

| Feature | Supported | Notes |
| --- | :---: | --- |
| Dan-i Dojo (COURSE:Dan, #NEXTSONG, EXAM1 and up) | ○ | Play several songs in a row and pass by meeting conditions such as the soul gauge, number of GOODs and combo. The conditions are shown on the play and results screens |
| #DIRECTION | ○ | Changes the direction the notes come from |
| #SUDDEN | ○ | Makes notes appear suddenly in front of the judge circle |
| #JPOSSCROLL | ○ | Moves the judge circle (over the specified time) |
| #HBSCROLL | ○ | #BMSCROLL with #SCROLL enabled |
| #LYRIC | ○ | Shows lyrics on the play screen |
| A / B joined big notes | × | Big notes hit by two players (treated as normal big notes) |
| F ADLIB | ○ | Invisible notes. Hitting one shows "ADLIB" (missing one is not a BAD) |
| HEADSCROLL | ○ | Initial #SCROLL value for the whole chart |
| DEMOSTART (song preview) | ○ | Plays the selected song on the song select screen |
| BGIMAGE (background image) | ○ | Background image on the play screen |
| BGMOVIE (background video) | × | Background video on the play screen |
| PREIMAGE (song select image) | × | Image shown on the song select screen |
| .score.ini (score saving) | ○ | Records high scores and clear status (TJAPlayer3 records can be read too) |

## OpenTaiko

| Feature | Supported | Notes |
| --- | :---: | --- |
| Taiko Tower (COURSE:Tower, LIFE) | ○ | You climb one floor for each bar line you pass. BADs cost lives, and it ends at 0 |
| Per-song Dan conditions, Dan LIFE | ○ | Conditions for a single song, such as "GOODs in song 2", and Dan courses with lives |
| C Bomb | ○ | A note that breaks your combo and lowers the soul gauge when hit |
| D Fuse roll | ○ | A balloon that explodes unless you pop it in time |
| G Kadon (purple note) | ○ | A note hit with Don and Ka together (the two hits can be up to 0.05 seconds apart) |
| H / I drumrolls | ○ | H is treated as a big drumroll, I as a drumroll |
| #SPLITLANE / #MERGELANE | ○ | Splits the lane (Don on top, Ka on the bottom) / merges it back |
| #ENABLEDORON / #DISABLEDORON | ○ | Hides the notes (Doron) / shows them again |
| #HISPEED | ○ | Changes the multiplier applied to #SCROLL |
| #BARLINE | ○ | Adds a bar line at any position |
| #NMSCROLL | ○ | Returns to normal scrolling (cancels #BMSCROLL / #HBSCROLL) |
| Complex numbers in #SCROLL (vertical / diagonal scrolling) | ○ | Vertical and diagonal scrolling written like `#SCROLL 1+1i` |
| MAKER / NOTESDESIGNER (charter name) | ○ | Shows the charter's name on the song select screen, loading screen, etc. |
| LYRICFILE (.lrc / .vtt lyrics) | ○ | Reads timed lyrics files |
| .tci (converted osu! charts) | ○ | Songs converted from osu!taiko charts |
| .tcm (Dan courses) | ○ | Dan courses written in JSON. Accuracy, ADLIB and bomb conditions are also supported |
| .tct (Towers) | ○ | Towers written in JSON |
| uniqueID.json | ○ | Song IDs (used to find songs from .tcm / .tct) |
| Additional #BRANCHSTART conditions | ○ | See "Branch conditions" below |

<details>
<summary>Branch conditions</summary>

The following conditions can be used with `#BRANCHSTART`.

| Condition | Description |
| --- | --- |
| `p` / `P` | Accuracy (uppercase: big notes only) |
| `pp` / `PP` | Percentage of GOODs (uppercase: big notes only) |
| `jp` / `JP` | Number of GOODs (uppercase: big notes only) |
| `jg` / `JG` | Number of OKs (uppercase: big notes only) |
| `jb` / `JB` | Number of BADs (uppercase: big notes only) |
| `r` / `R` | Drumroll hits / big drumroll hits |
| `rb` / `RB` | Balloon and kusudama hits / kusudama hits |
| `s` | Score |
| `d` | Number of GOODs on big notes |

The fourth argument sets how the value is compared.

| Argument | Comparison |
| --- | --- |
| `m` / `me` / omitted | Greater than or equal to |
| `mt` | Greater than |
| `l` | Less than |
| `le` | Less than or equal to |
| `e` | Equal to |
| `d` | Not equal to |

`#BRANCHSTART` without a condition keeps the current branch. Conditions that use chart variables (`lc:`, `lt`) are not supported, so they keep the current branch as well.

</details>

## Other Unsupported Features

- Two players at the same time
- Features unique to TaikoManyGimmicks and similar
- Audio in `.xa`, `.m4a` (AAC) and `.wma` formats

# Building

1. Install [devkitPro](https://devkitpro.org/wiki/Getting_Started). On Windows, choose the 3DS development environment in the [installer](https://github.com/devkitPro/installer/releases).
2. Install the packages with the following command. On Windows, run it from devkitPro's MSYS2. On Linux / macOS, replace `pacman` with `sudo dkp-pacman`.

   ```
   pacman -S 3ds-dev 3ds-libogg 3ds-libvorbisidec 3ds-jansson --noconfirm
   ```

3. To build the CIA as well, download [makerom](https://github.com/3DSGuy/Project_CTR/releases) and [bannertool](https://github.com/carstene1ns/3ds-bannertool/releases) and put them somewhere in your PATH.
4. Run `make`. On Windows, you can also build with `Build.bat`. Without makerom and bannertool, only the 3DSX is built.

# Credits

- [dr_libs](https://github.com/mackron/dr_libs) (dr_mp3 / dr_wav / dr_flac) - MP3, WAV, AIFF and FLAC decoding (Public Domain / MIT-0)
- [stb_image](https://github.com/nothings/stb) - Image loading (Public Domain / MIT)

---

> What happens if you enter the Konami Code on the song select screen...?
