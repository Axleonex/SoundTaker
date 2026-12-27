# SoundTaker

Turn a solo guitar recording into editable notes and a MIDI file. SoundTaker works best with one note at a time. Your audio stays on your device.

**[Launch SoundTaker in your browser](https://axleonex.github.io/SoundTaker/)** · [Browser instructions](docs/MANUAL.md#use-the-browser-editor) · [Windows app](#windows-app) · [Linux](#linux) · [Music programs and plugins](#use-soundtaker-with-your-music-program)

[![Open SoundTaker to play the demo or drop in a recording. The piano roll shows detected pitches under the waveform.](docs/images/web-editor.png)](https://axleonex.github.io/SoundTaker/)

Use the **File**, **Listen** and **Edit** rows in either editor. In the browser, press **Play** to hear the demo. Drop a WAV onto the editor or choose **Open audio**. Transcription starts automatically. Drag a note to correct it, then choose **Export → MIDI**. **Save project** downloads a ZIP you can reopen later.

Use **Install** for offline access in supported browsers. MP3 and MP4 support depends on your browser’s audio codecs. For desktop downloads, choose **Downloads** in the editor or use the links below.

## Windows app

**[Download Complete for Windows x64](https://github.com/Axleonex/SoundTaker/releases/download/v0.1.0-beta.9/SoundTaker-Complete-Windows-x64-v0.1.0-beta.9.zip)** · [Illustrated manual](docs/MANUAL.md) · [All releases](https://github.com/Axleonex/SoundTaker/releases)

Choose **one** ZIP from [version 0.1.0-beta.9](https://github.com/Axleonex/SoundTaker/releases/tag/v0.1.0-beta.9). **Complete** includes the editor and LV2, CLAP, VST3, Vamp and the Audacity analyzer. For LMMS, the browser or **Standalone** is enough.

| Windows x64 download | What's inside |
| --- | --- |
| [Complete ZIP](https://github.com/Axleonex/SoundTaker/releases/download/v0.1.0-beta.9/SoundTaker-Complete-Windows-x64-v0.1.0-beta.9.zip) | Editor, command line, LV2, CLAP, VST3, Vamp and Audacity |
| [Standalone ZIP](https://github.com/Axleonex/SoundTaker/releases/download/v0.1.0-beta.9/SoundTaker-Standalone-Windows-x64-v0.1.0-beta.9.zip) | Editor and command line |
| [Live ZIP](https://github.com/Axleonex/SoundTaker/releases/download/v0.1.0-beta.9/SoundTaker-Live-Windows-x64-v0.1.0-beta.9.zip) | LV2, CLAP and VST3 for real-time note detection |
| [Vamp ZIP](https://github.com/Axleonex/SoundTaker/releases/download/v0.1.0-beta.9/SoundTaker-Vamp-Windows-x64-v0.1.0-beta.9.zip) | Note analysis in Sonic Visualiser |

### Install and open SoundTaker

1. **Download** Complete or Standalone above. GitHub’s **Code → Download ZIP** gives you the source code.
2. **Extract** the ZIP. Open **Downloads** in File Explorer, right-click the ZIP, choose **Extract All**, then **Extract**. [See Microsoft’s ZIP instructions](https://support.microsoft.com/en-us/windows/experience/storage-filemanagement/zip-and-unzip-files).
3. **Launch the editor.** Inside the extracted SoundTaker folder, double-click **`SoundTakerDesktop.exe`**. The other program, `soundtaker.exe`, is for the command line. To install a plugin, [follow the instructions for your music program](#optional-plugins).

There’s no installer. The beta is unsigned. Keep the extracted folder and open `SoundTakerDesktop.exe` whenever you want to use it. **SoundTaker Manual.html** opens the illustrated guide offline.

### Make your first MIDI file

Start with a short WAV recording or choose **Try demo** to practice without a file. You don’t need any plugins. The desktop app accepts up to 20 minutes of audio. [MP3 and MP4 support](#open-mp3-and-mp4-files) is ready when the package includes the `ffmpeg` folder.

1. Choose **Open audio** or **Try demo** in the **File** row. Wait for the green waveform to appear.
2. Click **Transcribe** and wait for **Draft ready**. Each block below the waveform is a note.
3. Click a block. **Hear source** plays the recording and **Audition** plays the detected pitch. Drag the block up or down to correct it, or enter an exact **MIDI pitch** and choose **Apply**.
4. Click **Save project** to keep editing later. [Keep the linked WAV with your .stk project](docs/MANUAL.md#reopen-or-move-a-project).
5. Choose **Export → MIDI (.mid)** and save the file. Click **Open export folder** to find it, then import it into an instrument track in your music program.

[Follow the screenshots](docs/MANUAL.md#1-open-your-recording) · [Export Audacity labels, WAV or note tables](docs/MANUAL.md#choose-an-export-format) · [Troubleshoot a problem](docs/MANUAL.md#troubleshooting)

![SoundTaker showing four guitar notes below the waveform. The second E3 is selected in gold.](docs/images/piano-roll.jpg)

## Linux

For the piano roll, [open the browser editor](https://axleonex.github.io/SoundTaker/) and choose **Install** where available. Use the [Linux x86-64 download](https://github.com/Axleonex/SoundTaker/releases/download/v0.1.0-beta.9/SoundTaker-Linux-x86_64-v0.1.0-beta.9.tar.gz) for the native command line, LV2, CLAP, VST3, Vamp and Audacity plugins. Tested on Ubuntu 24.04 under WSL. [Linux setup and first transcription](docs/MANUAL.md#use-soundtaker-on-linux).

## Open MP3 and MP4 files

If you see an `ffmpeg` folder beside `SoundTakerDesktop.exe`, keep it there. Choose **Open audio** and select your MP3 or MP4. If a video has multiple audio tracks, select the one you want.

For downloads without that folder, including the original beta.9 ZIP, set up FFmpeg once.

1. [Download the FFmpeg Essentials ZIP for Windows from Gyan](https://www.gyan.dev/ffmpeg/builds/ffmpeg-release-essentials.zip) and use **Extract All**.
2. Beside `SoundTakerDesktop.exe`, create a folder named `ffmpeg`.
3. Open the extracted FFmpeg folder, then open `bin`. Copy **everything inside** `bin` into the new `ffmpeg` folder. You should see `ffmpeg.exe` and `ffprobe.exe` directly inside it.
4. Restart SoundTaker and click **Open audio**. If a video has multiple audio tracks, select the one you want.

[See the folder layout or use an existing FFmpeg installation](docs/MANUAL.md#open-mp3-and-mp4-files)

## Use SoundTaker with your music program

| Program | How to use SoundTaker | Connection |
| --- | --- | --- |
| **LMMS** | [Export an LMMS project](docs/MANUAL.md#open-notes-in-lmms), then choose **Project → Open**. | Editable .mmp or MIDI |
| **Ardour** | Import the MIDI on an instrument track and the WAV on an audio track. | MIDI and WAV files |
| **MuseScore Studio** | Open the exported MIDI to create a score. Review the rhythm and notation. | MIDI file |
| **Audacity** | [Download SoundTaker.ny](https://github.com/Axleonex/SoundTaker/releases/download/v0.1.0-beta.9/SoundTaker.ny) and [install the analyzer](docs/MANUAL.md#label-notes-in-audacity). Select audio and run **Analyze → SoundTaker Notes**. | Nyquist plugin or label files |
| **Sonic Visualiser** | [Install Vamp and run SoundTaker Notes](docs/MANUAL.md#use-vamp-in-sonic-visualiser). | Vamp plugin |

The music programs are separate downloads. File exchange works with the browser or desktop editor.

### Optional plugins

**Complete** includes the **Live** and **Vamp** plugins plus `Audacity/SoundTaker.ny`. Extracting a ZIP leaves plugin installation up to you. For real-time MIDI, your host must support note output from an effect. [Install LV2, CLAP or VST3 and route MIDI](docs/MANUAL.md#use-soundtaker-live).

[Keyboard shortcuts](docs/MANUAL.md#keyboard-shortcuts) · [Developer guide](docs/DEVELOPMENT.md) · [BSD 3-Clause license](LICENSE) · [Third-party notices](THIRD_PARTY_NOTICES.md)
