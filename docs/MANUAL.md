# SoundTaker Windows manual

SoundTaker turns a recording into an editable piano roll with pitches, starts, and ends. Start with an isolated guitar melody or bass line with one note sounding at a time. Chords, backing tracks, and overlapping notes usually need more correction. Transcription runs on your computer.

## Install and open

1. Open [SoundTaker Releases](https://github.com/axleonex/SoundTaker/releases) and download the Windows x64 ZIP from **Assets**.
2. In File Explorer, right-click the ZIP, choose **Extract All**, and extract it to a folder you can keep.
3. Open the extracted folder and run **SoundTakerDesktop.exe**. Keep the `ffmpeg` folder beside the executable for MP3 and MP4 import.

The portable beta runs from its folder on 64-bit Windows. The executable is unsigned. Remove the extracted app folder when you no longer need it, keeping any projects and WAVs you saved there.

## Make your first transcription

1. Click **Open audio** and select a WAV, MP3, or MP4. If an MP4 offers more than one audio track, pick the track that contains the part you want.
2. Click **Transcribe**. The waveform shows the recording. Each block on the piano roll is a detected note. Higher rows represent higher pitches, and the width of a block shows how long the note lasts.
3. Use **Play** to listen to the recording. Select a note and click **Hear source** to hear its part of the recording, or click **Audition** to hear a reference tone for the selected pitch.
4. Correct the draft before exporting. Use **Previous note** and **Next note** to work through it. Check notes marked **Check pitch** against the recording.
5. Click **Save project** to keep your editable draft, then use **Export** to create the files for your other programs.

SoundTaker accepts recordings up to 20 minutes. Direct WAV input supports mono or stereo 16-bit or 24-bit PCM at 44.1 or 48 kHz. The included FFmpeg build decodes MP3 and supported PCM audio, including when it is in an MP4. For a long or busy recording, use a shorter excerpt or an isolated track if available.

### Open MP4 files with AAC audio

For AAC or another codec outside the bundled build, get an open-source Windows FFmpeg build that supports it. The build must contain both `ffmpeg.exe` and `ffprobe.exe`. Set `SOUNDTAKER_FFMPEG_DIR` to their folder before starting SoundTaker. The selected build handles all MP3 and MP4 imports in that session. [FFmpeg downloads](https://ffmpeg.org/download.html)

```powershell
# Run from the extracted SoundTaker folder. Adjust the FFmpeg path.
$env:SOUNDTAKER_FFMPEG_DIR = 'C:\Tools\ffmpeg\bin'
.\SoundTakerDesktop.exe
```

## Edit notes and check timing

- Select a block in the piano roll. Drag its body to move it in time or change its pitch. Drag its right edge to change the end time.
- For precise edits, enter **Start (seconds)**, **End (seconds)**, or **MIDI pitch**, then click **Apply**. MIDI pitch 60 is middle C. The end time must be after the start time.
- Use **Zoom in**, **Zoom out**, and the horizontal scroll bar to inspect a passage. Hold Shift and drag across the waveform to set a loop range, then turn on **Loop** to repeat it.
- Use **Add** or **Delete** to adjust the draft. **Undo** and **Redo** step through edits.

| Shortcut | Action |
| --- | --- |
| Ctrl+O | Open audio |
| Ctrl+Shift+O | Open a SoundTaker project |
| Ctrl+S | Save the project |
| Ctrl+E | Open the export menu |
| Ctrl+Left / Ctrl+Right | Select the previous or next note |
| Ctrl+Z / Ctrl+Y | Undo or redo |
| Space | Toggle playback when the piano roll has focus |

## Save and move projects

A `.stk` file stores your notes and links to the WAV SoundTaker uses for playback. When you save a project from an MP3 or MP4, SoundTaker writes its decoded WAV beside the project. Move or share those two files together. For a project opened from a PCM WAV, keep that original WAV available. If SoundTaker asks you to locate a missing WAV, choose the matching recording and save the project again to keep the updated link.

## Export to other programs

| Choose | Use it for |
| --- | --- |
| **MIDI (.mid)** | Import an editable note track into a DAW or sequencer. The file uses 120 BPM and fixed velocity. Use 120 BPM and align the WAV and MIDI to the same starting point to keep their timing lined up. |
| **Audacity labels (.txt)** | Open the source WAV in Audacity, then choose **File → Import → Labels** and select the text file. Each label marks a note span and pitch name. [Audacity manual](https://manual.audacityteam.org/man/importing_and_exporting_labels.html) |
| **Note table (.csv)** | Open in a spreadsheet to inspect pitch, start, end, and review markers. |
| **Source audio (.wav)** | Copy the recording software can play. With imported video, this is the decoded version of the audio track you chose and shares the notes' timeline. |
| **All note formats (folder)** | Save MIDI, Audacity labels, CSV, JSON, and a plain-text note table together. Choose a new folder name. |
| **Note data (.json)** | Export sample positions, source metadata, and analysis settings for scripts. |

Choose **Open export folder** to find the output. To open the audio and the transcription together in another program, export both **MIDI** and **Source audio**, then import them at the same start point.

## Troubleshooting

| What you see | What to check |
| --- | --- |
| The converter is missing | Extract the entire Windows ZIP and launch the app from that folder. |
| The MP4 contains no audio tracks | Choose a video file with an audio track. |
| The selected track will not decode | Try another track, [configure a compatible FFmpeg build](#open-mp4-files-with-aac-audio), or open the audio as a PCM WAV. |
| A saved project asks for a WAV | Locate the original WAV or the decoded WAV that was saved next to the project. |
| Notes look wrong | Play the selected passage, check for overlapping voices or background sounds, and correct the draft. Starting from a clean solo track generally helps. |
| Export cannot write the destination | Choose a writable folder. For **All note formats**, give the export a new folder name. |

The release also includes a command-line transcriber and a Vamp adapter for Sonic Visualiser. See the [README](../README.md) for their setup.
