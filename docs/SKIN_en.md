[日本語](SKIN.md)

# How to Make Skins

In TJAPlayer for 3DS 2, the look of the character, dancers, notes and background, as well as the Don and Ka sounds, can be changed with skins placed on the SD card. This page explains how to make skins and the formats they use.

- [Where to Put Skins and How to Select Them](#where-to-put-skins-and-how-to-select-them)
- [Note Skins](#note-skins): just add images with the specified names
- [Background Skins](#background-skins): just add images with the specified names
- [Drum Sounds](#drum-sounds): just add the Don and Ka sounds
- [Character and Dancer Skins](#character-and-dancer-skins): made from an image and a text file that describes the motions

Ready-to-use samples are available in [skin_sample](../skin_sample/). Copy the `character`, `dancer`, `note`, `bg` and `tone` folders from it into `sdmc:/tjafiles/theme2/` and they will work as they are. The easiest way to start is to redraw one of the samples.

| Sample | Description |
| --- | --- |
| [character/sample](../skin_sample/character/sample/) | A character with the minimum setup |
| [character/owatatsujin](../skin_sample/character/owatatsujin/) | The default character, "Owatatsujin" |
| [dancer/sample](../skin_sample/dancer/sample/) | A dancer with the minimum setup |
| [dancer/lantern_bears](../skin_sample/dancer/lantern_bears/) | The default dancers, "Lantern Bears" |
| [note/square_ka](../skin_sample/note/square_ka/) | Notes where only Ka is square |
| [bg/night_sky](../skin_sample/bg/night_sky/) | A night sky background |
| [tone/wood_block](../skin_sample/tone/wood_block/) | Wood block drum sounds |

## Where to Put Skins and How to Select Them

Put each skin in its own folder, inside the folder for its type.

```
sdmc:/tjafiles/theme2/
├ character/<skin folder>/   Characters
├ dancer/<skin folder>/      Dancers
├ note/<skin folder>/        Notes
├ bg/<skin folder>/          Backgrounds
└ tone/<sound folder>/       Drum sounds
```

Select skins in the "Display" tab of the options (drum sounds are in the "Detail" tab). If you choose "Random", one of the checked skins is picked for each song.

- The lists are sorted by folder name. To set the order, start the name with a number and `_`, as in `01_night`. That part is not shown in the list.
- Text files must be encoded in UTF-8.
- Images must be in PNG format. Except for backgrounds, make the empty areas transparent.

### Skin Names

The name shown in the list is written in a text file in the skin's folder. The file name depends on the type: `character.txt`, `dancer.txt`, `note.txt`, `bg.txt` or `tone.txt`.

```
name_ja 夜空
name_en Night Sky
```

The following languages can be used. Write only the ones you need.

| Key | Language | Key | Language |
| --- | --- | --- | --- |
| `name_ja` | Japanese | `name_pt` | Portuguese |
| `name_en` | English | `name_nl` | Dutch |
| `name_es` | Spanish | `name_ru` | Russian |
| `name_fr` | French | `name_zh` | Chinese (Simplified) |
| `name_de` | German | `name_zh_tw` | Chinese (Traditional) |
| `name_it` | Italian | `name_ko` | Korean |

If you do not need separate names for each language, you can simply write `name <name>`. When there is no name for the current language, the following are used in order: `name`, English, Japanese, the first name written in the file, and the folder name.

## Note Skins

Put images with the names in the following tables in `sdmc:/tjafiles/theme2/note/<skin folder>/`.

**Only the images you add are replaced; the default images are used for everything else.** This means you can replace just some of them, such as only Ka or only drumrolls. The sample [note/square_ka](../skin_sample/note/square_ka/) makes only Ka square.

### Notes and Judgments

Add `.png` to the names in the table to get the file names (for example, `don.png`).

| Name | Description | Default size |
| --- | --- | --- |
| `don` / `katsu` | Don / Ka | 26×26 |
| `big_don` / `big_katsu` | Big Don / big Ka | 40×40 |
| `roll_start` / `roll_int` / `roll_end` | Drumroll head / body (stretched horizontally) / end (the left half continues the body) | 26×26 / 10×26 / 26×26 |
| `big_roll_start` / `big_roll_int` / `big_roll_end` | Big drumroll head / body / end | 40×40 / 10×40 / 40×40 |
| `balloon_face` / `balloon_body` | Face / rubber part of the scrolling balloon note | 30×26 / 38×22 |
| `balloon_1` to `balloon_5` | The balloon as it inflates (the mouth is at the left edge) | 40×24 and up |
| `balloon_6` | The popped balloon | 126×118 |
| `kusu_note` | The scrolling kusudama note | 40×40 |
| `kadon` | Kadon (purple note) | 40×40 |
| `bomb` | Bomb | 30×31 |
| `fuse` / `fuse_int` / `fuse_end` | Fuse roll head / body / end (the body and end must both be present) | 30×30 / 10×26 / 26×26 |
| `judge_face_perfect` / `judge_face_nice` | Face shown in the judge circle when you hit a note (GOOD / OK) | 34×34 |
| `judge_face_big_perfect` / `judge_face_big_nice` | Face shown in the judge circle when you hit a big note (GOOD / OK) | 48×48 |
| `kusu_1000` / `kusu_1200` / `kusu_5000` / `kusu_6000` | Points shown when a kusudama is broken | 156×48 to 184×54 |

- Images can be any size up to 200×200. They are not scaled; the center of the image is placed at the position of the note.
- If there is no `fuse`, the default clock image is used.

### Changing Faces

If you add the following images, the faces on the notes change with your combo. If you leave them out, the faces do not change.

| Name | When it is shown |
| --- | --- |
| `don_anim` / `katsu_anim` / `roll_start_anim` / `balloon_face_anim` / `big_don_anim` / `big_katsu_anim` / `big_roll_start_anim` / `kadon_anim` | At 50 combo or more, alternating with the original image in time with the beat |
| `don_ex` / `katsu_ex` / `roll_start_ex` / `balloon_face_ex` | At 300 combo or more |
| `fuse_anim` | Alternates with `fuse` while you are hitting a fuse roll |

### Kusudama

These are the images of the large kusudama shown at the top of the screen while you hit it. They can be up to 512×512.

| Name | Description | Default size |
| --- | --- | --- |
| `kusu_ball` | The closed kusudama (including the strings) | 170×282 |
| `kusu_open0` to `kusu_open3` | 4 frames of it breaking open | 306×200 to 400×288 |
| `kusu_num0` to `kusu_num9` | Digits for the remaining number of hits | 60×68 |
| `kusu_glow` | The flash at the moment it breaks | 228×228 |
| `kusu_spark0` to `kusu_spark12` | 13 frames of a bursting spark (in order from 0; shown at 2.25x size) | 24×24 |
| `kusu_lines0` to `kusu_lines2` | 3 frames of the left half of the focus lines (mirrored for the right half) | 200×240 |

- For `kusu_open`, `kusu_spark` and `kusu_lines`, you can add only some of the frames. A neighboring frame is used for any missing one.
- For `kusu_ball`, the point 68% of the way down from the top of the image is treated as the center of the ball. If the center is somewhere else, set it with `center`, described next.

### Setting the Center Position

To align a point other than the center of the image with the position of the note, write `center <image name> x y` in `note.txt`. The coordinates are in pixels from the top left of the image.

```
name_en Example
center balloon_3 9 31
center kusu_ball 100 192
```

## Background Skins

Put images with the names in the following table in `sdmc:/tjafiles/theme2/bg/<skin folder>/`. Even a single image is enough. There is a sample in [bg/night_sky](../skin_sample/bg/night_sky/).

| File | Where it is shown | Recommended size |
| --- | --- | --- |
| `bg.png` | The whole top screen (scaled to cover the screen if the size is different) | 400×240 |
| `up.png` | The upper part of the top screen. Tiled horizontally and scrolled to the left | 86 high (any width; the left and right edges should connect seamlessly) |
| `up2.png` | Decoration in front of `up.png` that scrolls at a different speed | Same height as `up.png` |
| `down.png` | The lower part of the top screen (behind the dancers) | 400×96 |
| `bottom.png` | The bottom screen (behind the drum) | 320×240 |

- Images with `_clear` after the name, such as `up_clear.png`, are shown while the soul gauge has reached the clear line.
- Likewise, images with `_gogo` are shown during Go-Go Time.
- Images can be up to 1024 wide and 512 high.
- The area of the top screen between heights 86 and 144 is hidden behind the lane.

Movement and position can be adjusted in `bg.txt`. This file is optional.

| Setting | Description |
| --- | --- |
| `up_scroll 30` | Speed at which `up.png` scrolls to the left (pixels per second). 0 stops it, and a negative value scrolls it to the right |
| `up2_scroll 45` | Speed at which `up2.png` scrolls (default: 45) |
| `down_scroll 0` / `bg_scroll 0` | Speed at which `down.png` / `bg.png` scrolls (default: 0) |
| `up_y 0` | Position of the top edge of `up.png` |
| `dim 0` | How much to darken the background (0 to 100) |

Background skins are shown on the loading screen and the play screen. On the top screen, the chart's `BGIMAGE` (if it has one) and the dedicated Taiko Tower background take priority.

## Drum Sounds

Put the following files in `sdmc:/tjafiles/theme2/tone/<sound folder>/`. There is a sample in [tone/wood_block](../skin_sample/tone/wood_block/).

| File | Description |
| --- | --- |
| `don.ogg` | Don sound |
| `ka.ogg` | Ka sound |

- The format is Ogg Vorbis.
- You can use just one of them; the default sound is used for the missing one.
- Silence at the start of a sound causes a delay between your hit and the sound, so trim it off.

## Character and Dancer Skins

The character is shown at the top left of the play screen, and the dancers in the lower part of the top screen. Both are made from one image and one text file that describes the motions.

| Type | Text file |
| --- | --- |
| Character | `sdmc:/tjafiles/theme2/character/<skin folder>/character.txt` |
| Dancer | `sdmc:/tjafiles/theme2/dancer/<skin folder>/dancer.txt` |

### Starting from a Sample

1. Copy the [character/sample](../skin_sample/character/sample/) folder to `sdmc:/tjafiles/theme2/character/` and rename it. For dancers, copy [dancer/sample](../skin_sample/dancer/sample/) to the `dancer` folder.
2. Redraw `character.png`. The sample is an image with 128×112 cells arranged in 4 columns and 2 rows. Cells are numbered 0, 1, 2, ... from the top left.
3. If you change the size or number of cells, edit the `grid` and `anim` lines in `character.txt`.
4. Select your skin in the "Display" tab of the options.

This is a minimal example of `character.txt`.

```
name_ja 見本キャラクター
name_en Sample Character
image character.png
grid 128 112
beat 4
pos normal 62 88
anim normal normal 1 0 0 1 1
```

This example uses an image divided into 128×112 cells, splits one beat into 4 frames, and shows cell 0 for the first half and cell 1 for the second half. `pos` sets where on the screen the bottom center of the cell is placed.

A character can be shown as long as it has the `normal` motion, and a dancer as long as it has `dance1`. Add other motions as needed.

### If a Skin Does Not Appear Correctly

If there is a mistake in the text file, the reason is shown when you select the skin, such as "character.txt line 14: frame 99 does not exist". The same message is also saved to `sdmc:/tjafiles/theme2/skin_log.txt`.

If a skin cannot be loaded, the default character or dancers are used.

### Text File Format

This format is shared by characters and dancers. Write one item per line and separate values with spaces. Lines starting with `#` are ignored as comments.

| Setting | Description |
| --- | --- |
| `name_en <name>`, etc. | Name shown in the list ([Skin Names](#skin-names)). Must be within the first 60 lines of the file and before any `quad` line |
| `image <file name>` | The image to use. It can be up to 1024 wide and 4096 high |
| `beat <frames>` | Number of frames per beat. Motions play at this speed, in time with the song |
| `pos <name> x y` | Display position, in top screen coordinates (400×240) |
| `grid <width> <height> [ox oy]` | Divides the image into cells of the same size. `ox oy` is the point in the cell that is aligned with the display position (default: bottom center) |
| `quad <number> u v w h ax ay bx by cx cy [a]` | Makes a frame from part of the image ([Using quad](#using-quad)) |
| `anim <name> <position> <loop> <frame> ...` | A motion. See the explanation below |

The items of `anim` are as follows.

- **name**: The name of the motion. The names you can use are listed in the tables below.
- **position**: A name defined with `pos`. Dancers do not use it, so write any name.
- **loop**: `1` repeats the motion and `0` plays it once. When played once, it stops on the last frame.
- **frame**: List the `grid` cell numbers or `quad` numbers in order. Joining them with `+`, as in `3+5`, draws them on top of each other (the first one is at the back). `-` is a frame that shows nothing.

As a guide, use a `beat` of 2 to 4 for motions with few frames, or around 40 for smooth motion.

### Character Motions

`normal` is required. If any other motion is left out, `normal` is shown instead.

| Name | When it is shown | Playback |
| --- | --- | --- |
| `normal` | Normally | Loop |
| `miss` | After a BAD, until your next successful hit | Loop |
| `gogo` | Go-Go Time | Loop |
| `combo` | Every 10 combo | Once |
| `clear_turn` | When the soul gauge becomes full | Once |
| `clear_dance` | After `clear_turn`, while the soul gauge is full | Loop |
| `balloon` | While inflating a balloon | Loop |
| `balloon_ok` / `balloon_ng` | When a balloon is popped / not popped | Once |
| `balloon_ng_fx` | The unpopped balloon deflating (shown in front, together with `balloon_ng`) | Once |
| `kusudama` | While hitting a kusudama | Loop |
| `kusudama_hit` / `kusudama_ok` / `kusudama_ng` | When a kusudama is hit / broken / not broken | Once |

The following names are used for display positions.

| Setting | Description | Value for the default character |
| --- | --- | --- |
| `pos normal x y` | Normal position | 60 6 |
| `pos balloon x y` | Position while inflating a balloon | 70 56 |
| `pos kusudama x y` | Position while hitting a kusudama | 60 140 |
| `balloon_mouth x y` | Position of the balloon's mouth (the left edge of the balloon image) | 104 109 |

Motions whose position is `balloon` or `kusudama` are shown in front of the notes.

If you add a motion whose name is another motion's name followed by `_fx`, it is drawn in front of the original motion.

### Dancer Motions

`<n>` is the dancer's number. Starting from 1, you can add as many dancers as you like.

| Name | When it is shown | Playback |
| --- | --- | --- |
| `dance<n>` | While dancing (all dancers move in time with the beat) | Loop |
| `in<n>` | When entering (if left out, the dancer starts dancing right away) | Once |
| `out<n>` | When leaving (if left out, the dancer disappears right away) | Once |

Use the following settings to set where the dancers stand and when they appear.

| Setting | Description |
| --- | --- |
| `pos slot1 x y` to `pos slot8 x y` | Where the dancers stand. They appear in numerical order. The default is 5 places (x = 200, 132, 268, 66, 334; y = 240) |
| `appear p1 p2 ...` | Soul gauge level at which the dancer in each place appears, as a percentage where the clear line is 100. With 0, the dancer is there from the start. The default is `0 25 50 75 100` |
| `cast random` | Picks the dancer for each place at random every time |
| `cast m1 m2 ...` | Sets the dancer for each place by number. By default they stand in order from 1, going back to 1 if there are not enough |

In Dan-i Dojo and Taiko Tower, only the dancers that are there from the start are shown.

### Using quad

If you use `quad` instead of `grid`, you can combine parts of different sizes, and rotate or scale them. `grid` and `quad` cannot be used together in the same file.

```
quad <number> u v w h ax ay bx by cx cy [a]
```

| Item | Description |
| --- | --- |
| `u v w h` | The area to cut out of the image (top-left coordinates, width, height) |
| `ax ay` / `bx by` / `cx cy` | Where to place the top left / top right / bottom left of the cut-out image (relative to `pos`) |
| `a` | Opacity (0 to 1; default: 1) |

For examples that use `quad`, see [character/owatatsujin](../skin_sample/character/owatatsujin/) and [dancer/lantern_bears](../skin_sample/dancer/lantern_bears/).

Make sure the area you cut out does not cross a boundary at every 512 rows of the image (row 512, row 1024 and so on).
