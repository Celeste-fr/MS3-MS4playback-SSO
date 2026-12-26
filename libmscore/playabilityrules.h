//=============================================================================
//  MuseScore
//  Music Composition & Notation
//
//  This program is free software; you can redistribute it and/or modify
//  it under the terms of the GNU General Public License version 2
//  as published by the Free Software Foundation and appearing in
//  the file LICENCE.GPL
//=============================================================================

#ifndef __PLAYABILITYRULES_H__
#define __PLAYABILITYRULES_H__

//---------------------------------------------------------
//   The playability checker's rules for bowed strings: multiple stops (S1 open strings, S2
//   stops), natural and artificial harmonics (S7, S8), div./unis. texts.
//
//   Ported from the owner's Playability Checker plugin for MuseScore 3.6 (strings/strings.js,
//   strings/harmonics.js, frozen since 2026-09-27); every limit and its source is as there, and
//   the reasons read word for word as the plugin's (its test results are the parity tests,
//   mtest/libmscore/playability). All pitches are SOUNDING MIDI numbers, moved by a note's
//   microtonal part (soundingPitch): a quarter-sharp G3 is 55.5.
//---------------------------------------------------------

#include <map>
#include <vector>
#include <QString>
#include <QStringList>
#include "playabilitywindsdyn.h"

namespace Ms {
namespace Playability {

//---------------------------------------------------------
//   StringInstrument
//
//   strings   sounding MIDI, string I (highest) first; Adler, The Study of Orchestration,
//             3rd ed., p. 9 (Ex 2-1…2-5), p. 44
//   span0     the 1st–4th finger stretch on ONE string, at the nut, in semitones (Forsyth,
//             Orchestration 1914: vn p. 357 fn aug 4th, va p. 391 P4, vc p. 425 M3, cb p. 441
//             whole tone). Used by the fingered tremolo check (S13).
//   crossMax  how much further up the neck the higher string may be stopped than its
//             neighbour, at the nut: Forsyth's interval with the 1st finger on the lower string
//             and the 4th on the next, less the tuning's fifth (vn minor 9th 13 − 7 = 6, va
//             octave 12 − 7 = 5, vc minor 7th 10 − 7 = 3); the bass reuses its whole tone
//             (derived, conservative).
//   requireOpenString  the double bass needs an open string in a stop (Adler p. 11, p. 86)
//   section   a section, not a single player (isSection)
//---------------------------------------------------------

struct StringInstrument {
      QString name;                 // "Violin", "Viola", "Cello", "Double bass"
      std::vector<int> strings;
      QStringList stringNames;      // as a scordatura text spells them; empty: from the pitch
      QString tuning;               // a scordatura in force: its strings, low to high ("F D A E"); else empty
      double span0 { 0 };
      double crossMax { 0 };
      bool requireOpenString { false };
      bool section { false };
      bool fretted { false };       // a guitar (G1-G8): its own harmonic tables; the bowed checks never see it
      bool valid() const { return !strings.empty(); }
      };

// instrumentId: the MusicXML sound id (Instrument::instrumentId(), "strings.violin"); longName:
// the part's or instrument's long name (fallback); program: the arco channel's MIDI program, or -1.
StringInstrument lookup(const QString& instrumentId, const QString& longName, int program);
bool isSection(const QString& instrumentId, const QString& longName, int program);

//---------------------------------------------------------
//   Spelling: names follow the score. A note in the chord is spelled as written (tpc1, the concert
//   spelling); a pitch worked out here (a harmonic's node or sound) takes the spelling of the same
//   pitch class in the chord, else follows the key signature (sharps in sharp keys, flats in flat
//   keys, the plugin's old default in C). A microtonal note is named with its offset in cents.
//---------------------------------------------------------

struct SpelledNote {
      int pitch;
      int tpc;
      double cents;
      };

class Spelling {
      struct Sound { int tpc; int pitch; double cents; };
      std::map<double, Sound> _bySound;
      std::map<int, int> _byPitch;
      std::map<int, int> _byPc;
      int _fifths { 0 };
      bool _set { false };

