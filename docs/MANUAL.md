# SoundTaker manual

## Use the browser editor

[Open SoundTaker](https://axleonex.github.io/SoundTaker/) and press **Play** to try the example. Use **Source** to hear the recording and **Notes** to hear the transcription. The editor processes audio on your device.

![SoundTaker browser editor with the Open audio, Save project and Export controls above the waveform and piano roll.](images/web-editor.png)

1. Choose **Open audio** or drop a recording on the editor. Use a short, clear melody with one note at a time. WAV is the most reliable choice. MP3, MP4 and other formats need a browser that can decode the audio track. The limits are 20 minutes and 192 MiB per input file. Large recordings need more memory.
2. Wait for the automatic draft. **Transcribe** creates a fresh draft, and **Undo** restores the previous one. Click the waveform to seek. Use **Zoom in** to zoom around the playhead and **Fit** to see the whole recording.
3. Select a note. Compare **Hear source** with **Audition**. An asterisk marks uncertain pitch. Drag up or down to change pitch, or use the up and down arrows. Drag the right edge to resize. For exact edits, enter **Start** and **End** in seconds and a **MIDI pitch** from 0 to 127, then choose **Apply**. Notes cannot overlap. Double-click a gap to add a note. Use **Undo** to reverse an edit.
4. Choose **Export** for MIDI, an LMMS project, note tables, Audacity labels, source WAV or all files together. WAV contains the recording. To hear your corrected pitches in a music program, import the MIDI into an instrument track.
5. Before closing the tab, choose **Save project** and keep the downloaded ZIP. Choose **Save as** to name a copy. Reopen a ZIP with **Open project**. For Windows, extract it first and keep the .stk and WAV together. To open a Windows project in the browser, select both files at once.

Choose **Install** to add the web app where supported. Open it online once so the app can cache its files. Clearing site data removes the offline copy. Save your work to a file before you leave. The editor keeps unsaved changes in memory.

## Use the Windows app

**First time here?** In the **File** row, choose **Try demo**, then **Transcribe**. You can edit and export this melody like any other recording. The demo has 19 notes. The shorter four-note recording below makes the individual edits easier to see.

The mint button shows the next step. **Listen** groups playback, note comparison and zoom. **Edit** keeps undo, note changes and precise timing together. Press **Tab** or **Shift+Tab** to move between available controls. **Enter** activates a focused button or applies values in the note fields.

Follow the five steps below with your own guitar recording.

[MP3 and MP4](#open-mp3-and-mp4-files) · [Export formats](#choose-an-export-format) · [Shortcuts](#keyboard-shortcuts) · [Live plugins](#use-soundtaker-live) · [Vamp](#use-vamp-in-sonic-visualiser) · [Troubleshooting](#troubleshooting)

## Before you start

On 64-bit Windows, get the **Standalone** ZIP from [SoundTaker releases](https://github.com/Axleonex/SoundTaker/releases). Under **Assets**, choose **Complete** for the editor and all four SoundTaker plugins, or **Standalone** for the editor alone. If you already have the editor, **Live** and **Vamp** are available separately. The source code ZIP is for developers.

Right-click the ZIP, choose **Extract All**, and open **SoundTakerDesktop.exe** in the extracted folder. There’s no installer. The Windows beta is unsigned.

For your first try, use a short recording of one guitar playing one note at a time. A clean melody works better than a song with chords, drums or several instruments. The desktop app accepts up to **20 minutes** of audio.

## 1. Open your recording

Click **Open audio** in the top left and choose a WAV file. A green waveform appears when the recording is ready. Use **Open project** only when you want to return to a saved SoundTaker project.

![Open audio and Try demo are outlined in yellow in the File row.](images/open.png)

WAV files open directly. Choose **Open audio** for MP3 or MP4 too. If the video has several audio tracks, choose the one with your melody. If SoundTaker asks for FFmpeg, [check the installation](#open-mp3-and-mp4-files).

## 2. Transcribe the melody

Click **Transcribe** once and wait for **Draft ready** at the bottom of the window. You can play the recording with **Play** and stop it with **Stop**.

![The Transcribe button is highlighted above the waveform of the open guitar recording.](images/transcribe.png)

Each block in the grid below the waveform is a note. Read from left to right. Higher blocks mean higher pitches, and longer blocks mean longer notes. Two blocks side by side on the same row can mean the same note was played twice.

## 3. Listen to a note

1. Click a block. It turns gold. Here the second note is **E3**, starting at **0.540 seconds**.
2. Click **Hear source** to hear that part of your recording.
3. Click **Audition** to hear a steady tone at the detected pitch. Compare the pitch, even if the tone sounds different from your guitar.

![Callout 1 marks the selected E3 block. Callout 2 marks Hear source. Callout 3 marks Audition.](images/listen.png)

Click a piano key to hear its pitch. Use **Previous note** and **Next note** to move through the draft. Give notes marked **Check pitch** an extra listen.

## 4. Correct the draft

Drag a block up or down to change pitch, or left or right to change when it starts. Drag its **right edge** to change its length. Notes cannot overlap.

**Try a one-step change.** Click any note in your draft. With the grid selected, press **Ctrl+Up** to raise it by one semitone. In this example E3 becomes F3, and **MIDI pitch** changes from 52 to 53. Press **Ctrl+Z** to undo the change.

![The edited note reads F3. The MIDI pitch field shows 53 beside the Apply button.](images/correct.png)

To enter values directly, change **Start (seconds)**, **End (seconds)** or **MIDI pitch**, then click **Apply**. The end must come after the start. MIDI pitch 60 is middle C.

| To do this | Use these controls |
| --- | --- |
| Add a missing note | Double-click an empty spot in the grid, or click **Add** at the current playback position. |
| Remove an extra note | Select it and click **Delete**. Click **Undo** to put it back. |
| Check a short passage | Hold **Shift** and drag across the waveform. The button changes to **Loop on**. Click **Play** to repeat the passage. Click **Loop on** to turn looping off. |
| See short notes more clearly | Use **Zoom in** and the horizontal scroll bar. Click **Zoom out** to see more of the recording. |

## 5. Save your work and export MIDI

1. Click **Save project** and choose a name for your `.stk` project. This is the file you’ll reopen to keep editing.
2. Click **Export** to see the available file types.
3. Choose **MIDI (.mid)**, pick a folder and save the file. Click **Open export folder** to find it.

![Callout 1 marks Save project and callout 2 marks Export in the File row.](images/save-export.png)

**MIDI tells an instrument which notes to play.** To hear them in another music program, import the file on a track with an instrument. To take the original sound with you, also export **Source audio (.wav)**.

## Reopen or move a project

Choose **Open project** and select your `.stk` file. Keep the linked WAV with it. The project stores the edits, and SoundTaker uses the WAV for playback.

- **Started with a WAV?** Keep the original WAV.
- **Started with an MP3 or MP4?** SoundTaker saves a playable WAV next to the project. Keep that WAV with the `.stk` file.
- **Moved the recording?** When prompted, select the matching WAV and save the project again to update the link.

Use **Save as** to keep a second version. Clicking **Transcribe** again replaces the draft after confirmation. **Undo** restores the previous notes.

## Choose an export format

| I want to… | Choose from **Export** |
| --- | --- |
| Open a playable project in LMMS | **LMMS project (.mmp)**. In LMMS, choose **Project → Open**. |
| Edit notes in a sequencer or notation program | **MIDI (.mid)**. The file uses a 120 BPM timeline and the same playback strength for every note. |
| See note names and times in Audacity | **Audacity labels (.txt)**. Open the matching WAV in Audacity, then choose **File → Import → Labels**. |
| Check pitches and times in a spreadsheet | **Note table (.csv)**. This also includes review flags. |
| Keep a playable recording | **Source audio (.wav)**. For video, this is the audio track you selected. |
| Save all six note files together | **All note formats (folder)**. Enter a new folder name for MIDI, LMMS, labels, CSV, JSON and a plain-text note list. Export the WAV separately. |
| Use the results in a script | **Note data (.json)**. Includes sample positions, recording details and analysis settings. |

**Keep MIDI and audio in sync.** In the other program, set the project tempo to 120 BPM and place both files at the same starting point. This tempo preserves the timing of the notes. It does not estimate the song’s tempo.

## Open MP3 and MP4 files

If your Windows ZIP includes an `ffmpeg` folder, extract the entire ZIP and keep that folder beside the editor. You can open MP3 and MP4 files immediately, including MP4s with AAC audio. Keep the DLLs with the two programs.

If your ZIP lacks the folder, use [FFmpeg for Windows](https://ffmpeg.org/download.html) to add MP3 and MP4 support. WAV needs no setup.

1. Extract a Windows FFmpeg build that includes both `ffmpeg.exe` and `ffprobe.exe`. Open its `bin` folder.
2. In the folder containing `SoundTakerDesktop.exe`, create a folder named `ffmpeg`.
3. Copy the **contents** of `bin`, including any DLLs, into `ffmpeg`. Check that both programs are directly inside it.
4. Restart SoundTaker and click **Open audio**. Choose the MP3 or MP4.

```text
SoundTakerDesktop.exe
ffmpeg/
    ffmpeg.exe
    ffprobe.exe
```

Already have FFmpeg? You can set the Windows environment variable `SOUNDTAKER_FFMPEG_DIR` to the folder containing both programs. This setting takes priority over the folder beside the app.

## Open notes in LMMS

1. Correct your notes in SoundTaker. Choose **Export → LMMS project (.mmp)**. The Linux command line writes `notes.mmp` automatically.
2. In LMMS, save any current song. Choose **Project → Open** and select the new `.mmp` file.
3. Press **Play**. Double-click the SoundTaker pattern to edit it in the piano roll. Change the built-in Triple Oscillator instrument to choose a different sound.

The project plays the notes, without the original recording. It sets 120 BPM to preserve timing at 48 ticks per beat (about 10 ms per tick). This is a playback setting, not a tempo estimate. Notes outside the standard LMMS keyboard use separate octave-shifted tracks.

To add notes to an existing song, export **MIDI** and choose **Project → Import** instead. Check the tempo and instrument if playback sounds wrong. LMMS 1.2.2 can keep the existing song tempo during MIDI import.

## Label notes in Audacity

1. Find `Audacity/SoundTaker.ny` in Complete or the Linux archive, or download `SoundTaker.ny` from [the releases page](https://github.com/Axleonex/SoundTaker/releases).
2. In Audacity 3.x, choose **Tools → Nyquist Plugin Installer**, browse to the file and choose **Apply**. Restart Audacity. If necessary, enable **SoundTaker Notes** in the Plugin Manager. [Installer help](https://manual.audacityteam.org/man/nyquist_plug_in_installer.html)
3. Select one track or part of it. Choose **Analyze → SoundTaker Notes**. For stereo, choose the channel with the clearest melody. Click **Apply**. The label track shows note names over the selected recording.

The analyzer uses Audacity’s built-in Nyquist YIN detector for single melodies, roughly B1 to C♯6. Lower the dB threshold to catch quiet notes. Raise the minimum length to ignore brief sounds. The editor uses a different detector, so boundaries can vary. If the plugin is unavailable or you want your edited pitches, export **Audacity labels (.txt)** from SoundTaker and choose **File → Import → Labels** in Audacity.

## Use SoundTaker on Linux

For a visual editor, [open SoundTaker](https://axleonex.github.io/SoundTaker/) in your browser. Choose **Install** if available for offline use. The Linux x86-64 archive includes the native command line and plugins. We tested it on Ubuntu 24.04 under WSL. Older system libraries may require a source build.

Extract the `.tar.gz`, open a terminal in the extracted folder and run this command with a mono or stereo 16- or 24-bit PCM WAV at 44.1 or 48 kHz. Choose a new output directory each time.

```bash
./soundtaker "melody.wav" --out melody-notes
```

Open `melody-notes/notes.mmp` in LMMS or import `melody-notes/notes.mid` into another sequencer. To install plugins, copy only the entries you need. Create missing folders and restart or rescan your host.

| Plugin | Copy from the archive | Destination in your home folder |
| --- | --- | --- |
| LV2 | `LV2/SoundTaker.lv2`, the whole folder | `~/.lv2/` |
| CLAP | `CLAP/SoundTaker.clap` | `~/.clap/` |
| VST3 | `VST3/SoundTaker.vst3`, the whole folder | `~/.vst3/` |
| Vamp | `vamp/soundtaker-vamp.so` | `~/vamp/` or a directory in `VAMP_PATH` |
| Audacity | `Audacity/SoundTaker.ny` | Use the installer described above. |

## Use SoundTaker Live

Choose the Linux archive or the Windows **Complete** or **Live** ZIP to send notes to another program while audio plays. Your program must support one of the formats below **and** let you record note output from an audio effect. If it can’t, [export MIDI from the desktop app](#5-save-your-work-and-export-midi).

Extract the archive and open the folder named **LV2**, **CLAP** or **VST3**. Install **one** format in a folder your music program scans for plugins.

| Format | Copy this | Audio track |
| --- | --- | --- |
| LV2 | The entire `SoundTaker.lv2` folder, including both TTL files | Stereo |
| CLAP | `SoundTaker.clap` | Stereo |
| VST3 | `SoundTaker.vst3` | Mono or stereo |

1. Rescan plugins or restart your music program. Add **SoundTaker Live** as an effect on the guitar audio track.
2. Create a separate MIDI or instrument track. Select the effect’s **Notes** output as its input. Enable recording on that track.
3. Start recording and play the melody. Leave a moment of silence after the last note so it can end. Keep the instrument’s audio out of the guitar track to avoid feedback.
4. Stop and review the recorded notes in your music program. The effect passes the audio through without changing it. It has no separate editor window.

The plugin sends notes on channel 1 at a fixed velocity. Notes may start a few tens of milliseconds late because the plugin needs to hear each pitch first. For more precise timing, use the standalone app or Vamp.

## Use Vamp in Sonic Visualiser

1. On Linux, install the `.so` from the table above. On Windows, extract the **Complete** or **Vamp** ZIP. Copy `soundtaker-vamp.dll` from the `vamp` folder into a Vamp plugin folder that Sonic Visualiser scans.
2. Restart Sonic Visualiser and open a mono WAV at 44.1 or 48 kHz, up to 30 minutes long.
3. Choose the **SoundTaker Notes** transform. The new Notes layer shows the pitch, start and duration of each detected note.

## Keyboard shortcuts

| Shortcut | Action |
| --- | --- |
| Ctrl+O / Ctrl+Shift+O | Open audio / open project |
| Ctrl+S / Ctrl+Shift+S | Save / save as |
| Ctrl+E | Open the export menu |
| Ctrl+Left / Ctrl+Right | Select the previous / next note |
| Ctrl+Up / Ctrl+Down | Raise / lower the selected note by one semitone |
| Ctrl+Page Up / Ctrl+Page Down | Move back / forward a quarter second |
| `Ctrl+[` / `Ctrl+]` | Set the loop start / end at the playhead |
| Ctrl+Z / Ctrl+Y | Undo / redo |
| Space | Start or stop playback when the grid has focus |

Press **Tab** to move between controls. **Space** activates a focused button. In a text field, editing shortcuts apply to the text.

## Troubleshooting

| Problem | What to try |
| --- | --- |
| A WAV won’t open | Use a nonempty 16-bit or 24-bit PCM WAV at 44.1 or 48 kHz, mono or stereo, up to 20 minutes long. |
| The app asks for FFmpeg | [Check the two program files](#open-mp3-and-mp4-files), restart SoundTaker or use a WAV. |
| An MP4 won’t open | Check that it contains audio. Try another track or an FFmpeg build that supports the audio format, such as AAC. |
| Notes are missing or sound wrong | Try a cleaner solo recording. Listen to each note and add or adjust blocks as needed. |
| A note won’t move | Check whether it would overlap another note. Shorten the neighboring note first. |
| A project asks for a WAV | [Locate the linked recording](#reopen-or-move-a-project). |
| Export fails | Choose a folder you can write to. For **All note formats**, give the new folder a name that doesn’t already exist. |
| Live passes audio but records no notes | Check the destination track’s input and recording button. If your program doesn’t expose plugin notes, use the desktop MIDI export. |

The editor supports up to 100,000 notes in one project. To remove SoundTaker, keep your projects and WAVs somewhere safe, then remove the extracted application folder.
