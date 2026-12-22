# Practicing MuseScore and MusicXML scores

Choose **File → Open** and select a solo piano score in MuseScore (`.mscz`, `.mscx`) or MusicXML (`.musicxml`, `.xml`, `.mxl`) format. You can also pass the file path on the command line. [This short exercise](../tests/piano.musicxml) puts a right-hand chord below the left-hand note so you can check the staff assignments.

## Practice controls

- **Song → Song Details** assigns the first staff to a hand. The other staff follows automatically. Two-staff scores start with staff 1 on the right. A single staff starts on the left for a bass clef and on the right otherwise. Reassigning a staff restarts practice and saves the mapping with the song in the book's `pb.cfg`. The folder must be writable to save it.
- **View → Show Written Notation** adds written note lengths, rests, dots and ties. The default view uses simple note heads. You can switch while playing. Tuplet numbers use the FTGL text renderer.
- Use **Listen**, **Follow You**, **Play Along** and **Rhythm Tapping** as for MIDI songs. Choose the hand to practice and use the mute control to hear the other hand as accompaniment.
- The bar display shows the source measure label and its playback position. Start and loop controls use positions beginning at zero. Each pass through a repeat has its own position. For example, if measures 1 and 2 repeat, the second pass through measure 1 starts at position 2.

## Supported scores

Choose a score with one pitched piano part and one or two staves. For MuseScore 3 and 4, PianoBooster opens the embedded MSCX directly. MuseScore does not need to be installed. On macOS you can also select **Open With → PianoBooster** in Finder. [This MuseScore exercise](../tests/piano.mscx) includes a tied bass note and a triplet.

For MusicXML, use a `score-partwise` document. The reader handles multiple voices, pickup measures, changes in divisions, meter, key and tempo, treble and bass clefs, simple repeats with numbered endings, explicit pedal directions and dynamics. It retains fingering and grace notes in the score. Grace notes do not sound or count toward practice targets. Tied continuations require no new key press. Simultaneous notes on the same key require one key press.

The scrolling view uses PianoBooster's existing staff spacing. It does not reproduce page layout, beaming or all engraving details. Hand assignment applies to a whole staff, including cross-staff passages. Advanced ornaments, nested repeats, navigation jumps, multi-part scores, timewise documents and nested tuplets are outside this release. Check the playback order of complex scores before practicing.

The reader limits XML documents to 32 MiB, accepts positive integer divisions with a shared resolution up to 1,000,000 units per quarter, and supports up to 20 simultaneous notes and rests. It reads the first root file in an MXL container without extracting files to disk.

## Implementation

`MusicXml::load` reads the source through Qt XML and libzip. The written score owns each note. A session tracks visits to measures and references source note IDs at each musical position. For MusicXML, the common denominator for exact musical positions is the least common multiple of 96 and all divisions in the document. MuseScore uses a base of 1920 units per quarter, increased for tuplets. The tempo map converts elapsed time to positions, including across tempo changes.

The conductor gets practice targets from the session and uses the existing chord matcher. The scrolling renderer reads written notes directly. Only the device boundary needs MIDI messages. No converter, temporary score file or intermediate MIDI stream is involved.

See [the build instructions](../BUILD.md#musicxml-tests) for automated reader, practice and rendering checks.