   public:
      Spelling() {}
      Spelling(const std::vector<SpelledNote>& notes, int fifths);
      QString name(double pitch) const;
      };

// Microtones: within microMinCents(pitch) of the equal-tempered pitch counts as that pitch (a HEJI
// schisma is not a different finger); the temperament never counts (a meantone G# is a G#).
// The smallest pitch change heard at the note's frequency (the owner, 2026-10-04, option A): Wier, Jesteadt & Green
// 1977 (J. Acoust. Soc. Am. 61, 178-184), Table IV, log10 dF = a sqrt(F) + b at 40 dB SL (the paper's moderate
// level, its Fig. 2): a 0.026, b -0.533, pulsed sinusoids, 71 % correct, measured from 200 to 8000 Hz. Outside that
// range the value at its edge (no extrapolation: 5.9 cents for every note under 200 Hz). In cents 3.4 (1000 Hz) to
// 5.9 (200 Hz) over the strings' range; 5 before (a fixed value)
constexpr double MICRO_DL_A = 0.026;
constexpr double MICRO_DL_B = -0.533;
constexpr double MICRO_DL_MIN_HZ = 200.0;
constexpr double MICRO_DL_MAX_HZ = 8000.0;
double microMinCents(int pitch);
double soundingPitch(int pitch, double cents);
QString centsSuffix(double cents, int pitch);
QString tpcName(int tpc, int pitch);
QString plainName(int pitch);                        // no spelling context: C C# D Eb E F F# G Ab A Bb B
QString stringName(int openPitch);                   // "G", never "G3": every open string is a natural
QString stringName(const StringInstrument& in, int index);    // under scordatura as its text spells it
extern const char* const ROMAN[7];
QString roman(int index);

// one decimal, no trailing ".0" (the plugin's fmtReach)
QString fmtReach(double x);

//---------------------------------------------------------
//   S2 multiple stops
//---------------------------------------------------------

enum class Verdict : char { PLAYABLE, OUT_OF_REACH, IMPOSSIBLE };

struct StopResult {
      Verdict verdict { Verdict::PLAYABLE };
      std::vector<int> assign;      // string index per note, -1 for a note with no string
      QString reason;
      double worst { 0 };
      };

// how far the hand reaches with its nearest stopped note `pos` semitones above the open string
double spanAt(double limit, double pos);
double reachAt(const StringInstrument& in, double pos);
int openStringIndex(const StringInstrument& in, double pitch);
// pitches descending
StopResult analyseStop(const StringInstrument& in, const std::vector<double>& pitches);
// "G3 (IV) + A3 (—)": bottom note first
QString describe(const StringInstrument& in, const std::vector<double>& pitches, const StopResult& res, const Spelling& sp);
// S3b: the other basses, tried for a note below the lowest string, or (otherwise) for any chord this one cannot play: the
// lowest string extended to C or a fifth string there (Kennan & Grantham pp. 24-25), a fifth string at B or the lowest
// tuned down to it (Del Mar p. 106; Kennan & Grantham p. 66), a five-string bass's lowest at B flat (Del Mar p. 106).
// The first of them with the best verdict, *needs saying what it is; in itself, *needs empty, when none does better
constexpr int BASS_EXTENSION_C = 24;                // C1
constexpr int BASS_FIFTH_STRING_B = 23;             // B0
constexpr int BASS_LOWEST = 22;                     // Bb0
StringInstrument withBassExtension(const StringInstrument& in, const std::vector<double>& pitches, bool otherwise, QString* needs);
// why no such bass takes the chord although it has each note: two or more of them lie below the bass's lowest string, and
// every one of these basses has a single string that goes lower. Empty otherwise
QString bassLowNotesClash(const StringInstrument& in, const std::vector<double>& pitches);

//---------------------------------------------------------
//   S7 / S8 harmonics
//---------------------------------------------------------

// NOTATION: playable, but written so that the player has to work out how (teal)
enum class HarmonicVerdict : char { OK, NOTATION, RISKY, IMPOSSIBLE };

struct HarmonicNote {
      int pitch;
      bool diamond;                 // a diamond notehead: written at the node
      bool circle;                  // a harmonic circle: written at the sounding pitch
      };

struct HarmonicResult {
      bool harmonic { false };      // false: an ordinary chord
      HarmonicVerdict verdict { HarmonicVerdict::OK };
      QString reason;
      QString detail;
      };

HarmonicResult classifyHarmonic(const StringInstrument& in, const std::vector<HarmonicNote>& list, const Spelling& sp);

// Every way to play one natural harmonic, highest string first. atNode: the written pitch is the
// node (diamond), else the sounding pitch (circle).
struct HarmonicNode {
      int pitch;
      int num;                      // the node's place on the string from the nut: num / den
      int den;
      bool solo;                    // the 2/5 node
      };
struct HarmonicOption {
      int string;
      int partial;
      int sounds;
      bool solo;                    // every node for it is solo only
      std::vector<HarmonicNode> nodes;
      };
std::vector<HarmonicOption> naturalOptions(const StringInstrument& in, int pitch, bool atNode);
// the Selected line for a natural harmonic chord: every string, node and sounding pitch of each
// note; empty when the chord is not a readable natural harmonic. atNode is set.
QString inspectNatural(const StringInstrument& in, const std::vector<HarmonicNote>& list, const Spelling& sp, bool* atNode = nullptr);

//---------------------------------------------------------
//   Bowing (S10–S13)
//---------------------------------------------------------

// S11: how long one slur may last on one bow (decision: orchestration-checker/research/bow-table-decision.md).
// Each source keeps its own unit: seconds, or quarter notes at the score's tempo. A slur is dark yellow
// only when it is longer than EVERY warning source's limit (a warning never falls on what another source
// shows as normal), red only when longer than every red source's limit (a source that calls it impossible).
//   Violin and viola, section: Sevsay p. 10 (12 / 6 / 3 / 1 / 0.5 s for pp p mf f ff) and Wagner p. 30
//     (violins and violas; his safe cases, not ceilings): up to a moderate andante "possible in two bows"
//     over 4 bars (8 quarters) at pp–mf, "a bow for each measure" (4 quarters) at f, ff; "in faster tempos
//     these four measures could be played in one bow" (16 quarters) at pp–mf, "in rapid tempos two bows"
//     (8 quarters) at f, ff. Faster = above ♩ = 72, his printed andante (Fig. I-15): our reading. Never red.
//     Forsyth p. 343 (4 bars at pp in "moderato") and Widor p. 162 (4 bars at ppp) print no tempo and agree with Wagner.
//   Violin and viola, single player: Sevsay p. 10, and 15 s at every tier (not Sevsay's; Flesch p. 64: a spun note
//     "varies between 1 and 15 seconds"; Askenfelt 1986 p. 1011: slowest steady bow about 15 s). Never red.
//   Viola as violin: Sevsay and Forsyth say shorter but print no number (a miss, never a false alarm).
//   Cello (G-VC1, owner 2026-12-22): timed against the violin's own limits (section: Sevsay p. 10 and Wagner p. 30;
//     single player: Sevsay p. 10, and the 15 s of Flesch and Askenfelt above) as a lenient ceiling, never red. No source
//     prints a cello number, but every
//     one puts it at or below the violin's: Sevsay p. 10 ("respectively shorter on the viola, cello and double bass"),
//     Adler p. 20 ("a bit shorter"), Wagner p. 30 ("Violoncello and contrabass bows are shorter"), Del Mar p. 72,
//     Forsyth p. 390 and Widor p. 181 (the same as the violin). So it misses slurs between the true cello limit and the
//     violin's, and never warns on a slur any source calls fine.
//   Double bass section: over 4 s at p (mp), mf, f (Forsyth p. 445: "even in the p the bow must be changed
//     every three or four seconds"; p. 446: at f and mf "still more pressing"); pp, ff: not timed (no source
//     brackets them). The message gives the books' remedy: break up the bowing (Forsyth p. 445) or "change
//     the bow at will" (Adler p. 87; such a text exempts the slur).
//   Single bass: over 4 s at mf, f only. OUR INFERENCE: Forsyth's reason is the bow's shortness, but his
//     passage is about a section; Widor p. 186: at p "the performer is at liberty to change" bow "without
//     attracting undue notice", in a forte "each attack of the bow is distinctly audible"; Blatter p. 68: one
//     performer needs "considerable skill" to change bows unheard.
//   Never red for any bass (owner 2026-11-06, section and single player apart): Blatter p. 68 (a section
//     staggers its bow changes; one player with skill) and Adler p. 87 show such slurs played.
//   A slur whose one note alone is over the limits is a phrase slur (the bow changes inside): not timed.
// Without any dynamic a passage counts as mp (velocity 64, the p tier): MS4's "natural" level, owner 2026-10-11.
struct BowSource {
      const char* cite;                         // "Sevsay p. 10"
      bool quarters;                            // the limit counts quarter notes, not seconds
      std::map<QString, double> perTier;        // a tier the source does not name: no limit from it there
      double fastAbove { 0 };                   // > 0: above this many quarters a minute, fastTier instead
      std::map<QString, double> fastTier;
      double limit(const QString& tier, double bpm) const;   // 0: none
      };
struct BowRules {
      bool valid { false };                     // this instrument's slurs are timed at all
      std::vector<const BowSource*> warn;       // over every one of these: dark yellow
      std::vector<const BowSource*> red;        // over every one of these: red (empty: never red)
      const char* note { nullptr };             // added to the message: how players cope (a source)
      };
BowRules bowRules(const StringInstrument& in);
// No dynamic in force = MS4's "natural" level (Ms4::NATURAL, 0.5 dB above mp), counted as mp:
// MuseScore's mp velocity 64 (owner decision 2026-10-11). Every level lookup falls back to it.
constexpr int NO_DYNAMIC_VELOCITY = 64;

// Dynamics as MuseScore's velocities (verified on 3.6.2): pp 33, p 49, mf 80, f 96, ff 112 …; a
// dynamic that changes after its attack settles at velocity + change (fp 49, sfp 65). Accents (sf,
// sfz, fz, rf, the lone letters) are not a level: -1, as is a text that is no dynamic.
// elVelocity / elChange: a Dynamic's own values, or -1 / 0 for other texts. The printed dynamic decides ("p", "p dolce", "sempre pp"),
// whatever velocity it plays at (an import's p at 38 would count as pp); the velocity only for a Dynamic that prints none.
int dynamicVelocity(const QString& text, int elVelocity, int elChange);
// f or louder: settled velocity 89 and up (Wagner p. 35: mf counts with the softer dynamics)
bool isLoud(double velocity);
// S11 tiers, split halfway between MuseScore's default velocities; mp goes with p
QString dynamicTier(double velocity);
int tierOrder(const QString& tier);
// W2/B1 levels (SPEC-w2b1): soft = the pp tier (pp or softer), p/mp = the p tier, fff = velocity 126
// or more, MuseScore's own fff velocity (owner 2026-10-10)
bool windLevelMatches(WindLevel level, double velocity);

// S10 slurred staccato, SECTIONS only (Wagner p. 35: four to six notes soft, three at f-ff;
// Forsyth p. 344, Sevsay p. 13); soloists: no count limit.
constexpr int GROUP_STACCATO_SOFT = 6;
constexpr int GROUP_STACCATO_LOUD = 3;
// S10 jeté, SECTIONS only: more than 6 notes on one stroke is a warning on every bowed string
// (Sevsay p. 18, Wagner p. 40; the owner's choice, 2026-09-14). A single player's jeté is timed.
constexpr int JETE_MAX = 6;
// S12 (fast double bass runs) dropped 2026-10-13: no source prints a speed or length (owner).

// S13 fingered tremolo ("between notes"): fine on one string within span0 at that position or with
// an open string; out of reach when both notes are stopped on two adjacent strings (Forsyth
// pp. 356-357; Kennan & Grantham p. 63: possible, but weak in effect). When no fingering reaches
// (wider than the hand's stretch across two strings, Forsyth p. 357 fn, pp. 391, 425, 441) also out of reach, never
// impossible: no source gives a maximum interval (Adler p. 30). The pass checks unmeasured tremolos only.
struct TremoloResult {
      Verdict verdict { Verdict::OUT_OF_REACH };
      bool fine { false };
      bool wide { false };          // no fingering on one string or two adjacent strings reaches
      int lower { -1 };             // string indices
      int upper { -1 };
      int interval { 0 };
      };
TremoloResult fingeredTremolo(const StringInstrument& in, int a, int b);
QString intervalName(int semitones);
// "3.8 s": one decimal, as the plugin's fmtSeconds
QString fmtSeconds(double x);

//---------------------------------------------------------
//   Text states: 1 on, 0 off, -1 no keyword
//   div. (Adler p. 12); jeté on (jeté, gettato, ricochet), off by Adler's cancel words (p. 33) or
//   another stroke; pizz. / arco
//---------------------------------------------------------

int jeteState(const QString& text);
// "change bow(s) at will", "free bowing", "bowing ad lib.", "staggered bowing": the players change bow where
// they like (Adler p. 87, for long bass slurs; Forsyth p. 445 "at discretion"), so a slur over it is not timed
bool freeBowText(const QString& text);

//---------------------------------------------------------
//   Scordatura: the strings' tuning. A part's String Data (Staff/Part Properties › Edit String
//   Data, saved in the file) is its tuning; a staff text naming the strings, low to high, after
//   "scord." / "scordatura" ("scord. G D A Eb", "Scordatura: F–D–A–E", octaves optional:
//   "G3 D4 A4 Eb5") retunes from there, and "normal tuning" / "standard tuning" / "accord." /
//   "accordatura" goes back to the String Data (the owner's choice, 2026-09-28). Notes are read at
//   sounding pitch.
//---------------------------------------------------------

struct ScordaturaText {
      bool reset { false };         // back to the String Data
      struct Str { int pc; int octave; QString name; };   // octave -100: not given
      std::vector<Str> strings;     // low to high, as written
      };

// false: the text is not about the tuning
bool scordaturaText(const QString& text, ScordaturaText* out);
// the instrument retuned: a text's strings, each without an octave placed nearest the string it
// replaces; left as it is when the count differs from the instrument's strings
StringInstrument retune(const StringInstrument& in, const ScordaturaText& t);
// from String Data pitches (low to high); the standard tuning when there are none
StringInstrument withStrings(const StringInstrument& in, const std::vector<int>& lowToHigh);
int pizzState(const QString& text);

//---------------------------------------------------------
//   div. state (Adler p. 12): 1 div. on, 0 off (unis.), -1 no keyword
//---------------------------------------------------------

int divState(const QString& text);
// "non div.": 1 (each player plays the multiple stop, Kennan & Grantham p. 31); 0 at "div." or "unis."; -1 neither
int nonDivState(const QString& text);
// a text as a player reads it: a dynamic's SMuFL symbols become their letters, other tags go
QString plainText(const QString& xmlText);

//---------------------------------------------------------
//   H1 harp pedals, H2 harp hands, P1 timpani, K1 keyboard span: the owner's approved spec
//   (diagrams-spec-htk.md, 2026-10-08). Severity: what a book calls impossible is red, what it
//   calls difficult / rare / to avoid is a warning.
//---------------------------------------------------------

// letters: 0 C, 1 D, 2 E, 3 F, 4 G, 5 A, 6 B
struct HarpNote {
      int letter { 0 };
      int alter { 0 };              // -2 … +2
      int octave { 0 };             // the octave of the letter: Cb4 is on the C string of octave 4
      };
HarpNote harpNote(int tpc, int pitch);
// 47 strings, C1 to G7 (Adler p. 90, Ex 4-1): with the pedals Cb1 to G#7
bool harpHasString(const HarpNote& n);
int harpStringIndex(const HarpNote& n);              // 0 = the C1 string; one per letter and octave
// the C and D of octave 1 have no pedal: retuned by hand (Adler p. 90)
bool harpHandTuned(const HarpNote& n);
// the bottom seven strings, C1 to B1 (the string layout, Adler p. 90 Ex 4-1; Blatter p. 256)
bool harpLowestOctave(const HarpNote& n);
// pedal order, left to right: D C B | E F G A; the left foot works D C B (Adler p. 91)
extern const int HARP_PEDAL_ORDER[7];                // letters
bool harpLeftFoot(int letter);
// the key signature's alteration of a letter (fifths: + sharps, - flats)
int keyAlter(int fifths, int letter);
QString letterName(int letter, int alter);           // "Cb", "F#", "D"
// the same pitch on a neighbouring letter, a single accidental at most (Cb = B, F = E#, F# = Gb);
// empty for D, G and A, which have none (Kennan & Grantham p. 279), and for double accidentals
QString harpEnharmonic(int letter, int alter);
// "Cb4", "G4"
QString harpNoteName(const HarpNote& n);
// H1a / H1c: the note as a harp plays it. Unchanged when its spelling has a pedal setting (one sharp or flat at most) and a
// string; else the same pitch on another letter's string (F##4 = G4, B0 = Cb1: Adler p. 90 Ex 4-1), the plainest first;
// unchanged when no string has the pitch
HarpNote harpResolve(const HarpNote& n);
// H1d: a spelling of notes sounding together that gives every letter one setting (the hand-tuned C1 and D1 strings their
// own); the fewest notes respelled. False: none exists (G + Ab + A)
bool harpRespell(const std::vector<HarpNote>& notes, std::vector<HarpNote>* out);
// the same over several moments: a note sounds from moment `from` to moment `to`, and at each moment every pedal has one
// setting; keep: the note's spelling stays. UNDECIDED: the search was cut short
struct HarpSounding { HarpNote note; int from; int to; bool keep; };
enum class HarpRespelling : char { FOUND, NONE, UNDECIDED };
HarpRespelling harpRespellOver(const std::vector<HarpSounding>& notes, std::vector<HarpNote>* out);
// H2: more notes in one hand at once is red (Blatter p. 256, K&G p. 282); a chord wider than a
// 10th in one hand a warning: ten strings, both ends counted (Blatter p. 256, K&G p. 282)
constexpr int HARP_HAND_NOTES = 4;
constexpr int HARP_HAND_STRINGS = 10;

//---------------------------------------------------------
//   P1 timpani: drum ranges (Adler p. 445 Ex 12-24, K&G p. 228 Ex 13.1, Blatter p. 211 Ex 5.4),
//   four drums, a fifth (the 20″ piccolo) only when the part names one; 15 s to retune a drum
//   (Blatter p. 210)
//---------------------------------------------------------

struct TimpaniDrum {
      const char* size;
      int lo, hi;                   // sounding MIDI
      double middle() const { return (lo + hi) / 2.0; }
      };
std::vector<TimpaniDrum> timpaniDrums(bool fifth);   // largest first
constexpr double TIMPANI_RETUNE_SECONDS = 15.0;
// the lowest and highest notes a book prints for any drum, both in brackets in Adler p. 445 Ex 12-24: C2 on the 32″, C4 on
// the 21″ piccolo (Kennan & Grantham p. 228 and Blatter p. 211 give the 20″ to C4). Red only below C2; above C4 dark
// yellow: smaller special drums exist, and no book names their top
constexpr int TIMPANI_LOWEST = 36;                  // C2
constexpr int TIMPANI_HIGHEST = 60;                 // C4
// a text naming a fifth drum: "5 drums", "five timpani", "piccolo timpano", "timpano piccolo"
bool timpaniFifthDrum(const QString& text);

struct TimpaniMoment {
      double start { 0 };           // seconds
      std::vector<int> pitches;     // distinct, ascending
      std::vector<double> ends;     // per pitch: the end of its longest note, seconds
      };
struct TimpaniNotePlan {
      // RANGE: below every drum; LOW: under D2; PICCOLO: over the four drums' A3, no fifth drum named; ABOVE: over C4
      enum class Problem : char { NONE, RANGE, LOW, PICCOLO, ABOVE, TOO_MANY, NO_DRUM, RETUNE };
      int pitch { 0 };
      int drum { -1 };
      Problem problem { Problem::NONE };
      int from { -1 };              // the drum's pitch before a retune, else -1
      double seconds { 0 };         // the time the retune has
      };
struct TimpaniPlan {
      std::vector<std::vector<TimpaniNotePlan>> moments;
      std::vector<std::vector<int>> tuning;          // per moment, per drum after it: pitch or -1
      };
// The planner (K&G p. 228, Blatter p. 211): a pitch goes to a free drum already tuned to it; else
// to a free drum whose range holds it, choosing (1) one that leaves TIMPANI_RETUNE_SECONDS from its
// last note to this one (a drum not yet used always does), (2) one that leaves every pitch still to
// come within TIMPANI_RETUNE_SECONDS a drum of its own with no retune (a look-ahead over the
// passage's pitch set, so F#2 B2 then A2 D3 is played on four drums), (3) a drum not yet used, so a
// tuned drum keeps its tuning, (4) the drum whose middle is nearest the pitch, (5) the larger drum.
// Pitches with fewer drums to choose from are placed first. A drum is free when it has no note
// at this moment and its last note has ended. When that leaves a pitch without a drum, every assignment of the moment's
// pitches to different drums is tried (a drum whose written note still lasts may retune too: a retune with 0 s): the most
// pitches placed, then the fewest retunes under 15 s, the fewest retunes, the nearest middles. NO_DRUM: none places it.
TimpaniPlan planTimpani(const std::vector<TimpaniMoment>& moments, bool fifth);

//---------------------------------------------------------
//   K1 keyboard hand span (Blatter p. 244): more than a 9th a warning, more than a 10th red.
//   Intervals bands are inclusive: a 9th is up to the major 9th (14 semitones), a 10th up to
//   the major 10th (16). Measured in semitones: keys are as wide whatever their spelling.
//---------------------------------------------------------

constexpr int KEYBOARD_NINTH = 14;
constexpr int KEYBOARD_TENTH = 16;                  // more is red, piano and organ (the owner, confirmed 2026-12-24)
constexpr int KEYBOARD_OCTAVE = 12;
// a keyboard with a grand staff: piano, harpsichord, celesta, clavichord, organ, harmonium,
// virginal (not accordions); harp, timpani by their MusicXML id, else the name
bool isKeyboard(const QString& instrumentId, const QString& name);
// A part's name that clearly names another instrument than its id, or a singer ("Snare Drum" or "Tenor" on a trumpet, "Vln 1" on an
// oboe): an import without the instrument's sound takes the first instrument with the part's MIDI program. A name that says nothing
// ("MusicXML Part", "Solo"), that names the instrument too ("Trombone II o Voce"), or a size the instrument has ("Bass" on a tuba) is
// no contradiction
bool nameContradicts(const QString& instrumentId, const QString& name);
// the id of an instrument whose rules are not applied: no table has it, and it is not empty (then the name alone would decide)
const char* const NOT_ITS_INSTRUMENT = "playability.not-its-instrument";
// a name that names an English horn and no oboe ("Oboe II (anche Corno Inglese)" names both)
bool englishHornName(const QString& name);
// a text that gives notes to a hand: 0 right, 1 left, -1 none (PLAYABILITY.md, K1, lists the forms)
int handText(const QString& text);
bool isHarp(const QString& instrumentId, const QString& name);
bool isTimpani(const QString& instrumentId, const QString& name);

//---------------------------------------------------------
//   Accordion, A1-A7 (owner-approved 2026-11-13, revised after the critic review the same day; sources:
//   Blatter 1997 pp. 295-298, Sevsay p. 136; PLAYABILITY.md "Accordion"). Red only where no accordion can play
//   it: A1 outside every model's right-hand keys is the only red. Everything else is dark yellow (A2 a span over
//   a 10th, A3, A5, A6, A7) or a notation row (A4).
//   Pitches are MIDI numbers (C4 = 60); Sevsay's Helmholtz names: c' = C4, 1E = E1.
//---------------------------------------------------------

// A1 right-hand range, read on the key (the written pitch: without ottava lines or an octave clef's sign). Red outside the union of every model
// Sevsay p. 136 gives (piano accordion f-a''' and e-c''''; button accordion a-e'''' and E-c#''''): E2-E7. Dark
// yellow outside the concert piano accordion's 41 keys, f-a''' (Sevsay p. 136; Blatter p. 295, 41 keys: F3-A6 is
// exactly 41 keys)
constexpr int ACCORDION_RH_LO = 40;                 // E2
constexpr int ACCORDION_RH_HI = 100;                // E7
// ... and above E7 up to G7 dark yellow: concert bayans are built with 64 right-hand notes, E to G (the maker Pigini's
// Bayan 58/B De Luxe, https://www.pigini.com/en/?p=3801, read 2026-12-24; the page names no octave: 64 notes from E2 end
// at G7). No book in the studies folder gives them. Red above it
constexpr int ACCORDION_RH_BAYAN_HI = 103;          // G7
constexpr int ACCORDION_RH_CONCERT_LO = 53;         // F3
constexpr int ACCORDION_RH_CONCERT_HI = 93;         // A6
// A2 right-hand span: dark yellow over a 10th, never red. Blatter p. 296: the accordion's keys are a little smaller
// than the piano's, so a 10th is playable; no source gives a span no hand can reach on the accordion. The 10th
// is up to the major 10th, inclusive (KEYBOARD_TENTH, 16 semitones)
constexpr int ACCORDION_SPAN_WARN = KEYBOARD_TENTH;
// A2 / A7 cluster (our definition, after Sevsay p. 136's "cluster chords" among the accordion's effects): 3 or more
// different notes struck at once in the right hand, every neighbouring gap at most 2 semitones; exempt like an
// arpeggio
constexpr int ACCORDION_CLUSTER_NOTES = 3;
constexpr int ACCORDION_CLUSTER_GAP = 2;
// A7 more than this many notes struck at once in the right hand: dark yellow. Derived (five fingers; a thumb can
// take two adjacent keys, so not red); no book gives a number
constexpr int ACCORDION_RH_FINGERS = 5;
// A3 / A4 Stradella bass notation (Blatter p. 297): notes on the bass clef's middle line (D3) and below are single
// bass notes, notes in the third space (E3) and above are chord buttons with a symbol. Compared by diatonic step,
// as written (an Eb3 is in the E space, a D#3 on the D line; an ottava line or an octave clef does not move a note).
// A left-hand note shown in a G clef is not read as a Stradella bass (the convention is the bass clef's). A4 is
// reported once per run of moments, a run ending at a left-hand silence of a whole bar or longer, a chord symbol or
// a section break.
constexpr int ACCORDION_D_LINE_PITCH = 50;          // D3 (with tpc 16, D)
// A3 checks sets of 3 or more pitch classes only: two notes may be a button's chord written short (Blatter p. 296,
// fn. 22: the button's voicing need not concern the orchestrator). Derived
constexpr int ACCORDION_CHORD_MIN_PCS = 3;
// A5 bellows (Blatter p. 298): at full loudness with full chords one stroke sustains about four seconds
constexpr double ACCORDION_BELLOWS_SECONDS = 4.0;
constexpr int ACCORDION_FULL_RH = 3;                // "full chords": derived, 3+ notes sounding in the right hand
// A6 free-bass left hand, dark yellow (Sevsay p. 136, the 185-button combination model's single bass register,
// 1E-c#''': one model's range, the only free-bass range in the sources)
constexpr int ACCORDION_FREE_LO = 28;               // E1
constexpr int ACCORDION_FREE_HI = 85;               // C#6
// the score's switch (a metaTag, saved in the file; "1": every accordion part of the score starts free-bass)
constexpr const char* ACCORDION_FREE_BASS_TAG = "playabilityFreeBass";

// an accordion: MusicXML id keyboard.accordion (MuseScore's "accordion"), else by name (accordion, accordéon,
// acordeón, Akkordeon, akordeon, fisarmonica, bayan, bajan, button accordion, the Cyrillic аккордеон / баян;
// plural too). Bandoneon and concertina are not.
bool isAccordion(const QString& instrumentId, const QString& name);
// a one-staff accordion part named for the bass (bass accordion, Bassakkordeon) is a left hand
bool bassAccordionName(const QString& name);
// a free-bass marking in a part name or a staff text: 1 free bass (free bass / free-bass / freebass / converter /
// melodic bass / M III / MIII / M.III / Manual III / Melodiebass / Einzeltonbass), -1 standard bass (a negation or
// the standard bass named: converter off, no free bass, standard bass, Stradella, M II, Manual II, ... off / aus),
// 0 neither. A negation wins over a free-bass word in the same text ("M II (converter off)" is -1). "Bayan" is
// neither: bayans are built with either bass.
int freeBassText(const QString& text);
// a chord symbol written as staff text on the left-hand staff (Blatter p. 297's M, m, 7, d, dim, and the common
// root-and-quality forms Cm, C7, Cdim, CM, F#m, Bb7, ...). A root letter alone is not one (it may be a section
// letter)
bool chordSymbolText(const QString& text);
// a pitch-class set (bit 0 = C) one Stradella chord button gives (Blatter pp. 296-297; Sevsay p. 136): a major or
// minor triad, a dominant 7th (Blatter p. 297: the button's 7th has no fifth; written with or without it), a
// diminished 7th; or 3+ pitch classes that are a subset of one button's notes, since the button sounds them all:
// a diminished triad (part of the dim7 button, Blatter p. 297 / Sevsay p. 136; also a rootless dominant 7th),
// root + fifth + 7th (part of the dominant 7th as written with its fifth). A triad's 3-note subsets are the triad
// itself. Anything else (a major 7th, an added 6th, ...) is NONE
enum class StradellaChord : char { NONE, MAJOR, MINOR, DOMINANT7, DIMINISHED7 };
StradellaChord stradellaChord(int pitchClassMask);

//---------------------------------------------------------
//   Guitar, G1-G8 (owner-approved 2026-11-23; PLAYABILITY.md "Guitar"). The six-string classical / acoustic
//   guitar, at SOUNDING pitch (MuseScore keeps the sound; the guitar is written an octave higher: Blatter p. 279
//   Ex. 6.18, Sevsay p. 224, Adler p. 102). Red only for what no guitar in the tuning in force can play, and only
//   from STRUCK notes of one player: more notes than strings (G1, not rolled), struck notes that cannot each have a
//   string (G2), a note below the lowest string of a tuning the score states (G3). Everything else is dark yellow
//   (a section staff, a held note, an unstated tuning, an unclear String Data octave). Sources are cited by page only.
//   A guitar is a StringInstrument with fretted set (strings string I first; the String Data or a scordatura
//   text retunes it as for the bowed strings), but it is never one of the bowed strings: lookup() does not know
//   it, so no bowing, divisi, stop or tremolo check reads it (the guitar pass, Pass::checkGuitar, is its own).
//---------------------------------------------------------

constexpr int GUITAR_STRINGS = 6;                   // Blatter pp. 278, 445; Sevsay p. 224; Adler p. 102
// G2: a note may be stopped up to fret 24 (Blatter p. 283, footnote: some guitars have 24 frets, not all; the
// usual 19 frets, Blatter pp. 278, 445, only for G4): red only when no 24-fret guitar has a string for every note
constexpr int GUITAR_MAX_FRET = 24;
// G4: above the highest string as tuned + 20 frets: in standard tuning sounding C6, written C7. Sevsay p. 224 gives the
// concert guitar's top as written b''' or c'''' (sounding C6 = fret 20 of string I); Blatter p. 278 gives 19 frets and
// p. 282 says the top varies, some guitars reach C or a little above. Dark yellow, never red; one row per run of the
// same pitch repeated in a voice (a tremolo)
constexpr int GUITAR_FRETS = 20;
// G5 hand frame: Blatter p. 445's position with one extension. In position I (the index ready at fret 1) the
// hand covers frets 1-4 and the little finger's extension reaches fret 5: the reference is the LENGTH along the
// string from fret 1 to fret 5. Frets follow the 12-TET geometry, so the same length covers more frets higher up
// (spanAt, the violin's hand frame; the string length cancels). Both extensions at once (not possible together,
// Blatter p. 445) would be fret 1 to 6: kept as a constant, not used for red (the owner may want it later)
constexpr double GUITAR_SPAN_POS = 1;               // fret 1
constexpr double GUITAR_SPAN_FRETS = 4;             // to fret 5
constexpr double GUITAR_BOTH_EXT_FRETS = 5;         // to fret 6: both extensions (not used)
// G6: four left-hand fingers (Sevsay p. 225; Blatter p. 445; Adler p. 102); the index may barre (Blatter p. 285;
// Sevsay p. 225: up to six tones with four fingers)
constexpr int GUITAR_FINGERS = 4;
// G8: the fastest artificial harmonics, moving eighths at quarter = about 90 (Blatter p. 283): 1/3 s apart
constexpr double GUITAR_ARTIFICIAL_BPM = 90;
constexpr double GUITAR_ARTIFICIAL_SECONDS = 60.0 / GUITAR_ARTIFICIAL_BPM / 2;

// a six-string classical or acoustic guitar: MusicXML id pluck.guitar.nylon-string, .acoustic or .steel-string,
// pluck.guitar or no id with a guitar name (guitar, guitare, Gitarre, chitarra, guitarra, violão; plurals too; "Steel
// Guitar" is Soundslice's name for the acoustic guitar). Not the bass guitar, 12-string, high-G (Nashville) tuning,
// electric, pedal or lap steel, dobro, Hawaiian, 7- / 11-string, soprano, alto, baritone, contra or terz guitars (out of
// scope: PLAYABILITY.md "Guitar")
bool isGuitar(const QString& instrumentId, const QString& name);
// a guitar section, one staff for several players: a plural name (Guitars, Gitarren, chitarre, guitarras, guitares) or
// "I/II", "1 & 2"; like the bowed sections, a chord one player cannot play is dark yellow (players may divide it)
// unless a "non div." text is in force
bool isSteelNamedGuitar(const QString& id, const QString& name);
bool isGuitarSection(const QString& name);
// an artificial harmonic's touch above the stop: 12, 5, 4 or 3 frets (Blatter p. 283)
bool guitarArtificialTouch(int interval);
// the String Data's lowest string after the octave check: within B1-A2 (window, ours: E2 with drop tunings down to B1
// and a fourth up; MusicXML import can leave a guitar's String Data an octave off). Outside it the strings move by
// octaves into it; a lowest string that no octave brings in (A#1 / Bb1) leaves the part without red from G2 / G3
constexpr int GUITAR_LOW_WINDOW_LO = 35;            // B1
constexpr int GUITAR_LOW_WINDOW_HI = 45;            // A2
// the standard guitar, E4 B3 G3 D3 A2 E2 sounding, string I first (Blatter p. 279 Ex. 6.18; Sevsay p. 224)
StringInstrument guitarInstrument();
// a guitar tuning text, read conservatively: "6=D", "⑥ = D", "(6) = D", several in one text ("6=D 5=G"), "6th string to
// D", "6. Saite nach D", "6ª en Re", solfège (Do Re Mi Fa Sol La Si) and German H; "Drop D"; "Tuning: D A D G B E" (six
// names after the word tuning / Stimmung / afinación / accordatura) and "DADGAD". Out: string number 1-6 and the pitch
// class. False when the text has none, and for a jianpu header (a text with a meter, "1=D 4/4")
// strings: the instrument's string count (the plucked instruments reuse it, PLAYABILITY.md "Mandolin, banjo, ukulele"):
// string numbers 1..strings, and exactly that many names after the tuning word; "Drop D" and DADGAD only for six
bool guitarStringText(const QString& text, std::vector<std::pair<int, int>>* out, int strings = GUITAR_STRINGS);
// those strings retuned, each to the pitch class nearest the reference's string (the String Data's; default: the
// string it replaces), as retune; an exact tritone goes down ("6=Bb" is Bb1, and a later "6=E" E2 again)
StringInstrument retuneGuitarStrings(const StringInstrument& in, const std::vector<std::pair<int, int>>& changes,
                                     const StringInstrument* reference = nullptr);
// G5: how many frets the hand covers from fret `pos` (its lowest stopped fret): the length from fret
// GUITAR_SPAN_POS to GUITAR_SPAN_POS + refFrets, moved along the neck (spanAt)
double guitarSpanAt(double pos, double refFrets = GUITAR_SPAN_FRETS);

struct GuitarFit {
      bool assignable { false };    // G2: every note a string of its own, frets 0-GUITAR_MAX_FRET
      std::vector<int> spanAssign;  // the assignment with the smallest G5 excess
      int lowFret { 0 }, highFret { 0 };      // its stopped notes' lowest and highest frets
      double allowed { 0 };         // guitarSpanAt(lowFret)
      double excess { -1 };         // (highFret - lowFret) - allowed, the smallest over every assignment; <= 0: fits
      std::vector<int> fingerAssign;// the assignment needing the fewest fingers
      int fingers { 0 };            // G6: the fewest over every assignment
      };
// pitches: the notes sounding together (semitones, any order). Tries every assignment of distinct strings (at
// most 6! = 720); open strings are free for G5 and G6
// maxFret: the last fret (GUITAR_MAX_FRET), or -1 for no cap (the plucked instruments: no source gives their frets);
// skipString: a string index no note may take (-1 none; P6, the banjo's string V under a pick)
GuitarFit fitGuitar(const StringInstrument& in, const std::vector<int>& pitches, int maxFret = GUITAR_MAX_FRET,
                    int skipString = -1);
// G6: fingers for one assignment (derived): a finger lies along one fret over a run of neighbouring strings, broken by a
// string played open or stopped lower in between; the index barres any run at the lowest fret (Blatter p. 285: the
// grande barre over the upper five, lower five or all six strings), any other finger three strings or fewer (Blatter
// p. 285: a half barre by one finger over three or fewer strings); one finger per such group
int guitarFingers(const StringInstrument& in, const std::vector<int>& pitches, const std::vector<int>& assign);

//---------------------------------------------------------
//   Organ, O1-O6 and K1 on organ parts (owner-approved 2026-12-22; PLAYABILITY.md "Organ"). No organ red: every
//   number comes from words and counts in the books (Blatter 1997 pp. 264-265, 269; Adler 3rd ed. p. 480; Sevsay
//   p. 247; Kennan & Grantham p. 354). Pitches are the KEY, the written note (MuseScore's pitch less an octave clef's
//   sign, ottava lines left out): the books' ranges are written ranges, and 16' / 8' / 4' stops change the sound,
//   not the key (Blatter p. 269; K&G p. 354). O1-O6 only on parts with pipe-organ evidence (a pedal staff or part, a
//   "Ped." text, the pipe-organ id or name): the generic organ id is also the pop / jazz organ, and a 2-staff
//   "Organ" may be a reed organ, whose compass the books do not give as C2.
//---------------------------------------------------------

// O1: C2, "the lowest written pitch on each organ keyboard" (Blatter p. 269, PDF 284): the low C of an open pipe
// "close to eight feet long". Its octave, C2, is derived (an 8 ft open pipe sounds about 70 Hz; C2 = 65.4 Hz) and the
// four range figures agree (Blatter p. 264, Sevsay p. 247, K&G p. 354, Adler p. 481). Below it: dark yellow, never
// red, since the books give the remedy: write it an octave up with +16' (two octaves: +32') (Adler p. 480)
constexpr int ORGAN_KEY_LO = 36;                    // C2
// O2: a manual's ranks are "of sixty-one pipes" (Blatter p. 264, PDF 279): 61 keys from C2 = C2-C7 (96 - 36 + 1 = 61,
// derived); the figures (Blatter p. 264, Sevsay p. 247, K&G p. 354) agree. Above: dark yellow (+4' moves the sound)
constexpr int ORGAN_MANUAL_HI = 96;                 // C7
// O4: "Standard pedal claviers have 32 notes" (Blatter p. 265 fn, PDF 280): from C2 = C2-G4 (67 - 36 + 1 = 32,
// derived); Blatter p. 264: the pedal "usually" has the written range C2-G4 (Sevsay p. 247's figure agrees). Some
// boards have only 25 notes (same footnote): no check at C4. Above G4: dark yellow
constexpr int ORGAN_PEDAL_HI = 67;                  // G4
// O5 / K1 feet candidates: two feet (derived)
constexpr int ORGAN_FEET = 2;

// an organ part's kind: ORGAN (keyboard.organ, keyboard.organ.pipe; no id and an organ word), ELECTRONIC (Hammond,
// drawbar, rotary, percussive ids or names: K1 as before, no O rows), REED (harmonium, reed organ ids or names: K1
// as before, no O rows), NONE (not an organ: mouth / barrel / street organ, organetto, positive / portative /
// chamber organ, or another id). Ids compare exactly; names is the instrument's and the part's names joined
enum class OrganKind : char { NONE, ORGAN, ELECTRONIC, REED };
OrganKind organKind(const QString& id, const QString& names);
// an organ word (organ, orgue, Orgel, organo, órgano: Blatter p. 264) in a name
bool organWord(const QString& names);
// a name that is no keyboard at all though it says "organ": mouth organ, barrel / street organ, Drehorgel, orgue de
// Barbarie, organetto (isKeyboard leaves them out)
bool notKeyboardOrganName(const QString& names);
// pipe organ / church organ / Kirchenorgel / Pfeifenorgel / grand orgue / orgue à tuyaux: pipe evidence by name
bool pipeOrganName(const QString& names);
// a one-staff pedal part's name: Pedal, Ped., Pedale, Pédale, Pédalier, "Organ Pedal", "Orgel Pedal"
bool organPedalName(const QString& names);
// an organist's text, matched whole (after plainText and trim, case-insensitive): 1 "Ped." / pedal / pedale /
// pedaliter / péd. / pédale (feet from here), -1 "man." / manual / manuale (hands again), -2 "manualiter" (hands
// only), 0 anything else
// ("Ped.: Subbass 16'" is 0: a registration, not the feet's entry)
int organFeetText(const QString& text);
// O5's cluster (as the accordion's A2 / A7): 3 or more notes, every neighbouring gap at most 2 semitones (pitches
// sorted, distinct). Clusters on the pedals: Sevsay pp. 250-251
bool keyCluster(const std::vector<int>& sortedPitches);

//---------------------------------------------------------
//   Mandolin, 5-string banjo, tenor banjo, ukulele, baritone ukulele, P1-P7 (owner-approved 2026-12-22, "option A":
//   banjo and ukulele shipped; PLAYABILITY.md "Mandolin, banjo, ukulele"). At SOUNDING pitch, string I first as the
//   guitar (a StringInstrument with fretted set), the String Data in its physical order (the re-entrant ukulele and
//   the banjo's string V are not sorted). Red only for one player from struck notes: more notes than courses /
//   strings (P1), no string for every note (P2: the mandolin when its octave is settled; banjo / ukulele only in a
//   stated tuning), below the lowest string of a stated tuning (P3). Everything else dark yellow or teal.
//---------------------------------------------------------

enum class Fretted : char { NONE, MANDOLIN, BANJO5, TENOR_BANJO, UKULELE, BARITONE_UKE };
// MuseScore's templates for one id, as instruments.xml gives them (String Data order, sounding pitch); the first is
// the one pre-3.6 files and MusicXML imports get (updateInstrumentId, instrument.cpp)
struct FrettedTemplate {
      const char* name;
      std::vector<int> strings;
      };
const std::vector<FrettedTemplate>& frettedTemplates(const QString& id);
// the kind: exact ids pluck.mandolin, pluck.banjo, pluck.banjo.tenor, pluck.ukulele, pluck.ukulele.tenor (the
// baritone by its template, see frettedTemplateFor), else (no id) a whole-word name: mandolin, mandoline, mandolino,
// mandolina (Blatter p. 288); banjo, bangio (p. 290); tenor banjo, banjo ténor, Tenorbanjo, banjo tenore (p. 291);
// ukulele, ukulélé, uke (p. 289). Exclusions first: mandola, octave mandolin, mandocello, mandolone, banjolin,
// banjo-mandolin, banjolele, banjo-ukulele, banjitar, guitar-banjo, 6-string / plectrum banjo, 6- / 8-string ukulele,
// taropatch, guitalele, guitarlele, timple, tiple, lute, bouzouki, balalaika, oud (no source gives their compass)
Fretted frettedKind(const QString& id, const QString& names);
// the id whose templates a part of that kind uses when it has none (a name-only part)
QString frettedDefaultId(Fretted k);
// the template a name word picks (baritone, low G, Irish), else -1
int frettedTemplateByName(const QString& id, const QString& names);
// the String Data's octave window: the chosen template's lowest string +- 5, inclusive (a minor 7th wide, as the
// guitar's B1-A2 = E2 +- 5)
constexpr int FRETTED_WINDOW = 5;
// P1: courses / strings, one pitch per course (derived). Mandolin: four courses of identical pairs (Blatter p. 288,
// K&G p. 353, Sevsay p. 226); tenor banjo "only four strings" (Blatter p. 291); ukulele and baritone "4-string"
// (Blatter p. 289); the 5-string banjo five only when its name says so (Blatter pp. 290-291), else dark yellow above
// the String Data's count (Sevsay p. 227: banjos have 4 to 9 strings)
constexpr int MANDOLIN_COURSES = 4;
constexpr int TENOR_BANJO_STRINGS = 4;
constexpr int UKULELE_STRINGS = 4;
constexpr int FIVE_STRING_BANJO = 5;
// P4 tops (dark yellow above), from the highest open string as tuned:
// mandolin A6 = E5 + 17 (Sevsay p. 226, Adler p. 104; the owner confirmed the reading 2026-12-22)
constexpr int MANDOLIN_TOP = 93;
// banjo (both kinds): "the ranges of the individual strings are a major ninth above the open string" (Blatter p. 291,
// Adler p. 107): + 14
constexpr int BANJO_STRING_RANGE = 14;
// ukulele: one octave per string (Blatter Ex. 6.29; the owner confirmed the reading 2026-12-22): + 12
constexpr int UKULELE_STRING_RANGE = 12;
// baritone ukulele: "12 to 18 frets" (Blatter p. 289): + 18
constexpr int BARITONE_UKE_FRETS = 18;
// the P4 top for the strings as tuned (sounding)
int frettedTop(Fretted k, const std::vector<int>& strings);
// P4 is shipped for the mandolin; for banjo / ukulele only after a clean sweep (the plan's gate): see the definition
bool frettedTopShipped(Fretted k);
// P5 (the mandolin's stop reach) shipped: after the mandolin sweep, see the definition
bool mandolinReachShipped();
// a plucked section, one staff for several players: a plural name (Mandolins, Mandolini, Mandolinen, Banjos,
// Ukuleles) or "I/II", "1 & 2"
bool isPluckedSection(const QString& names);
// a numbered mandolin part ("Mandolin I", "1st Mandolin", "Mandolino 2"): a section when the score has a mandolin
// orchestra (two or more mandolin parts, or a mandola / mandocello part); the Pass decides
bool numberedMandolinName(const QString& names);
// a mandola / mandocello part's name (a mandolin orchestra's other members)
bool mandolinFamilyName(const QString& names);
// P6: a pick in force: 1 for "plectrum", "pick", "plettro", "Plektrum", "médiator" (whole words; Sevsay p. 227: the high
// g string cannot be used with a plectrum), -1 for fingers again ("fingers", "fingerstyle", "finger picking", "senza
// plettro", "no pick", "ohne Plektrum"), 0 neither
int pickText(const QString& text);
// P5: the mandolin's stop reach (Blatter p. 289: chords "following the cautions given for such writing on the violin").
// Over every assignment of distinct courses (crossings allowed), the violin's stretch |fret a - fret b| only between
// stopped notes on NEIGHBOURING courses (open strings free), against reachAt(violin, the lowest stopped fret). over:
// every assignment is over the reach (2+ stopped notes); best: the assignment with the smallest excess
struct MandolinReach {
      bool any { false };           // an assignment exists
      bool over { false };
      std::vector<int> assign;
      double worst { 0 };           // its largest neighbouring stretch (frets)
      double allowed { 0 };         // reachAt(violin, its position)
      int position { 0 };           // its lowest stopped fret
      };
MandolinReach mandolinReach(const StringInstrument& in, const std::vector<int>& pitches);

//---------------------------------------------------------
//   Range bands for MuseScore's range colours (the owner, 2026-12-22: "just remove MS's own range colors where it
//   conflicts with ours"). One place for every band the organ and plucked checks use; checkOrgan / checkPlucked set
//   PlayabilityResult::rangeInside from these, only while the part's first instrument is in force. lo / hi: the first
//   and last pitch inside, inclusive; -1 = no limit of ours on that side (MuseScore's colour stays). written: the band
//   is on the key (pitch() less the octave clef's sign, ottava left out), else on the sound (ppitch()). checkOrgan /
//   checkPlucked use exactly these limits (O1, O2, O4, P3, P4).
//---------------------------------------------------------

struct RangeBand {
      int lo { -1 };
      int hi { -1 };
      bool written { false };
      };
// organ (pipe evidence only; electronic organs and harmoniums have no band: no source gives a compass): a manual
// C2-C7, the pedal C2-G4, written keys (O1, O2, O4)
RangeBand organRangeBand(bool pedal);
// plucked: the lowest string as tuned (P3) to frettedTop (P4, only when shipped and the String Data's octave is
// settled), sounding
RangeBand pluckedRangeBand(Fretted k, const std::vector<int>& strings, bool settled);

//---------------------------------------------------------
//   B4-B6 trombone slide, valve brass fingerings: the owner's approved spec (diagrams-spec-brass.md,
//   2026-10-08). The lists come from Blatter's charts (playabilitybrass.h, generated): trombone
//   pp. 469-470, valved brass pp. 463-468, horn pp. 461-462; where a chart covers a note its entries
//   are the list, in printed order, the first the standard one. Outside a chart's range the list is
//   derived: partials 2-16 (Adler p. 299, BR1) of each valve combination's or position's fundamental,
//   valve steps 2 / 1 / 3 semitones (Adler p. 303, Blatter p. 459), the 4th valve a perfect 4th (the chart's +4 row
//   bears it out); no 7th partial on valve brass (Blatter p. 459, BR8).
//---------------------------------------------------------

enum class Brass : char { NONE, TENOR_TROMBONE, BASS_TROMBONE, ALTO_TROMBONE, CONTRABASS_TROMBONE,
      HORN, TRUMPET, EUPHONIUM, BARITONE, F_TUBA, EB_TUBA, CC_TUBA, BBB_TUBA };
// by the MusicXML id (brass.trombone…, brass.french-horn, brass.trumpet…, brass.cornet…,
// brass.flugelhorn, brass.euphonium, brass.baritone-horn, brass.tuba…), else the name; a tuba's key
// from its name (generic: BB-flat, MuseScore's tuba range starting on that fundamental)
Brass brassType(const QString& instrumentId, const QString& name);
bool isTrombone(Brass b);
QString brassName(Brass b);

constexpr int VALVE_STEP[4] = { 2, 1, 3, 5 };       // valves 1-4, semitones; the 5th's is not known
constexpr int BRASS_PARTIAL_LO = 2;                 // derived lists (BR1)
constexpr int BRASS_PARTIAL_HI = 16;
constexpr int BRASS_SPECIALIST = 9;                 // partials 9 and up (Blatter p. 458, BR4)
bool outOfTunePartial(int n);                       // 7, 11, 13, 14 (Adler p. 299, BR2)
// the harmonic n whose 12 log2 n lies within half a semitone of the interval; 0 none
int partialOf(int semitones);
// a raised (♯) slide position: the partial just under the note, by less than a semitone
int raisedPartialOf(int semitones);

// a text naming a trombone attachment ("F attachment", "F trigger", "with F", "E attachment"):
// bit 1 F, bit 2 E
int brassAttachments(const QString& text);
// the text says the trombone has no F attachment ("without F attachment", "no F trigger", "without attachment"). partName: a
// name of the part, read anywhere in it but not after "or", "and" or "if"; else a text on the staff, which must say this
// and nothing else, and of an attachment: a trigger or valve there is a playing instruction
bool brassNoAttachment(const QString& text, bool partName);
constexpr int ATTACH_F = 1;
constexpr int ATTACH_E = 2;
// a text naming the valves ("4 valves", "five-valve"): their count, else 0
int brassValveText(const QString& text);
// the valves assumed without a text: trumpet group 3 (Adler p. 335; Sevsay p. 94), euphonium 4
// (Adler p. 354; Sevsay p. 109), baritone 3 (Sevsay p. 109), tubas 4 (Sevsay p. 109; Kennan &
// Grantham, tuba section), horn 3 and the thumb
int brassValves(Brass b);
// whether partials 9-16 are labelled "specialists": not on horn and tubas, whose players reach the
// 16th partial (Blatter p. 458, BR4); unnamed there (trombones, euphonium, baritone): the usual 1-8
bool brassSpecialists(Brass b);

struct BrassEntry {
      // a slide position
      int side { 0 };               // 0 no attachment, 1 F, 2 E
      int position { 0 };           // as Blatter numbers it, 1-7
      bool raised { false };
      // a fingering
      int mask { 0 };               // bit 0 valve 1 … bit 4 valve 5; 0x20 the horn's thumb
      int chartRow { -1 };          // 0 the 3-valve row, 1 +4, 2 +5; -1 derived or the horn
      // both
      int partial { 0 };            // 0 not known (5th valve)
      bool pedal { false };         // the chart's pedal bracket, or partial 1
      bool extra { false };         // an attachment the part doesn't name (tenor's F)
      bool playable { true };       // with the instrument's valves
      bool derived { false };
      QString name;                 // "II", "♯IV", "F VI", "E 3"; "0", "1+3", "T2+3"
      QStringList labels;
      double slot() const;          // on the slide: 0 = I … 6 = VII, a raised position a little toward I
      };

// B6 lists: sounding pitch for trombones, tubas, euphonium and baritone; written for the trumpet
// group (any key) and the horn (as in F)
std::vector<BrassEntry> slideEntries(Brass b, int attachments, int pitch);
std::vector<BrassEntry> valveEntries(Brass b, int valves, int pitch);
std::vector<BrassEntry> brassEntries(Brass b, int attachments, int valves, int pitch);
// the pitch the lists are read at
int brassChartPitch(Brass b, int sounding, int transposeChromatic);
constexpr int TRUMPET_BFLAT = -2;                   // written to sounding
// the transposition a trumpet part's note is read with: the part's own (written pitch on a trumpet of its key), or the B-flat
// trumpet's (-2) for a trumpet in F, E, E♭, D, A, ... when only that has a fingering: parts for the old keys are played on
// today's B-flat trumpet, and their own large trumpets reach lower than the chart (Sevsay pp. 101-102). In C and B-flat, the
// piccolo and other brass: the part's own
int brassReadAs(Brass b, bool piccolo, int valves, int sounding, int transposeChromatic);
QString slidePositionName(int side, int position, bool raised);
QString fingeringName(int mask);
// B6 dark yellow: why a note the lists have no standard entry for (or only a deep pedal) is still played, by a book:
// above the 16th partial, a second valve or a four-valve model the part does not name, the low pedals. Empty: judge by the
// lists alone (no standard entry: red). pitch: as the lists read it (brassChartPitch); entries: the lists at it
// noAttachment: the part says it has none (brassNoAttachment): the tenor trombone's B1-E♭2 stay red
QString brassCaution(Brass b, bool piccolo, bool valvesStated, int pitch, const std::vector<BrassEntry>& entries, bool noAttachment = false);
constexpr int BASS_TROMBONE_LOWEST = 22;            // B♭0 (Sevsay p. 106: the lowest pedal, F and G♭ attachments, position V)
// a piccolo trumpet, by its id or name (within Brass::TRUMPET)
bool isPiccoloTrumpet(const QString& instrumentId, const QString& name);
// B5: a glissando between two sounding pitches: 0 fine, 1 dark yellow: on the pedal partial, or not one slide movement (wider
// than a tritone, no shared partial, or one only with an F attachment the part does not name; never red, the owner,
// 2026-12-24); why in *reason
int slideGlissando(Brass b, int attachments, int from, int to, QString* reason);
constexpr int GLISSANDO_MAX = 6;                    // a tritone (Adler p. 347, TB17)

// G7 ledger lines (SPEC-g7g8, owner-approved 2026-10-11), counted from the note's displayed staff line on
// 5-line pitched staves, the way Chord::addLedgerLines draws them
// (the double-bass rule, 3 or more -> a clef change, is replaced by C1-CLEF-CHANGE below, SPEC-c1c3)
constexpr int LEDGER_OTTAVA_MAX = 4;                // pitched instruments not in C1_MULTI_CLEF_IDS: more than 4, 8va / 15ma / 8vb (Adler p. 767)
// G8: "div." / "div" / "divisi" as a whole word in a wind or brass staff's text (Adler p. 179)
constexpr const char* WIND_DIVISI_WORDS = "\\b(div|divisi)\\b";

//---------------------------------------------------------
//   N1 uncancelled techniques, N2 shared-staff accidentals, T1-T4 (SPEC-n1n2t, owner-approved 2026-10-11).
//   Word lists: case-insensitive regexes matched as whole words (the pass wraps each list in
//   (?<!\w)(?:...)(?!\w)); only the spellings in research/n1n2-notes.md and t1-t4-notes.md.
//---------------------------------------------------------

// N1 "ord." family: cancels non vibrato, special pizzicati, col legno, sul ponticello, sul tasto
// (Adler p. 33, p. 171; Kennan & Grantham p. 66; Sevsay p. 122; Blatter pp. 37-38)
constexpr const char* N1_ORD_WORDS = "ord\\.?|ordinario|modo\\s+ordinario|normale|normal|naturale|natural|nat\\.|naturel|ordinaire|"
                                     "natürlich|ordinary|gewöhnlich";
// senza / non vibrato -> con vibrato, normale, ord. (Adler p. 171; Kennan & Grantham p. 66; Sevsay pp. 32, 122; Blatter p. 40)
constexpr const char* N1_VIB_ON = "senza\\s+vibrato|non\\s+vibrato|senza\\s+vib\\.|non\\s+vib\\.|kein\\s+vib\\.|white\\s+tone";
constexpr const char* N1_VIB_OFF = "con\\s+vibrato|con\\s+vib\\.|mit\\s+vib\\.|normal\\s+vibrato";
// strings con sordino -> senza sordino (Kennan & Grantham p. 64; Sevsay p. 47; Blatter p. 36)
constexpr const char* N1_STR_MUTE_ON = "con\\s+(?:la\\s+)?sord(?:ino|ina|\\.)|with\\s+(?:a\\s+)?mutes?|mutes?\\s+on|muted|"
                                       "mit\\s+dämpfer|avec\\s+sourdine|put\\s+on\\s+mutes";
constexpr const char* N1_STR_MUTE_OFF = "senza\\s+sord(?:ino|ina|\\.)|without\\s+(?:a\\s+)?mutes?|mutes?\\s+off|ohne\\s+dämpfer|"
                                        "sans\\s+sourdine|sin\\s+sordina|take\\s+off\\s+mutes";
// brass con sordino / mute -> senza sordino, open; trumpets: "gestopft" = muted, "offen" = mute off
// (Adler pp. 322, 333-334; Kennan & Grantham p. 133; Blatter p. 143)
constexpr const char* N1_BRASS_MUTE_ON = "con\\s+sord(?:ino|ina|\\.)|with\\s+mute|muted|mit\\s+dämpfer|gedämpft|"
                                         "avec\\s+sourdine|sourdine";
constexpr const char* N1_TRUMPET_MUTE_ON = "gestopft";
constexpr const char* N1_BRASS_MUTE_OFF = "senza\\s+sord(?:ino|ina|\\.)|open|offen|ouvert|without\\s+mute|remove\\s+mute|"
                                          "enlever\\s+la\\s+sourdine|ôter\\s+la\\s+sourdine|dämpfer\\s+weg|dämpfer\\s+absetzen|"
                                          "togliere\\s+la\\s+sordina|via\\s+sordina|quitar\\s+la\\s+sordina|sans\\s+sourdine|"
                                          "keine\\s+dämpfer|ohne\\s+dämpfer|sin\\s+sordina";
// pizz. -> arco: the strings pass's pizzState (Adler p. 34; Kennan & Grantham p. 8; Sevsay p. 41; Blatter p. 27; Jacob p. 16)
// special pizzicati -> arco, ord. (Kennan & Grantham p. 66: snap, nail, plectrum, pinch, buzz, guitar pizz.,
// pizz. tremolo / glissando / behind the bridge)
constexpr const char* N1_SPECIAL_PIZZ_ON = "(?:snap|bart[oó]k|nail|plectrum|pinch|buzz|guitar)\\s+pizz(?:\\.|icato)?|"
                                           "pizz(?:\\.|icato)?\\s+(?:trem(?:olo|\\.)|gliss(?:ando|\\.)|behind\\s+the\\s+bridge)";
constexpr const char* N1_SPECIAL_PIZZ_OFF = "arco";
// col legno, sul ponticello, sul tasto -> ord. (Adler p. 33; Blatter pp. 37-38; col legno also Sevsay p. 41)
constexpr const char* N1_COL_LEGNO_ON = "col\\s+legno(?:\\s+(?:battuto|tratto))?";
constexpr const char* N1_PONT_ON = "sul\\s+pont(?:icello|\\.)";
constexpr const char* N1_TASTO_ON = "sul\\s+tasto";
// horn stopped (the word) -> open (Adler p. 323; Kennan & Grantham p. 134 names bouché too)
constexpr const char* N1_HORN_STOP_ON = "stopped|gestopft|chiuso|bouché";
constexpr const char* N1_HORN_STOP_OFF = "open|offen|aperto";

// flutter-tongue (owner 2026-10-11, the tied case only): a flutter-tongued note (single-note tremolo strokes
// under a flutter text) tied into a note without strokes needs ord. / nat. / norm. at the plain note
// (Gould, Behind Bars p. 247; cancel words p. 495)
constexpr const char* N1_FLUTTER_ON = "flz\\.?|flt\\.|frull\\.|flatterzunge|frullato|flutter[-\\s]?tongu(?:e|ed|ing)";
constexpr const char* N1_FLUTTER_OFF = "ord\\.|nat\\.|norm\\.|ordinario|modo\\s+ordinario|normale|naturale";

// T1 horn stopped notes: written pitch (as in F) below G♭3 needs a stopping mute (Kennan & Grantham p. 134)
constexpr int STOPPED_HORN_LOW = 54;                // written G♭3: lower is marked
constexpr const char* T1_STOPPING_MUTE_ON = "stopping\\s+mute|stopfdämpfer";
constexpr const char* T1_STOPPING_MUTE_OFF = "open|offen|aperto|senza\\s+sord(?:ino|ina|\\.)";
// T2 left-hand pizzicato: sections on open strings only (Kennan & Grantham p. 9); a soloist's run of
// left-hand pizz. notes spans at most a perfect 4th (Sevsay p. 42; Adler p. 35 Ex 2-56)
constexpr int LH_PIZZ_RUN_MAX = 5;                  // semitones, a perfect 4th
// T4 flutter-tongue on double reeds (Adler p. 174; Kennan & Grantham p. 109; Sevsay p. 121; Blatter p. 80)
constexpr const char* T4_FLUTTER_WORDS = "flz\\.?|flatterzunge|flatterz\\.|flutter[-\\s]?tongu(?:e|ed|ing)|frullato|fltg\\.?";

//---------------------------------------------------------
//   R1 mallet chords, R2 clarinet key choice, R3 string glissando, R4 vocal notation (SPEC-r1r4,
//   owner-approved 2026-10-11; research/r1r2-notes.md, r3r4-notes.md). Every row "risky".
//---------------------------------------------------------

// R1 marimba, vibraphone, xylophone, glockenspiel (instrument ids; else the name when there is no id)
constexpr const char* R1_MALLET_IDS = "^pitched-percussion\\.(marimba|vibraphone|xylophone|glockenspiel)(\\.|$)";
constexpr const char* R1_MALLET_NAMES = "marimba|vibraphone|xylophone|glockenspiel";
// R1-COUNT: more than 4 notes struck at one onset, one player, two mallets per hand
// (Adler pp. 437-441; Blatter pp. 200, 204; Kennan & Grantham pp. 235-241; Sevsay pp. 147-153)
constexpr int R1_MAX_NOTES = 4;
constexpr int R1_MAX_PER_HAND = 2;
// R1-SPAN: one hand's two mallets at most an octave apart (Kennan & Grantham p. 238; Sevsay p. 147)
constexpr int R1_HAND_SPAN_MAX = 12;                // semitones; more is marked

// R2 written key signature of a transposing part (Kennan & Grantham pp. 89-90, 118, 209; Gould p. 252)
constexpr int R2_BB_TO_A_SHARPS = 5;                // B♭ clarinet: 5+ sharps -> A clarinet (K&G pp. 89-90)
constexpr int R2_BB_TO_A_FLATS = 6;                 // B♭ clarinet: 6+ flats -> A clarinet (K&G pp. 118, 209)
constexpr int R2_A_TO_BB = 6;                       // A clarinet: 6+ sharps or flats -> B♭ clarinet (K&G p. 90)
constexpr int R2_RESPELL_7 = 7;                     // 7 sharps / flats -> the 5-accidental key (Gould p. 252; K&G p. 90)
constexpr int R2_RESPELL_6 = 6;                     // 6 on the wrong side for the instrument's key (Gould p. 252)

// R3 string indications (Gould p. 394; Adler p. 54): "sul" + a note letter, or a roman numeral I-IV
// leading the text ("IV", "II sempre"). The research notes list no German or Italian string names.
constexpr const char* R3_STRING_LETTER = "\\bsul(?:la)?\\s+(?:the\\s+)?([A-G])(?![A-Za-z])";
constexpr const char* R3_STRING_ROMAN = "^(IV|I{1,3})(?![A-Za-z])";

// R4 voice staves: MusicXML ids voice.* (not the kazoo); tenor: voice.tenor (Gould p. 433: treble 8vb)
constexpr const char* R4_VOICE_IDS = "^voice\\.(?!kazoo)";
constexpr const char* R4_VOICE_NAMES = "\\b(voice|choir|chorus|soprano|mezzo|alto|contralto|countertenor|tenor|baritone|bass)\\b";
constexpr const char* R4_TENOR_ID = "voice.tenor";
// R5 tessitura (Blatter p. 380; central pitches Blatter pp. 314-319, sounding, as printed): most of the sung time within a
// perfect 5th either side of the voice's central pitch; under R5_MIN_SHARE the notes outside are marked
// R6 choir ranges (owner 2026-11-07: a choir part only, dark yellow; readings confirmed on
// https://claude.ai/artifact/2H5chNkg7aXNtftHvQ7ptp): a note of a choir part (isChoirName) outside EVERY source's
// chorus range for its voice. Kennan & Grantham p. 393 (chorus chart, the open "possible" notes; p. 394:
// professional choirs may use the full range, church and civic choirs the practical one) and Blatter's choir charts
// (Ex. 7.17a/b, 7.19, 7.20b, 7.22, 7.24, 7.26; white range and black notes). Sounding pitches.
struct ChoirRange { const char* id; int lo, loTpc, hi, hiTpc; const char* voice; const char* sources; };
constexpr ChoirRange R6_RANGES[] = {
      { "voice.soprano",       58, 12, 81, 17, "soprano",  "Kennan & Grantham p. 393; Blatter Ex. 7.17" },     // Bb3 (Blatter 7.17b) - A5
      { "voice.mezzo-soprano", 57, 17, 74, 16, "mezzo",    "Blatter Ex. 7.19" },                               // A3 - D5
      { "voice.alto",          54, 20, 74, 16, "alto",     "Kennan & Grantham p. 393; Blatter Ex. 7.20b" },    // F#3 - D5
      { "voice.tenor",         46, 12, 69, 17, "tenor",    "Kennan & Grantham p. 393; Blatter Ex. 7.22" },     // Bb2 (Blatter) - A4
      { "voice.baritone",      43, 15, 65, 13, "baritone", "Blatter Ex. 7.24" },                               // G2 - F4
      { "voice.bass",          38, 16, 62, 16, "bass",     "Kennan & Grantham p. 393; Blatter Ex. 7.26" } };   // D2 (Blatter) - D4
// a name folded for the word tests: lower case, diacritics dropped (G-NAME: "Ténors" = "tenors"; "œ" kept)
QString foldName(const QString& name);
// a choir part: a plural voice name (Sopranos, Altos, Tenors, Basses, Soprani, Bassi ...) or Choir / Chorus / Coro / Chor
bool isChoirName(const QString& name);
// a voice word of a name: where it starts, the voice's id (R6_RANGES / R5_CENTRES), its rank (soprano 1, mezzo 2,
// alto and contralto 3, tenor 4, baritone 5, bass 6; female = 1-3, male = 4-6) and the voice as the rows name it
struct VoiceWord { int pos; const char* id; int rank; const char* voice; };
// the different voice words (soprano, mezzo, alto, contralto, tenor, baritone, bass) of a name, in the order they appear
std::vector<VoiceWord> voiceWordList(const QString& name);
// how many different voice words a name holds
int voiceWords(const QString& name);
// G-CH1 PAIR NAME (gaps-plan-v2): a voice.* id and a raw long name with exactly two voice words of one class, the first
// ranked at or above the second ("Sopranos/Altos", "Tenors/Basses", "Altos/Contraltos"). Female + male ("Sopranos/Tenors",
// one line for both: Blatter p. 383) and reversed names ("Altos/Sopranos") are not pairs.
bool pairVoices(const QString& rawName, const QString& id, VoiceWord* upper, VoiceWord* lower);
// G-CH2 MULTI-PART NAME: the raw long name split on / & + , " and " " und " " et " and line breaks has two or more
// pieces with a part word (the voice words, barbershop "lead" and "bari"): "TENOR\nLEAD", "BARI\nBASS",
// "Soprano and Alto"; not "Tenor\nI", "Sopranos I, II", "Soprano\nsolo"
bool isMultiPartName(const QString& rawName);

constexpr int R5_BAND = 7;                          // semitones either side, both ends inside
constexpr double R5_MIN_SHARE = 0.75;               // Blatter's 75-80 %, the lower end
struct VoiceCentre { const char* id; int pitch; int tpc; };        // the band's ends: tpc -1 / +1 (a 5th down / up)
constexpr VoiceCentre R5_CENTRES[] = {
      { "voice.soprano", 70, 12 }, { "voice.child", 70, 12 }, { "voice.mezzo-soprano", 69, 17 },
      { "voice.alto", 67, 15 }, { "voice.countertenor", 67, 15 }, { "voice.tenor", 59, 19 },
      { "voice.baritone", 53, 13 }, { "voice.bass", 50, 16 } };


//---------------------------------------------------------
//   C1 clefs, C2 tempo marking, C3 slur over repeated notes (SPEC-c1c3, owner-approved 2026-10-13;
//   research/c1c3-notes.md). Every row "risky"; the category of each kind is set in NOTATION_KINDS.
//---------------------------------------------------------

// C1-CLEF-SET: instruments with one clef (Gould pp. 253, 260, 262, 276, 279; Kennan & Grantham p. 22).
// Treble = treble, treble 8vb / 8va / 15mb / 15ma; bass = bass and its octave clefs. Not marked, the books
// conflicting: tenor trombone treble, bass trombone tenor / treble, bass clarinet bass clef.
constexpr const char* C1_TREBLE_ONLY_IDS =          // flute, piccolo, oboe, clarinets (E♭, B♭, A), saxophones, trumpets
      "^(wind\\.flutes\\.flute|wind\\.flutes\\.flute\\.piccolo|wind\\.reed\\.oboe|"
      "wind\\.reed\\.clarinet(\\.(eflat|bflat|a))?|wind\\.reed\\.saxophone(\\..*)?|"
      "brass\\.trumpet(\\.(bflat|c|d|piccolo|pocket))?)$";
constexpr const char* C1_BASS_ONLY_IDS = "^brass\\.tuba(\\.bass)?$";                    // tuba (Gould p. 262)
constexpr const char* C1_NO_ALTO_IDS = "^strings\\.cello$";                             // cello: never alto (Kennan & Grantham p. 22)
constexpr const char* C1_NO_BASS_IDS = "^pitched-percussion\\.(glockenspiel|vibraphone)$";  // always treble (Gould p. 276)
// unpitched percussion (a drumset instrument): no treble or bass clef (Gould p. 279)

// C1-CLEF-CHANGE: instruments that read more than one clef (Sevsay p. 6; Adler p. 84; Gould pp. 7, 393)
constexpr const char* C1_MULTI_CLEF_IDS =
      "^(strings\\.(viola|cello|contrabass)|wind\\.reed\\.(bassoon|contrabassoon)|brass\\.french-horn|"
      "brass\\.trombone(\\.(tenor|alto|bass|contrabass))?|brass\\.(euphonium|baritone-horn)|pluck\\.harp|"
      "keyboard\\.(piano(\\..*)?|celesta|harpsichord|organ(\\..*)?|clavichord)|pitched-percussion\\.marimba(\\.bass)?)$";
// of those, the ones whose outermost clefs are treble (above) and bass (below): no clef lies beyond them, so a note
// above the treble clef or below the bass clef is not a clef-change case
constexpr const char* C1_OUTER_CLEF_IDS =
      "^(pluck\\.harp|keyboard\\.(piano(\\..*)?|celesta|harpsichord|organ(\\..*)?|clavichord)|pitched-percussion\\.marimba(\\.bass)?)$";
constexpr int C1_CLEF_LEDGER_MIN = 3;               // a note needing 3 or more ledger lines (Sevsay p. 6; Adler p. 84)
constexpr int C1_CLEF_RUN_MIN = 3;                  // 3 such notes in a row; 1 or 2 are not marked (Sevsay p. 6: individual notes; the count of 3 is ours)
// C1-HORN-BASS: a horn note in bass clef written above G3 (Blatter p. 152)
constexpr int C1_HORN_BASS_MAX = 55;                // written MIDI pitch, G3; higher is marked

// C2-TEMPO-I: a return to the first tempo, confirmed with its metronome mark the first time (Gould p. 184)
constexpr const char* C2_TEMPO_I_WORDS = "tempo\\s+(i|1|primo)";

// C3-SLUR-REPEAT: a slurred repeated pitch needs an articulation (Gould pp. 245, 401, 403; Kennan & Grantham p. 108).
// Articulations (SMuFL names) that rearticulate:
constexpr const char* C3_ARTIC_NAMES = "^artic(Staccato|Staccatissimo|Tenuto|Accent|Marcato)";
// the written-instruction alternative (Gould p. 245): a "legato" text at or after the slur's start
constexpr const char* C3_LEGATO_WORDS = "legato";

// The two categories (PLAYABILITY.md): every row kind listed here is a NOTATION finding (its own
// colour and count); every other kind is playability. Re-tag a kind by moving it in or out of this list.
constexpr const char* NOTATION_KINDS[] = {
      "ledger", "clef", "divisi", "firstDynamic", "technique", "accidental", "clarinetKey",
      "stringName", "harmonicString", "harmonicLine", "harmonicNotation", "harpSpelling", "vocal", "tempo", "slurRepeat",
      "accordionNotation", "guitarHeld", "recorderOctave", "recorderSize", "organOttava", "organSustain",
      "pluckedHeld" };
// the guitar's row kinds (G1-G8), in order
constexpr const char* GUITAR_KINDS[] = {
      "guitarNotes", "guitarStrings", "guitarLow", "guitarHigh", "guitarSpan", "guitarFingers", "guitarHarmonic",
      "guitarHarmonicSpeed", "guitarHeld" };
// the organ's row kinds (O1-O6; K1 keeps "span")
constexpr const char* ORGAN_KINDS[] = {
      "organLow", "organHigh", "organOttava", "organPedalHigh", "organPedalNotes", "organSustain" };
// the plucked instruments' row kinds (P1-P6; P7 has none)
constexpr const char* PLUCKED_KINDS[] = {
      "pluckedNotes", "pluckedStrings", "pluckedLow", "pluckedHigh", "mandolinStretch", "banjoPick", "pluckedHeld" };

//---------------------------------------------------------
//   Recorders (REC-*, research/plan-sax-recorders-v2.md section 3, owner-approved 2026-12-22; the contrabass
//   reading F2-G4 confirmed by the owner 2026-12-22)
//---------------------------------------------------------

// REC_RANGES: THE BOOKS' RANGE BAND per recorder size, SOUNDING MIDI, both ends inside (the table the mscolour range
// coverage reads: inside it MuseScore's own range colour is not drawn). Sevsay p. 137 (six sizes, "the most common sizes
// and ranges") and Blatter p. 302 Ex. 6.42 (seven sizes, "typical"); the contrabass from Blatter's example alone. Each band
// is 26 semitones, two octaves and a major 2nd ("a little over two octaves", Blatter p. 301). octave: +1 = the size sounds
// an octave above the written note (Blatter p. 301; MuseScore's templates write it in G8va / F8va), 0 = as written.
// MuseScore's own ranges are read from the Instrument, never copied here. The garklein has no book: not listed.
// REC-LOW stays red below the bottom: no book on disk gives a note below these (searched 2026-12-23: Blatter pp. 301-302,
// Sevsay pp. 136-137, Kennan & Grantham, Jacob, Adler; nor closing the bell).
struct RecorderRange {
      const char* id;               // MusicXML instrument id (Instrument::instrumentId)
      const char* size;             // as the rows name it
      int lo, loTpc, hi, hiTpc;
      int octave;
      const char* sources;
      };
constexpr RecorderRange REC_RANGES[] = {
      { "wind.flutes.recorder.sopranino",  "sopranino",  77, 13, 103, 15, 1, "Sevsay p. 137; Blatter p. 302 Ex. 6.42" },  // F5-G7
      { "wind.flutes.recorder.soprano",    "soprano",    72, 14,  98, 16, 1, "Sevsay p. 137; Blatter p. 302 Ex. 6.42" },  // C5-D7
      { "wind.flutes.recorder.alto",       "alto",       65, 13,  91, 15, 0, "Sevsay p. 137; Blatter p. 302 Ex. 6.42" },  // F4-G6
      { "wind.flutes.recorder.tenor",      "tenor",      60, 14,  86, 16, 0, "Sevsay p. 137; Blatter p. 302 Ex. 6.42" },  // C4-D6
      { "wind.flutes.recorder.bass",       "bass",       53, 13,  79, 15, 1, "Sevsay p. 137; Blatter p. 302 Ex. 6.42" },  // F3-G5
      { "wind.flutes.recorder.great-bass", "great bass", 48, 14,  74, 16, 1, "Sevsay p. 137; Blatter p. 302 Ex. 6.42" },  // C3-D5
      { "wind.flutes.recorder.contrabass", "contrabass", 41, 13,  67, 15, 0, "Blatter p. 302 Ex. 6.42" } };                // F2-G4
constexpr const char* REC_GENERIC_ID = "wind.flutes.recorder";
// REC-GENERIC: a generic recorder's notes are checked only inside the union of the sizes' bands (F2-G7)
constexpr int REC_UNION_LO = 41;
constexpr int REC_UNION_HI = 103;
// a part's recorder size: an index into REC_RANGES; REC_SIZE_GENERIC = a recorder of no known size; REC_SIZE_NONE = not a
// recorder (or the garklein, no book). By id first; by name only for the generic id or none, for no id only with a family
// word (recorder, Blockflöte and its compounds, flûte à bec, flûte douce, flauto dolce, flauto a becco, flauta dulce), and
// a size word in English, French, German, Italian or Spanish (Blatter p. 301's table). "descant" = soprano and "treble" =
// alto are our own additions: neither word is in that table, and Sevsay p. 137 puts "(descant)" on the sopranino.
constexpr int REC_SIZE_NONE = -1;
constexpr int REC_SIZE_GENERIC = -2;
int recorderSize(const QString& instrumentId, const QString& name);

}     // namespace Playability
}     // namespace Ms

#endif
