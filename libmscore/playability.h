//=============================================================================
//  MuseScore
//  Music Composition & Notation
//
//  This program is free software; you can redistribute it and/or modify
//  it under the terms of the GNU General Public License version 2
//  as published by the Free Software Foundation and appearing in
//  the file LICENCE.GPL
//=============================================================================

#ifndef __PLAYABILITY_H__
#define __PLAYABILITY_H__

//---------------------------------------------------------
//   The playability checker, built in (PLAYABILITY.md): successor of the owner's Playability
//   Checker plugin for MuseScore 3.6. A pass over the score's bowed-string staves judges every
//   chord (playabilityrules.h) and keeps, beside the score, a mark per note and a row per problem.
//   Nothing is written to the score: Note::draw colours a marked notehead the way MuseScore colours
//   notes out of an instrument's range, never when printing, so files stay as MuseScore 3.6 reads
//   and writes them. The pass runs after each layout while the checker is on (Score::doLayoutRange).
//---------------------------------------------------------

#include "fraction.h"

#include <vector>
#include <QColor>
#include <QHash>
#include <QString>
#include <QStringList>

namespace Ms {

class Note;
class Part;
class Score;

enum class PlayMark : char {
      NONE,
      OPEN,             // played on an open string
      OUT_OF_REACH,     // a stretch, or risky: dark yellow, as MuseScore's "out of amateur range"
      IMPOSSIBLE,       // red, as MuseScore's "out of professional range"
      NOTATION          // a notation finding (NOTATION_KINDS): teal; a playability mark wins over it
      };

struct PlayabilityRow {
      int bar { 0 };                // 1-based measure index (not the displayed number), as the plugin
      Fraction tick;
      Fraction tickEnd;
      int track { -1 };
      int grace { -1 };             // -1 the main chord, else its index in graceNotes()
      QString staff;                // the part's long name
      QString staffShort;           // its short name, else an abbreviation of the long name
      QString kind;                 // "stop", "harmonic"
      QString verdict;              // "impossible", "outOfReach", "risky"; "notation" for a NOTATION_KINDS kind
      QString reason;
      QString notes;
      bool error() const { return verdict == "impossible"; }
      bool notation() const { return verdict == "notation"; }
      };

struct PlayabilityResult {
      QHash<const Note*, PlayMark> marks;
      std::vector<PlayabilityRow> rows;
      int open { 0 };
      int playable { 0 };
      int outOfReach { 0 };
      int impossible { 0 };
      int notation { 0 };           // notation rows (counted apart from outOfReach)
      int div { 0 };
      int harmonics { 0 };
      // MuseScore's range colours (PLAYABILITY.md › MuseScore's range colours): per note, the ends of one of the
      // checker's own ranges the note lies inside (RANGE_LOW_INSIDE, RANGE_HIGH_INSIDE). Where a bit is set,
      // Note::draw leaves out MuseScore's colour for that side (noteColor); a note without it keeps MuseScore's
      QHash<const Note*, unsigned char> rangeInside;
      };

class Chord;

//---------------------------------------------------------
//   ChordInfo: one chord for the panel, by the same rules as the pass: the Selected line and the
//   fingerboard (a playable stop, or a natural harmonic's strings and nodes)
//---------------------------------------------------------

struct FingerNote {
      double pitch;
      QString name;
      int string;
      double offset;                // semitones above its open string
      };

struct HarmonicNodeInfo {
      int pitch;
      QString name;
      int num, den;                 // the node's place from the nut
      bool solo;
      };

struct HarmonicOptionInfo {
      int string;
      int partial;
      int sounds;
      QString soundsName;
      bool solo;
      std::vector<HarmonicNodeInfo> nodes;
      };

struct HarmonicNoteInfo {
      int pitch;
      QString name;
      std::vector<HarmonicOptionInfo> options;
      };

// H1: the harp's pedals at a chord, in pedal order D C B | E F G A
struct HarpPedalInfo {
      int letter[7] {};             // the letter of each pedal (0 C … 6 B)
      int setting[7] {};            // -1 up (flat), 0 middle (natural), 1 down (sharp)
      bool changed[7] {};           // changed just before the chord
      };

// P1: one drum at a chord
struct TimpaniDrumInfo {
      QString size;                 // "32″"
      int lo { 0 }, hi { 0 };
      QString range;                // "D2–A2"
      int pitch { -1 };             // its tuning after the chord, -1 none yet
      QString name;
      bool playing { false };       // struck at the chord
      bool retunedHere { false };   // retuned for the chord
      bool hasNext { false };       // its next retune
      QString nextFrom, nextTo;
      double nextSeconds { 0 };
      int nextBar { 0 };
      bool nextShort { false };     // under the 15 s
      };

// K1: one hand at a chord
struct KeyboardHandInfo {
      bool right { true };
      std::vector<int> pitches;     // ascending
      QStringList names;
      bool arpeggio { false };
      };

// B4-B6: one slide position or valve fingering of a brass note (diagrams-spec-brass.md)
struct BrassEntryInfo {
      QString name;                 // "II", "♯IV", "F VI", "E 3"; "1+3", "T2"
      int side { 0 };               // trombone: 0 no attachment, 1 F, 2 E
      int position { 0 };           // trombone: the chart's position number on its side
      bool raised { false };        // a ♯ (shortened) position
      double slot { 0 };            // trombone: 0 = I … 6 = VII on the slide
      int mask { 0 };               // valves: bit 0 valve 1 … bit 4 valve 5, 0x20 the horn's thumb
      bool standard { false };      // the chart's first choice (the horn: on each side)
      bool extra { false };         // an attachment the part does not name, shown as an extra
      bool playable { true };       // the instrument has the valves
      QStringList labels;           // "partial 4", "out of tune", "specialists", …
      };

struct BrassInfo {
      QString instrument;
      QString note;                 // the note, as the chart reads it (written for transposing brass)
      int valves { 0 };             // 3, 4 or 5; 0 a trombone
      bool horn { false };          // F and B♭ sides, thumb T
      bool caution { false };       // no standard entry, or a very low pedal, but a book has it played (dark yellow)
      std::vector<BrassEntryInfo> entries;
      bool hasPrevious { false };   // trombone: the previous note's standard position
      double previousSlot { 0 };
      QString previousName;
      bool noTrueLegato { false };  // B4: slurred, the slide moves with the pitch
      };

struct ChordInfo {
      enum class Kind : char { NONE, STOP, HARMONIC, HARP, TIMPANI, KEYBOARD, SLIDE, VALVES };
      QString text;                 // the Selected line, without "Selected: "
      bool bowedString { false };   // the chord is on a bowed string instrument
      Kind kind { Kind::NONE };     // what the fingerboard shows
      QString instrument;
      std::vector<int> strings;
      QStringList stringNames;
      QString tuning;               // a scordatura in force (strings low to high), else empty
      std::vector<FingerNote> notes;                // STOP
      int stopped { 0 };
      double worst { 0 };
      double position { 0 };
      double reach { 0 };
      std::vector<HarmonicNoteInfo> harmonics;      // HARMONIC
      bool atNode { false };
      HarpPedalInfo harp;                           // HARP
      std::vector<TimpaniDrumInfo> drums;           // TIMPANI
      KeyboardHandInfo hand;                        // KEYBOARD
      BrassInfo brass;                              // SLIDE, VALVES
      QStringList windNotes;        // woodwinds / brass: "<note>: <W2/B1 rule text> (<source>)", every rule it falls under;
                                    // then W5 "<main> tr <upper>" / "<a> ↔ <b>: <rule text> (<source>)"
                                    // then B3 "<entering notes>" / "<from> → <to>: <rule text> (<source>)"
      };

namespace Playability {

// the checker's switches, set from the preferences (mscore/musescore.cpp), like MScore::warnPitchRange
extern bool enabled;                  // the checker runs and marks notes
extern bool openStringMarks;          // open strings are marked (the owner: switchable)
extern QColor openStringColor;        // the owner's choice, 2026-09-27: slate grey #7d8791

const QColor IMPOSSIBLE_COLOR = QColor(Qt::red);
const QColor OUT_OF_REACH_COLOR = QColor(Qt::darkYellow);
const QColor NOTATION_COLOR = QColor(0x00, 0x97, 0xa7);          // teal #0097a7: not red, dark yellow, the open-string grey or a voice colour
bool isNotationKind(const QString& kind);

// the whole pass; always runs (tests call it directly), whatever `enabled` says
PlayabilityResult analyse(Score* score);
// the panel's view of one chord (a grace chord too)
ChordInfo inspect(Chord* chord);
// the chord a selection is about: the first selected note or part of a chord, walking up
Chord* selectedChord(Score* score);
// the staff column's name: the part's short name, else an abbreviation of its long name
QString shortStaffName(const Part* part, const QString& longName, const Fraction& tick);
// Scordatura shown as fingered (Score::scordaturaView): per note on a retuned string, the interval
// from what it sounds to what is written for it, as if the string had its standard tuning:
// { diatonic steps, semitones }. The string: a string number on the note, else a "sul G" / "sul
// IV" text in force, else the pass's own choice (a chord's strings; a single note: the highest
// string it lies on). Harmonics are left as they are.
QHash<const Note*, std::pair<int, int>> scordaturaShifts(Score* score);
// does the score have an accordion part (the panel shows the free-bass switch only then)
bool hasAccordion(Score* score);
// the checker's own mark colour for a note, or an invalid QColor
QColor markColor(const Note* note, bool selected);

// MuseScore's range colours (PLAYABILITY.md › MuseScore's range colours; the owner, 2026-12-22: "just remove MS's own
// range colors where it conflicts with ours"; then "Red only"). Where the checker has its own range for the note's
// instrument and that end of it, and the note lies inside it, MuseScore's red (out of the professional range) becomes
// its amateur dark yellow (the note is outside the amateur range too); the checker's own mark still wins over it. A
// note MuseScore colours dark yellow keeps it. Everywhere else, and with the checker off, MuseScore colours as stock.
// View only, never saved.
constexpr unsigned char RANGE_LOW_INSIDE = 1;         // at or above the checker's low limit for the note
constexpr unsigned char RANGE_HIGH_INSIDE = 2;        // at or below its high limit
// MuseScore's own range colour (stock Note::draw): red outside the instrument's professional range, dark yellow
// outside its amateur range (darker when selected); invalid inside both, with MScore::warnPitchRange off or on a
// drum staff. *low: the note lies below the range (else above)
QColor stockRangeColor(const Note* note, bool selected, bool* low = nullptr);
// the checker is on, MuseScore's colour for the note is the professional-range red, and the checker's own range
// covers that side of the instrument's range with the note inside it: the red is replaced by the amateur dark yellow
bool hidesStockRange(const Note* note);
// the colour Note::draw gives a notehead outside printing: MuseScore's range colour (dark yellow for its red where
// hidesStockRange), the checker's mark over it; invalid: the note's own colour
QColor noteColor(const Note* note, bool selected);

}     // namespace Playability
}     // namespace Ms
#endif
