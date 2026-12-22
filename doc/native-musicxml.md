# Native MusicXML support

## Goal

Open a piano score and practice either hand or both with the existing scrolling display, Follow You, playback, looping and scoring. The written score remains the source of truth. No external converter, generated MIDI file, synthetic MIDI tracks or CMidiEvent stream sits between MusicXML and practice or notation. MIDI remains available for physical keyboard input and sound output.

Start with score-partwise MusicXML in .musicxml and .xml files. Add compressed .mxl with the same reader. Keep .mid, .midi and .kar behavior intact. Native MuseScore .mscz needs a separate reader and is outside this first release. Exact page engraving and editing are also outside scope.

## Architecture

    MusicXML or MXL → MusicXmlReader → WrittenScore
                                          ├─ notation and staff display
                                          ├─ expected notes for practice
                                          └─ playback scheduling → sound device

Use a shared traversal of the written measures for display, practice and playback. Each visit references the original measure and notes, including on repeats. Do not serialize an intermediate file or flatten the score into note-on and note-off messages.

- WrittenScore owns parts, measures, staves, voice identifiers, rests, directions and notes. Preserve stable source IDs, printed measure labels, pitch spelling, onset, duration, written type, dots, tuplet ratios, ties and staff separately. Retain written and sounding pitch where they differ.
- Represent musical time as checked rational quarter-note values. Apply divisions in effect at each position. Derive elapsed time from the tempo map at scheduling boundaries. Keep display and practice positions in musical time.
- Treat upper and lower piano staves as default right and left hand assignments. Preserve staff identity when users override hands. Do not infer hands from voice numbers. Flag ambiguous cases such as a single staff or cross-staff passages and allow manual assignment.
- A practice target references all notes starting together. A tied continuation creates no new attack. Preserve simultaneous unisons on both staves even if a single key press satisfies both. Apply hand selection before deduplicating keys.
- Seek and loop by measure visit. Restore tempo, meter, key and active directions at the destination. Release sounding notes and clear stale targets on seek, stop and song change.

## Implementation order

### 1. Prove the data path with one two-staff score

Add a headless CTest target and a small hand-authored fixture with a left-hand note above middle C, a right-hand note below it, a chord and a rest. Capture equivalent existing MIDI behavior in separate regression tests.

Implement WrittenScore and a QXmlStreamReader reader. Parse part-list, attributes, pitch, duration, rest, chord, backup and forward. Track a measure cursor, reuse the preceding onset for chord members and use the furthest voice end for measure extent. Preserve pickup lengths. Report malformed input with part, measure and XML location.

Test exact onsets, staff assignments and separate left, right and both-hand targets without loading CMidiFile or constructing CMidiEvent. This is the first implementation milestone.

### 2. Connect practice, notation and playback

- In Song.h and Song.cpp, let CSong own a loaded score and playback position alongside the existing MIDI loader. Validate a new score before replacing the current song. Bypass midiFileInfo and the MIDI event fan-out for MusicXML.
- In Chord.cpp and TrackList.cpp, supply score-based practice targets and a part/staff selection path. Keep channel and average-pitch heuristics confined to MIDI. Store overrides by source part and staff in Settings.cpp.
- In Score.h and Notation.cpp, accept written notes, rests and measure boundaries directly. Use written durations instead of estimating them from playback length. Reuse existing drawing primitives and document unsupported symbols.
- In Conductor.cpp, separate target matching and scheduling from MIDI queue consumption. Use the score position for Follow You, speed changes, transposition, rewind and looping. Translate to device messages only at sound output.
- Remove reliance on global CMidiFile resolution from shared timing calculations in Bar, Tempo, Chord, Conductor, Notation, Scroll and Draw. Pass song-specific timing explicitly. Test switching between scores and MIDI files with different resolutions.

Acceptance requires opening the fixture, seeing the correct staves, practicing each hand, hearing accompaniment and looping without drift. Verify identical results with device output disabled.

### 3. Cover common piano repertoire

Add ties across measures, multiple voices, divisions changes, tuplets, key and meter changes, tempo directions, dynamics, pedal, simple repeats and numbered endings. Bound repeat traversal. Distinguish printed measure numbers from playback visits. Warn about unsupported playback instructions and reject files whose timing cannot be represented reliably.

Test a pickup followed by a meter change, overlapping voices, repeated measures with different endings, tied notes across loop boundaries and simultaneous unisons. Use expected written positions and practice targets as the oracle.

### 4. Package and expose the feature

Add a maintained ZIP reader for .mxl. Resolve the score through META-INF/container.xml, bound decompression and read in memory. Reject unsafe archive paths and external XML resource loading. Cover malformed archives, missing root files and oversized input.

Centralize supported extensions for QtWindow.cpp and Settings.cpp, covering command-line opening, the file dialog and book discovery. Verify the root element for generic .xml files. Preserve the source path for settings and history. Update CMake and pianobooster.pro, help and sample scores. Test Qt 5 and Qt 6 builds and run MIDI regression tests.

## Estimate and review points

Allow roughly 1–2 developer weeks for the reader and headless targets, 2–4 for interactive integration and 2–4 for repertoire coverage, packaging and regression testing. Revisit after the first playable score. The largest uncertainty is how much MIDI-specific timing and notation logic can be shared without changing existing MIDI behavior.
