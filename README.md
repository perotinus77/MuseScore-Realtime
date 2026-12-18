
# MuseScore Realtime 4.7 — Real-Time MIDI Recording Fork

[![DOI](https://zenodo.org/badge/github/1474304151.svg)](https://doi.org/10.5281/zenodo.25121776)

> **AI-Assisted Software:** This application was developed with the assistance of Artificial Intelligence (AI).

**Disclaimer:** *MuseScore Realtime is an independent, unofficial community fork of MuseScore Studio and is not affiliated with, endorsed by, or sponsored by MuseScore Limited / Muse Group. "MuseScore" is a registered trademark of MuseScore Limited.*

An experimental fork of **MuseScore Studio 4.7** introducing true **real-time MIDI recording** directly onto the score with intelligent post-recording quantization, polyphonic voice separation, drumkit voicing, and swing-to-straight notation conversion.

🔗 **Download pre-built binaries (Windows `.msi` & Portable `.paf.exe`, macOS `.dmg`, Linux `.AppImage`):**  
👉 **[Latest Releases (`v4.7.8-realtime-stable`)](https://github.com/perotinus77/MuseScore-Realtime/releases/tag/v4.7.8-realtime-stable)**

🎬 **Video Demos & Tutorials:** **[YouTube — MuseScore Realtime Playlist](https://www.youtube.com/playlist?list=PLJSbCDOMgwpY)**

📖 **Step-by-Step User Tutorial (EN / PL):** **[Read TUTORIAL.md](TUTORIAL.md)**

<img width="1920" height="1080" alt="Musescore-Realtime-2026-12-10 07-35-32" src="https://github.com/user-attachments/assets/9fa4cf2f-ba6f-4101-b7c5-e1596d376944" />

---

## ✨ Key Features

- **Real-Time MIDI Capture (`Shift + R`):**
  - Press **`Shift + R`** (or click the Record button) to start a 1-bar metronome count-in and record live MIDI input into the active staff.
  - Press **`Space`** (or Stop) to finish recording and open the quantization dialog.
- **Native `Muse::Ui` (QML) Quantization Dialog:**
  - Fully themed (`ui.theme`), screen-reader accessible (`NavigationPanel`), and translatable (`qsTrc`), automatically remembering your preferred settings across recordings.
- **Flexible Quantization & Triplet Detection:**
  - Supports **1/4**, **1/8**, **1/16**, and **1/32** grids.
  - Optional **Allow triplets** ratio analyzer (`33/33/33` triplet feel vs. `8+16+16` / `16+16+8` / `16+8+16`).
- **Swing Input → Straight Notation ("De-swing"):**
  - Perform with a natural swing feel while recording into a score with *Swing* enabled; maps swung beat timing (`~67%` triplet feel) back to clean straight eighth/sixteenth notation on the staff while playback applies the score's swing.
- **Preserve Recorded MIDI Velocity (Optional):**
  - Optionally retains per-note incoming MIDI `velocity` (`1–127`) on created `Note` elements for SoundFont playback and DAW MIDI export.
- **Smart Dynamics & Accents from Velocity (Optional):**
  - Automatically places clean phrase dynamics (**`p`**, **`mf`**, **`f`**) using phrase-background estimation and 3-note stability, while marking isolated loud hits (including accented phrase openings) with articulation accents (**`>`**) — ideal for **Muse Sounds** playback.
- **Dedicated 2-Voice Drumkit Separation (`Drumset`-Aware):**
  - Automatically defaults to **Auto polyphony** on drum staves and reads voice assignments directly from the active **`Drumset`** map (including custom user drum maps and MIDI pad controllers): hands (hi-hats, cymbals, snare, toms, percussion) are placed in **Voice 1** (stems up), while feet (kick drums, pedal hi-hat) go into **Voice 2** (stems down), with short 16th-note impulses cleanly extended within each beat to avoid cluttered 16th rests.
- **Multi-Voice & Overdub Modes:**
  - **Chords only (1 voice per staff)** (default for pitched instruments), **Auto polyphony**, **Overdub into Voice 2 (keep Voice 1)**, and **Overdub into Voice 3 (keep Voices 1 & 2)**.
- **Smart Chromatic & Harmonic Pitch Spelling (`Auto` / `Major` / `Minor` / `No Key / Atonal`):**
  - Selectable directly in the quantization dialog (remembered across recordings), combining irregular chromatic scale voice-leading, cross-staff tertian chord spelling, tritone-substitute detection, and automatic atonal (`No Key`) handling.
- **Grand Staff Hand Split, Audio Latency Compensation & Non-Destructive Undo Re-Quantization:**
  - Optional configurable split point (`No split (active staff only)` by default, or `C3`–`C5`) for two-hand piano recording, automatic audio buffer latency detection, and automatic **Regroup rhythms** (clean beaming & ties across beats).
  - Pressing **`Ctrl + Z` (Undo)** after applying a take removes the written notes and automatically reopens the **MIDI Quantization Settings** dialog with your original raw MIDI capture so you can tweak the split point, grid, or spelling—or click **Cancel / Discard Take** to erase it completely.

---

## 🛠️ Recent Fixes & Improvements (`v4.7.8-realtime-stable`)

- **Smart Chromatic & Harmonic Pitch Spelling (`Auto` / `Major` / `Minor` / `No Key / Atonal`):**
  - **Auto Mode:** Automatically detects major, minor, or atonal (`No Key`) staff signatures from bass voice-leading and harmonic context (remembering your last selected mode across recordings).
  - **Irregular Chromatic Scale Rules:** Applies classical functional chromatic spelling across all 15 major and 15 minor keys (major ascending uses raised `I, II, IV, V` and lowered `VII`; major descending uses lowered `VII, VI, III, II` with `#IV`; minor ascending follows the relative major and minor descending follows the parallel major, with double sharps/flats disabled for clean sight-reading).
  - **Cross-Staff Tertian Chord & Tritone-Sub Spelling:** Analyzes simultaneous and sustained chords across both piano staves (including stride/oom-pah textures) to spell chords in thirds (`A7` with `C#`, `Eb7` with `Db`) and properly spell downward-resolving tritone substitutes (`Db7 → C`, `Cb7 → Bb`, `Gb7 → F`).
  - **No Key / Atonal Mode:** Automatically activates on atonal key signatures (or when selected manually) to spell ascending chromatic motion with sharps and descending chromatic motion with flats.
- **Fixed macOS crash at score end:** Recording now safely auto-stops just before the end of the last measure and defers quantization dialog opening out of the audio/playback callback thread.
- **Fixed `Undo` / `Redo` (`Ctrl+Z` / `Ctrl+Y`) with triplets & empty measures:** All tuplet slots and measure rests now use full undo-aware engraving commands, eliminating duplicate rests on `Undo` and missing notes on `Redo`.
- **Reopen Quantization Dialog on `Undo` (`Ctrl + Z`):** Pressing **`Ctrl + Z`** after **Apply & Write Notes** now reopens the quantization dialog with the raw MIDI take intact (with a **Cancel / Discard Take** button to fully discard it).
- **`Drumset`-Aligned 2-Voice Percussion & Cleaner 16th Grouping:** Drum voice separation now follows the active instrument's **`Drumset`** definition (hands in Voice 1, feet in Voice 2) and extends isolated 16th hits within each beat instead of leaving `16th note + 16th rest` clutter.
- **Added optional Smart Dynamics (`p` / `mf` / `f`) & Accents (`>`)** plus **Swing input → straight notation** and **Preserve recorded MIDI velocity**.

## 📥 Installation

* **Windows (`x86_64`):** Download `musescore-realtime-4.7.8-...-x86_64.msi` and run the installer (installs side-by-side without overwriting official MuseScore Studio), or download the portable `.paf.exe` package (`musescore-realtime-4.7.8-...-x86_64.paf.exe`), extract it to any folder, and run the application without modifying the Windows registry. If Windows SmartScreen appears, click **More info** → **Run anyway**.
* **macOS (Universal Apple Silicon M1–M4 & Intel):**
  1. Download `musescore-realtime-4.7.8-....dmg` and drag **MuseScore Realtime 4.app** into **Applications**.
  2. On first launch, **Right-click** (or Control-click) the app → **Open** to bypass Gatekeeper.
  3. On **macOS Sequoia / Tahoe**, if macOS reports that the app cannot be opened or verified, open **Terminal** and run:
     ```bash
     xattr -cr "/Applications/MuseScore Realtime 4.app"
     ```
* **Linux (`x86_64` & `aarch64`):** Download the `.AppImage` file, make it executable (`chmod +x musescore-realtime-*.AppImage`), and run it.

---

## 🎹 Quick Start

1. Select a measure/staff in your score and press **`Shift + R`**.
2. Wait for the **1-bar metronome count-in**, then play your part live on your MIDI controller.
3. Press **`Space`** to stop recording.
4. Choose your quantization grid and options in the dialog and click **Apply & Write Notes** (or press **`Enter`**).

---

## 🎛️ MIDI Quantization Settings Dialog

Right after stopping a recording (**`Space`**), the **MIDI Quantization Settings** dialog opens automatically (showing your active **Time signature** at the top and remembering your last used choices across takes):

1. **Smallest note value (`1/4`, `1/8`, `1/16`, `1/32`):** Sets the rhythmic quantization grid for snapping note onset times and durations.
2. **Allow triplets (eighth / quarter):** Enables triplet ratio detection so triplet figures are notated cleanly alongside binary rhythms.
3. **Regroup rhythms (fix beaming & ties):** Enabled by default; automatically splits notes across beat boundaries with ties and groups beams according to standard engraving rules.
4. **Swing input → straight notation:** Lets you perform with a natural swing feel and writes clean, even eighth/sixteenth notation onto the score *(add a **Swing** text marking from the **Tempo** palette to your score first so playback swings automatically)*.
5. **Preserve recorded MIDI velocity:** Keeps the exact incoming MIDI `velocity` (`1–127`) on every recorded note so MuseScore plays back your exact touch and phrasing.
6. **Generate dynamics & accents from velocity:** Automatically places phrase dynamics (**`p`**, **`mf`**, **`f`**) and articulation accents (**`>`**) derived from your playing velocity — ideal for expressive **Muse Sounds** playback.
7. **Audio latency compensation:** Automatically calculates and compensates for audio output buffer latency *(in **Edit → Preferences → I/O**, select your MIDI keyboard and set the audio buffer size to **256 samples or lower** (e.g., **128** or **256 samples**) for low-latency live playing)*.
8. **Hand split point:** Choose **No split (active staff only)** when recording a single hand/staff, or pick a split pitch from **`C3` to `C5`** to automatically route left- and right-hand notes onto the two staves of a Grand Staff (Piano/Organ).
9. **Voice mode:**
   - **Chords only (1 voice per staff):** Default for pitched instruments; writes single lines and block chords into Voice 1.
   - **Auto polyphony:** Automatically separates independent rhythmic layers into Voice 1 and Voice 2 on a single staff (also the default mode for drum staves).
   - **Overdub into Voice 2 (keep Voice 1)** & **Overdub into Voice 3 (keep Voices 1 & 2):** Layer up to 3 independent polyphonic voices sequentially onto the same staff, each with its own rhythm.
10. **Chromatic spelling (`Auto` / `Major` / `Minor` / `No Key / Atonal`):**
    - **Auto:** Detects major, minor, or atonal (`No Key`) context from your key signature, bass voice-leading, and vertical chords.
    - **Major / Minor:** Manually locks irregular chromatic scale spelling to major or minor mode for the active key signature.
    - **No Key / Atonal:** Automatically activates when a *No Key* signature is present (or when selected manually), spelling ascending chromatic steps with sharps and descending steps with flats.

Click **Apply & Write Notes** (or press **`Enter`**) to write the quantized notation onto the score and listen back immediately — or click **Cancel** (**`Esc`**) to discard the take.

---

## 🛠️ Building from Source

This repository follows the standard MuseScore Studio 4.7 CMake + Ninja build workflow (Qt 6.2+, C++17):

```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target mscore -j$(nproc)
```

---

## 📄 License

Licensed under the **GNU General Public License v3.0 (GPL-3.0)**, following upstream [MuseScore](https://github.com/musescore/MuseScore).
