#include "dom/rest.h"
#include "dom/factory.h"
#include "dom/tie.h"
#include "dom/tuplet.h"
/*
 * SPDX-License-Identifier: GPL-3.0-only
 * MuseScore-Studio-CLA-applies
 *
 * MuseScore Studio
 * Music Composition & Notation
 *
 * Copyright (C) 2026 MuseScore Limited and others
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include "midirecorder.h"
#include "dom/dynamic.h"
#include "dom/articulation.h"

#include <cmath>

#include "types/translatablestring.h"

#include "engraving/dom/chord.h"
#include "engraving/dom/engravingobject.h"
#include "engraving/dom/note.h"
#include "engraving/dom/staff.h"
#include "engraving/dom/part.h"
#include "engraving/dom/noteval.h"
#include "engraving/dom/score.h"
#include "engraving/dom/segment.h"
#include "engraving/dom/drumset.h"

namespace mu::engraving {

std::vector<QuantizedChord> MidiRecorder::analyzeAndQuantize(
    const std::vector<RecordedNote>& rawNotes,
    int gridTicks,
    int measureTicks,
    bool allowTriplets,
    VoiceSeparationMode voiceMode,
    bool isDrumStaff,
    bool deSwing,
    const Drumset* drumset)
{
    std::vector<QuantizedChord> result;
    if (rawNotes.empty() || gridTicks <= 0) {
        return result;
    }

    struct QuantizedSingleNote {
        int pitch;
        int velocity;
        int startTick;
        int durationTicks;
    };

    // Pre-cluster raw onset times within chord tolerance (45 ticks ~ 23 ms at 120 BPM)
    std::vector<RecordedNote> clusteredNotes = rawNotes;
    if (deSwing) {
        const int swingPeriod = 480; // Standard eighth-note swing matching MuseScore's Swing style
        const int halfPeriod = swingPeriod / 2;
        const int swingSplit = (swingPeriod * 2) / 3;
        auto unswingTick = [&](int t) -> int {
            if (t <= 0) return 0;
            int b = (t / swingPeriod) * swingPeriod;
            int off = t - b;
            return (off <= swingSplit)
                ? b + static_cast<int>(std::round(static_cast<double>(off) * halfPeriod / swingSplit))
                : b + halfPeriod + static_cast<int>(std::round(static_cast<double>(off - swingSplit) * halfPeriod / (swingPeriod - swingSplit)));
        };
        for (auto& rn : clusteredNotes) {
            int s = unswingTick(rn.startTick);
            int e = unswingTick(rn.startTick + rn.durationTicks);
            rn.startTick = s;
            rn.durationTicks = std::max(gridTicks, e - s);
        }
    }
    std::sort(clusteredNotes.begin(), clusteredNotes.end(), [](const RecordedNote& a, const RecordedNote& b) {
        return a.startTick < b.startTick;
    });

    const int chordToleranceTicks = 15;
    for (size_t i = 1; i < clusteredNotes.size(); ++i) {
        if (clusteredNotes[i].startTick - clusteredNotes[i - 1].startTick <= chordToleranceTicks) {
            clusteredNotes[i].startTick = clusteredNotes[i - 1].startTick;
        }
    }

    std::vector<QuantizedSingleNote> qNotes;
    qNotes.reserve(clusteredNotes.size());

    // Clean durations: avoid double/triple-dotted values (e.g. 1800 ticks = half note with 3 dots)
    // while preserving 1/16 grid precision (120 ticks)
    auto cleanDuration = [](int ticks) -> int {
        // Snap only when a tiny trailing 1/16 rest (120 ticks) would remain at the end of a long note,
        // while keeping dotted quarter (720) and dotted eighth (360) intact!
        if (ticks >= 1800 && ticks < 1920) return 1920; // whole note minus 1/16 -> whole note
        if (ticks >= 840 && ticks < 960) return 960;    // half note minus 1/16 -> half note (preserves 720 dotted quarter)
        return ticks;
    };

    // Group raw note onsets by quarter-note beats (480 ticks = 100% beat)
    // and compare rhythmic ratios (triplet 33/33/33 vs 8+16+16 vs 16+16+8 vs 16+8+16)
    std::vector<bool> isTripletNote(clusteredNotes.size(), false);
    std::vector<int> forcedStart(clusteredNotes.size(), -1);
    std::vector<int> forcedDur(clusteredNotes.size(), -1);

    if (allowTriplets) {
        for (size_t i = 0; i < clusteredNotes.size(); ) {
            int beatIdx = (clusteredNotes[i].startTick + 75) / 480;
            int beatStart = beatIdx * 480;
            size_t j = i;
            int distinctOnsets = 0;
            int prevOnset = -1;
            while (j < clusteredNotes.size() && ((clusteredNotes[j].startTick + 75) / 480) == beatIdx) {
                if (clusteredNotes[j].startTick != prevOnset) {
                    if (distinctOnsets >= 3) {
                        break;
                    }
                    ++distinctOnsets;
                    prevOnset = clusteredNotes[j].startTick;
                }
                ++j;
            }

            // Collect unique onset timestamps within this beat
            std::vector<int> onsets;
            for (size_t k = i; k < j; ++k) {
                if (onsets.empty() || clusteredNotes[k].startTick != onsets.back()) {
                    onsets.push_back(clusteredNotes[k].startTick);
                }
            }

            if (onsets.size() == 3) {
                double d1 = (onsets.at(1) - onsets.at(0)) / 480.0;
                double d2 = (onsets.at(2) - onsets.at(0)) / 480.0;

                double errTriplet = std::abs(d1 - (1.0 / 3.0)) + std::abs(d2 - (2.0 / 3.0));
                double err8_16_16 = std::abs(d1 - 0.50) + std::abs(d2 - 0.75);
                double err16_16_8 = std::abs(d1 - 0.25) + std::abs(d2 - 0.50);
                double err16_8_16 = std::abs(d1 - 0.25) + std::abs(d2 - 0.75);

                double bestBinaryErr = std::min({ err8_16_16, err16_16_8, err16_8_16 });
                if (gridTicks >= 240 || errTriplet <= bestBinaryErr + 0.12) {
                    int currentSlot = 0;
                    int lastRawOnset = clusteredNotes.at(i).startTick;
                    for (size_t k = i; k < j; ++k) {
                        if (clusteredNotes.at(k).startTick != lastRawOnset) {
                            currentSlot = std::min(2, currentSlot + 1);
                            lastRawOnset = clusteredNotes.at(k).startTick;
                        }
                        isTripletNote.at(k) = true;
                        forcedStart.at(k) = beatStart + currentSlot * 160;
                        forcedDur.at(k) = 160;
                    }
                }
            } else if (onsets.size() == 2) {
                double d1 = (onsets.at(1) - onsets.at(0)) / 480.0;
                if (std::abs(d1 - (2.0 / 3.0)) <= 0.11) {
                    for (size_t k = i; k < j; ++k) {
                        int slot = (clusteredNotes.at(k).startTick == onsets.at(0)) ? 0 : 2;
                        isTripletNote.at(k) = true;
                        forcedStart.at(k) = beatStart + slot * 160;
                        forcedDur.at(k) = 160;
                    }
                }
            }
            i = j;
        }
    }

    for (size_t k = 0; k < clusteredNotes.size(); ++k) {
        const auto& rn = clusteredNotes[k];
        if (isTripletNote[k]) {
            qNotes.push_back({ rn.pitch, rn.velocity, forcedStart[k], forcedDur[k] });
        } else {
            int qStart = std::max(0, static_cast<int>(std::round(static_cast<double>(rn.startTick) / gridTicks)) * gridTicks);
            int qDur = std::max(gridTicks, static_cast<int>(std::round(static_cast<double>(rn.durationTicks) / gridTicks)) * gridTicks);
            qDur = cleanDuration(qDur);
            qNotes.push_back({ rn.pitch, rn.velocity, qStart, qDur });
        }
    }

    // Sort quantized notes by startTick, then durationTicks descending, then pitch
    std::sort(qNotes.begin(), qNotes.end(), [](const QuantizedSingleNote& a, const QuantizedSingleNote& b) {
        if (a.startTick != b.startTick) {
            return a.startTick < b.startTick;
        }
        if (a.durationTicks != b.durationTicks) {
            return a.durationTicks > b.durationTicks;
        }
        return a.pitch < b.pitch;
    });

    // 1. Smart chord grouping:
    // Notes starting at the same quantized tick in the same staff belong to ONE chord
    // UNLESS another note starts at least an 8th note (240 ticks) later while the longer note is still ringing.
    std::vector<QuantizedChord> groupedChords;
    for (size_t idx = 0; idx < qNotes.size(); ) {
        size_t endIdx = idx + 1;
        int onset = qNotes[idx].startTick;
        int maxDurAtOnset = qNotes[idx].durationTicks;
        while (endIdx < qNotes.size() && qNotes[endIdx].startTick == onset) {
            maxDurAtOnset = std::max(maxDurAtOnset, qNotes[endIdx].durationTicks);
            ++endIdx;
        }

        bool hasInnerMovingVoice = false;
        for (size_t check = endIdx; check < qNotes.size(); ++check) {
            if (qNotes[check].startTick >= onset + 240 && qNotes[check].startTick < onset + maxDurAtOnset) {
                hasInnerMovingVoice = true;
                break;
            }
        }

        // If the current bar already has two active polyphonic voices (e.g., melody + inner voice),
        // split a simultaneous 2-note interval to continue both voices instead of merging into one chord
        int mTicksCheck = (measureTicks > 0) ? measureTicks : 1920;
        int curBarStart = (onset / mTicksCheck) * mTicksCheck;
        bool barAlreadyPolyphonic = false;
        int activeBeforeOnset = 0;
        for (const auto& prevCh : groupedChords) {
            if (prevCh.startTick >= curBarStart && prevCh.startTick < onset && prevCh.endTick() > curBarStart + 120) {
                activeBeforeOnset++;
            }
        }
        if (activeBeforeOnset >= 3 && (endIdx - idx) == 2
            && std::abs(qNotes[idx + 1].pitch - qNotes[idx].pitch) >= 5) {
            barAlreadyPolyphonic = true;
        }

        if (!hasInnerMovingVoice && !barAlreadyPolyphonic) {
            QuantizedChord ch;
            ch.startTick = onset;
            ch.durationTicks = maxDurAtOnset;
            for (size_t k = idx; k < endIdx; ++k) {
                if (std::find(ch.pitches.begin(), ch.pitches.end(), qNotes[k].pitch) == ch.pitches.end()) {
                    ch.pitches.push_back(qNotes[k].pitch);
                    ch.velocities.push_back(qNotes[k].velocity);
                }
            }
            groupedChords.push_back(ch);
        } else {
            for (size_t k = idx; k < endIdx; ++k) {
                if (!groupedChords.empty()
                    && groupedChords.back().startTick == onset
                    && std::abs(groupedChords.back().durationTicks - qNotes[k].durationTicks) <= gridTicks) {
                    if (std::find(groupedChords.back().pitches.begin(), groupedChords.back().pitches.end(), qNotes[k].pitch)
                        == groupedChords.back().pitches.end()) {
                        groupedChords.back().pitches.push_back(qNotes[k].pitch);
                        groupedChords.back().velocities.push_back(qNotes[k].velocity);
                    }
                } else {
                    QuantizedChord ch;
                    ch.startTick = onset;
                    ch.durationTicks = qNotes[k].durationTicks;
                    ch.pitches.push_back(qNotes[k].pitch);
                    groupedChords.push_back(ch);
                }
            }
        }

        idx = endIdx;
    }

    // Snap long chord durations within +-140 ticks to clean musical note values
    // (eliminates 840-tick double-dotted quarters + 1/16 rest and 2040-tick trailing 1/16 ties)
    const int mTicks = (measureTicks > 0) ? measureTicks : 1920;
    const int cleanDurations[] = { 480, 960, 1440, 1920, 2400, 2880, 3360, 3840 };
    int snapTolerance = std::min(140, gridTicks / 2 + 20);
    for (auto& ch : groupedChords) {
        std::sort(ch.pitches.begin(), ch.pitches.end());
        if (allowTriplets && (ch.durationTicks % 160 == 0 || ch.durationTicks % 80 == 0) && (ch.durationTicks % 480 != 0)) {
            continue;
        }
        for (int targetDur : cleanDurations) {
            if (targetDur > mTicks && (targetDur % mTicks != 0)) continue;
            if (std::abs(ch.durationTicks - targetDur) <= snapTolerance) {
                ch.durationTicks = targetDur;
                break;
            }
        }
    }

    // 2. Allocate voices (0..3) for overlapping notes with different start/duration
    // Sorted by startTick ascending, then duration descending
    std::sort(groupedChords.begin(), groupedChords.end(), [](const QuantizedChord& a, const QuantizedChord& b) {
        if (a.startTick != b.startTick) {
            return a.startTick < b.startTick;
        }
        return a.durationTicks > b.durationTicks;
    });

    // 1b. Legato overlap trimming: if consecutive melodic notes overlap slightly
    // (<= 180 ticks, i.e., <= 1.5 sixteenth note), trim the earlier note to the onset
    // of the next note so smooth legato playing stays in a single voice, while genuine
    // polyphony (e.g., half-note bass under sixteenth notes) remains in two voices.
    const int maxLegatoOverlapTicks = 180;
    for (size_t i = 0; i + 1 < groupedChords.size(); ++i) {
        QuantizedChord& curr = groupedChords[i];
        const QuantizedChord& next = groupedChords[i + 1];
        if (curr.startTick < next.startTick) {
            int overlap = curr.endTick() - next.startTick;
            if (overlap > 0 && overlap <= maxLegatoOverlapTicks) {
                curr.durationTicks = next.startTick - curr.startTick;
            }
        }
    }

    int voiceEndTick[VOICES] = { 0, 0, 0, 0 };
    int voiceLastPitch[VOICES] = { -1, -1, -1, -1 };
    int voiceLastBar[VOICES] = { -1, -1, -1, -1 };

    for (auto& ch : groupedChords) {
        int chPitch = ch.pitches.empty() ? 60 : ch.pitches.back();
        int chBar = ch.startTick / mTicks;
        int bestVoice = -1;
        int bestScore = 1000000;

        for (int v = 0; v < static_cast<int>(VOICES); ++v) {
            if (voiceEndTick[v] <= ch.startTick) {
                // Prefer a voice already active in the same bar with the closest pitch
                // (prevents lower-voice 16th notes from jumping into the upper voice on repeated pitches)
                if (voiceLastBar[v] == chBar && voiceLastPitch[v] >= 0) {
                    int pitchDist = std::abs(voiceLastPitch[v] - chPitch);
                    int gapTicks = ch.startTick - voiceEndTick[v];
                    int score = pitchDist * 10 + (gapTicks / 60);
                    if (score < bestScore) {
                        bestScore = score;
                        bestVoice = v;
                    }
                } else if (bestVoice == -1) {
                    bestVoice = v;
                }
            }
        }

        if (bestVoice != -1) {
            ch.voice = bestVoice;
            voiceEndTick[bestVoice] = ch.endTick();
            voiceLastPitch[bestVoice] = chPitch;
            voiceLastBar[bestVoice] = chBar;
        } else {
            // All voices busy at ch.startTick; fallback to voice that frees up earliest
            int earliestVoice = 0;
            for (int v = 1; v < static_cast<int>(VOICES); ++v) {
                if (voiceEndTick[v] < voiceEndTick[earliestVoice]) {
                    earliestVoice = v;
                }
            }
            ch.voice = earliestVoice;
            voiceEndTick[earliestVoice] = ch.endTick();
            voiceLastPitch[earliestVoice] = chPitch;
            voiceLastBar[earliestVoice] = chBar;
        }
    }

    // 2b. Ensure higher pitch voice is Voice 0 (stems up) and lower bass voice is Voice 1 (stems down)
    int maxTick = 0;
    for (const auto& ch : groupedChords) {
        maxTick = std::max(maxTick, ch.endTick());
    }
    const int barTicks = (measureTicks > 0) ? measureTicks : 1920;
    for (int barStart = 0; barStart <= maxTick; barStart += barTicks) {
        int barEnd = barStart + barTicks;
        double sum0 = 0.0, sum1 = 0.0;
        int cnt0 = 0, cnt1 = 0;
        for (const auto& ch : groupedChords) {
            if (ch.startTick >= barStart && ch.startTick < barEnd) {
                for (int p : ch.pitches) {
                    if (ch.voice == 0) { sum0 += p; cnt0++; }
                    else if (ch.voice == 1) { sum1 += p; cnt1++; }
                }
            }
        }
        if (cnt0 > 0 && cnt1 > 0 && (sum0 / cnt0) < (sum1 / cnt1)) {
            for (auto& ch : groupedChords) {
                if (ch.startTick >= barStart && ch.startTick < barEnd) {
                    if (ch.voice == 0) ch.voice = 1;
                    else if (ch.voice == 1) ch.voice = 0;
                }
            }
        }
    }

    // 2c. Split 2-note simultaneous intervals into separate voices ONLY in bars where
    // genuine two-voice rhythm polyphony was already detected (barHasVoice1 == true).
    // If all notes in the bar share the same rhythm, everything stays untouched in Voice 0.
    for (int barStart = 0; barStart <= maxTick; barStart += barTicks) {
        int barEnd = barStart + barTicks;
        bool barHasVoice1 = false;
        for (const auto& ch : groupedChords) {
            if (ch.startTick >= barStart && ch.startTick < barEnd && ch.voice == 1) {
                barHasVoice1 = true;
                break;
            }
        }
        if (!barHasVoice1) continue;

        std::vector<QuantizedChord> extraChords;
        for (auto& ch : groupedChords) {
            if (ch.startTick >= barStart && ch.startTick < barEnd && ch.pitches.size() == 2) {
                int otherVoice = (ch.voice == 0) ? 1 : 0;
                bool otherBusy = false;
                for (const auto& other : groupedChords) {
                    if (&other != &ch && other.voice == otherVoice
                        && other.startTick < ch.endTick() && other.endTick() > ch.startTick) {
                        otherBusy = true;
                        break;
                    }
                }
                if (!otherBusy) {
                    std::sort(ch.pitches.begin(), ch.pitches.end());
                    QuantizedChord upperCh;
                    upperCh.startTick = ch.startTick;
                    upperCh.durationTicks = ch.durationTicks;
                    upperCh.voice = 0;
                    upperCh.pitches.push_back(ch.pitches[1]); // higher note -> Voice 0

                    ch.voice = 1;
                    ch.pitches.resize(1); // lower note -> Voice 1
                    extraChords.push_back(upperCh);
                }
            }
        }
        groupedChords.insert(groupedChords.end(), extraChords.begin(), extraChords.end());

        // Re-verify after splitting: ensure higher voice is always Voice 0 and lower is Voice 1
        double sum0 = 0.0, sum1 = 0.0;
        int cnt0 = 0, cnt1 = 0;
        for (const auto& ch : groupedChords) {
            if (ch.startTick >= barStart && ch.startTick < barEnd) {
                for (int p : ch.pitches) {
                    if (ch.voice == 0) { sum0 += p; cnt0++; }
                    else if (ch.voice == 1) { sum1 += p; cnt1++; }
                }
            }
        }
        if (cnt0 > 0 && cnt1 > 0 && (sum0 / cnt0) < (sum1 / cnt1)) {
            for (auto& ch : groupedChords) {
                if (ch.startTick >= barStart && ch.startTick < barEnd) {
                    if (ch.voice == 0) ch.voice = 1;
                    else if (ch.voice == 1) ch.voice = 0;
                }
            }
        }
    }

    // 2c-bis. Fix voice crossing where a high melody note (e.g., C5 in m.74/82)
    // fell into Voice 1 while Voice 0 was slightly held over (Bb4), causing Bb4 to become
    // a quarter note and G4 half-note to lose its tied eighth note.
    for (int barStart = 0; barStart <= maxTick; barStart += barTicks) {
        int barEnd = barStart + barTicks;
        for (size_t i = 0; i < groupedChords.size(); ++i) {
            QuantizedChord& v1Note = groupedChords[i];
            if (v1Note.voice != 1 || v1Note.startTick < barStart || v1Note.startTick >= barEnd) continue;
            if (v1Note.pitches.size() != 1) continue;
            int p1 = v1Note.pitches[0];

            // Check if Voice 0 has an overlapping note with LOWER pitch (voice crossing)
            for (size_t j = 0; j < groupedChords.size(); ++j) {
                if (i == j) continue;
                QuantizedChord& v0Note = groupedChords[j];
                if (v0Note.voice != 0 || v0Note.pitches.size() != 1) continue;
                int p0 = v0Note.pitches[0];

                if (v0Note.startTick < v1Note.startTick && v0Note.endTick() > v1Note.startTick && p1 > p0) {
                    // Trim the held Voice 0 note (Bb4 -> eighth) and move the higher note (C5) to Voice 0
                    v0Note.durationTicks = v1Note.startTick - v0Note.startTick;
                    v1Note.voice = 0;

                    // Extend the preceding Voice 1 note (G4 half -> tied eighth) up to the next Voice 1 note
                    int bestPrevV1 = -1;
                    for (size_t k = 0; k < groupedChords.size(); ++k) {
                        if (k == i) continue;
                        if (groupedChords[k].voice == 1 && groupedChords[k].endTick() <= v1Note.startTick
                            && groupedChords[k].startTick >= barStart) {
                            if (bestPrevV1 == -1 || groupedChords[k].startTick > groupedChords[bestPrevV1].startTick) {
                                bestPrevV1 = static_cast<int>(k);
                            }
                        }
                    }
                    if (bestPrevV1 != -1) {
                        groupedChords[bestPrevV1].durationTicks = v1Note.endTick() - groupedChords[bestPrevV1].startTick;
                    }
                    break;
                }
            }
        }
    }

    // 2d. Strict per-voice non-overlap enforcement:
    // Within a single voice, no note may ever overlap the start of the next note in that voice.
    for (int v = 0; v < static_cast<int>(VOICES); ++v) {
        std::vector<size_t> vIdx;
        for (size_t i = 0; i < groupedChords.size(); ++i) {
            if (groupedChords[i].voice == v) {
                vIdx.push_back(i);
            }
        }
        std::sort(vIdx.begin(), vIdx.end(), [&](size_t a, size_t b) {
            return groupedChords[a].startTick < groupedChords[b].startTick;
        });
        for (size_t k = 0; k + 1 < vIdx.size(); ++k) {
            QuantizedChord& curr = groupedChords[vIdx[k]];
            const QuantizedChord& next = groupedChords[vIdx[k + 1]];
            if (curr.endTick() > next.startTick) {
                curr.durationTicks = std::max(gridTicks, next.startTick - curr.startTick);
            }
        }
    }

    // 3. Auto-Legato / Fill small gaps (<= 240 ticks = 1/8 note) within each voice
    // Prevents unwanted 1/16 rests when lifting fingers between chord changes
    const int maxGapFillTicks = 240;
    for (int v = 0; v < static_cast<int>(VOICES); ++v) {
        std::vector<size_t> indices;
        for (size_t i = 0; i < groupedChords.size(); ++i) {
            if (groupedChords[i].voice == v) {
                indices.push_back(i);
            }
        }
        std::sort(indices.begin(), indices.end(), [&](size_t a, size_t b) {
            return groupedChords[a].startTick < groupedChords[b].startTick;
        });
        for (size_t k = 0; k + 1 < indices.size(); ++k) {
            QuantizedChord& curr = groupedChords[indices[k]];
            const QuantizedChord& next = groupedChords[indices[k + 1]];
            int gap = next.startTick - curr.endTick();
            if (gap > 0 && gap <= maxGapFillTicks) {
                int newDur = next.startTick - curr.startTick;
                if (newDur >= 1800 && newDur < 1920) newDur = 1920;
                else if (newDur >= 840 && newDur < 960) newDur = 960;
                curr.durationTicks = newDur;
            }
        }

        // 3b. Clean engraving rules before rests / phrase endings:
        // - Never write dotted-eighth (360) + 16th rest on a beat when no 16th note follows -> round to quarter (480)
        // - Never tie a stray trailing 16th (+120) onto a half/dotted-half note (>= 960) followed by a rest -> trim to beat
        for (size_t k = 0; k < indices.size(); ++k) {
            QuantizedChord& curr = groupedChords[indices[k]];
            bool hasNext = (k + 1 < indices.size());
            int nextStart = hasNext ? groupedChords[indices[k + 1]].startTick : -1;

            int barStartForCurr = (curr.startTick / mTicks) * mTicks;
            if ((curr.startTick == barStartForCurr) && (curr.durationTicks == mTicks - 120)) {
                if (!hasNext || nextStart >= barStartForCurr + mTicks) {
                    curr.durationTicks = mTicks;
                }
            } else if (curr.durationTicks == 360 && (curr.startTick % 480 == 0)) {
                if (!hasNext || nextStart >= curr.startTick + 480) {
                    curr.durationTicks = 480;
                }
            } else if (curr.durationTicks >= 600 && (curr.durationTicks % 480 == 120)) {
                if (!hasNext || nextStart >= curr.endTick() + 120) {
                    curr.durationTicks -= 120;
                }
            }
        }
    }

    // Dedicated 2-voice drumkit separation in AutoPolyphony matching MuseScore Studio's Drumset standard:
    // Voice 0 (stems up): hands (hi-hats, cymbals, snare, toms, percussion)
    // Voice 1 (stems down): feet (kick drums 35/36, pedal hi-hat 44)
    if (isDrumStaff && voiceMode == VoiceSeparationMode::AutoPolyphony) {
        auto resolveDrumVoice = [&](int pitch) -> int {
            if (drumset && drumset->isValid(pitch)) {
                int v = drumset->voice(pitch);
                return (v >= 0 && v < static_cast<int>(VOICES)) ? v : 0;
            }
            return (pitch == 35 || pitch == 36 || pitch == 44) ? 1 : 0;
        };
        std::vector<QuantizedChord> drumChords;
        std::set<int> usedVoices;
        for (const auto& ch : groupedChords) {
            std::map<int, std::vector<int>> voicePitches;
            for (int p : ch.pitches) {
                int v = resolveDrumVoice(p);
                voicePitches[v].push_back(p);
                usedVoices.insert(v);
            }
            for (auto& kv : voicePitches) {
                QuantizedChord cv = ch;
                cv.voice = kv.first;
                cv.pitches = std::move(kv.second);
                drumChords.push_back(std::move(cv));
            }
        }
        if (usedVoices.size() <= 1) {
            for (auto& ch : drumChords) {
                ch.voice = 0;
            }
        }
        // Merge chords with identical startTick and voice
        std::sort(drumChords.begin(), drumChords.end(), [](const QuantizedChord& a, const QuantizedChord& b) {
            if (a.voice != b.voice) return a.voice < b.voice;
            return a.startTick < b.startTick;
        });
        std::vector<QuantizedChord> mergedDrums;
        for (const auto& ch : drumChords) {
            if (!mergedDrums.empty() && mergedDrums.back().voice == ch.voice && mergedDrums.back().startTick == ch.startTick) {
                for (int p : ch.pitches) {
                    if (std::find(mergedDrums.back().pitches.begin(), mergedDrums.back().pitches.end(), p) == mergedDrums.back().pitches.end()) {
                        mergedDrums.back().pitches.push_back(p);
                    }
                }
                mergedDrums.back().durationTicks = std::max(mergedDrums.back().durationTicks, ch.durationTicks);
            } else {
                mergedDrums.push_back(ch);
            }
        }
        // Polyrhythm 3:2 separation for ANY two hand percussion instruments (e.g. Ride vs Snare, Tom vs Snare):
        // Group hits by MIDI pitch within each measure in Voice 0; if a triplet subdivision exists and one pitch
        // plays a duple pattern (<= 2 hits/beat) against another pitch playing triplets (3 hits/beat), move the
        // duple pitch(es) into Voice 1 so 3:2 notates cleanly for any drum/cymbal combination.
        std::set<int> barsInDrums;
        for (const auto& ch : mergedDrums) {
            barsInDrums.insert((ch.startTick / measureTicks) * measureTicks);
        }
        std::vector<QuantizedChord> polyMovedToV1;
        bool didMovePoly = false;
        for (int barStart : barsInDrums) {
            bool hasTriplet = false;
            std::map<int, std::map<int, int>> pitchBeatCounts;
            for (const auto& ch : mergedDrums) {
                if (ch.voice != 0 || ch.startTick < barStart || ch.startTick >= barStart + measureTicks) continue;
                int bStart = (ch.startTick / 480) * 480;
                int off = ch.startTick - bStart;
                if (off == 160 || off == 320) hasTriplet = true;
                for (int pt : ch.pitches) {
                    pitchBeatCounts[pt][bStart]++;
                }
            }
            if (!hasTriplet || pitchBeatCounts.size() < 2) continue;

            std::map<int, int> maxPerBeatByPitch;
            int overallMax = 0, overallMin = 99;
            for (const auto& kv : pitchBeatCounts) {
                int m = 0;
                for (const auto& bkv : kv.second) {
                    m = std::max(m, bkv.second);
                }
                maxPerBeatByPitch[kv.first] = m;
                overallMax = std::max(overallMax, m);
                overallMin = std::min(overallMin, m);
            }

            bool hasDuplePitch = false;
            for (const auto& kv : maxPerBeatByPitch) {
                if (kv.second == 2) {
                    hasDuplePitch = true;
                    break;
                }
            }
            if (hasDuplePitch && (overallMax >= 3 || overallMax == 2)) {
                int tripletPitch = -1;
                if (overallMax == 2) {
                    for (const auto& ch : mergedDrums) {
                        if (ch.voice != 0 || ch.startTick < barStart || ch.startTick >= barStart + measureTicks) continue;
                        int off = ch.startTick % 480;
                        if ((off == 160 || off == 320) && !ch.pitches.empty()) {
                            tripletPitch = ch.pitches[0];
                            break;
                        }
                    }
                }
                std::set<int> pitchesToMove;
                for (const auto& kv : maxPerBeatByPitch) {
                    if (overallMax >= 3) {
                        if (kv.second == 2) pitchesToMove.insert(kv.first);
                    } else if (kv.first != tripletPitch) {
                        pitchesToMove.insert(kv.first);
                    }
                }
                if (!pitchesToMove.empty()) {
                    didMovePoly = true;
                    for (auto& ch : mergedDrums) {
                        if (ch.voice != 0 || ch.startTick < barStart || ch.startTick >= barStart + measureTicks) continue;
                        std::vector<int> keepV0, moveV1;
                        for (int pt : ch.pitches) {
                            if (pitchesToMove.count(pt)) moveV1.push_back(pt);
                            else keepV0.push_back(pt);
                        }
                        ch.pitches = keepV0;
                        if (!moveV1.empty()) {
                            QuantizedChord c1 = ch;
                            c1.voice = 1;
                            c1.pitches = moveV1;
                            polyMovedToV1.push_back(c1);
                        }
                    }
                }
            }
        }
        if (didMovePoly) {
            mergedDrums.erase(std::remove_if(mergedDrums.begin(), mergedDrums.end(),
                [](const QuantizedChord& ch) { return ch.pitches.empty(); }), mergedDrums.end());
            mergedDrums.insert(mergedDrums.end(), polyMovedToV1.begin(), polyMovedToV1.end());
            std::sort(mergedDrums.begin(), mergedDrums.end(), [](const QuantizedChord& a, const QuantizedChord& b) {
                if (a.voice != b.voice) return a.voice < b.voice;
                return a.startTick < b.startTick;
            });
            std::vector<QuantizedChord> reMerged;
            for (const auto& ch : mergedDrums) {
                if (!reMerged.empty() && reMerged.back().voice == ch.voice && reMerged.back().startTick == ch.startTick) {
                    for (int pt : ch.pitches) {
                        if (std::find(reMerged.back().pitches.begin(), reMerged.back().pitches.end(), pt) == reMerged.back().pitches.end()) {
                            reMerged.back().pitches.push_back(pt);
                        }
                    }
                } else {
                    reMerged.push_back(ch);
                }
            }
            mergedDrums = std::move(reMerged);
        }

        // Polyrhythm 3:2 cleanup for drum voices:
        // In Voice 1 (lower voice), if a beat has only 1 or 2 hits (no 3-note triplet) and any hit landed
        // on a triplet subdivision (160 or 320), snap it cleanly to straight eighth-note grid (0 or 240)
        // so incomplete tuplets with fractional rests never appear.
        for (size_t k = 0; k < mergedDrums.size(); ++k) {
            if (mergedDrums[k].voice != 1) continue;
            int bStart = (mergedDrums[k].startTick / 480) * 480;
            // Count how many Voice 1 hits fall in this beat [bStart, bStart + 480)
            size_t firstInBeat = k;
            while (firstInBeat > 0 && mergedDrums[firstInBeat - 1].voice == 1 && mergedDrums[firstInBeat - 1].startTick >= bStart) {
                --firstInBeat;
            }
            size_t lastInBeat = k;
            while (lastInBeat + 1 < mergedDrums.size() && mergedDrums[lastInBeat + 1].voice == 1 && mergedDrums[lastInBeat + 1].startTick < bStart + 480) {
                ++lastInBeat;
            }
            size_t countInBeat = lastInBeat - firstInBeat + 1;
            auto hasSimultaneousVoice0Hit = [&](int tick) {
                for (const auto& ch0 : mergedDrums) {
                    if (ch0.voice == 0 && ch0.startTick == tick) {
                        return true;
                    }
                }
                return false;
            };
            if (countInBeat == 1) {
                int tick = mergedDrums[firstInBeat].startTick;
                int off = tick - bStart;
                if (off == 160 || (off == 320 && !hasSimultaneousVoice0Hit(tick))) {
                    mergedDrums[firstInBeat].startTick = bStart + 240;
                }
            } else if (countInBeat == 2) {
                int tick0 = mergedDrums[firstInBeat].startTick;
                int tick1 = mergedDrums[lastInBeat].startTick;
                int off0 = tick0 - bStart;
                int off1 = tick1 - bStart;
                if (off0 == 0 && (off1 == 160 || (off1 == 320 && !hasSimultaneousVoice0Hit(tick1)))) {
                    mergedDrums[lastInBeat].startTick = bStart + 240;
                } else if (off0 == 160 && off1 == 320 && !hasSimultaneousVoice0Hit(tick0) && !hasSimultaneousVoice0Hit(tick1)) {
                    mergedDrums[firstInBeat].startTick = bStart;
                    mergedDrums[lastInBeat].startTick = bStart + 240;
                }
            }
        }

        // Percussion duration rule:
        // Keep a 16th note (120 ticks) ONLY if another note follows immediately on the next 16th in the same voice,
        // or if it is the final 16th of a quarter-note beat (offset 360). Otherwise extend to the next note in the same beat
        // (or to the end of the current quarter-note beat) so 16th note + 16th rest never clutters the score.
        for (size_t k = 0; k < mergedDrums.size(); ++k) {
            int start = mergedDrums[k].startTick;
            int barEnd = ((start / measureTicks) + 1) * measureTicks;
            int beatStart = (start / 480) * 480;
            int beatEnd = std::min(barEnd, beatStart + 480);
            int maxInBeat = std::max(gridTicks, beatEnd - start);
            int maxInBar = std::max(gridTicks, barEnd - start);
            int gapToNext = maxInBar;
            if (k + 1 < mergedDrums.size() && mergedDrums[k].voice == mergedDrums[k + 1].voice) {
                gapToNext = std::min(maxInBar, std::max(gridTicks, mergedDrums[k + 1].startTick - start));
            }
            int beatOffset = start % 480;
            if (beatOffset == 160 || beatOffset == 320) {
                // Triplet subdivision
                mergedDrums[k].durationTicks = (beatOffset == 160 && gapToNext >= 320) ? 320 : 160;
            } else if (beatOffset == 0) {
                if (gapToNext == 160 || gapToNext == 320) {
                    mergedDrums[k].durationTicks = gapToNext;
                } else if (gapToNext >= 480 && maxInBeat >= 480) {
                    mergedDrums[k].durationTicks = 480;
                } else if (gapToNext >= 240 && maxInBeat >= 240) {
                    mergedDrums[k].durationTicks = 240;
                } else {
                    mergedDrums[k].durationTicks = 120;
                }
            } else if (beatOffset == 120) {
                if (gapToNext >= 240 && maxInBeat >= 240) {
                    mergedDrums[k].durationTicks = 240;
                } else {
                    mergedDrums[k].durationTicks = 120;
                }
            } else if (beatOffset == 240) {
                if (gapToNext >= 240 && maxInBeat >= 240) {
                    mergedDrums[k].durationTicks = 240;
                } else {
                    mergedDrums[k].durationTicks = 120;
                }
            } else {
                // beatOffset == 360 (final 16th of the beat)
                mergedDrums[k].durationTicks = 120;
            }
        }
        for (auto& ch : mergedDrums) {
            std::sort(ch.pitches.begin(), ch.pitches.end());
        }
        return mergedDrums;
    }

    // Apply explicit user VoiceSeparationMode override if not AutoPolyphony
    if (voiceMode != VoiceSeparationMode::AutoPolyphony) {
        int targetVoice = 0;
        if (voiceMode == VoiceSeparationMode::OverdubVoice2) targetVoice = 1;
        else if (voiceMode == VoiceSeparationMode::OverdubVoice3) targetVoice = 2;

        // Re-cluster notes by startTick into clean single-voice chords
        std::vector<QuantizedChord> flatChords;
        std::sort(groupedChords.begin(), groupedChords.end(), [](const QuantizedChord& a, const QuantizedChord& b) {
            return a.startTick < b.startTick;
        });
        for (const auto& ch : groupedChords) {
            if (!flatChords.empty() && flatChords.back().startTick == ch.startTick) {
                for (int p : ch.pitches) {
                    if (std::find(flatChords.back().pitches.begin(), flatChords.back().pitches.end(), p)
                        == flatChords.back().pitches.end()) {
                        flatChords.back().pitches.push_back(p);
                    }
                }
                flatChords.back().durationTicks = std::max(flatChords.back().durationTicks, ch.durationTicks);
            } else {
                QuantizedChord single = ch;
                single.voice = targetVoice;
                flatChords.push_back(single);
            }
        }
        // Strictly trim overlaps in targetVoice so consecutive chords never collide
        for (size_t k = 0; k + 1 < flatChords.size(); ++k) {
            if (flatChords[k].endTick() > flatChords[k + 1].startTick) {
                flatChords[k].durationTicks = std::max(gridTicks, flatChords[k + 1].startTick - flatChords[k].startTick);
            }
        }
        for (auto& ch : flatChords) {
            std::sort(ch.pitches.begin(), ch.pitches.end());
            ch.voice = targetVoice;
        }
        return flatChords;
    }

    return groupedChords;
}

void MidiRecorder::writeToScore(
    Score* score,
    staff_idx_t staffIdx,
    int recordingStartTick,
    const std::vector<QuantizedChord>& chords,
    bool isDrumStaff,
    bool preserveVelocity,
    bool generateDynamics,
    ChromaticSpellingMode spellingMode,
    bool regroupRhythms)
{
    if (!score || chords.empty()) {
        return;
    }



    std::vector<QuantizedChord> voiceChords[VOICES];
    for (const auto& ch : chords) {
        if (ch.voice >= 0 && ch.voice < static_cast<int>(VOICES)) {
            voiceChords[ch.voice].push_back(ch);
        }
    }

    // Clear existing ChordRest (and Dynamic) elements across all voices of staffIdx
    // from recordingStartTick through the full end of the last touched measure,
    // unless recording strictly into an overdub voice (Voice 2/3 only).
    int maxChordEnd = recordingStartTick;
    for (const auto& ch : chords) {
        maxChordEnd = std::max(maxChordEnd, ch.endTick());
    }
    Measure* lastTouchedM = score->tick2measure(Fraction::fromTicks(std::max(recordingStartTick, maxChordEnd - 1)));
    int clearEndTick = lastTouchedM ? lastTouchedM->endTick().ticks() : maxChordEnd;

    std::vector<int> voicesToClear;
    if (!voiceChords[0].empty()) {
        for (int v = 0; v < static_cast<int>(VOICES); ++v) {
            voicesToClear.push_back(v);
        }
    } else {
        for (int v = 1; v < static_cast<int>(VOICES); ++v) {
            if (!voiceChords[v].empty()) {
                voicesToClear.push_back(v);
            }
        }
    }

    std::vector<EngravingItem*> itemsToRemove;
    for (Measure* m = score->tick2measure(Fraction::fromTicks(recordingStartTick)); m && m->tick().ticks() < clearEndTick; m = m->nextMeasure()) {
        for (Segment* s = m->first(SegmentType::ChordRest); s; s = s->next(SegmentType::ChordRest)) {
            int sTick = s->tick().ticks();
            if (sTick < recordingStartTick || sTick >= clearEndTick) {
                continue;
            }
            for (int v : voicesToClear) {
                track_idx_t trk = staffIdx * VOICES + v;
                if (EngravingItem* el = s->element(trk)) {
                    itemsToRemove.push_back(el);
                }
            }
            if (!voiceChords[0].empty()) {
                for (EngravingItem* ann : s->annotations()) {
                    if (ann && ann->isDynamic() && ann->staffIdx() == staffIdx) {
                        itemsToRemove.push_back(ann);
                    }
                }
            }
        }
    }
    for (EngravingItem* el : itemsToRemove) {
        if (el) {
            score->undoRemoveElement(el);
        }
    }
    if (!voiceChords[0].empty()) {
        track_idx_t trk0 = staffIdx * VOICES;
        for (Measure* m = score->tick2measure(Fraction::fromTicks(recordingStartTick)); m && m->tick().ticks() < clearEndTick; m = m->nextMeasure()) {
            int mStart = std::max(recordingStartTick, m->tick().ticks());
            score->setRest(Fraction::fromTicks(mStart), trk0, Fraction::fromTicks(m->endTick().ticks() - mStart), false, nullptr);
        }
    }

    auto fillGapWithRests = [&](track_idx_t trk, int fromTick, int toTick) {
        int cur = fromTick;
        while (cur < toTick) {
            Measure* curM = score->tick2measure(Fraction::fromTicks(cur));
            if (!curM) break;
            int mStart = curM->tick().ticks();
            int mEnd = curM->endTick().ticks();
            int targetInM = std::min(toTick, mEnd);

            Segment* fullRestSeg = nullptr;
            bool hasAnyNoteInM = false;
            bool hasAnyRestInM = false;
            for (Segment* s = curM->first(SegmentType::ChordRest); s; s = s->next(SegmentType::ChordRest)) {
                EngravingItem* el = s->element(trk);
                if (!el) continue;
                if (el->isChord()) {
                    hasAnyNoteInM = true;
                } else if (el->isRest()) {
                    hasAnyRestInM = true;
                    Rest* r = toRest(el);
                    if (r->isFullMeasureRest() || r->durationType() == DurationType::V_MEASURE) {
                        fullRestSeg = s;
                    }
                }
            }

            if (cur == mStart && targetInM == mEnd) {
                if (!hasAnyRestInM && !hasAnyNoteInM) {
                    if (Segment* rSeg = curM->getSegment(SegmentType::ChordRest, curM->tick())) {
                        Rest* r = Factory::createRest(rSeg, TDuration(DurationType::V_MEASURE));
                        r->setTicks(curM->ticks());
                        r->setTrack(trk);
                        r->setParent(rSeg);
                        score->undoAddElement(r);
                    }
                }
                cur = mEnd;
                continue;
            }

            if (fullRestSeg) {
                if (EngravingItem* fr = fullRestSeg->element(trk)) {
                    score->undoRemoveElement(fr);
                }
            }

            int rem = targetInM - cur;
            if (rem <= 0) break;
            int pos = cur;
            while (rem > 0) {
                int rel = pos - mStart;
                // Pick the largest clean binary rest duration (without dots) that fits into rem
                // and aligns naturally with the bar start offset (rel)
                int beatDenom = curM->timesig().denominator();
                std::vector<int> candidates = (beatDenom >= 8)
                    ? std::vector<int>{ 240, 160, 120, 60 }
                    : std::vector<int>{ 1920, 960, 480, 240, 160, 120, 60 };
                if (rem % 120 != 0 && rem % 160 == 0) {
                    candidates = { 160 };
                }
                int step = 0;
                for (int c : candidates) {
                    if (c <= rem && (rel % c == 0)) {
                        step = c;
                        break;
                    }
                }
                if (step == 0) {
                    for (int c : candidates) {
                        if (c <= rem) {
                            step = c;
                            break;
                        }
                    }
                }
                if (step <= 0) {
                    step = rem;
                }
                for (Segment* s = curM->first(SegmentType::ChordRest); s; s = s->next(SegmentType::ChordRest)) {
                    int sTick = s->tick().ticks();
                    if (sTick >= pos && sTick < pos + step) {
                        if (EngravingItem* oldEl = s->element(trk); oldEl && oldEl->isRest()) {
                            score->undoRemoveElement(oldEl);
                        }
                    }
                }
                Segment* restSeg = curM->getSegment(SegmentType::ChordRest, Fraction::fromTicks(pos));
                if (restSeg) {
                    if (EngravingItem* remEl = restSeg->element(trk)) {
                        score->undoRemoveElement(remEl);
                    }
                    Fraction stepFrac = Fraction::fromTicks(step);
                    Rest* r = Factory::createRest(restSeg, TDuration(stepFrac));
                    r->setTicks(stepFrac);
                    r->setTrack(trk);
                    r->setParent(restSeg);
                    score->undoAddElement(r);
                }
                pos += step;
                rem -= step;
            }
            cur = targetInM;
        }
    };

    int maxRequiredTick = recordingStartTick;
    for (const auto& ch : chords) maxRequiredTick = std::max(maxRequiredTick, ch.endTick());
    if (Measure* lastM = score->lastMeasure()) {
        int curEnd = lastM->endTick().ticks();
        int mLen = lastM->ticks().ticks() > 0 ? lastM->ticks().ticks() : 1920;
        if (maxRequiredTick > curEnd) score->appendMeasures((maxRequiredTick - curEnd + mLen - 1) / mLen);
    }

    for (int v = 0; v < static_cast<int>(VOICES); ++v) {
        if (voiceChords[v].empty()) {
            continue;
        }

        // Sort chords in this voice by startTick
        std::sort(voiceChords[v].begin(), voiceChords[v].end(), [](const QuantizedChord& a, const QuantizedChord& b) {
            return a.startTick < b.startTick;
        });

        track_idx_t track = staffIdx * VOICES + v;
        int currentTick = recordingStartTick;
        if (v > 0 && !voiceChords[v].empty()) {
            Measure* firstVoiceMeasure = score->tick2measure(Fraction::fromTicks(voiceChords[v].front().startTick));
            if (firstVoiceMeasure) {
                currentTick = std::max(recordingStartTick, firstVoiceMeasure->tick().ticks());
            }
        }

        // Write quantized chords in this voice while keeping measure durations complete
        for (size_t idx = 0; idx < voiceChords[v].size(); ++idx) {
            const auto& ch = voiceChords[v][idx];
            if (ch.pitches.empty()) {
                continue;
            }

            // Fill any completed measures before ch.startTick according to each measure's time signature
            if (ch.startTick > currentTick) {
                Measure* curM = score->tick2measure(Fraction::fromTicks(currentTick));
                if (curM && ch.startTick >= curM->endTick().ticks()) {
                    Measure* targetM = score->tick2measure(Fraction::fromTicks(ch.startTick));
                    int limitTick = targetM ? targetM->tick().ticks() : ch.startTick;
                    if (limitTick > currentTick) {
                        fillGapWithRests(track, currentTick, limitTick);
                        currentTick = limitTick;
                    }
                }
            }

            // Check whether this note (or group of 2-3 notes in the same quarter beat) forms an eighth-note triplet (160/320 ticks)
            int beatStart = (ch.startTick / 480) * 480;
            size_t endGroup = idx;
            // Collect all notes whose onset (startTick) falls within [beatStart, beatStart + 480)
            while (endGroup + 1 < voiceChords[v].size()
                   && voiceChords[v][endGroup + 1].startTick >= beatStart
                   && voiceChords[v][endGroup + 1].startTick < beatStart + 480) {
                ++endGroup;
            }
            bool hasTripletOffset = false;
            for (size_t g = idx; g <= endGroup; ++g) {
                int off = voiceChords[v][g].startTick - beatStart;
                if (off == 160 || off == 320) {
                    hasTripletOffset = true;
                    break;
                }
            }
            bool isTripletBeat = hasTripletOffset;

            if (!isTripletBeat && ch.startTick > currentTick) {
                fillGapWithRests(track, currentTick, ch.startTick);
                currentTick = ch.startTick;
            }

            if (isTripletBeat && beatStart >= currentTick) {
                if (beatStart > currentTick) {
                    fillGapWithRests(track, currentTick, beatStart);
                    currentTick = beatStart;
                }

                if (Measure* tripM = score->tick2measure(Fraction::fromTicks(beatStart))) {
                    for (Segment* s = tripM->first(SegmentType::ChordRest); s; s = s->next(SegmentType::ChordRest)) {
                        if (EngravingItem* oldEl = s->element(track); oldEl && oldEl->isRest()) {
                            Rest* r = toRest(oldEl);
                            if (r->isFullMeasureRest() || r->durationType() == DurationType::V_MEASURE) {
                                score->undoRemoveElement(oldEl);
                            }
                        }
                    }
                }
                if (isDrumStaff && v > 0) {
                    if (Measure* anchorM = score->tick2measure(Fraction::fromTicks(beatStart)); anchorM && beatStart + 480 < anchorM->endTick().ticks()) {
                        fillGapWithRests(track, beatStart + 480, anchorM->endTick().ticks());
                    }
                }
                Rest* qRest = score->setRest(Fraction::fromTicks(beatStart), track, Fraction(1, 4), false, nullptr, false);
                if (qRest) {
                    Tuplet* tuplet = score->addTuplet(qRest, Fraction(3, 2), TupletNumberType::SHOW_NUMBER, TupletBracketType::AUTO_BRACKET);
                    if (tuplet) {
                        std::array<const QuantizedChord*, 3> slotChords = { nullptr, nullptr, nullptr };
                        size_t groupCount = endGroup - idx + 1;
                        if (groupCount == 3) {
                            for (int s = 0; s < 3; ++s) {
                                if (!voiceChords[v][idx + s].pitches.empty()) {
                                    slotChords[s] = &voiceChords[v][idx + s];
                                }
                            }
                        } else {
                            for (size_t g = idx; g <= endGroup; ++g) {
                                int s = (voiceChords[v][g].startTick - beatStart) / 160;
                                if (s >= 0 && s < 3 && !voiceChords[v][g].pitches.empty()) {
                                    slotChords[s] = &voiceChords[v][g];
                                }
                            }
                        }

                        // Populate occupied slots using official undo-aware setNoteRest / addNote.
                        // If slot 0 and slot 2 are occupied while slot 1 is empty (classic triplet shuffle),
                        // write slot 0 as a triplet quarter note (1/4) followed by slot 2 as a triplet eighth (1/8).
                        auto populateTupletElem = [&](DurationElement* el, const QuantizedChord* qch, const Fraction& durFrac) {
                            if (!el || !el->isChordRest() || !qch || qch->pitches.empty()) return;
                            Segment* slotSeg = toChordRest(el)->segment();
                            if (!slotSeg) return;
                            NoteVal nv0 = score->noteVal(qch->pitches[0], staffIdx, true);
                            DirectionV tupletStemDir = (isDrumStaff && !voiceChords[1].empty()) ? ((v == 0) ? DirectionV::UP : DirectionV::DOWN) : DirectionV::AUTO;
                            score->setNoteRest(slotSeg, track, nv0, durFrac, tupletStemDir);
                            if (qch->pitches.size() > 1) {
                                Segment* freshSeg = score->tick2segment(slotSeg->tick(), false, SegmentType::ChordRest);
                                if (EngravingItem* created = (freshSeg ? freshSeg->element(track) : slotSeg->element(track)); created && created->isChord()) {
                                    Chord* crd = toChord(created);
                                    for (size_t pi = 1; pi < qch->pitches.size(); ++pi) {
                                        NoteVal nv = score->noteVal(qch->pitches[pi], staffIdx, true);
                                        score->addNote(crd, nv);
                                    }
                                }
                            }
                        };

                        std::vector<DurationElement*> initEls = tuplet->elements();
                        if (isDrumStaff && slotChords[0] && !slotChords[1] && slotChords[2] && initEls.size() >= 3) {
                            populateTupletElem(initEls[0], slotChords[0], Fraction(1, 4));
                            std::vector<DurationElement*> afterEls = tuplet->elements();
                            if (!afterEls.empty()) {
                                populateTupletElem(afterEls.back(), slotChords[2], Fraction(1, 8));
                            }
                        } else {
                            for (int s = 0; s < 3 && s < static_cast<int>(initEls.size()); ++s) {
                                if (slotChords.at(s)) {
                                    populateTupletElem(initEls[s], slotChords.at(s), Fraction(1, 8));
                                }
                            }
                        }
                    }
                }

                currentTick = beatStart + 480;
                idx = endGroup;
                continue;
            }

            // Zabezpieczenie: jesli pojedyncza nuta poza triola ma nietypowa dlugosc triolowa (np. 160),
            // zaokraglamy ja do najblizszej czystej wartosci binarnej (120/240), zeby uniknac lukow 1/32+1/64+1/128!
            int safeDuration = ch.durationTicks;
            if (safeDuration % 60 != 0) {
                safeDuration = std::max(120, static_cast<int>(std::round(static_cast<double>(safeDuration) / 120.0)) * 120);
            }

            // Fill gap before chord with rests if necessary
            if (ch.startTick > currentTick) {
                fillGapWithRests(track, currentTick, ch.startTick);
                currentTick = ch.startTick;
            }

            // Insert note/chord at exact ch.startTick segment in its measure (never overwrites previous 16ths after tuplets)
            Measure* noteM = score->tick2measure(Fraction::fromTicks(ch.startTick));
            Segment* seg = noteM ? noteM->getSegment(SegmentType::ChordRest, Fraction::fromTicks(ch.startTick)) : nullptr;
            if (!seg) {
                currentTick = ch.endTick();
                continue;
            }

            if (noteM) {
                for (Segment* s = noteM->first(SegmentType::ChordRest); s; s = s->next(SegmentType::ChordRest)) {
                    int sTick = s->tick().ticks();
                    if (EngravingItem* oldEl = s->element(track); oldEl && oldEl->isRest()) {
                        Rest* r = toRest(oldEl);
                        bool isFullBarRest = r->isFullMeasureRest() || r->durationType() == DurationType::V_MEASURE;
                        if (isFullBarRest || (sTick >= ch.startTick && sTick < ch.startTick + safeDuration)) {
                            score->undoRemoveElement(oldEl);
                        }
                    }
                }
            }
            NoteVal nv0 = score->noteVal(ch.pitches[0], staffIdx, true);
            DirectionV stemDir = DirectionV::AUTO;
            if (isDrumStaff && !voiceChords[1].empty()) {
                stemDir = (v == 0) ? DirectionV::UP : DirectionV::DOWN;
            }
            score->setNoteRest(seg, track, nv0, Fraction::fromTicks(safeDuration), stemDir);
            if (isDrumStaff && v > 0 && (ch.startTick % 240) != 0) {
                const int noteEndTick = ch.startTick + safeDuration;
                Measure* endNoteM = score->tick2measure(Fraction::fromTicks(std::max(ch.startTick, noteEndTick - 1)));
                const int cleanLimit = endNoteM ? endNoteM->endTick().ticks() : noteEndTick;
                for (Measure* cleanM = noteM; cleanM && cleanM->tick().ticks() < cleanLimit; cleanM = cleanM->nextMeasure()) {
                    for (Segment* s = cleanM->first(SegmentType::ChordRest); s; s = s->next(SegmentType::ChordRest)) {
                        int sTick = s->tick().ticks();
                        if (sTick > ch.startTick && sTick < noteEndTick) {
                            if (EngravingItem* trailingEl = s->element(track); trailingEl && trailingEl->isRest() && !toRest(trailingEl)->tuplet()) {
                                score->undoRemoveElement(trailingEl);
                            }
                        }
                    }
                }
            }

            if (preserveVelocity && !ch.velocities.empty()) {
                if (Segment* baseSeg = score->tick2segment(Fraction::fromTicks(ch.startTick), false, SegmentType::ChordRest)) {
                    if (EngravingItem* baseEl = baseSeg->element(track); baseEl && baseEl->isChord()) {
                        Note* n0 = toChord(baseEl)->upNote();
                        int vel0 = std::clamp(ch.velocities[0], 1, 127);
                        while (n0) {
                            n0->setUserVelocity(vel0);
                            n0 = (n0->tieFor() && n0->tieFor()->endNote()) ? n0->tieFor()->endNote() : nullptr;
                        }
                    }
                }
            }
            // If chord has multiple notes, add remaining pitches to the created Chord element
            // AND propagate them across any tied chords spanning barlines!
            if (ch.pitches.size() > 1) {
                Segment* chordSeg = score->tick2segment(Fraction::fromTicks(ch.startTick), false, SegmentType::ChordRest);
                if (chordSeg) {
                    EngravingItem* item = chordSeg->element(track);
                    if (item && item->isChord()) {
                        Chord* firstChord = toChord(item);
                        std::vector<Chord*> tiedChords = { firstChord };
                        Note* baseNote = firstChord->upNote();
                        while (baseNote && baseNote->tieFor() && baseNote->tieFor()->endNote()) {
                            baseNote = baseNote->tieFor()->endNote();
                            if (baseNote && baseNote->chord()) {
                                tiedChords.push_back(baseNote->chord());
                            }
                        }

                        for (size_t i = 1; i < ch.pitches.size(); ++i) {
                            NoteVal nv = score->noteVal(ch.pitches[i], staffIdx, true);
                            Note* prevAddedNote = nullptr;
                            for (Chord* c : tiedChords) {
                                Note* added = score->addNote(c, nv);
                                if (added && preserveVelocity && i < ch.velocities.size()) added->setUserVelocity(std::clamp(ch.velocities[i], 1, 127));
                                if (prevAddedNote && added) {
                                    Tie* tie = Factory::createTie(prevAddedNote);
                                    tie->setStartNote(prevAddedNote);
                                    tie->setEndNote(added);
                                    tie->setTrack(track);
                                    prevAddedNote->setTieFor(tie);
                                    added->setTieBack(tie);
                                    score->undoAddElement(tie);
                                }
                                prevAddedNote = added;
                            }
                        }
                    }
                }
            }

            currentTick = ch.startTick + safeDuration;
        }

        // Pad the remainder of the final measure in each active voice up to its full time signature
        if (!voiceChords[v].empty()) {
            Measure* lastVoiceM = score->tick2measure(Fraction::fromTicks(std::max(recordingStartTick, currentTick - 1)));
            if (lastVoiceM && currentTick < lastVoiceM->endTick().ticks()) {
                fillGapWithRests(track, currentTick, lastVoiceM->endTick().ticks());
            }
        }
    }



    // Ensure no measure in the score has 0 duration in Voice 1
    const track_idx_t mainTrk = staffIdx * VOICES;
    for (Measure* m = score->firstMeasure(); m; m = m->nextMeasure()) {
        bool hasAnyEl = false;
        for (Segment* s = m->first(SegmentType::ChordRest); s; s = s->next(SegmentType::ChordRest)) {
            if (s->element(mainTrk)) {
                hasAnyEl = true;
                break;
            }
        }
        if (!hasAnyEl) {
            if (Segment* rSeg = m->getSegment(SegmentType::ChordRest, m->tick())) {
                Rest* r = Factory::createRest(rSeg, TDuration(DurationType::V_MEASURE));
                r->setTicks(m->ticks());
                r->setTrack(mainTrk);
                r->setParent(rSeg);
                score->undoAddElement(r);
            }
        }
    }

    if (generateDynamics && !chords.empty()) {
        std::vector<QuantizedChord> sortedAll = chords;
        std::sort(sortedAll.begin(), sortedAll.end(), [](const QuantizedChord& a, const QuantizedChord& b) {
            return a.startTick < b.startTick;
        });
        std::vector<std::pair<int, int>> timelineVel;
        for (const auto& c : sortedAll) {
            if (c.velocities.empty()) continue;
            int maxV = *std::max_element(c.velocities.begin(), c.velocities.end());
            if (!timelineVel.empty() && timelineVel.back().first == c.startTick) {
                timelineVel.back().second = std::max(timelineVel.back().second, maxV);
            } else {
                timelineVel.push_back({ c.startTick, maxV });
            }
        }
        auto velToDyn = [](int v) -> DynamicType {
            if (v <= 58) return DynamicType::P;
            if (v <= 98) return DynamicType::MF;
            return DynamicType::F;
        };
        if (!timelineVel.empty()) {
            // Estimate initial phrase background level from the lower-middle of the first up to 4 notes
            // so an accented opening note(s) gets an accent (>) over the true phrase dynamic (e.g., p)
            std::vector<int> initVels;
            for (size_t k = 0; k < std::min<size_t>(4, timelineVel.size()); ++k) {
                initVels.push_back(timelineVel[k].second);
            }
            std::sort(initVels.begin(), initVels.end());
            int baselineVel = (initVels.size() >= 3) ? initVels[1] : initVels[0];
            DynamicType currentDyn = velToDyn(baselineVel);
            auto addDynAtTick = [&](int tick, DynamicType dt) {
                Segment* s = score->tick2segment(Fraction::fromTicks(tick), false, SegmentType::ChordRest);
                if (!s) return;
                Dynamic* dyn = Factory::createDynamic(s);
                dyn->setDynamicType(dt);
                dyn->setXmlText(Dynamic::dynamicText(dt));
                dyn->setTrack(staffIdx * VOICES);
                dyn->setParent(s);
                score->undoAddElement(dyn);
            };
            auto addAccentAtTick = [&](int tick) {
                Segment* s = score->tick2segment(Fraction::fromTicks(tick), false, SegmentType::ChordRest);
                if (!s) return;
                for (int vIdx = 0; vIdx < static_cast<int>(VOICES); ++vIdx) {
                    EngravingItem* el = s->element(staffIdx * VOICES + vIdx);
                    if (el && el->isChord()) {
                        Chord* cr = toChord(el);
                        Articulation* art = Factory::createArticulation(cr);
                        art->setSymId(SymId::articAccentAbove);
                        art->setTrack(cr->track());
                        art->setParent(cr);
                        score->undoAddElement(art);
                        break;
                    }
                }
            };
            addDynAtTick(timelineVel[0].first, currentDyn);
            for (size_t i = 0; i < timelineVel.size(); ++i) {
                int v = timelineVel[i].second;
                int diff = v - baselineVel;
                if (std::abs(diff) <= 28) continue;
                DynamicType candidateDyn = velToDyn(v);
                // Require at least 3 consecutive notes in the new dynamic zone to change phrase dynamics;
                // otherwise treat isolated loud hits as accents (>) and ignore isolated ghost notes
                bool sustainedChange = (candidateDyn != currentDyn)
                    && (i + 2 < timelineVel.size())
                    && (velToDyn(timelineVel[i + 1].second) == candidateDyn)
                    && (velToDyn(timelineVel[i + 2].second) == candidateDyn);
                if (sustainedChange) {
                    currentDyn = candidateDyn;
                    baselineVel = v;
                    addDynAtTick(timelineVel[i].first, currentDyn);
                } else if (diff > 28) {
                    addAccentAtTick(timelineVel[i].first);
                }
            }
        }
    }

    // Apply contextual harmonic/melodic pitch spelling (Cambouropoulos algorithm)
    // so chromatic alterations follow musical voice-leading (e.g., F# -> G in C minor, C# -> D in D minor)
    if (!isDrumStaff) {
        std::vector<Note*> spelledNotes;
        for (Measure* m = score->tick2measure(Fraction::fromTicks(recordingStartTick));
             m && m->tick().ticks() < clearEndTick;
             m = m->nextMeasure()) {
            for (Segment* s = m->first(SegmentType::ChordRest); s; s = s->next(SegmentType::ChordRest)) {
                int sTick = s->tick().ticks();
                if (sTick < recordingStartTick || sTick >= clearEndTick) {
                    continue;
                }
                for (int vIdx = 0; vIdx < static_cast<int>(VOICES); ++vIdx) {
                    EngravingItem* el = s->element(staffIdx * VOICES + vIdx);
                    if (el && el->isChord()) {
                        Chord* cr = toChord(el);
                        for (Note* n : cr->notes()) {
                            if (n && !n->tieBack()) {
                                spelledNotes.push_back(n);
                            }
                        }
                    }
                }
            }
        }
        if (!spelledNotes.empty()) {
            score->spellNotelist(spelledNotes);

            // Irregular chromatic scale spelling on the line of fifths (TPC) for all 15 major & 15 minor keys:
            // - Major ascending:  I, #I, II, #II, III, IV, #IV, V, #V, VI, bVII, VII  (e.g. C: c cis d dis e f fis g gis a b h)
            // - Major descending: I, VII, bVII, VI, bVI, V, #IV, IV, III, bIII, II, bII (e.g. C: c h b a as g fis f e es d des)
            // - Minor ascending uses the relative major irregular chromatic scale (e.g. c-minor -> Eb-major ascending)
            // - Minor descending uses the parallel major irregular chromatic scale (e.g. c-minor -> C-major descending)
            static constexpr int kAscTpcOffsets[12]  = { 0,  7, 2,  9, 4, -1, 6, 1,  8, 3, -2, 5 };
            static constexpr int kDescTpcOffsets[12] = { 0, -5, 2, -3, 4, -1, 6, 1, -4, 3, -2, 5 };

            // Helper: determine minor vs major mode dynamically for the active key signature at a given tick
            auto isMinorForKeyAt = [&](Key activeKey) -> bool {
                int majTpc = key2Tpc(activeKey);
                int minTpc = majTpc + 3;
                int majTonicPc = ((tpc2pitch(majTpc) % 12) + 12) % 12;
                int minTonicPc = ((tpc2pitch(minTpc) % 12) + 12) % 12;
                int majThirdPc = (majTonicPc + 4) % 12;
                int minThirdPc = (minTonicPc + 3) % 12;
                int minLeadingPc = (minTonicPc + 11) % 12;

                int minorScore = 0;
                int majorScore = 0;

                if (Part* part = spelledNotes.front()->part()) {
                    staff_idx_t pStartStaff = track2staff(part->startTrack());
                    staff_idx_t pEndStaff = pStartStaff + part->nstaves();
                    staff_idx_t bassStaff = pEndStaff - 1;
                    Note* firstBassNote = nullptr;
                    Note* lastBassNote = nullptr;

                    for (Measure* m = score->tick2measure(Fraction::fromTicks(recordingStartTick));
                         m && m->tick().ticks() < clearEndTick;
                         m = m->nextMeasure()) {
                        for (Segment* s = m->first(SegmentType::ChordRest); s; s = s->next(SegmentType::ChordRest)) {
                            int sTick = s->tick().ticks();
                            if (sTick < recordingStartTick || sTick >= clearEndTick) continue;
                            Staff* refSt = score->staff(bassStaff);
                            if (refSt && refSt->key(Fraction::fromTicks(sTick)) != activeKey) continue;

                            for (staff_idx_t st = pStartStaff; st < pEndStaff; ++st) {
                                for (int vIdx = 0; vIdx < static_cast<int>(VOICES); ++vIdx) {
                                    EngravingItem* el = s->element(st * VOICES + vIdx);
                                    if (el && el->isChord()) {
                                        Chord* cr = toChord(el);
                                        if (st == bassStaff) {
                                            if (Note* lowest = cr->downNote()) {
                                                if (!firstBassNote) firstBassNote = lowest;
                                                lastBassNote = lowest;
                                            }
                                        }
                                        for (Note* fn : cr->notes()) {
                                            if (!fn || fn->tieBack()) continue;
                                            int pc = ((fn->pitch() % 12) + 12) % 12;
                                            if (pc == minTonicPc) minorScore += 4;
                                            if (pc == minThirdPc) minorScore += 2;
                                            if (pc == minLeadingPc) minorScore += 5;
                                            if (pc == majTonicPc) majorScore += 2;
                                            if (pc == majThirdPc) majorScore += 2;
                                        }
                                    }
                                }
                            }
                        }
                    }
                    if (firstBassNote) {
                        int fPc = ((firstBassNote->pitch() % 12) + 12) % 12;
                        if (fPc == minTonicPc) minorScore += 20;
                        if (fPc == majTonicPc) majorScore += 20;
                    }
                    if (lastBassNote) {
                        int lPc = ((lastBassNote->pitch() % 12) + 12) % 12;
                        if (lPc == minTonicPc) minorScore += 25;
                        if (lPc == majTonicPc) majorScore += 25;
                    }
                }
                return minorScore >= majorScore;
            };

            // Vertical tertian chord spelling helper:
            // When >= 3 distinct pitch classes sound simultaneously at a tick (e.g. A7, Eb7, Db7, Dm7),
            // choose the enharmonic spelling that minimizes fifth-line (TPC) span so chords spell in thirds.
            auto verticalChordTpcFor = [&](int targetTick, int targetPitch, Key activeKey) -> int {
                std::vector<int> pcs;
                if (Part* part = spelledNotes.front()->part()) {
                    staff_idx_t pStartStaff = track2staff(part->startTrack());
                    staff_idx_t pEndStaff = pStartStaff + part->nstaves();
                    Measure* m = score->tick2measure(Fraction::fromTicks(targetTick));
                    if (m) {
                        if (Segment* s = m->findSegment(SegmentType::ChordRest, Fraction::fromTicks(targetTick))) {
                            for (staff_idx_t st = pStartStaff; st < pEndStaff; ++st) {
                                for (int vIdx = 0; vIdx < static_cast<int>(VOICES); ++vIdx) {
                                    EngravingItem* el = s->element(st * VOICES + vIdx);
                                    if (el && el->isChord()) {
                                        for (Note* cn : toChord(el)->notes()) {
                                            if (!cn) continue;
                                            int pc = ((cn->pitch() % 12) + 12) % 12;
                                            if (std::find(pcs.begin(), pcs.end(), pc) == pcs.end()) {
                                                pcs.push_back(pc);
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
                if (pcs.size() < 3) {
                    return TPC_INVALID;
                }

                int keyCenterTpc = key2Tpc(activeKey);
                int targetPc = ((targetPitch % 12) + 12) % 12;
                int sharpCand = clampEnharmonic(pitch2tpc(targetPitch, Key::C, Prefer::SHARPS), false);
                int flatCand  = clampEnharmonic(pitch2tpc(targetPitch, Key::C, Prefer::FLATS), false);
                if (sharpCand == flatCand) {
                    return sharpCand;
                }

                // Evaluate total fifth-line compactness of the simultaneous chord for each candidate
                auto scoreCandidate = [&](int candTpc) -> int {
                    int minTpc = candTpc;
                    int maxTpc = candTpc;
                    int accidentalPenalty = std::abs(candTpc - keyCenterTpc);
                    for (int pc : pcs) {
                        if (pc == targetPc) continue;
                        int sT = clampEnharmonic(pitch2tpc(60 + pc, Key::C, Prefer::SHARPS), false);
                        int fT = clampEnharmonic(pitch2tpc(60 + pc, Key::C, Prefer::FLATS), false);
                        int bestOther = (std::abs(sT - candTpc) <= std::abs(fT - candTpc)) ? sT : fT;
                        minTpc = std::min(minTpc, bestOther);
                        maxTpc = std::max(maxTpc, bestOther);
                    }
                    int span = maxTpc - minTpc;
                    return span * 10 + accidentalPenalty;
                };

                return (scoreCandidate(sharpCand) <= scoreCandidate(flatCand)) ? sharpCand : flatCand;
            };

            for (size_t i = 0; i < spelledNotes.size(); ++i) {
                Note* n = spelledNotes[i];
                if (!n || !n->chord()) continue;
                Fraction tick = n->chord()->tick();
                Key key = n->staff() ? n->staff()->key(tick) : Key::C;
                int pPitch = n->pitch();

                // Determine melodic direction (ascending vs descending) from neighbors
                int nextPitch = -1;
                for (size_t j = i + 1; j < spelledNotes.size(); ++j) {
                    if (spelledNotes[j]->chord() && spelledNotes[j]->chord()->tick() > tick) {
                        nextPitch = spelledNotes[j]->pitch();
                        break;
                    }
                }
                int prevPitch = -1;
                for (size_t j = i; j > 0; --j) {
                    if (spelledNotes[j - 1]->chord() && spelledNotes[j - 1]->chord()->tick() < tick) {
                        prevPitch = spelledNotes[j - 1]->pitch();
                        break;
                    }
                }

                bool descending = false;
                if (nextPitch >= 0 && nextPitch != pPitch) {
                    descending = (nextPitch < pPitch);
                } else if (prevPitch >= 0 && prevPitch != pPitch) {
                    descending = (pPitch < prevPitch);
                }

                // If an octave/unison of the same pitch class already exists lower in the exact same Chord,
            // copy its TPC so octaves (e.g. E2 + E3) never split into diminished octaves (E2 + Fb3).
            if (Chord* cr = n->chord(); cr && cr->notes().size() > 1) {
                int myPc = ((pPitch % 12) + 12) % 12;
                Note* matchingLower = nullptr;
                for (Note* other : cr->notes()) {
                    if (other && other != n && other->pitch() < pPitch && (((other->pitch() % 12) + 12) % 12) == myPc) {
                        matchingLower = other;
                        break;
                    }
                }
                if (matchingLower) {
                    int octTpc = matchingLower->tpc();
                    if (octTpc != n->tpc() && tpcIsValid(octTpc)) {
                        for (Note* tied = n; tied; tied = (tied->tieFor() && tied->tieFor()->endNote()) ? tied->tieFor()->endNote() : nullptr) {
                            tied->setTpc1(octTpc);
                            tied->setTpc2(octTpc);
                        }
                    }
                    continue;
                }
            }

            int chosenTpc = n->tpc();
                bool isStaffAtonal = (n->staff() && n->staff()->keySigEvent(tick).isAtonal());
                int chordTpc = (spellingMode == ChromaticSpellingMode::NoKeyAtonal || (spellingMode == ChromaticSpellingMode::Auto && isStaffAtonal))
                    ? TPC_INVALID
                    : verticalChordTpcFor(tick.ticks(), pPitch, key);
                if (chordTpc != TPC_INVALID) {
                    chosenTpc = chordTpc;
                } else if (spellingMode == ChromaticSpellingMode::NoKeyAtonal
                    || (spellingMode == ChromaticSpellingMode::Auto && isStaffAtonal)) {
                    // Atonal / No Key mode: ascending chromatic motion uses sharps, descending uses flats
                    int rawTpc = pitch2tpc(pPitch, Key::C, descending ? Prefer::FLATS : Prefer::SHARPS);
                    chosenTpc = clampEnharmonic(rawTpc, false);
                } else {
                    bool isMinorContext = false;
                    if (spellingMode == ChromaticSpellingMode::Major) {
                        isMinorContext = false;
                    } else if (spellingMode == ChromaticSpellingMode::Minor) {
                        isMinorContext = true;
                    } else {
                        isMinorContext = isMinorForKeyAt(key);
                    }
                    int majTonicTpc = key2Tpc(key);
                    int minTonicTpc = majTonicTpc + 3;
                    // In minor: ascending follows relative major (majTonicTpc), descending follows parallel major (minTonicTpc)
                    int baseTonicTpc = (isMinorContext && descending) ? minTonicTpc : majTonicTpc;
                    int baseTonicPc = ((tpc2pitch(baseTonicTpc) % 12) + 12) % 12;
                    int semitoneFromBase = (((pPitch - baseTonicPc) % 12) + 12) % 12;

                    int rawTpc = baseTonicTpc + (descending ? kDescTpcOffsets[semitoneFromBase] : kAscTpcOffsets[semitoneFromBase]);
                    chosenTpc = clampEnharmonic(rawTpc, false);
                }

                if (chosenTpc != n->tpc() && tpcIsValid(chosenTpc)) {
                    Note* tied = n;
                    while (tied) {
                        tied->setTpc1(chosenTpc);
                        tied->setTpc2(chosenTpc);
                        tied = (tied->tieFor() && tied->tieFor()->endNote()) ? tied->tieFor()->endNote() : nullptr;
                    }
                }
            }
        }
    }

    if (regroupRhythms && !isDrumStaff) {
        Fraction regStart = Fraction::fromTicks(recordingStartTick);
        Fraction regEnd   = Fraction::fromTicks(clearEndTick);
        for (int v = 0; v < static_cast<int>(VOICES); ++v) {
            if (voiceChords[v].empty()) continue;
            track_idx_t trk = staffIdx * VOICES + v;
            score->regroupNotesAndRests(regStart, regEnd, trk);

            for (Measure* m = score->tick2measure(regStart); m && m->tick().ticks() < clearEndTick; m = m->nextMeasure()) {
                int mStart = m->tick().ticks();
                int mLen   = m->ticks().ticks();
                int halfBar = mStart + mLen / 2;
                bool isEvenDuple = ((m->timesig().numerator() == 2 || m->timesig().numerator() == 4)
                                    && (m->timesig().denominator() == 4 || m->timesig().denominator() == 8));
                if (!isEvenDuple || mLen < 480) continue;

                Segment* preSeg = m->findSegmentR(SegmentType::ChordRest, Fraction::fromTicks((halfBar - 120) - mStart));
                if (!preSeg) continue;
                EngravingItem* preEl = preSeg->element(trk);
                if (!preEl || !preEl->isChord()) continue;
                Chord* preChord = toChord(preEl);
                if (preChord->actualTicks().ticks() != 240) continue;

                struct SplitNoteInfo { int pitch; int tpc1; int tpc2; int userVel; Note* oldEndNote; };
                std::vector<SplitNoteInfo> notesInfo;
                for (Note* n : preChord->notes()) {
                    if (!n) continue;
                    Note* endN = (n->tieFor() && n->tieFor()->endNote()) ? n->tieFor()->endNote() : nullptr;
                    notesInfo.push_back({ n->pitch(), n->tpc1(), n->tpc2(), n->userVelocity(), endN });
                }
                if (notesInfo.empty()) continue;

                DirectionV stemDir = preChord->stemDirection();
                NoteVal nvFirst = score->noteVal(notesInfo[0].pitch, staffIdx, true);
                score->setNoteRest(preSeg, trk, nvFirst, Fraction::fromTicks(120), stemDir);

                Segment* halfSeg = m->getSegment(SegmentType::ChordRest, Fraction::fromTicks(halfBar));
                if (!halfSeg) continue;
                score->setNoteRest(halfSeg, trk, nvFirst, Fraction::fromTicks(120), stemDir);

                EngravingItem* el1 = preSeg->element(trk);
                EngravingItem* el2 = halfSeg->element(trk);
                if (el1 && el1->isChord() && el2 && el2->isChord()) {
                    Chord* c1 = toChord(el1);
                    Chord* c2 = toChord(el2);
                    for (size_t ni = 1; ni < notesInfo.size(); ++ni) {
                        NoteVal nvExtra = score->noteVal(notesInfo[ni].pitch, staffIdx, true);
                        score->addNote(c1, nvExtra);
                        score->addNote(c2, nvExtra);
                    }
                    for (const auto& info : notesInfo) {
                        Note* n1 = c1->findNote(info.pitch);
                        Note* n2 = c2->findNote(info.pitch);
                        if (n1) { n1->setTpc1(info.tpc1); n1->setTpc2(info.tpc2); if (info.userVel > 0) n1->setUserVelocity(info.userVel); }
                        if (n2) { n2->setTpc1(info.tpc1); n2->setTpc2(info.tpc2); if (info.userVel > 0) n2->setUserVelocity(info.userVel); }
                        if (n1 && n2) {
                            Tie* midTie = Factory::createTie(n1);
                            midTie->setStartNote(n1); midTie->setEndNote(n2); midTie->setTrack(trk);
                            n1->setTieFor(midTie); n2->setTieBack(midTie); score->undoAddElement(midTie);
                        }
                        if (n2 && info.oldEndNote) {
                            Tie* fwdTie = Factory::createTie(n2);
                            fwdTie->setStartNote(n2); fwdTie->setEndNote(info.oldEndNote); fwdTie->setTrack(trk);
                            n2->setTieFor(fwdTie); info.oldEndNote->setTieBack(fwdTie); score->undoAddElement(fwdTie);
                        }
                    }
                }
            }
        }
    }
}
void MidiRecorder::applyPitchSpelling(
    Score* score,
    staff_idx_t startStaffIdx,
    staff_idx_t endStaffIdx,
    int recordingStartTick,
    int clearEndTick,
    ChromaticSpellingMode spellingMode)
{
    if (!score || startStaffIdx >= score->nstaves()) {
        return;
    }
    endStaffIdx = std::min(endStaffIdx, score->nstaves());

    static constexpr int kAscTpcOffsets[12]  = { 0,  7, 2,  9, 4, -1, 6, 1,  8, 3, -2, 5 };
    static constexpr int kDescTpcOffsets[12] = { 0, -5, 2, -3, 4, -1, 6, 1, -4, 3, -2, 5 };

    struct SoundingEntry {
        int startTick;
        int endTick;
        int pitch;
        staff_idx_t staffIdx;
    };
    std::vector<SoundingEntry> allSounding;
    for (Measure* m = score->tick2measure(Fraction::fromTicks(recordingStartTick));
         m && m->tick().ticks() < clearEndTick;
         m = m->nextMeasure()) {
        for (Segment* s = m->first(SegmentType::ChordRest); s; s = s->next(SegmentType::ChordRest)) {
            int sTick = s->tick().ticks();
            if (sTick < recordingStartTick || sTick >= clearEndTick) continue;
            for (staff_idx_t st = startStaffIdx; st < endStaffIdx; ++st) {
                Staff* stObj = score->staff(st);
                if (!stObj || stObj->isDrumStaff(Fraction::fromTicks(sTick))) continue;
                for (int vIdx = 0; vIdx < static_cast<int>(VOICES); ++vIdx) {
                    EngravingItem* el = s->element(st * VOICES + vIdx);
                    if (el && el->isChord()) {
                        Chord* cr = toChord(el);
                        int cEnd = sTick + cr->actualTicks().ticks();
                        for (Note* cn : cr->notes()) {
                            if (cn) {
                                allSounding.push_back({ sTick, cEnd, cn->pitch(), st });
                            }
                        }
                    }
                }
            }
        }
    }

    auto isMinorForKeyAt = [&](Key activeKey) -> bool {
        int majTpc = key2Tpc(activeKey);
        int minTpc = majTpc + 3;
        int majTonicPc = ((tpc2pitch(majTpc) % 12) + 12) % 12;
        int minTonicPc = ((tpc2pitch(minTpc) % 12) + 12) % 12;
        int majThirdPc = (majTonicPc + 4) % 12;
        int minThirdPc = (minTonicPc + 3) % 12;
        int minLeadingPc = (minTonicPc + 11) % 12;

        int minorScore = 0;
        int majorScore = 0;
        staff_idx_t bassStaff = endStaffIdx - 1;
        Note* firstBassNote = nullptr;
        Note* lastBassNote = nullptr;

        for (Measure* m = score->tick2measure(Fraction::fromTicks(recordingStartTick));
             m && m->tick().ticks() < clearEndTick;
             m = m->nextMeasure()) {
            for (Segment* s = m->first(SegmentType::ChordRest); s; s = s->next(SegmentType::ChordRest)) {
                int sTick = s->tick().ticks();
                if (sTick < recordingStartTick || sTick >= clearEndTick) continue;
                Staff* refSt = score->staff(bassStaff);
                if (refSt && refSt->key(Fraction::fromTicks(sTick)) != activeKey) continue;

                for (staff_idx_t st = startStaffIdx; st < endStaffIdx; ++st) {
                    for (int vIdx = 0; vIdx < static_cast<int>(VOICES); ++vIdx) {
                        EngravingItem* el = s->element(st * VOICES + vIdx);
                        if (el && el->isChord()) {
                            Chord* cr = toChord(el);
                            if (st == bassStaff) {
                                if (Note* lowest = cr->downNote()) {
                                    if (!firstBassNote) firstBassNote = lowest;
                                    lastBassNote = lowest;
                                }
                            }
                            for (Note* fn : cr->notes()) {
                                if (!fn || fn->tieBack()) continue;
                                int pc = ((fn->pitch() % 12) + 12) % 12;
                                if (pc == minTonicPc) minorScore += 3;
                                if (pc == minThirdPc) minorScore += 2;
                                if (int(activeKey) <= 0 && pc == minLeadingPc) minorScore += 3;
                                if (pc == majTonicPc) majorScore += 4;
                                if (pc == majThirdPc) majorScore += 3;
                            }
                        }
                    }
                }
            }
        }
        if (firstBassNote) {
            int fPc = ((firstBassNote->pitch() % 12) + 12) % 12;
            if (fPc == minTonicPc) minorScore += 12;
            if (fPc == majTonicPc) majorScore += 12;
        }
        if (lastBassNote) {
            int lPc = ((lastBassNote->pitch() % 12) + 12) % 12;
            if (lPc == minTonicPc) minorScore += 14;
            if (lPc == majTonicPc) majorScore += 14;
        }
        return minorScore >= majorScore;
    };

    auto verticalChordTpcFor = [&](int targetTick, int targetPitch, Key activeKey, staff_idx_t noteStaff) -> int {
        std::vector<int> pcs;
        for (const auto& se : allSounding) {
            if (se.staffIdx == noteStaff && se.startTick <= targetTick && se.endTick > targetTick) {
                int pc = ((se.pitch % 12) + 12) % 12;
                if (std::find(pcs.begin(), pcs.end(), pc) == pcs.end()) {
                    pcs.push_back(pc);
                }
            }
        }
        // Only borrow harmonic context from other staves when the BASS staff has < 3 notes (e.g. single bass note under RH chord).
        // A single melodic passing/chromatic note in the treble staff should follow melodic voice-leading rules instead!
        // Only borrow harmonic context from other staves when the bass staff has at least 2 distinct pitch classes
        // (never distort a single bass note or pure bass octave like E2+E3 with a single melody note like Bb4).
        if (pcs.size() < 2 || (pcs.size() < 3 && noteStaff == startStaffIdx)) {
            return TPC_INVALID;
        }
        int lookaheadEnd = targetTick + 960;
        if (pcs.size() < 3) {
            for (const auto& se : allSounding) {
                if (se.startTick <= targetTick && se.endTick > targetTick) {
                    lookaheadEnd = std::min(lookaheadEnd, se.endTick);
                    int pc = ((se.pitch % 12) + 12) % 12;
                    if (std::find(pcs.begin(), pcs.end(), pc) == pcs.end()) {
                        pcs.push_back(pc);
                    }
                }
            }
        }
        // If bass note is struck alone (stride / oom-pah texture) before the right-hand chord enters after a rest,
        // include chord tones entering within the same bass note's span (up to 1 quarter note ahead).
        if (pcs.size() < 3 && lookaheadEnd > targetTick) {
            int firstChordTick = -1;
            for (const auto& se : allSounding) {
                if (se.startTick > targetTick && se.startTick < lookaheadEnd) {
                    if (firstChordTick < 0 || se.startTick < firstChordTick) {
                        firstChordTick = se.startTick;
                    }
                }
            }
            if (firstChordTick > targetTick) {
                for (const auto& se : allSounding) {
                    if (se.startTick <= firstChordTick && se.endTick > firstChordTick) {
                        int pc = ((se.pitch % 12) + 12) % 12;
                        if (std::find(pcs.begin(), pcs.end(), pc) == pcs.end()) {
                            pcs.push_back(pc);
                        }
                    }
                }
            }
        }
        if (pcs.size() < 3) {
            return TPC_INVALID;
        }

        int keyCenterTpc = key2Tpc(activeKey);
        int targetPc = ((targetPitch % 12) + 12) % 12;
        int sharpCand = clampEnharmonic(pitch2tpc(targetPitch, Key::C, Prefer::SHARPS), false);
        int flatCand  = clampEnharmonic(pitch2tpc(targetPitch, Key::C, Prefer::FLATS), false);
        if (sharpCand == flatCand) {
            return sharpCand;
        }

        // Check if the bass voice is moving chromatically downward by semitones (e.g. D -> Db -> C or C -> Cb -> Bb):
        // in tonal/jazz harmony, a chromatic downward-resolving bass chord is a tritone sub (Db7, Cb7) -> prefer flats!
        staff_idx_t bassStaff = endStaffIdx - 1;
        int bassPitchAtTick = -1;
        int prevBassPitch = -1;
        int nextBassPitch = -1;
        for (Measure* m = score->tick2measure(Fraction::fromTicks(recordingStartTick));
             m && m->tick().ticks() < clearEndTick;
             m = m->nextMeasure()) {
            for (Segment* s = m->first(SegmentType::ChordRest); s; s = s->next(SegmentType::ChordRest)) {
                int sTick = s->tick().ticks();
                if (sTick < recordingStartTick || sTick >= clearEndTick) continue;
                for (int vIdx = 0; vIdx < static_cast<int>(VOICES); ++vIdx) {
                    EngravingItem* el = s->element(bassStaff * VOICES + vIdx);
                    if (el && el->isChord()) {
                        Note* low = toChord(el)->downNote();
                        if (!low) continue;
                        int bp = low->pitch();
                        int sEnd = sTick + toChord(el)->actualTicks().ticks();
                        if (sEnd <= targetTick) {
                            prevBassPitch = bp;
                        } else if (sTick <= targetTick && sEnd > targetTick) {
                            bassPitchAtTick = bp;
                        } else if (sTick > targetTick && nextBassPitch < 0) {
                            nextBassPitch = bp;
                        }
                    }
                }
            }
        }
        int tritoneSubFlatBonus = 0;
        if (bassPitchAtTick >= 0 && prevBassPitch >= 0 && nextBassPitch >= 0) {
            if ((prevBassPitch - bassPitchAtTick == 1) && (bassPitchAtTick - nextBassPitch == 1)) {
                tritoneSubFlatBonus = 60; // Strongly prefer flat tritone-sub spelling (Db7, Cb7)
            } else if ((bassPitchAtTick - prevBassPitch == 1) && (nextBassPitch - bassPitchAtTick == 1)) {
                tritoneSubFlatBonus = -60; // Strongly prefer sharp ascending-bass spelling (C#dim7, B7)
            }
        }

        auto scoreCandidate = [&](int candTpc) -> int {
            int minTpc = candTpc;
            int maxTpc = candTpc;
            int accidentalPenalty = std::abs(candTpc - keyCenterTpc);
            for (int pc : pcs) {
                if (pc == targetPc) continue;
                int sT = clampEnharmonic(pitch2tpc(60 + pc, Key::C, Prefer::SHARPS), false);
                int fT = clampEnharmonic(pitch2tpc(60 + pc, Key::C, Prefer::FLATS), false);
                if (pc == 11 && std::abs(7 - candTpc) < std::abs(fT - candTpc)) {
                    fT = 7;
                } else if (pc == 4 && std::abs(6 - candTpc) < std::abs(fT - candTpc)) {
                    fT = 6;
                }
                int bestOther = (std::abs(sT - candTpc) <= std::abs(fT - candTpc)) ? sT : fT;
                minTpc = std::min(minTpc, bestOther);
                maxTpc = std::max(maxTpc, bestOther);
            }
            int span = maxTpc - minTpc;
            return span * 10 + accidentalPenalty;
        };

        return (scoreCandidate(sharpCand) <= (scoreCandidate(flatCand) - tritoneSubFlatBonus)) ? sharpCand : flatCand;
    };

    for (staff_idx_t st = startStaffIdx; st < endStaffIdx; ++st) {
        Staff* stObj = score->staff(st);
        if (!stObj || stObj->isDrumStaff(Fraction::fromTicks(recordingStartTick))) {
            continue;
        }
        std::vector<Note*> spelledNotes;
        for (Measure* m = score->tick2measure(Fraction::fromTicks(recordingStartTick));
             m && m->tick().ticks() < clearEndTick;
             m = m->nextMeasure()) {
            for (Segment* s = m->first(SegmentType::ChordRest); s; s = s->next(SegmentType::ChordRest)) {
                int sTick = s->tick().ticks();
                if (sTick < recordingStartTick || sTick >= clearEndTick) continue;
                for (int vIdx = 0; vIdx < static_cast<int>(VOICES); ++vIdx) {
                    EngravingItem* el = s->element(st * VOICES + vIdx);
                    if (el && el->isChord()) {
                        for (Note* n : toChord(el)->notes()) {
                            if (n && !n->tieBack()) {
                                spelledNotes.push_back(n);
                            }
                        }
                    }
                }
            }
        }
        if (spelledNotes.empty()) {
            continue;
        }

        score->spellNotelist(spelledNotes);

        for (size_t i = 0; i < spelledNotes.size(); ++i) {
            Note* n = spelledNotes[i];
            if (!n || !n->chord()) continue;
            Fraction tick = n->chord()->tick();
            Key key = n->staff() ? n->staff()->key(tick) : Key::C;
            int pPitch = n->pitch();

            int nextPitch = -1;
            for (size_t j = i + 1; j < spelledNotes.size(); ++j) {
                if (spelledNotes[j]->chord() && spelledNotes[j]->chord()->tick() > tick) {
                    nextPitch = spelledNotes[j]->pitch();
                    break;
                }
            }
            int prevPitch = -1;
            for (size_t j = i; j > 0; --j) {
                if (spelledNotes[j - 1]->chord() && spelledNotes[j - 1]->chord()->tick() < tick) {
                    prevPitch = spelledNotes[j - 1]->pitch();
                    break;
                }
            }

            bool descending = false;
            if (nextPitch >= 0 && nextPitch != pPitch) {
                descending = (nextPitch < pPitch);
            } else if (prevPitch >= 0 && prevPitch != pPitch) {
                descending = (pPitch < prevPitch);
            }

            if (Chord* cr = n->chord(); cr && cr->notes().size() > 1) {
                int myPc = ((pPitch % 12) + 12) % 12;
                Note* matchingLower = nullptr;
                for (Note* other : cr->notes()) {
                    if (other && other != n && other->pitch() < pPitch && (((other->pitch() % 12) + 12) % 12) == myPc) {
                        matchingLower = other;
                        break;
                    }
                }
                if (matchingLower) {
                    int octTpc = matchingLower->tpc();
                    if (octTpc != n->tpc() && tpcIsValid(octTpc)) {
                        for (Note* tied = n; tied; tied = (tied->tieFor() && tied->tieFor()->endNote()) ? tied->tieFor()->endNote() : nullptr) {
                            tied->setTpc1(octTpc);
                            tied->setTpc2(octTpc);
                        }
                    }
                    continue;
                }
            }

            int chosenTpc = n->tpc();
            bool isStaffAtonal = (n->staff() && n->staff()->keySigEvent(tick).isAtonal());
            int chordTpc = (spellingMode == ChromaticSpellingMode::NoKeyAtonal || (spellingMode == ChromaticSpellingMode::Auto && isStaffAtonal))
                ? TPC_INVALID
                : verticalChordTpcFor(tick.ticks(), pPitch, key, n->staffIdx());
            if (chordTpc != TPC_INVALID) {
                chosenTpc = chordTpc;
            } else if (spellingMode == ChromaticSpellingMode::NoKeyAtonal
                || (spellingMode == ChromaticSpellingMode::Auto && isStaffAtonal)) {
                int rawTpc = pitch2tpc(pPitch, Key::C, descending ? Prefer::FLATS : Prefer::SHARPS);
                chosenTpc = clampEnharmonic(rawTpc, false);
            } else {
                bool isMinorContext = false;
                if (spellingMode == ChromaticSpellingMode::Major) {
                    isMinorContext = false;
                } else if (spellingMode == ChromaticSpellingMode::Minor) {
                    isMinorContext = true;
                } else {
                    isMinorContext = isMinorForKeyAt(key);
                }
                int majTonicTpc = key2Tpc(key);
                int minTonicTpc = majTonicTpc + 3;
                int baseTonicTpc = (isMinorContext && descending) ? minTonicTpc : majTonicTpc;
                int baseTonicPc = ((tpc2pitch(baseTonicTpc) % 12) + 12) % 12;
                int semitoneFromBase = (((pPitch - baseTonicPc) % 12) + 12) % 12;

                int rawTpc = baseTonicTpc + (descending ? kDescTpcOffsets[semitoneFromBase] : kAscTpcOffsets[semitoneFromBase]);
                chosenTpc = clampEnharmonic(rawTpc, false);
            }

            if (chosenTpc != n->tpc() && tpcIsValid(chosenTpc)) {
                Note* tied = n;
                while (tied) {
                    tied->setTpc1(chosenTpc);
                    tied->setTpc2(chosenTpc);
                    tied = (tied->tieFor() && tied->tieFor()->endNote()) ? tied->tieFor()->endNote() : nullptr;
                }
            }
        }
    }
}
} // namespace mu::engraving
