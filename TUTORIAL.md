# 🎹 MuseScore Realtime — Step-by-Step User Tutorial (EN / PL)

> **Language / Język:** [English Guide](#-english-guide) | [Polski Poradnik](#-polski-poradnik)

---

## 🇬🇧 English Guide

### Before You Start (1-Minute Setup)
1. Connect your MIDI keyboard or controller (USB MIDI, Bluetooth MIDI, or virtual MIDI port).
2. Open **Edit → Preferences → Audio & MIDI → MIDI Input** (macOS: **MuseScore Realtime → Settings → Audio & MIDI → MIDI Input**):
   - Select your MIDI input device.
   - Set the audio buffer size to **256 samples or lower** (e.g., **128** or **256 samples**) for low-latency live playing; automatic latency compensation will adjust for your buffer size.
3. Create or open a score, make sure **Play** works properly, and select the measure where you want to start recording.

### Scenario 1: Recording Melody or Chords on a Single Staff
*Ideal for solo instruments or single-staff keyboard/guitar parts.*
1. Click the first measure (or rest) in the target staff and press **`Shift + R`**.
2. Listen to the **1-bar metronome count-in**, play your part, and press **`Space`** to stop.
3. In **MIDI Quantization Settings**:
   - **Smallest note value:** Choose **`1/16`** (or **`1/8`**).
   - **Regroup rhythms:** Keep **checked** for clean beaming and barline ties.
   - **Hand split point:** **`No split (active staff only)`**.
   - **Voice mode:** **`Chords only (1 voice per staff)`**.
   - **Chromatic spelling:** **`Auto`** (or lock to **`Major`**, **`Minor`**, or **`No Key / Atonal`**).
   - *(Optional)* Check **Generate dynamics & accents from velocity** (`p`, `mf`, `f`, `>`).
4. Click **Apply & Write Notes** (or press **`Enter`**).

### Scenario 2: Two-Hand Piano Recording with Automatic Split Point
*Ideal for simultaneous two-hand recording onto a Piano or Organ Grand Staff.*
1. Click the starting measure in a **Piano** score, press **`Shift + R`**, play both hands after the count-in, and press **`Space`**.
2. Set **Hand split point** to **`C4 (Middle C)`** (or **`F3` / `G3`**) — notes below go to the bass staff, notes at or above go to the treble staff.
3. Keep **Chromatic spelling** on **`Auto`** (cross-staff analysis aligns chords and tritone subs across both staves) and click **Apply & Write Notes** (**`Enter`**).

### Scenario 3: Polyphonic Piano / Organ Recording with Overdub (Up to 3 Voices)
*Ideal for contrapuntal pieces (fugues, chorales) or recording accompaniment and melody in separate passes.*
1. **Pass 1 (Voice 1):** Record the top voice, stop with **`Space`**, choose **`Chords only (1 voice per staff)`**, and apply.
2. **Pass 2 (Voice 2):** Click the **exact same starting measure**, press **`Shift + R`**, record the second voice, choose **`Overdub into Voice 2 (keep Voice 1)`**, and apply.
3. **Pass 3 (Optional Voice 3):** Click the same measure, record the third layer, choose **`Overdub into Voice 3 (keep Voices 1 & 2)`**, and apply.

### Scenario 4: Recording Swing Music → Clean Straight Eighth Notation
*Play with natural swing feel while writing clean, even eighth notes.*
1. Drag a **Swing** marking from the **Tempo** palette onto your first measure.
2. Press **`Shift + R`**, play with a **swing feel** (`~67%` triplet groove), and press **`Space`**.
3. Set **Smallest note value** to **`Eighth note (1/8)`**, leave **Allow triplets** unchecked, check **Swing input → straight notation**, and click **Apply & Write Notes**.

### Scenario 5: Recording Drumkit Parts (Automatic 2-Voice Separation)
*Ideal for electronic drumkits, MIDI pad controllers, or finger-drumming (including custom Drumset maps).*
1. Add a **Drumset** instrument, click the starting measure, press **`Shift + R`**, play your groove, and press **`Space`**.
2. **Voice mode** automatically defaults to **`Auto polyphony`** for drum staves and follows the active **`Drumset`** voice map:
   - **Voice 1 (stems up):** Hands — hi-hat, ride, crash, snare, toms, and percussion.
   - **Voice 2 (stems down):** Feet — bass drum (kick) and pedal hi-hat.
3. *(Optional)* Check **Preserve recorded MIDI velocity** and click **Apply & Write Notes** (**`Enter`**).

### Scenario 6: Tweaking Settings After Recording (`Ctrl + Z` Re-Quantize)
*Adjust your hand split point, rhythmic grid, or chromatic spelling without re-playing your take.*
1. After clicking **Apply & Write Notes**, press **`Ctrl + Z` (Undo)** (or click the **Undo** toolbar button).
2. The written notes are removed and the **MIDI Quantization Settings** dialog reopens automatically with your original MIDI take.
3. Adjust any setting (such as **Hand split point** or **Smallest note value**) and click **Apply & Write Notes** again—or click **Cancel / Discard Take** (**`Esc`**) to completely erase the take.

---
---

## 🇵🇱 Polski Poradnik

### Zanim zaczniesz (konfiguracja w 1 minutę)
1. Podłącz klawiaturę sterującą lub kontroler MIDI (USB MIDI, Bluetooth MIDI lub wirtualny port MIDI).
2. Wejdź w **Edycja → Ustawienia → Dźwięk i MIDI → Wejście MIDI** (macOS: **MuseScore Realtime → Ustawienia → Dźwięk i MIDI → Wejście MIDI**):
   - Wybierz swoje urządzenie wejściowe MIDI.
   - Ustaw rozmiar bufora audio na **256 próbek lub mniej** (np. **128** lub **256 próbek**), aby zachować niskie opóźnienie odsłuchu podczas gry; automatyczna kompensacja latencji dopasuje się do wybranego bufora.
3. Otwórz lub utwórz partyturę, upewnij się, że odtwarzanie działa, i kliknij takt, od którego chcesz rozpocząć nagrywanie.

### Scenariusz 1: Zapis muzyki na jednej pięciolinii (melodia lub akordy)
*Idealny dla instrumentów solowych lub pojedynczej partii klawiszowej.*
1. Kliknij pierwszy takt (lub pauzę) na wybranej pięciolinii i naciśnij **`Shift + R`**.
2. Odczekaj **1 takt odliczania metronomu**, zagraj partię i naciśnij **`Spację`**, aby zatrzymać.
3. W oknie **MIDI Quantization Settings**:
   - **Smallest note value:** Wybierz **`1/16`** (lub **`1/8`**).
   - **Regroup rhythms:** Zostaw **zaznaczone** dla poprawnych belek i ligatur przez kreski taktowe.
   - **Hand split point:** **`No split (active staff only)`**.
   - **Voice mode:** **`Chords only (1 voice per staff)`**.
   - **Chromatic spelling:** **`Auto`** (lub wybierz ręcznie **`Major`**, **`Minor`** albo **`No Key / Atonal`**).
   - *(Opcjonalnie)* Zaznacz **Generate dynamics & accents from velocity** (`p`, `mf`, `f`, `>`).
4. Kliknij **Apply & Write Notes** (lub naciśnij **`Enter`**).

### Scenariusz 2: Zapis muzyki fortepianowej z automatycznym punktem Split
*Idealny do jednoczesnego nagrywania obu rąk na systemie fortepianowym lub organowym.*
1. Kliknij takt początkowy w partyturze **Fortepianu**, naciśnij **`Shift + R`**, zagraj obiema rękami po odliczaniu i naciśnij **`Spację`**.
2. Ustaw **Hand split point** na **`C4 (Middle C)`** (lub **`F3` / `G3`**) — dźwięki poniżej trafią na dolną pięciolinię, a od punktu podziału w górę — na górną.
3. Zostaw **Chromatic spelling** na **`Auto`** (analiza między pięcioliniami uzgadnia akordy i substytuty trytonowe) i kliknij **Apply & Write Notes** (**`Enter`**).

### Scenariusz 3: Zapis polifoniczny (fortepian / organy) z funkcją dogrywania (Overdub)
*Idealny do polifonii (fugi, chorały) lub osobnego nagrania akompaniamentu i melodii na tej samej pięciolinii.*
1. **Przebieg 1 (Głos 1):** Nagraj głos górny, zatrzymaj **`Spacją`**, wybierz **`Chords only (1 voice per staff)`** i zatwierdź.
2. **Przebieg 2 (Głos 2):** Kliknij **ten sam takt początkowy**, naciśnij **`Shift + R`**, dograj drugi głos z własnym rytmem, wybierz **`Overdub into Voice 2 (keep Voice 1)`** i zatwierdź.
3. **Przebieg 3 (Opcjonalny Głos 3):** Kliknij ten sam takt, dograj trzecią warstwę, wybierz **`Overdub into Voice 3 (keep Voices 1 & 2)`** i zatwierdź.

### Scenariusz 4: Zapis muzyki swingowej → prosta notacja ósemkowa
*Grasz z naturalnym groovem swingowym, a program zapisuje czytelne, równe ósemki.*
1. Przeciągnij oznaczenie **Swing** z palety **Tempo** na pierwszy takt partytury.
2. Naciśnij **`Shift + R`**, zagraj z **wyczuciem swingowym** (`~67%` triolowy groove) i naciśnij **`Spację`**.
3. Ustaw **Smallest note value** na **`Eighth note (1/8)`**, zostaw **Allow triplets** odznaczone, zaznacz **Swing input → straight notation** i kliknij **Apply & Write Notes**.

### Scenariusz 5: Zapis perkusji (Drumkit — automatyczny podział na 2 głosy)
*Idealny do elektronicznych zestawów perkusyjnych, padów MIDI oraz gry palcami (w tym z własnymi mapami Drumset).*
1. Dodaj instrument **Zestaw perkusyjny (Drumset)**, kliknij takt początkowy, naciśnij **`Shift + R`**, zagraj rytm i naciśnij **`Spację`**.
2. **Voice mode** domyślnie ustawia **`Auto polyphony`** dla pięciolinii perkusyjnej i pobiera przypisanie głosów bezpośrednio z aktywnego **`Drumset`**:
   - **Głos 1 (ogonki w górę):** Ręce — hi-hat, talerze ride/crash, werbel, tomy i perkusjonalia.
   - **Głos 2 (ogonki w dół):** Nogi — stopa (kick) oraz hi-hat nożny (pedal hi-hat).
3. *(Opcjonalnie)* Zaznacz **Preserve recorded MIDI velocity** i kliknij **Apply & Write Notes** (**`Enter`**).

### Scenariusz 6: Poprawianie parametrów po zapisie (`Ctrl + Z` — powrót do kwantyzacji)
*Zmień punkt podziału rąk, siatkę rytmiczną lub pisownię chromatyczną bez ponownego nagrywania.*
1. Po kliknięciu **Apply & Write Notes** naciśnij **`Ctrl + Z` (Cofnij / Undo)** (lub ikonę Cofnij na pasku narzędzi).
2. Wpisane nuty znikną z partytury, a okno **MIDI Quantization Settings** otworzy się ponownie z Twoim oryginalnym nagraniem MIDI.
3. Popraw wybrane ustawienie (np. **Hand split point** lub **Smallest note value**) i kliknij ponownie **Apply & Write Notes** — albo kliknij **Cancel / Discard Take** (**`Esc`**), aby całkowicie usunąć nagranie.
