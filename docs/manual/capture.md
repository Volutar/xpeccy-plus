# Capture menu

```{index} Capture menu
```

The **Capture** menu saves what the machine shows and plays: still pictures, video, sound,
and RZX recordings of a game as you play it. You set where the files go and what they look
like in the **Screenshots** and **Recording** groups of the [Video page](options-video.md).

## Screenshots

```{index} Screenshot, Screenshot to Clipboard, Screenshot Series, clipboard; screenshot
```

```{index} see: screen capture; Screenshot
```

**Capture > Screenshot** (F7 in both hotkey presets) saves the picture to a file. A message
in the corner of the picture shows the file's name, such as
**screenshot: xpeccy-plus_20261110_153012_Tetris GB_001.png**, or says
**can't save screenshot** if the file cannot be written.

**Capture > Screenshot to Clipboard** (Ctrl+F7 in Modern, Shift+F7 in Classic) puts the same
picture into the clipboard instead, so you can paste it into an image editor or a chat. The
message says **screenshot copied**. The clipboard always gets a picture, whatever file
format is set.

**Capture > Screenshot Series** takes several screenshots in a row, a set number of the
machine's frames apart. To stop a series, choose **Capture > Screenshot**.

The files go into the screenshots folder. Their names are made from a template. By default
it is the date, the time, the file in use (a snapshot, tape, disk or divMMC card, or the
machine's name if there is none) and a number:
`xpeccy-plus_20261110_153012_Tetris GB_001.png`. A screenshot never overwrites another
file. You can take the machine's own picture, with no shader, or the picture as the window
shows it, shader and all. This choice, the folder, the format, the size, the name and the
number of pictures in a series are set in [Screenshots](options-video.md#screenshots) on
the **Video** page.

## Record Video

```{index} Record Video, video
```

**Capture > Record Video** starts a video, and choosing it again stops the video. While it
records, a blinking sign in the top right corner of the picture says so; the sign does not
get into the video. When the recording stops, the message **video saved:** shows the file's
name. You set the video's size, codec and name in [Recording](options-video.md#recording)
on the **Video** page. There you can also have a video start and stop by itself
([Auto recording](options-video.md#auto-recording)).

The video has the picture and the sound together, in an MP4 file by default. It is made by
FFmpeg, a free program that is not part of Xpeccy+. If FFmpeg fails, what was recorded stays
in the videos folder as two files, the picture (`.part.mp4`) and the sound (`.part.wav`), and
the message says so. An unfinished MP4 may not play; an MKV does.

### Getting FFmpeg

```{index} FFmpeg, Get FFmpeg
```

Xpeccy+ looks for FFmpeg in the `ffmpeg` folder inside the
[settings folder](getting-started.md#where-the-settings-are), then wherever your system
finds programs (and on macOS in Homebrew's folders). To use another copy, give its path in
the **FFmpeg** field of the [Recording](options-video.md#recording) group. Leave the field
empty to let Xpeccy+ find it.

If FFmpeg is not found, **Record Video** opens the **Get FFmpeg** window instead (the
{icon}`arrow-down` arrow button beside the **FFmpeg** field opens it too):

- **Windows** - downloads a ready-made FFmpeg (about 185 MB) into the settings folder and
  checks it. {icon}`arrow-down` **Get latest** downloads the newest release,
  {icon}`arrow-down` **Get previous** downloads the one before it. If your graphics driver
  is old, take the previous one: with an old driver the newest release cannot use the
  graphics card to encode. If a download was cancelled or cut off, it continues from where
  it stopped the next time.
- **Linux** - installs the distribution's `ffmpeg` package; the system asks for your
  password.
- **macOS** - installs it with Homebrew. If Homebrew is not installed, the window says
  where to get it.

When the window says **FFmpeg ... is ready**, close it and choose **Record Video** again.

## Record Sound to WAV

```{index} Record Sound to WAV, WAV; recording sound, sound; recording
```

**Capture > Record Sound to WAV...** asks for a file name and writes everything the machine
plays into that file, until you choose the command again. The file is 16-bit stereo, at the
**Rate** set on the **Sound** page of **Options**. The messages **start WAV output** and
**stop WAV output** show when recording starts and stops. To record from the start, run
Xpeccy+ with `--wav-out <file>`.

## RZX

```{index} RZX
```

An RZX file records a game as it is played: the machine's state at the start, and every
key press and joystick move after it. When you play it back, the game repeats exactly,
frame for frame, in any program that plays RZX. The file is much smaller than a video.
Players use RZX to show a long game played to the end, or how to get through a hard part.

### Playing an RZX

```{index} RZX Player, RZX; playing
```

![The RZX Player](images/rzx-player.png)

Open an `.rzx` file with **File > Open...**, or with the {icon}`fileopen` button in the
**RZX Player** (**Capture > RZX > RZX Player**). It plays on the machine it was recorded on.
While it plays, a sign in the top right corner of the picture says so: a green triangle
blinking next to **RZX**. While the machine is paused or runs at another speed, the pause or
speed sign is shown in its place. Like the recording sign, it does not get into a video of
the window.

The **RZX Player** shows:

- **Recorded with**, **Machine**, **Length** and **Snapshots** - what the file says about
  itself. For files made by Xpeccy+, **Recorded with** also shows how many rollbacks and how
  much slow motion were used while recording.
- the list of the file's blocks, with **Start**, **Length**, **Block** and **Info**. The
  part being played is marked. Double-click a row to go there.
- the progress bar and the time. Click the bar to go to that point.
- {icon}`tape-rec` **Record**, {icon}`tape-play` **Play / Pause**, {icon}`tape-stop` **Stop**,
  and {icon}`rzx-bookmark` **Add a bookmark to roll back to**.

### Recording an RZX

```{index} RZX; recording, Add Bookmark, Rollback to Bookmark, Stop and Finalize, bookmark; RZX
```

![Capture > RZX](images/menu-rzx.png)

**Capture > RZX > Record...** asks for a file name and starts recording from the machine's
current state. A blinking sign in the corner of the picture shows that recording is on. The
file is saved every 30 seconds, so a crash does not lose the game.

You can also start recording during playback: press {icon}`tape-rec` **Record** in the
**RZX Player**. Everything played up to that moment stays in the recording, and from then
on it records what you do.

While you record:

- **Add Bookmark** - remember this point. If you add a bookmark while the machine is paused,
  it is set when the machine runs again.
- **Rollback to Bookmark** - go back to the last bookmark (or to the start, if there is
  none) and play on from there. What was recorded after that point is thrown away.
  [Rewind](time.md#rewind) takes the recording back in the same way.
- **Stop and Finalize** - end the recording and save it without the bookmarks. This is the
  file to share.

```{index} Open and Continue, Finalize File
```

If you end the recording in any other way - **Record...** again, {icon}`tape-stop` **Stop**
in the player, opening another RZX file, switching machines or quitting Xpeccy+ - it is
saved with its bookmarks, so you can go on with it later. To go on, use
**Open and Continue...**: it opens a recording, runs it to its end at full speed, and
records on from there. It asks for the file to record into and offers the same file.

**Finalize File...** removes the bookmarks from a recording saved earlier, without playing
it.

```{index} ZX Spectrum Next; RZX
```

A recording of the ZX Spectrum Next plays only in Xpeccy+. It holds what the Next reads,
but not what comes in on its serial lines. If the ESP-01 answers, or a computer's serial
port sends bytes, while you record, the message **UART input: this RZX will not replay it**
warns you: from that point the recording will not play back the same.

## Streaming with OBS

```{index} OBS, streaming, Borderless Window; streaming
```

On Windows, OBS can take the picture alone from the ordinary window, without the menu bar,
the toolbar and the status bar. Add a **Game Capture** source, set **Mode** to **Capture
specific window** and pick the Xpeccy+ window. This needs the picture drawn with OpenGL, as
it is by default.

Viewers then see what is drawn in the picture: messages, indicators, watches, the Console,
and what players and navigators point at and draw in a netplay session. They do not see
menus, other windows of Xpeccy+, the bars that come over the picture in fullscreen, or
netplay messages with buttons.

A **Window Capture** source, the one to use on Linux and macOS, takes everything in the
window. To show only the picture with it, turn on
[View > Borderless Window](view.md#borderless-window) (Shift with a double click on the
picture). On Windows, set its **Capture Method** to **Modern (WGC)**.

With either source, set **Bounds Type** to **Fit** in its **Edit Transform**: when you resize
the window, the source keeps its place and size in the scene.

Both sources keep working when you switch to fullscreen and back. On Windows, the windows of
other programs, such as a chat or an overlay, show over Xpeccy+ in fullscreen too.
