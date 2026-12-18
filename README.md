# SoundTaker

Turn a solo guitar recording into editable notes and a MIDI file. SoundTaker runs offline on 64-bit Windows. It works best when you play **one note at a time**. Chords and full-band recordings can confuse the detector.

**[Find the Windows downloads](https://github.com/Axleonex/SoundTaker/releases) · [Follow the illustrated manual](docs/MANUAL.md)**

## Make your first MIDI file

1. Download the **Standalone** ZIP from the release assets. Right-click it, choose **Extract All**, then open `SoundTakerDesktop.exe` in the extracted folder.
2. Click **Open audio** and choose a short WAV file. [MP3 and MP4 need a separate FFmpeg installation](docs/MANUAL.md#open-mp3-and-mp4-files).
3. Click **Transcribe**. Select a note to compare **Hear source** (your recording) with **Audition** (the detected pitch). Drag a block to correct it.
4. Click **Save project** to keep your edits. Choose **Export → MIDI (.mid)** to use the notes in another music app.

![SoundTaker showing four guitar notes below the waveform. The second E3 is selected in gold.](docs/images/piano-roll.jpg)

## Which download do I need?

| I want to… | Choose |
| --- | --- |
| Edit notes, export MIDI or create Audacity labels | **Standalone**. Start here if you’re unsure. No plugin required. |
| Record notes during playback in a music program | **Live**. [Choose LV2, CLAP or VST3](docs/MANUAL.md#use-soundtaker-live) if your program can record notes from an effect. |
| Analyze a recording in Sonic Visualiser | **Vamp**. [Add the SoundTaker Notes transform](docs/MANUAL.md#use-vamp-in-sonic-visualiser). |

The [manual](docs/MANUAL.md) covers file formats, keyboard shortcuts and troubleshooting. In the Windows ZIP, open **SoundTaker Manual.html** in your browser to read it offline.

[Build from source, use the command line or run tests](docs/DEVELOPMENT.md)

[BSD 3-Clause license](LICENSE) · [Third-party notices](THIRD_PARTY_NOTICES.md)
