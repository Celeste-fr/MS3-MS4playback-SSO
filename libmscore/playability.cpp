//=============================================================================
//  MuseScore
//  Music Composition & Notation
//
//  This program is free software; you can redistribute it and/or modify
//  it under the terms of the GNU General Public License version 2
//  as published by the Free Software Foundation and appearing in
//  the file LICENCE.GPL
//=============================================================================

#include "playability.h"
#include "playabilityrules.h"
#include "playabilitybrass.h"
#include "playabilitydiagram.h"
#include "playabilitywinds.h"
#include "playabilitywindtrills.h"
#include "playabilitybrassentry.h"
#include "playabilitybrasstrills.h"
#include <set>

#include "arpeggio.h"
#include "utils.h"
#include "key.h"
#include "keysig.h"
#include "lyrics.h"
#include "clef.h"
#include "accidental.h"
#include "articulation.h"
#include "chord.h"
#include "fingering.h"
#include "glissando.h"
#include "dynamic.h"
#include "hairpin.h"
#include "instrument.h"
#include "measure.h"
#include "mscore.h"
#include "note.h"
#include "ottava.h"
#include "pedal.h"
#include "pitchspelling.h"
#include "part.h"
#include "score.h"
#include "segment.h"
#include "staff.h"
#include "stafftextbase.h"
#include "stafftype.h"
#include "stringdata.h"
#include "sym.h"
#include "symbol.h"
#include "slur.h"
#include "tempo.h"
#include "tempotext.h"
#include "textbase.h"
#include "tie.h"
#include "tremolo.h"
#include "trill.h"
#include "tuning.h"
#include "undo.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <functional>
#include <map>
#include <tuple>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>

namespace Ms {

// playback's ornament reading (rendermidi.cpp), shared so a trill's upper note is the one it plays
int articulationExcursion(Note* noteL, Note* noteR, int deltastep);
bool isUpperNeighbourTrill(SymId articulationType, MScore::OrnamentStyle ornamentStyle);

namespace Playability {

bool enabled = true;
bool openStringMarks = true;
QColor openStringColor = QColor(0x7d, 0x87, 0x91);

//---------------------------------------------------------
//   Pass: one analysis of a score
//---------------------------------------------------------

// A state that texts switch, as the plugin's [{tick, on}] lists: the value in force at a tick.
struct StateList {
      std::vector<std::pair<int, int>> changes;     // tick, value
      int index(double tick) const {                // the last change at or before tick, or -1
            auto i = std::upper_bound(changes.begin(), changes.end(), tick,
                                      [](double t, const std::pair<int, int>& c) { return t < c.first; });
            return int(i - changes.begin()) - 1;
            }
      int valueAt(double tick, int dflt) const {
            int i = index(tick);
            return i < 0 ? dflt : changes[i].second;
            }
      bool on(int tick) const { return valueAt(tick, 0) != 0; }
      };

struct StaffTexts {
      StateList div, nonDiv, jete, pizz, dyn;
      std::vector<int> freeBow;     // ticks of "change bow at will" texts (freeBowText)
      std::vector<std::pair<int, ScordaturaText>> scord;      // tick, retuning (or back to the String Data)
      std::vector<std::pair<int, QString>> sul;               // tick, "G" / "IV" (a string to play on), or "" (off)
      };

struct Walked {                                     // a voice's chords, in order
      std::vector<int> ticks;
      std::vector<Chord*> chords;
      };

struct HairpinSpan {
      int from, to;
      bool cresc;
      int change;
      };

struct BowUse {
      bool valid { false };
      double secs { 0 };
      double quarters { 0 };
      BowRules rules;
      std::vector<double> warnUse;  // per rules.warn source: the share of its limit the stroke uses
      std::vector<double> redUse;
      std::vector<double> warnLimit;  // per source: its limit where the stroke starts (for the message)
      std::vector<double> redLimit;
      double warn { 0 };            // the smallest share over the warning sources (0: none)
      double red { 0 };             // the smallest share over the red sources (0: none)
      QStringList tiers;            // soft to loud
      };

// harp, timpani, keyboards: every note of a part at one moment (a tick; grace notes before it,
// in order, have sub < 0, grace notes after it sub > 0), all voices and staves
struct PartNote {
      Note* note;
      Chord* chord;
      int grace;                    // -1, or the chord's index among its main chord's grace notes
      int end;                      // tick its sound ends (ties followed); a grace note: its main chord's tick
      int hand;                     // the staff of the part it is shown on (cross-staff moves followed): 0 upper
      bool attack;                  // not tied from before
      int own;                      // the staff it is written on (a hand text, L.H. / R.H., sets both)
      bool pinned;                  // a hand text gives it to that hand (K1 keeps it there)
      };

struct PartMoment {
      int tick { 0 };
      int sub { 0 };
      std::vector<PartNote> notes;
      bool attack() const {
            for (const PartNote& n : notes)
                  if (n.attack)
                        return true;
            return false;
            }
      };

// H1 per moment: every pedal's setting after it (letters 0 C … 6 B; 7, 8 the hand-tuned C1 and D1)
struct HarpPlan {
      int tick { 0 }, sub { 0 };
      int setting[9] {};
      bool changed[9] {};
      };

enum class Family : char { NONE, HARP, TIMPANI, KEYBOARD, BRASS, ACCORDION, GUITAR, ORGAN, FRETTED };

// a brass part: its type, the trombone attachments and the valves it names (else the defaults)
struct BrassPart {
      Brass type { Brass::NONE };
      int attachments { 0 };
      int valves { 0 };
      bool valvesStated { false };  // the part names the count
      bool noAttachment { false };  // the part says it has no F attachment
      bool piccolo { false };       // a piccolo trumpet: four valves unless the part says otherwise
      };

struct BrassEntryEvent;       // checkBrassEntries

// a guitar tuning text at a tick: "6=D" strings, or a scordatura text (six names, or back to the String Data)
struct GuitarTuningText {
      int tick { 0 };
      std::vector<std::pair<int, int>> strings;
      ScordaturaText scord;
      };

struct HandSpan;              // K1 (checkKeyboard)

//---------------------------------------------------------
//   Stretch: the ticks one instrument of a part is in force, [from, to). Every check judges the notes by the
//   instrument in force: a check chosen by the instrument (a family's, chimes, mallets, voices, ...) runs once per
//   stretch, and what it walks (firstCR / nextCR, partMoments, techTexts) ends at the instrument change
//---------------------------------------------------------

struct Stretch {
      int from { std::numeric_limits<int>::min() };
      int to { std::numeric_limits<int>::max() };
      const Instrument* in { nullptr };
      bool has(const Fraction& tick) const { return tick.ticks() >= from && tick.ticks() < to; }
      int start() const { return std::max(from, 0); }
      };

// Is an instrument change to the same instrument again (its id, name, strings and transposition: a change of sound, or a
// change text left as it was dropped)? Then nothing changes for the player
static bool sameInstrument(const Instrument* a, const Instrument* b)
      {
      auto name = [](const Instrument* in) { return in->longNames().isEmpty() ? QString() : in->longNames().front().name(); };
      if (a->instrumentId() != b->instrumentId() || name(a) != name(b) || a->useDrumset() != b->useDrumset()
          || a->transpose().chromatic != b->transpose().chromatic)
            return false;
      const QList<instrString>& sa = a->stringData()->stringList();
      const QList<instrString>& sb = b->stringData()->stringList();
      if (sa.size() != sb.size())
            return false;
      for (int i = 0; i < sa.size(); ++i)
            if (sa[i].pitch != sb[i].pitch)
                  return false;
      return true;
      }

// the part's instruments in order, each with the ticks it is in force (one that a change at tick 0 replaces is left out)
static std::vector<Stretch> stretches(const Part* part)
      {
      std::vector<Stretch> out;
      for (const auto& i : *part->instruments()) {
            if (!out.empty()) {
                  if (sameInstrument(out.back().in, i.second))
                        continue;
                  out.back().to = i.first;
                  if (i.first <= 0)
                        out.pop_back();
                  }
            Stretch st;
            st.from = i.first;
            st.in = i.second;
            out.push_back(st);
            }
      if (out.empty()) {
            Stretch st;
            st.in = part->instrument();
            out.push_back(st);
            }
      return out;
      }

// Where a check looks at the other parts (an orchestra, the organ before a pedal part, a guitar's TAB partner, a mandolin
// orchestra, whose tuning text it is), it looks at the full score's: a linked part alone gives the full score's verdict
static const QList<Part*>& contextParts(const Score* score)
      {
      return score->masterScore()->parts();
      }

static Stretch stretchAt(const Part* part, int tick)
      {
      const Fraction t = Fraction::fromTicks(std::max(tick, 0));
      for (const Stretch& st : stretches(part))
            if (st.has(t))
                  return st;
      return stretches(part).front();
      }

//---------------------------------------------------------
//   InstrumentFacts: what the checks ask about an instrument of a part (its names, family, wind id, ...), all read from
//   names and ids by regular expressions. Pass works them out once per stretch: its members partIdName, familyOf, windAt
//   and so on answer from here and stand, inside Pass, before the free functions of the same names that work them out
//---------------------------------------------------------

struct InstrumentFacts {
      Stretch span;
      QString id, name;             // partIdName
      QStringList names;            // nameList
      QString joined;               // partNames
      Family family { Family::NONE };
      bool organSkip { false };
      QString wind;                 // windAt
      QString windFamily;
      bool brass { false };         // isBrassAt
      bool horn { false };          // isHornAt
      };

class Pass {
      Score* _score;
      ScoreTuning _tuning;
      PlayabilityResult& _res;
      std::vector<std::pair<Fraction, int>> _barStarts;      // measure start, displayed number
      std::map<const Instrument*, StringInstrument> _instruments;
      std::map<int, std::vector<std::pair<int, int>>> _slurs;     // track -> [from, to]
      std::map<int, std::vector<HairpinSpan>> _hairpins;          // staff -> hairpins
      bool _spanners { false };                                   // collected
      mutable std::map<Part*, std::map<const Chord*, int>> _handTexts;     // handTexts, per part
      int _orchestra { -1 };                                      // orchestraLayout, -1 = not yet known
      Stretch _span;                                              // what the check running now walks: a stretch, or all
      mutable std::map<const Part*, std::vector<InstrumentFacts>> _facts;
      std::map<const Instrument*, bool> _multiClef;               // multiClefAt
      mutable std::map<int, StaffTexts> _staffTexts;              // staffTexts, per staff

      const InstrumentFacts& facts(const Part* part, int tick) const;
      const Stretch& stretchAt(const Part* part, int tick) const        { return facts(part, tick).span; }
      void partIdName(Part* part, int tick, QString* id, QString* name) const
            {
            const InstrumentFacts& f = facts(part, tick);
            *id = f.id;
            *name = f.name;
            }
      const QStringList& nameList(Part* part, int tick) const           { return facts(part, tick).names; }
      const QString& partNames(Part* part, int tick) const              { return facts(part, tick).joined; }
      Family familyOf(Part* part, int tick) const                       { return facts(part, tick).family; }
      bool organSkip(Part* part, int tick) const                        { return facts(part, tick).organSkip; }
      const QString& windAt(const Part* part, int tick) const           { return facts(part, tick).wind; }
      const QString& windFamily(const Part* part, int tick) const       { return facts(part, tick).windFamily; }
      bool isBrassAt(Part* part, int tick) const                        { return facts(part, tick).brass; }
      bool isHornAt(Part* part, int tick) const                         { return facts(part, tick).horn; }
      Segment* firstCR() const;
      Segment* nextCR(const Segment* s) const;

      bool orchestraLayout();
      StringInstrument asLaidOut(StringInstrument si, const QString& name);

      int barOf(const Fraction& tick) const;
      int barOf(int tick) const { return barOf(Fraction::fromTicks(tick)); }
      const StringInstrument& instrumentAt(Part* part, const Fraction& tick);
      StringInstrument tunedAt(Part* part, const Fraction& tick, const StaffTexts& tx);
      StringInstrument standardAt(Part* part, const Fraction& tick);
      const StaffTexts& staffTexts(int staffIdx) const;
      double microCents(const Note* note);
      void handle(Chord* chord, int grace, const QString& staffName, const StringInstrument& in, bool div, int fifths, int noRed = 0);
      void mark(const Note* n, PlayMark m) { _res.marks[n] = m; }
      // a later check never takes a note's red away
      void markOver(const Note* n, PlayMark m) {
            const PlayMark had = _res.marks.value(n, PlayMark::NONE);
            if (m == PlayMark::NOTATION ? (had == PlayMark::NONE || had == PlayMark::OPEN) : had != PlayMark::IMPOSSIBLE)
                  _res.marks[n] = m;
            }
      // MuseScore's range colours: the note lies inside the checker's own low / high limit for its instrument
      // (an end the checker has no limit for: false); hidesStockRange reads it
      void inRange(const Note* n, bool lowInside, bool highInside) {
            const unsigned char b = (lowInside ? RANGE_LOW_INSIDE : 0) | (highInside ? RANGE_HIGH_INSIDE : 0);
            if (b)
                  _res.rangeInside[n] |= b;
            }
      void rangeBands(Part* part);
      // a warning's mark: teal for a notation kind (NOTATION_KINDS), else dark yellow
      void warnNote(const Note* n, const QString& kind) {
            markOver(n, isNotationKind(kind) ? PlayMark::NOTATION : PlayMark::OUT_OF_REACH);
            }
      // count the row just added: notation or outOfReach
      void countLast() {
            (_res.rows.back().notation() ? _res.notation : _res.outOfReach)++;
            }
      void collectSpanners();
      double secondsBetween(double t0, double t1) const;
      QString topName(const Chord* c) const;
      BowUse bowUse(const StringInstrument& in, const StateList& dyn, const std::vector<HairpinSpan>& allHairpins,
                    int t0, int t1, const std::vector<int>& cuts) const;
      void checkSlurs(int st, Part* part, const QString& staffName, const StaffTexts& tx, const Walked* walked);
      void checkTremolos(int st, Part* part, const QString& staffName, const StaffTexts& tx, const Walked* walked);
      void addRow(int tick, int tickEnd, int track, const QString& staff, const QString& kind, const QString& verdict,
                  const QString& reason, const QString& notes);
      // harp, timpani, keyboards (diagrams-spec-htk.md)
      std::vector<PartMoment> partMoments(Part* part) const;
      const std::map<const Chord*, int>& handTexts(Part* part) const;
      void momentRow(const PartMoment& m, const std::vector<const PartNote*>& on, const QString& staff, const QString& kind,
                     bool red, const QString& reason);
      std::vector<HarpPlan> checkHarp(Part* part, const QString& staffName);
      TimpaniPlan checkTimpani(Part* part, const QString& staffName, std::vector<PartMoment>* moments, bool* fifth);
      void checkKeyboard(Part* part, const QString& staffName);
      void keyboardRows(const PartMoment& m, const std::vector<HandSpan>& over, const QString& staffName);
      // accordion, A1-A7 (PLAYABILITY.md "Accordion")
      std::map<int, bool> accordionBass(Part* part) const;
      void checkAccordion(Part* part, const QString& staffName);
      void checkBellows(Part* part, const QString& staffName, const std::vector<PartMoment>& moments,
                        const std::map<int, bool>& bass, int dStep);
      // guitar, G1-G8 (PLAYABILITY.md "Guitar")
      std::map<Part*, std::vector<GuitarTuningText>> _guitarTexts;
      struct GuitarTuning {
            StringInstrument in;          // invalid: not checked here
            bool stated { false };        // the score gives the tuning (String Data not standard, or a tuning text)
            bool noRed { false };         // the String Data's octave could not be settled: no red from G2 / G3
            };
      // a tuning depends on the instrument in force (and the TAB partner's) and on how many of the part's texts have come
      typedef std::tuple<const Part*, const Instrument*, const Instrument*, size_t> TuningKey;
      std::map<TuningKey, GuitarTuning> _guitarTunings;
      GuitarTuning guitarTuning(Part* part, int tick);
      std::map<Part*, StateList> _capos;
      int capoAt(Part* part, int tick);
      std::map<Part*, Part*> _tabPartners;
      Part* guitarTabPartner(Part* part);
      int expectedStrings(Part* part, int tick);
      bool pairedTab(Part* part);
      void checkGuitar(Part* part, const QString& staffName);
      // organ, O1-O6 and K1 on organ parts (PLAYABILITY.md "Organ")
      struct OrganPart {
            bool pipe { false };          // pipe-organ evidence: O1-O6 apply
            bool pedalPart { false };     // a one-staff pedal part
            int lowestManual { -1 };      // the lowest staff that is not the pedal's: K1's feet candidates
            std::vector<bool> pedalStaff; // per staff of the part: the pedal's
            StateList manualiterAt;       // "manualiter" in force (1) from a tick until a "Ped." / "pedaliter" text (0)
            std::set<const Chord*> feet;  // chords on feet duty (a "Ped." text or a text-only Pedal start in their voice)
            std::vector<Spanner*> sustainPedals;    // Pedal spanners with a line, a hook or an end text (O6)
            };
      OrganPart organPart(Part* part);
      void organFeet(Part* part, const OrganPart& op, const PartMoment& m, std::set<const PartNote*>* feet,
                     std::vector<const PartNote*>* candidates);
      void checkOrgan(Part* part, const QString& staffName);
      // mandolin, banjo, ukulele, P1-P7 (PLAYABILITY.md "Mandolin, banjo, ukulele")
      struct PluckedTuning {
            Fretted kind { Fretted::NONE };
            StringInstrument in;          // invalid: not checked here
            int templ { -1 };             // the template chosen (frettedTemplates)
            bool stated { false };        // the String Data differs from every template, a tuning text, or a TAB partner
            bool noRed { false };         // the String Data's octave could not be settled
            bool settled { false };       // !noRed
            bool pairsApart { false };    // a mandolin scordatura naming eight strings
            };
      struct PluckedText {
            int tick;                     // -1: a name of the part's first instrument
            QString text;
            bool shared;                  // a system text or a frame's: not only this part's
            bool name;                    // one of the part's names
            };
      std::map<Part*, std::vector<PluckedText>> _pluckedTexts;
      const std::vector<PluckedText>& pluckedTexts(Part* part);
      std::map<TuningKey, PluckedTuning> _pluckedTunings;
      bool sharedTuningText(Part* self, Fretted kind, int strings, const QString& text, int tick);
      int _mandolinOrchestra { -1 };
      bool mandolinOrchestra();
      PluckedTuning pluckedTuning(Part* part, int tick);
      void checkPlucked(Part* part, const QString& staffName);
      // brass (diagrams-spec-brass.md)
      BrassPart brassPart(Part* part, int tick) const;
      std::vector<BrassEntry> noteEntries(const BrassPart& bp, const Note* n) const;
      void checkBrass(Part* part, const QString& staffName);
      ChordInfo inspectBrass(Chord* chord);
      ChordInfo inspectFamily(Chord* chord, Family f);
      ChordInfo inspectBody(Chord* chord);
      // woodwinds and brass: register x dynamic (SPEC-w2b1)
      double windLevel(const Note* n, int tick);
      void checkWindDynamics(Part* part, const QString& staffName);
      void checkEntrance(int st, const QString& staffName);
      // woodwind trills and two-note tremolos (SPEC-w5)
      void checkWindTrills(Part* part, const QString& staffName);
      // brass entrances and leaps (SPEC-b3)
      std::vector<BrassEntryEvent> brassEntryEvents(int st);
      bool slurredOver(int track, int from, int to) const;
      void checkBrassEntries(int st, const QString& staffName);
      // brass trills and two-note tremolos (SPEC-b8)
      void checkBrassTrills(Part* part, const QString& staffName);
      // chimes: at most two notes at once (P4)
      void checkChimes(Part* part, const QString& staffName);
      // ledger lines (G7) and "divisi" in wind and brass parts (G8), SPEC-g7g8
      void checkLedgerLines(Part* part, const QString& staffName);
      void checkWindDivisi(Part* part, const QString& staffName);
      // N1, N2, T1-T4 (SPEC-n1n2t)
      struct TechText { int tick; Segment* seg; QString text; };
      std::vector<TechText> techTexts(int st) const;
      Chord* firstChordFrom(Segment* s, int st) const;
      void textRow(const TechText& t, int st, const QString& staffName, const QString& kind, const QString& reason);
      bool timpaniFifth(Part* part) const;
      void checkTechniqueCancels(Part* part, const QString& staffName);
      void checkFlutterTies(Part* part, const QString& staffName);
      void checkSharedAccidentals(Part* part, const QString& staffName);
      void checkStoppedHorn(Part* part, const QString& staffName);
      void checkLeftHandPizz(Part* part, const QString& staffName);
      void checkTimpaniGliss(Part* part, const QString& staffName);
      void checkDoubleReedFlutter(Part* part, const QString& staffName);
      // R1-R4 (SPEC-r1r4)
      void chordRow(Segment* s, int st, const QString& staffName, const QString& kind, const QString& reason, const QString& notes);
      void checkMalletChords(Part* part, const QString& staffName);
      void checkClarinetKey(Part* part, const QString& staffName);
      void checkStringGliss(Part* part, const QString& staffName);
      void checkVocalNotation(Part* part, const QString& staffName);
      void checkVocalTessitura(Part* part, const QString& staffName);
      void checkChoirRange(Part* part, const QString& staffName);
      void checkRecorder(Part* part, const QString& staffName);
      // C1-C3 (SPEC-c1c3)
      bool multiClefAt(Part* part, const Fraction& tick);
      void checkClefs(Part* part, const QString& staffName);
      void checkTempoMarks();
      void checkSlurRepeats(Part* part, const QString& staffName);
      void brassTrillNotes(Chord* chord, ChordInfo& info);

   public:
      Pass(Score* score, PlayabilityResult& res) : _score(score), _tuning(score), _res(res) {}
      void run();
      ChordInfo inspect(Chord* chord);
      QHash<const Note*, std::pair<int, int>> shifts();
      };

// the ChordRest segments of _span, in order
Segment* Pass::firstCR() const
      {
      Segment* s = _score->firstSegment(SegmentType::ChordRest);
      while (s && s->tick().ticks() < _span.from)
            s = s->next1(SegmentType::ChordRest);
      return s && _span.has(s->tick()) ? s : nullptr;
      }

Segment* Pass::nextCR(const Segment* s) const
      {
      Segment* n = s->next1(SegmentType::ChordRest);
      return n && _span.has(n->tick()) ? n : nullptr;
      }

int Pass::barOf(const Fraction& tick) const
      {
      auto i = std::upper_bound(_barStarts.begin(), _barStarts.end(), tick,
                                [](const Fraction& t, const std::pair<Fraction, int>& b) { return t < b.first; });
      return i == _barStarts.begin() ? 1 : std::max(1, (i - 1)->second);
      }

// the sound an instrument plays when bowed: its "arco" channel, else its first
static int arcoProgram(const Instrument* in)
      {
      const QList<Channel*>& chs = in->channel();
      for (const Channel* c : chs)
            if (c->name() == "arco")
                  return c->program();
      return chs.isEmpty() ? -1 : chs.front()->program();
      }

// The instrument in force at a tick (a staff can change instrument part-way), as the plugin's
// scanInstruments: the instrument's own id and long name, else the part's.
const StringInstrument& Pass::instrumentAt(Part* part, const Fraction& tick)
      {
      const Instrument* in = part->instrument(tick);
      auto i = _instruments.find(in);
      if (i != _instruments.end())
            return i->second;
      QString id = in->instrumentId();
      QString name = in->longNames().isEmpty() ? QString() : in->longNames().front().name();
      if (id.isEmpty() && name.isEmpty()) {
            id = part->instrumentId();
            name = part->longName();
            if (name.isEmpty())
                  name = part->partName();
            }
      // the part's own tuning: its String Data (Staff/Part Properties › Edit String Data), low to high
      StringInstrument si = asLaidOut(lookup(id, name, arcoProgram(in)), name);
      if (si.valid()) {
            std::vector<int> lowToHigh;
            for (const instrString& s : in->stringData()->stringList())
                  lowToHigh.push_back(s.pitch);
            si = withStrings(si, lowToHigh);
            }
      return _instruments[in] = si;
      }

// the instrument's standard tuning (the table's), whatever its String Data says
StringInstrument Pass::standardAt(Part* part, const Fraction& tick)
      {
      const Instrument* in = part->instrument(tick);
      QString id = in->instrumentId();
      QString name = in->longNames().isEmpty() ? QString() : in->longNames().front().name();
      if (id.isEmpty() && name.isEmpty()) {
            id = part->instrumentId();
            name = part->longName();
            }
      return asLaidOut(lookup(id, name, arcoProgram(in)), name);
      }

// An orchestra, not chamber music (owner 2026-10-13): the score has a double bass, or a wind or brass
// instrument. String quartets and trios keep singular names as single players.
bool Pass::orchestraLayout()
      {
      if (_orchestra >= 0)
            return _orchestra;
      _orchestra = 0;
      for (Part* p : contextParts(_score)) {
            for (const auto& i : *p->instruments()) {
                  const Instrument* in = i.second;
                  const QString id = in->instrumentId();
                  const QString name = in->longNames().isEmpty() ? p->longName() : in->longNames().front().name();
                  if (id.startsWith("wind.") || id.startsWith("brass.")
                      || lookup(id, name, arcoProgram(in)).name == "Double bass")
                        _orchestra = 1;
                  }
            }
      return _orchestra;
      }

// a string staff in an orchestra is a section unless its name says solo
StringInstrument Pass::asLaidOut(StringInstrument si, const QString& name)
      {
      static const QRegularExpression SOLO("(^|[^a-z])(solo|soli)([^a-z]|$)");
      if (si.valid() && !si.section && orchestraLayout() && !SOLO.match(plainText(name).toLower()).hasMatch())
            si.section = true;
      return si;
      }

// the instrument at a tick with the scordatura in force there (the last scordatura text at or
// before it, unless that returned to normal tuning; a text from before an instrument change retuned the instrument
// before it)
StringInstrument Pass::tunedAt(Part* part, const Fraction& tick, const StaffTexts& tx)
      {
      const StringInstrument& in = instrumentAt(part, tick);
      if (tx.scord.empty())
            return in;
      const Stretch now = stretchAt(part, tick.ticks());
      const ScordaturaText* last = nullptr;
      for (const auto& s : tx.scord) {
            if (s.first > tick.ticks())
                  break;
            if (s.first >= now.from)
                  last = &s.second;
            }
      return (last && in.valid()) ? retune(in, *last) : in;
      }

// the staff's texts that switch div., jeté, pizz. and the dynamic level, in one walk
const StaffTexts& Pass::staffTexts(int staffIdx) const
      {
      auto found = _staffTexts.find(staffIdx);
      if (found != _staffTexts.end())
            return found->second;
      StaffTexts& tx = _staffTexts[staffIdx];
      for (Segment* s = _score->firstSegment(SegmentType::ChordRest); s; s = s->next1(SegmentType::ChordRest))
            for (Element* e : s->annotations()) {
                  if (e->staffIdx() != staffIdx || !e->isTextBase())
                        continue;
                  QString text = plainText(toTextBase(e)->xmlText());
                  if (text.isEmpty())
                        continue;
                  int tick = s->tick().ticks();
                  int v;
                  if ((v = divState(text)) >= 0)
                        tx.div.changes.push_back({ tick, v });
                  if ((v = nonDivState(text)) >= 0) {
                        tx.nonDiv.changes.push_back({ tick, v });
                        // a plain "non div." holds for its passage, up to the staff's next rest; "sempre non div."
                        // until div. / unis. (Sevsay p. 21 writes "sempre non divisi")
                        static const QRegularExpression SEMPRE("\\bsempre\\b", QRegularExpression::CaseInsensitiveOption);
                        if (v == 1 && !SEMPRE.match(text).hasMatch()) {
                              for (Segment* r = s->next1(SegmentType::ChordRest); r; r = r->next1(SegmentType::ChordRest)) {
                                    bool rest = false;
                                    for (int t = staffIdx * VOICES; t < (staffIdx + 1) * VOICES; ++t)
                                          rest |= r->element(t) && r->element(t)->isRest() && !r->element(t)->generated();
                                    if (rest) {
                                          tx.nonDiv.changes.push_back({ r->tick().ticks(), 0 });
                                          break;
                                          }
                                    }
                              }
                        }
                  if ((v = jeteState(text)) >= 0)
                        tx.jete.changes.push_back({ tick, v });
                  if ((v = pizzState(text)) >= 0)
                        tx.pizz.changes.push_back({ tick, v });
                  if (freeBowText(text))
                        tx.freeBow.push_back(tick);
                  ScordaturaText st;
                  if (scordaturaText(text, &st))
                        tx.scord.push_back({ tick, st });
                  static const QRegularExpression SUL("\\b[Ss]ul(?:la)?\\s+(?:the\\s+)?([A-G]|IV|V|I{1,3})(?![A-Za-z])");
                  static const QRegularExpression SUL_OFF("(^|[^a-z])(ord(\\.|in)|nat(\\.|ural)|norm(\\.|al)|modo\\s+ordinario)",
                                                          QRegularExpression::CaseInsensitiveOption);
                  QRegularExpressionMatch sm = SUL.match(text);
                  if (sm.hasMatch())
                        tx.sul.push_back({ tick, sm.captured(1) });
                  else if (SUL_OFF.match(text).hasMatch())
                        tx.sul.push_back({ tick, QString() });
                  int vel = -1, change = 0;
                  if (e->isDynamic()) {
                        vel = e->getProperty(Pid::VELOCITY).toInt();
                        change = e->getProperty(Pid::VELO_CHANGE).toInt();
                        }
                  if ((v = dynamicVelocity(text, vel, change)) >= 0)
                        tx.dyn.changes.push_back({ tick, v });
                  }
      std::stable_sort(tx.nonDiv.changes.begin(), tx.nonDiv.changes.end(),
                       [](const std::pair<int, int>& a, const std::pair<int, int>& b) { return a.first < b.first; });
      return tx;
      }

// Slurs per track (not phrase marks) and hairpins per staff, from the score's spanners.
void Pass::collectSpanners()
      {
      if (_spanners)
            return;
      _spanners = true;
      for (const auto& sp : _score->spanner()) {
            Spanner* s = sp.second;
            if (s->isSlur() && !toSlur(s)->phraseMark())     // a phrase mark is not a bow stroke (slur.h)
                  _slurs[s->track()].push_back({ s->tick().ticks(), s->tick2().ticks() });
            else if (s->isHairpin()) {
                  Hairpin* h = toHairpin(s);
                  int type = int(h->hairpinType());
                  if (type < 0 || type > 3 || s->ticks().ticks() <= 0)
                        continue;
                  _hairpins[s->staffIdx()].push_back({ s->tick().ticks(), s->tick2().ticks(), type == 0 || type == 2, h->veloChange() });
                  }
            }
      for (auto& t : _slurs)
            std::stable_sort(t.second.begin(), t.second.end());
      }

// seconds from tick t0 to t1 as written: the score's tempo map (every tempo change, gradual tempo
// lines, fermatas), not the Play Panel's speed (TempoMap::writtenTime; the owner, 2026-09-28: the
// same note lengths as playback's articulation choice). The plugin read tempo texts only.
double Pass::secondsBetween(double t0, double t1) const
      {
      return _score->masterScore()->tempomap()->writtenTime(int(std::lround(t0)), int(std::lround(t1)));
      }

// the chord's top note, spelled as written
QString Pass::topName(const Chord* c) const
      {
      std::vector<SpelledNote> sp;
      for (const Note* n : c->notes())
            sp.push_back({ n->ppitch(), n->tpc1(), 0.0 });
      return Spelling(sp, int(c->staff()->key(c->tick()))).name(c->upNote()->ppitch());
      }

// staccato-type articulations make a slur a bounced stroke; portato (tenuto + staccato) does not
static bool hasStaccato(const Chord* c)
      {
      static const QRegularExpression STACCATO("^artic(Staccato|Staccatissimo|AccentStaccato|MarcatoStaccato)");
      for (const Articulation* a : c->articulations())
            if (STACCATO.match(Sym::id2name(a->symId())).hasMatch())
                  return true;
      return false;
      }

// the end of a stroke's last chord, or of the last note tied on from it: a tie continues the bow
static int strokeEnd(const Chord* last)
      {
      int end = (last->tick() + last->actualTicks()).ticks();
      for (const Note* n : last->notes()) {
            const Chord* lc = n->lastTiedNote()->chord();
            end = std::max(end, (lc->tick() + lc->actualTicks()).ticks());
            }
      return end;
      }

// the tick of the last chord a stroke sounds on (its last chord, or one tied on from it)
static int strokeLastTick(const Chord* last)
      {
      int t = last->tick().ticks();
      for (const Note* n : last->notes())
            t = std::max(t, n->lastTiedNote()->chord()->tick().ticks());
      return t;
      }

//---------------------------------------------------------
//   bowUse
//    How much bow a stroke uses, per source (bowRules): t seconds (or q quarter notes) at a tier with
//    limit L use t / L of that source's bow (Sevsay p. 10 works his example this way), summed over the
//    stroke; a source with no limit at a tier adds nothing. warn / red = the smallest share over the
//    warning / red sources: above 1 = over every one of them. Inside a hairpin the level moves in a straight line from its
//    start to its target: the first dynamic at or after its end if that lies the right way, else
//    the start plus the hairpin's own velocity change; a dynamic inside the hairpin takes over.
//    Cut at every chord, dynamic and hairpin end; a stretch in a hairpin is sampled in 8 parts.
//---------------------------------------------------------


static double levelAt(const StateList& dyn, const std::vector<HairpinSpan>& hairpins, double t)
      {
      double base = dyn.valueAt(t, NO_DYNAMIC_VELOCITY);
      for (const HairpinSpan& hp : hairpins) {
            if (!(hp.from <= t && t < hp.to))
                  continue;
            if (dyn.index(t) > dyn.index(hp.from))
                  continue;                         // a dynamic inside the hairpin wins
            double v0 = dyn.valueAt(hp.from, NO_DYNAMIC_VELOCITY), v1 = v0 + hp.change;
            int e = dyn.index(hp.to - 1) + 1;      // the first dynamic at or after the end
            if (e < int(dyn.changes.size()) && (hp.cresc ? dyn.changes[e].second > v0 : dyn.changes[e].second < v0))
                  v1 = dyn.changes[e].second;
            return v0 + (v1 - v0) * (t - hp.from) / (hp.to - hp.from);
            }
      return base;
      }

// F2 (research/plan-sax-recorders-v2.md): the transposition giving a wind part's WRITTEN pitch (written = sounding -
// this) for the written-pitch rules (W2/B1 saxophones and trumpets, W5, B8, SX): the part's own transposition at the tick
// when it has one, so a generic saxophone id named "Alto Sax" with -9 is read at the alto's written pitch; for saxophones
// a part transposition an octave (or octaves) from the wind data's is an import's octave slip, read with the data's.
// Other winds: a part transposition that differs from the wind data's gives NO_WRITTEN (critic 2026-12-23: only marks go). A part without
// a transposition whose wind data transposes (a MusicXML import without <transpose>) gives NO_WRITTEN: what the player
// reads is unknown, so the written-pitch rules are skipped there. The horn keeps the wind data's (read as in F, B1/B8).
constexpr int NO_WRITTEN = -1000;

static int writtenTranspose(const Part* part, int tick, const QString& id, int windTr)
      {
      if (id == "horn")
            return windTr;
      const int pt = part->instrument(Fraction::fromTicks(tick))->transpose().chromatic;
      if (id.contains("saxophone")) {
            if (pt != 0 && windTr != 0 && (pt - windTr) % 12 == 0)
                  return windTr;        // only the octave differs (an import's octave slip): the instrument's own reading
            if (pt != 0)
                  return pt;            // the generic id sized by its transposition (windAt)
            return windTr == 0 ? 0 : NO_WRITTEN;
            }
      // other winds: a part transposition other than the wind data's (a piccolo or bass trumpet on the trumpet's id, an
      // English horn on the oboe's, an octave slip) leaves what the player reads unknown: no written-pitch rules
      return pt == windTr ? pt : NO_WRITTEN;
      }

// a wind rule's instrument, band (both ends) and level; tr: writtenTranspose
static bool windRuleHits(const WindDynRule& r, const QString& id, int tr, int ppitch, double level)
      {
      bool inst = false;
      for (const char* i : r.instruments)
            if (id == QLatin1String(i))
                  inst = true;
      if (r.written && tr == NO_WRITTEN)
            return false;
      int p = r.written ? ppitch - tr : ppitch;
      return inst && p >= r.lo && p <= r.hi && windLevelMatches(r.level, level);
      }

BowUse Pass::bowUse(const StringInstrument& in, const StateList& dyn, const std::vector<HairpinSpan>& allHairpins,
                    int t0, int t1, const std::vector<int>& cuts) const
      {
      BowUse res;
      res.rules = bowRules(in);
      if (!res.rules.valid)
            return res;
      res.warnUse.assign(res.rules.warn.size(), 0.0);
      res.redUse.assign(res.rules.red.size(), 0.0);
      res.warnLimit.assign(res.rules.warn.size(), 0.0);
      res.redLimit.assign(res.rules.red.size(), 0.0);
      const double quarterTicks = Fraction(1, 4).ticks();
      std::vector<double> pts = { double(t0), double(t1) };
      std::vector<HairpinSpan> hairpins;
      auto addCut = [&](double t) { if (t > t0 && t < t1) pts.push_back(t); };
      for (int c : cuts)
            addCut(c);
      for (int b = dyn.index(t0) + 1; b < int(dyn.changes.size()) && dyn.changes[b].first < t1; ++b)
            addCut(dyn.changes[b].first);
      for (const HairpinSpan& h : allHairpins)          // only the hairpins touching the stroke
            if (h.from < t1 && h.to > t0)
                  hairpins.push_back(h);
      for (const HairpinSpan& h : hairpins) {
            addCut(h.from);
            addCut(h.to);
            }
      std::sort(pts.begin(), pts.end());
      QSet<QString> seen;
      for (size_t k = 0; k + 1 < pts.size(); ++k) {
            double a0 = pts[k], a1 = pts[k + 1];
            if (a1 <= a0)
                  continue;
            bool inHairpin = false;
            for (const HairpinSpan& h : hairpins)
                  if (h.from < a1 && h.to > a0)
                        inHairpin = true;
            int parts = inHairpin ? 8 : 1;
            for (int m = 0; m < parts; ++m) {
                  double s0 = a0 + (a1 - a0) * m / parts, s1 = a0 + (a1 - a0) * (m + 1) / parts;
                  QString tier = dynamicTier(levelAt(dyn, hairpins, (s0 + s1) / 2));
                  double secs = secondsBetween(s0, s1), quarters = (s1 - s0) / quarterTicks;
                  res.secs += secs;
                  res.quarters += quarters;
                  // a source with no limit at this tier adds nothing (a miss, never a false alarm)
                  double bpm = _score->masterScore()->tempomap()->tempo(int(std::lround((s0 + s1) / 2))) * 60;
                  auto add = [&](const std::vector<const BowSource*>& srcs, std::vector<double>& use, std::vector<double>& shown) {
                        for (size_t i = 0; i < srcs.size(); ++i) {
                              double lim = srcs[i]->limit(tier, bpm);
                              if (lim > 0) {
                                    use[i] += (srcs[i]->quarters ? quarters : secs) / lim;
                                    if (shown[i] == 0)
                                          shown[i] = lim;
                                    }
                              }
                        };
                  add(res.rules.warn, res.warnUse, res.warnLimit);
                  add(res.rules.red, res.redUse, res.redLimit);
                  seen.insert(tier);
                  }
            }
      for (const QString& t : { "pp", "p", "mf", "f", "ff" })
            if (seen.contains(t))
                  res.tiers << t;
      auto smallest = [](const std::vector<double>& v) { return v.empty() ? 0.0 : *std::min_element(v.begin(), v.end()); };
      res.warn = smallest(res.warnUse);
      res.red = smallest(res.redUse);
      res.valid = true;
      return res;
      }

// "slur 9 s, 18 quarter notes, at p (over Sevsay p. 10: 6 s, and Wagner p. 30: 8 quarter notes)"; a stroke
// over several tiers: "slur 8 s, 16 quarter notes, p–f (uses 467% of Sevsay p. 10, and 150% of Wagner p. 30)";
// red: "slur 5 s at p (longer than one bow; Forsyth p. 445: 4 s)"
static QString bowReason(const BowUse& use, bool red)
      {
      const std::vector<const BowSource*>& srcs = red ? use.rules.red : use.rules.warn;
      const std::vector<double>& shares = red ? use.redUse : use.warnUse;
      auto num = [](double x) { return QString::number(std::floor(x * 10 + 1e-6 + 0.5) / 10, 'g', 12); };
      bool anyQuarters = false;
      for (const BowSource* b : srcs)
            anyQuarters |= b->quarters;
      QString r = "slur " + fmtSeconds(use.secs);
      if (anyQuarters)
            r += ", " + num(use.quarters) + " quarter notes";
      QStringList over;
      if (use.tiers.size() == 1) {
            r += (anyQuarters ? ", at " : " at ") + use.tiers[0];
            const std::vector<double>& limits = red ? use.redLimit : use.warnLimit;
            for (size_t i = 0; i < srcs.size(); ++i) {
                  const BowSource* b = srcs[i];
                  double lim = limits[i];
                  over << QString(b->cite) + ": " + (b->quarters ? num(lim) + " quarter notes" : fmtSeconds(lim));
                  }
            }
      else {
            r += QString(", ") + use.tiers.front() + QChar(0x2013) + use.tiers.back();
            for (size_t i = 0; i < srcs.size(); ++i)
                  over << QString("%1% of %2").arg(qRound(shares[i] * 100)).arg(srcs[i]->cite);
            }
      QString list = (use.tiers.size() == 1 ? "" : "uses ") + (over.size() == 2 ? over[0] + ", and " + over[1] : over.join(", "));
      if (use.rules.note)
            list += QString("; ") + use.rules.note;
      if (red)
            return r + " (longer than one bow; " + list + ")";
      return r + (use.tiers.size() == 1 ? " (over " : " (") + list + ")";
      }

void Pass::addRow(int tick, int tickEnd, int track, const QString& staff, const QString& kind, const QString& verdict,
                  const QString& reason, const QString& notes)
      {
      PlayabilityRow r;
      r.bar = barOf(tick);
      r.tick = Fraction::fromTicks(tick);
      r.tickEnd = Fraction::fromTicks(tickEnd);
      r.track = track;
      r.staff = staff;
      r.kind = kind;
      r.verdict = verdict == "risky" && isNotationKind(kind) ? QString("notation") : verdict;
      r.reason = reason;
      r.notes = notes;
      _res.rows.push_back(r);
      }

// The microtonal part of a note's tuning (its accidental, the carried accidental, a custom key
// signature, its own tuning), without the temperament; under microMinCents (playabilityrules.h) it is none.
double Pass::microCents(const Note* note)
      {
      NoteTuning t = _tuning.tuning(note);
      double c = t.accidental + t.manual;
      return std::fabs(c) >= microMinCents(note->ppitch()) ? c : 0.0;
      }

static bool isHarmonicCircle(SymId id)
      {
      return id == SymId::stringsHarmonic;
      }

//---------------------------------------------------------
//   handle
//    one chord (ordinary or grace): harmonics first (never a double stop), then a single note on
//    an open string, then a multiple stop unless div. is in force. Invisible notes are left out (a
//    hidden helper note is not played); so are they in partMoments, checkTremolos and R6.
//---------------------------------------------------------

// noRed: 1 "div." in a part named as one player, 2 a section's chord with neither "div." nor "non div.":
// an impossible stop is dark yellow there, a section may divide it; 3 (set here) a rolled chord
void Pass::handle(Chord* chord, int grace, const QString& staffName, const StringInstrument& tuned, bool div, int fifths, int noRed)
      {
      struct Item { Note* note; int pitch; double sound; bool diamond; bool circle; };
      std::vector<Item> list;
      std::vector<SpelledNote> spelled;

      // a circle from the Articulations palette belongs to the whole chord
      bool chordCircle = false;
      for (const Articulation* a : chord->articulations())
            if (isHarmonicCircle(a->symId()))
                  chordCircle = true;
      bool anyD = false, anyC = chordCircle;
      for (Note* n : chord->notes()) {
            if (!n->visible())
                  continue;               // a hidden helper note (e.g. one giving a trill its accidental): not played
            bool d = n->headGroup() == NoteHead::Group::HEAD_DIAMOND;
            bool c = chordCircle;
            for (const Element* e : n->el())
                  if (e->isSymbol() && isHarmonicCircle(toSymbol(e)->sym()))
                        c = true;
            anyD |= d;
            anyC |= c;
            double cents = microCents(n);
            list.push_back({ n, n->ppitch(), soundingPitch(n->ppitch(), cents), d, c });
            spelled.push_back({ n->ppitch(), n->tpc1(), cents });
            }
      if (list.empty())
            return;
      Spelling sp(spelled, fifths);
      Fraction tick = chord->tick();

      auto addRow = [&](const QString& kind, const QString& verdict, const QString& reason, const QString& notes) {
            PlayabilityRow r;
            r.bar = barOf(tick);
            r.tick = tick;
            r.tickEnd = tick;
            r.track = chord->track();
            r.grace = grace;
            r.staff = staffName;
            r.kind = kind;
            r.verdict = verdict;
            r.reason = reason;
            r.notes = notes;
            _res.rows.push_back(r);
            };

      // S7/S8: harmonics get their own check; an artificial harmonic is not a double stop
      if (anyD || anyC) {
            std::vector<HarmonicNote> hl;
            for (const Item& i : list)
                  hl.push_back({ i.pitch, i.diamond, i.circle });
            HarmonicResult h = classifyHarmonic(tuned, hl, sp);
            if (h.harmonic) {
                  _res.harmonics++;
                  if (h.verdict == HarmonicVerdict::OK)       // MuseScore's range colours: S7/S8 judge it, both ends
                        for (const Item& i : list)
                              inRange(i.note, true, true);
                  if (h.verdict != HarmonicVerdict::OK) {
                        bool bad = h.verdict == HarmonicVerdict::IMPOSSIBLE;
                        const bool teal = h.verdict == HarmonicVerdict::NOTATION;
                        for (const Item& i : list)
                              mark(i.note, bad ? PlayMark::IMPOSSIBLE : teal ? PlayMark::NOTATION : PlayMark::OUT_OF_REACH);
                        addRow(teal ? "harmonicNotation" : "harmonic", bad ? "impossible" : teal ? "notation" : "risky", h.reason, h.detail);
                        if (teal)
                              _res.notation++;
                        }
                  return;
                  }
            }

      if (list.size() == 1) {
            if (openStringIndex(tuned, list[0].sound) >= 0) {    // a quarter-sharp G is not the open G
                  mark(list[0].note, PlayMark::OPEN);
                  _res.open++;
                  }
            return;
            }
      // S2r: rolled, the notes follow one another, so no two of them need the string (or a fifth string) at one time
      const bool rolled = chord->arpeggio() != nullptr;
      // dividing helps only when no note is impossible by itself: a note below the lowest string stays wrong
      // whoever plays it (then the chord is judged as written, red allowed)
      bool eachAlone = true;
      QString needs;
      for (const Item& i : list)
            // (a bass's stopped note alone reads "no open string": not impossible)
            eachAlone &= analyseStop(withBassExtension(tuned, { i.sound }, false, &needs), { i.sound }).verdict != Verdict::IMPOSSIBLE;
      if (div && eachAlone) {
            _res.div++;
            return;
            }
      if (!eachAlone)
            noRed = 0;
      else if (rolled && !noRed)
            noRed = 3;

      // fingering pitches: a quarter-flat G3 is below the violin's G string, a quarter-sharp G3 is
      // stopped on it
      std::stable_sort(list.begin(), list.end(), [](const Item& a, const Item& b) { return a.sound > b.sound; });
      std::vector<double> pitches;
      for (const Item& i : list)
            pitches.push_back(i.sound);
      // S3b: a bass's notes below its lowest string, and a single player's chord it cannot take, may lie on another bass:
      // a remedy, not red (a section's unmarked chord has a nearer one, dividing)
      const StringInstrument in = withBassExtension(tuned, pitches, !noRed, &needs);
      StopResult res = analyseStop(in, pitches);
      const bool extended = !needs.isEmpty();
      const QString extension = "needs " + needs;
      if (res.verdict == Verdict::PLAYABLE && extended) {
            _res.outOfReach++;
            for (const Item& i : list)
                  mark(i.note, PlayMark::OUT_OF_REACH);
            addRow("stop", "outOfReach", extension, describe(in, pitches, res, sp));
            return;
            }
      if (res.verdict == Verdict::PLAYABLE) {
            _res.playable++;
            // an open string only where the voicing used plays it: D4 + G4 on the violin is D4
            // stopped on the G string, not the open D
            for (size_t j = 0; j < list.size(); ++j)
                  if (res.assign[j] >= 0 && list[j].sound == in.strings[res.assign[j]]) {
                        mark(list[j].note, PlayMark::OPEN);
                        _res.open++;
                        }
            return;
            }
      // under "div." in a part named as one player the name may be wrong ("soli", a string group laid out as
      // chamber music) and a section would split the chord (Adler p. 12): never red there
      bool bad = res.verdict == Verdict::IMPOSSIBLE && !noRed;
      (bad ? _res.impossible : _res.outOfReach)++;
      for (const Item& i : list)
            mark(i.note, bad ? PlayMark::IMPOSSIBLE : PlayMark::OUT_OF_REACH);
      QString reason = res.reason;
      if (noRed == 1 && res.verdict == Verdict::IMPOSSIBLE)
            reason += QString(" (under div.: impossible for one player, a section would split it)");
      // a section's unmarked chord: Adler p. 12 and Kennan & Grantham p. 31 read it as a multiple stop, Sevsay
      // p. 21 has the players divide unless "non div." is marked (owner 2026-11-07: dark yellow, not red)
      if (noRed == 2 && res.verdict == Verdict::IMPOSSIBLE)
            reason += QString(" (impossible for one player; a section may divide it unmarked, Sevsay p. 21; "
                              "non div. if each player is to play it)");
      if (noRed == 3 && res.verdict == Verdict::IMPOSSIBLE)
            reason += QString(" (rolled: playable one after another, not held together)");
      if (extended)
            reason += "; " + extension;
      addRow("stop", bad ? "impossible" : "outOfReach", reason, describe(in, pitches, res, sp));
      }

//---------------------------------------------------------
//   checkSlurs (S10, S11)
//    Every slur on a bowed string is one bow stroke; chords are counted (a double stop is one
//    note, grace notes are not). Under pizz. there is no bow, over tremolo chords there is no one-bow
//    stroke, and a slur with one note that alone outlasts the longest bow is a phrase slur: not timed. A section's dotted slur under a jeté
//    text is jeté, judged by its note count; everything else is timed, and a section's slurred
//    staccato (every note dotted, no jeté text) also has a note limit. A note already red stays red.
//---------------------------------------------------------

void Pass::checkSlurs(int st, Part* part, const QString& staffName, const StaffTexts& tx, const Walked* walked)
      {
      const std::vector<HairpinSpan> noHairpins;
      auto hp = _hairpins.find(st);
      const std::vector<HairpinSpan>& allHairpins = hp == _hairpins.end() ? noHairpins : hp->second;

      for (int v = 0; v < VOICES; ++v) {
            int trk = st * VOICES + v;
            auto sl = _slurs.find(trk);
            if (sl == _slurs.end())
                  continue;
            const Walked& w = walked[v];
            for (const auto& slur : sl->second) {
                  int from = slur.first, to = slur.second;
                  if (tx.pizz.on(from))
                        continue;
                  const StringInstrument& in = instrumentAt(part, Fraction::fromTicks(from));
                  if (!in.valid())
                        continue;                 // not a bowed string here
                  std::vector<Chord*> chords;
                  bool dotted = false, allDotted = true;
                  size_t first = std::lower_bound(w.ticks.begin(), w.ticks.end(), from) - w.ticks.begin();
                  for (size_t i = first; i < w.ticks.size() && w.ticks[i] <= to; ++i) {
                        chords.push_back(w.chords[i]);
                        dotted |= hasStaccato(w.chords[i]);
                        allDotted &= hasStaccato(w.chords[i]);
                        }
                  int n = int(chords.size());
                  if (n < 2)
                        continue;
                  // a slur over tremolo chords marks the tremolo, and one note (with its ties) that alone
                  // outlasts the longest bow makes it a phrase slur: the bow changes inside: neither is timed
                  bool tremolo = false, phrase = false;
                  for (const Chord* c : chords) {
                        tremolo |= c->tremolo() != nullptr;
                        BowUse one = bowUse(in, tx.dyn, allHairpins, c->tick().ticks(), strokeEnd(c), {});
                        phrase |= one.valid && std::max(one.warn, one.red) > 1 + 1e-9;
                        }
                  if (tremolo)
                        continue;
                  QString verdict, reason, kind;
                  bool jeteText = tx.jete.on(from);
                  if (dotted && in.section && jeteText) {
                        if (n <= JETE_MAX)
                              continue;
                        verdict = "outOfReach";
                        kind = "jete";
                        reason = QString::fromUtf8("jeté: %1 notes on one bow (section max %2)").arg(n).arg(JETE_MAX);
                        }
                  else {
                        QString groupVerdict, groupReason, timedVerdict, timedReason;
                        // slurred staccato only when every note is dotted (owner 2026-10-13)
                        if (allDotted && in.section && !jeteText) {
                              bool loud = isLoud(tx.dyn.valueAt(from, 0));
                              int gmax = loud ? GROUP_STACCATO_LOUD : GROUP_STACCATO_SOFT;
                              if (n > gmax) {
                                    groupVerdict = "outOfReach";
                                    groupReason = QString("slurred staccato%1: %2 notes on one bow (section max %3)")
                                                  .arg(loud ? " at f" : "").arg(n).arg(gmax);
                                    }
                              }
                        int endTick = strokeEnd(chords.back());
                        std::vector<int> cuts;
                        for (const Chord* c : chords)
                              cuts.push_back(c->tick().ticks());
                        BowUse use = bowUse(in, tx.dyn, allHairpins, from, endTick, cuts);
                        bool freeBow = std::any_of(tx.freeBow.begin(), tx.freeBow.end(), [&](int t) { return t >= from && t <= to; });
                        if (use.valid && !phrase && !freeBow && use.warn > 1 + 1e-9) {
                              bool red = use.red > 1 + 1e-9;
                              timedReason = bowReason(use, red);
                              timedVerdict = red ? "impossible" : "outOfReach";
                              }
                        if (groupVerdict.isEmpty() && timedVerdict.isEmpty())
                              continue;
                        if (!groupVerdict.isEmpty() && !timedVerdict.isEmpty()) {     // one row, the worse colour
                              verdict = timedVerdict == "impossible" ? "impossible" : groupVerdict;
                              reason = groupReason + "; " + timedReason;
                              kind = "group";
                              }
                        else if (!groupVerdict.isEmpty()) {
                              verdict = groupVerdict;
                              reason = groupReason;
                              kind = "group";
                              }
                        else {
                              verdict = timedVerdict;
                              reason = timedReason;
                              kind = "slur";
                              }
                        }

                  // the notes tied on from the stroke's last chord sound on the same bow: marked, not named
                  QStringList names;
                  for (const Chord* c : chords)
                        names << topName(c);
                  int lastTick = strokeLastTick(chords.back());
                  for (size_t i = first + n; i < w.ticks.size() && w.ticks[i] <= lastTick; ++i)
                        chords.push_back(w.chords[i]);
                  PlayMark m = verdict == "impossible" ? PlayMark::IMPOSSIBLE : PlayMark::OUT_OF_REACH;
                  for (const Chord* c : chords)
                        for (const Note* note : c->notes())
                              markOver(note, m);
                  QString noteText = (kind == "jete" || kind == "group") ? names.join(" ")
                                     : names.front() + QString(" ") + QChar(0x2026) + " " + names.back() + QString(" (%1 notes)").arg(names.size());
                  addRow(from, lastTick, trk, staffName, kind, verdict, reason, noteText);
                  }
            }
      }

//---------------------------------------------------------
//   checkTremolos (S13)
//    every unmeasured "between notes" tremolo: its chord and the next in the voice; single notes only
//    (visible ones), no harmonics. A measured one (one or two strokes: eighths or sixteenths) is a
//    written-out alternation, not judged as a fingered tremolo: three strokes are the unmeasured sign
//    (Forsyth p. 357; Kennan & Grantham p. 60), the fingered tremolo is usually unmeasured (Kennan &
//    Grantham p. 62), and no rule gives the pace at which a measured one becomes a tremolo (Forsyth
//    p. 350). Never red (fingeredTremolo).
//---------------------------------------------------------

// where Forsyth gives the instrument's stretch on one string and across two (the figures of span0 / crossMax)
static QString forsythReach(const StringInstrument& in)
      {
      if (in.name == "Viola")
            return "p. 391";
      if (in.name == "Cello")
            return "p. 425";
      if (in.name == "Double bass")
            return "p. 441";
      return "p. 357 fn";
      }

static std::vector<Note*> visibleNotes(const Chord* c)
      {
      std::vector<Note*> out;
      for (Note* n : c->notes())
            if (n->visible())
                  out.push_back(n);
      return out;
      }

void Pass::checkTremolos(int st, Part* part, const QString& staffName, const StaffTexts& tx, const Walked* walked)
      {
      auto nameOf = [this](const Chord* c, const Note* n) {
            return c->notes().size() == 1 ? topName(c) : tpcName(n->tpc1(), n->ppitch());     // beside a hidden note
            };
      for (int v = 0; v < VOICES; ++v) {
            int trk = st * VOICES + v;
            const Walked& w = walked[v];
            for (size_t i = 0; i + 1 < w.chords.size(); ++i) {
                  Chord* a = w.chords[i];
                  Tremolo* t = a->tremolo();
                  if (!t || !t->twoNotes() || t->chord1() != a)
                        continue;
                  if (t->tremoloType() == TremoloType::C8 || t->tremoloType() == TremoloType::C16)
                        continue;                 // measured
                  Chord* b = w.chords[i + 1];
                  int t0 = w.ticks[i];
                  const StringInstrument in = tunedAt(part, a->tick(), tx);
                  if (!in.valid())
                        continue;
                  const std::vector<Note*> va = visibleNotes(a), vb = visibleNotes(b);
                  if (va.size() != 1 || vb.size() != 1)
                        continue;
                  Note* na = va[0];
                  Note* nb = vb[0];
                  if (na->headGroup() == NoteHead::Group::HEAD_DIAMOND || nb->headGroup() == NoteHead::Group::HEAD_DIAMOND)
                        continue;
                  TremoloResult res = fingeredTremolo(in, na->ppitch(), nb->ppitch());
                  if (res.fine)
                        continue;
                  markOver(na, PlayMark::OUT_OF_REACH);
                  markOver(nb, PlayMark::OUT_OF_REACH);
                  QString reason = res.wide
                        ? "fingered tremolo too wide (" + intervalName(res.interval) + "): beyond the hand's stretch on one string "
                          "or two adjacent strings (Forsyth " + forsythReach(in) + ")"
                        : "fingered tremolo across strings " + stringName(in, res.lower) + QChar(0x2013)
                          + stringName(in, res.upper) + " (" + intervalName(res.interval) + ")";
                  addRow(t0, w.ticks[i + 1], trk, staffName, "tremolo", "outOfReach", reason,
                         nameOf(a, na) + " " + QChar(0x2194) + " " + nameOf(b, nb));
                  }
            }
      }

//---------------------------------------------------------
//   Harp (H1, H2), timpani (P1), keyboards (K1): the owner's approved spec,
//   diagrams-spec-htk.md (2026-10-08)
//---------------------------------------------------------

// the id and long name of the part's instrument in force at a tick, else the part's own
static void partIdName(Part* part, int tick, QString* id, QString* name)
      {
      const Instrument* in = stretchAt(part, tick).in;
      *id = in->instrumentId();
      *name = in->longNames().isEmpty() ? QString() : plainText(in->longNames().front().name());
      if (id->isEmpty() && name->isEmpty()) {
            *id = part->instrumentId();
            *name = plainText(part->longName());
            if (name->isEmpty())
                  *name = plainText(part->partName());
            }
      }

// every name that says what the instrument in force is: its own; the part's names too while the part's first instrument
// is in force (or one with neither an id nor a name)
static QStringList nameList(Part* part, int tick)
      {
      QString id, name;
      partIdName(part, tick, &id, &name);
      const Instrument* in = stretchAt(part, tick).in;
      if (in != part->instrument() && !(in->instrumentId().isEmpty() && in->longNames().isEmpty()))
            return { name };
      return { name, plainText(part->longName()), plainText(part->partName()) };
      }

static QString partNames(Part* part, int tick)
      {
      return nameList(part, tick).join(" | ");
      }

// the family of the part's instrument in force at a tick
static Family familyOf(Part* part, int tick)
      {
      QString id, name;
      partIdName(part, tick, &id, &name);
      if (isHarp(id, name))
            return Family::HARP;
      if (isTimpani(id, name))
            return Family::TIMPANI;
      if (isAccordion(id, name))
            return Family::ACCORDION;       // before the keyboards: a part named for one is an accordion
      // a guitar: the id, else the name; the part's own names may also rule it out (a part renamed "Bass Guitar")
      const QString names = partNames(part, tick);
      // an organ (O1-O6, K1 with the pedal by role): before the keyboards; electronic organs and harmoniums stay keyboards
      if (organKind(id, names) == OrganKind::ORGAN)
            return Family::ORGAN;
      // a one-staff pedal part right after an organ part ("Organ" + "Pedal")
      if (part->nstaves() == 1 && organPedalName(names)) {
            const QList<Part*>& parts = contextParts(part->score());
            const int idx = parts.indexOf(part->masterPart());
            if (idx > 0 && familyOf(parts[idx - 1], 0) == Family::ORGAN)
                  return Family::ORGAN;
            }
      if (isGuitar(id, names))
            return Family::GUITAR;
      if (isSteelNamedGuitar(id, names)) {
            // six strings near the standard tuning (the lowest in B1-A2, an octave either way for an import's
            // octave error), or no String Data (the default)
            const Instrument* ins = stretchAt(part, tick).in;
            const QList<instrString>& data = ins->stringData()->stringList();
            if (data.isEmpty())
                  return Family::GUITAR;
            if (data.size() == GUITAR_STRINGS) {
                  int low = 999;
                  for (const instrString& s : data)
                        low = std::min(low, s.pitch + ins->transpose().chromatic);
                  for (int shift : { 0, -12, 12 })
                        if (low + shift >= GUITAR_LOW_WINDOW_LO && low + shift <= GUITAR_LOW_WINDOW_HI)
                              return Family::GUITAR;
                  }
            }
      if (frettedKind(id, names) != Fretted::NONE)
            return Family::FRETTED;
      if (isKeyboard(id, name) && part->nstaves() >= 2)
            return Family::KEYBOARD;
      if (brassType(id, name) != Brass::NONE)
            return Family::BRASS;
      return Family::NONE;
      }

// An organ part for the skip list (critic S1, N7): the organ family, or a part whose name says organ whatever its id (an
// export that called the instrument "Violin" under the part name "Organ 2"): no check chosen by a wind, brass, bowed,
// mallet or voice id, and checkClefs reads it as an organ
static bool organSkip(Part* part, int tick)
      {
      return familyOf(part, tick) == Family::ORGAN || organKind("", partNames(part, tick)) != OrganKind::NONE;
      }

// the part's stretches put together while organSkip stays the same (one, but for an organ part changed to another
// instrument or the other way): the checks organ parts skip run on the others
struct OrganRegion { Stretch span; bool organ; };

static std::vector<OrganRegion> organRegions(Part* part)
      {
      std::vector<OrganRegion> out;
      for (const Stretch& st : stretches(part)) {
            const bool organ = organSkip(part, st.start());
            if (!out.empty() && out.back().organ == organ)
                  out.back().span.to = st.to;
            else
                  out.push_back({ st, organ });
            }
      return out;
      }

// The hand a hand text (L.H., R.H., m.s., m.d.) gives the chords of the voice it is written in: from
// its tick on, until the next hand text of that voice or a rest longer than a measure.
const std::map<const Chord*, int>& Pass::handTexts(Part* part) const
      {
      auto found = _handTexts.find(part);
      if (found != _handTexts.end())
            return found->second;
      std::map<const Chord*, int>& out = _handTexts[part];
      static const QRegularExpression RH_TEXT("^(?:r\\.?\\s?h\\.?|m\\.?\\s?d\\.?)$", QRegularExpression::CaseInsensitiveOption);
      static const QRegularExpression LH_TEXT("^(?:l\\.?\\s?h\\.?|m\\.?\\s?s\\.?)$", QRegularExpression::CaseInsensitiveOption);
      std::map<int, std::vector<std::pair<int, int>>> events;     // track -> [tick, hand]
      for (Segment* s = _score->firstSegment(SegmentType::ChordRest); s; s = s->next1(SegmentType::ChordRest))
            for (Element* e : s->annotations()) {
                  if (!e->isStaffText() || e->track() < part->startTrack() || e->track() >= part->endTrack())
                        continue;
                  QString t = plainText(toTextBase(e)->xmlText()).simplified();
                  if (RH_TEXT.match(t).hasMatch())
                        events[e->track()].push_back({ s->tick().ticks(), 0 });
                  else if (LH_TEXT.match(t).hasMatch())
                        events[e->track()].push_back({ s->tick().ticks(), 1 });
                  }
      for (const auto& ev : events) {
            size_t next = 0;
            int hand = -1, end = -1;
            for (Segment* s = _score->firstSegment(SegmentType::ChordRest); s; s = s->next1(SegmentType::ChordRest)) {
                  Element* e = s->element(ev.first);
                  if (!e || !e->isChord())
                        continue;
                  const int tick = s->tick().ticks();
                  if (hand >= 0 && end >= 0 && tick - end > s->measure()->ticks().ticks())
                        hand = -1;
                  while (next < ev.second.size() && ev.second[next].first <= tick)
                        hand = ev.second[next++].second;
                  if (hand >= 0) {
                        out[toChord(e)] = hand;
                        for (Chord* g : toChord(e)->graceNotes())
                              out[g] = hand;
                        }
                  end = tick + toChord(e)->actualTicks().ticks();
                  }
            }
      return out;
      }

std::vector<PartMoment> Pass::partMoments(Part* part) const
      {
      std::map<std::pair<int, int>, PartMoment> byKey;
      int first = part->staff(0)->idx();
      const std::map<const Chord*, int>& texts = handTexts(part);
      for (Segment* s = firstCR(); s; s = nextCR(s)) {
            for (int track = part->startTrack(); track < part->endTrack(); ++track) {
                  Element* e = s->element(track);
                  if (!e || !e->isChord())
                        continue;
                  Chord* c = toChord(e);
                  int tick = c->tick().ticks();
                  int hand = c->vStaffIdx() - first, own = c->staffIdx() - first;
                  auto text = texts.find(c);
                  if (text != texts.end())
                        hand = own = text->second;
                  auto add = [&](Chord* ch, int grace, int sub, int end) {
                        PartMoment& m = byKey[{ tick, sub }];
                        m.tick = tick;
                        m.sub = sub;
                        for (Note* n : ch->notes()) {
                              if (!n->visible())
                                    continue;     // hidden notes are not played: no hand, drum or pedal for them
                              int e2 = end;
                              if (grace < 0) {
                                    const Chord* lc = n->lastTiedNote()->chord();
                                    e2 = (lc->tick() + lc->actualTicks()).ticks();
                                    }
                              m.notes.push_back({ n, ch, grace, e2, hand, n->tieBack() == nullptr, own, text != texts.end() });
                              }
                        };
                  const QVector<Chord*>& graces = c->graceNotes();
                  for (int g = 0; g < graces.size(); ++g)
                        add(graces[g], g, graces[g]->isGraceAfter() ? 1 + g : g - graces.size(), tick);
                  add(c, -1, 0, -1);
                  }
            }
      std::vector<PartMoment> out;
      for (auto& m : byKey)
            out.push_back(m.second);
      return out;
      }

// The capo (Staff Text Properties; the text's words are not read). MuseScore leaves the stored pitch as it is, the shape
// fretted from the capo (what TAB shows, StringData), and Note::ppitch adds the capo to the sound, once playback has read
// the capo texts (Score::updateCapo). The pitch without it is read against the strings as tuned: open strings are open and
// frets count from the capo
static int fretPitch(const Note* n)
      {
      return n->ppitch() - std::max(0, n->staff()->capo(n->chord()->tick()) - 1);
      }

// the capo in force on a part, in frets, from the texts themselves (0 none; the text's property is 1 for "no capo", n + 1
// for fret n)
int Pass::capoAt(Part* part, int tick)
      {
      auto found = _capos.find(part);
      if (found == _capos.end()) {
            StateList& list = _capos[part];
            for (Segment* s = _score->firstSegment(SegmentType::ChordRest); s; s = s->next1(SegmentType::ChordRest))
                  for (Element* e : s->annotations())
                        if (e->isStaffTextBase() && e->track() >= part->startTrack() && e->track() < part->endTrack()
                            && toStaffTextBase(e)->capo() > 0 && !toStaffTextBase(e)->xmlText().isEmpty())
                              list.changes.push_back({ s->tick().ticks(), toStaffTextBase(e)->capo() - 1 });
            found = _capos.find(part);
            }
      return found->second.valueAt(tick, 0);
      }

// a row about some notes of a moment, at the first of them; they are marked red or dark yellow
void Pass::momentRow(const PartMoment& m, const std::vector<const PartNote*>& on, const QString& staff, const QString& kind,
                     bool red, const QString& reason)
      {
      if (on.empty())
            return;
      std::vector<const PartNote*> sorted = on;
      std::stable_sort(sorted.begin(), sorted.end(), [](const PartNote* a, const PartNote* b) { return a->note->ppitch() < b->note->ppitch(); });
      QStringList names;
      for (const PartNote* n : sorted) {
            QString nm = tpcName(n->note->tpc1(), fretPitch(n->note));
            if (!names.contains(nm))
                  names << nm;
            if (red)
                  mark(n->note, PlayMark::IMPOSSIBLE);
            else
                  warnNote(n->note, kind);
            }
      addRow(m.tick, m.tick, on.front()->chord->track(), staff, kind, red ? "impossible" : "risky", reason, names.join(" + "));
      _res.rows.back().grace = on.front()->grace;
      if (red)
            _res.impossible++;
      else
            countLast();
      }

//---------------------------------------------------------
//   checkWindDynamics
//    W2 (woodwinds) / B1 (brass), the owner's spec SPEC-w2b1: a note in a register band at a
//    level the books call hard (dark yellow) or impossible (red), or a note for the panel only
//    (playabilitywindsdyn.h, generated from tools/playability/w2b1_rules.py). The level is the
//    dynamics and hairpins' at the note's chord (levelAt); bands are sounding pitches, or
//    written (sounding - writtenTranspose). Tied continuations are not checked again. One row per
//    moment and rule; a "run" rule (SX1, SX2) one row per run of the same note in a voice. The SX
//    saxophone altissimo rows (reg) have kind "register", the others "dynamic".
//---------------------------------------------------------

double Pass::windLevel(const Note* n, int tick)
      {
      int st = n->staffIdx();
      return levelAt(staffTexts(st).dyn, _hairpins[st], tick);
      }

void Pass::checkWindDynamics(Part* part, const QString& staffName)
      {
      bool any = false;
      for (auto i = part->instruments()->begin(); i != part->instruments()->end(); ++i)
            if (!windAt(part, i->first).isEmpty())
                  any = true;
      if (!any)
            return;
      std::map<int, StaffTexts> texts;
      std::map<std::pair<const WindDynRule*, int>, int> runs;     // [run rule, track] -> the note of the run in progress
      std::map<int, int> lastEnd;                                  // track -> where its last note's sound ends
      for (const PartMoment& m : partMoments(part)) {
            // a rest or a gap before this moment ends the runs of that track (critic 2026-12-23)
            for (const PartNote& pn : m.notes) {
                  const int t = pn.chord->track();
                  auto le = lastEnd.find(t);
                  if (le == lastEnd.end() || m.tick <= le->second)
                        continue;
                  for (auto it = runs.begin(); it != runs.end();)
                        it = it->first.second == t ? runs.erase(it) : std::next(it);
                  }
            for (const PartNote& pn : m.notes)
                  lastEnd[pn.chord->track()] = std::max(lastEnd.count(pn.chord->track()) ? lastEnd[pn.chord->track()] : 0, pn.end);
            QString id = windAt(part, m.tick);
            auto wd = windData().find(id);
            if (wd == windData().end())
                  continue;
            const int tr = writtenTranspose(part, m.tick, id, wd->second.tr);
            std::vector<double> levels;
            for (const PartNote& n : m.notes) {
                  int st = n.note->staffIdx();
                  if (!texts.count(st))
                        texts[st] = staffTexts(st);
                  levels.push_back(levelAt(texts[st].dyn, _hairpins[st], m.tick));
                  }
            for (const WindDynRule& r : windDynRules()) {
                  if (r.kind == WindDynKind::NOTE)
                        continue;
                  std::vector<const PartNote*> on;
                  for (size_t k = 0; k < m.notes.size(); ++k)
                        if (m.notes[k].attack && windRuleHits(r, id, tr, m.notes[k].note->ppitch(), levels[k]))
                              on.push_back(&m.notes[k]);
                  const QString kind = r.reg ? "register" : "dynamic";
                  const bool red = r.kind == WindDynKind::RED;
                  if (r.run) {
                        // one row per run of the same note repeated in a voice; every note keeps its mark
                        std::vector<const PartNote*> fresh;
                        std::map<int, int> now;           // track -> the pitch hitting the rule now
                        for (const PartNote* pn : on) {
                              const int track = pn->chord->track(), p = pn->note->ppitch();
                              auto run = runs.find({ &r, track });
                              if (run != runs.end() && run->second == p)
                                    red ? mark(pn->note, PlayMark::IMPOSSIBLE) : warnNote(pn->note, kind);
                              else
                                    fresh.push_back(pn);
                              now[track] = p;
                              }
                        for (const PartNote& pn : m.notes)
                              if (pn.attack)
                                    runs[{ &r, pn.chord->track() }] = now.count(pn.chord->track()) ? now[pn.chord->track()] : -1;
                        on = fresh;
                        }
                  momentRow(m, on, staffName, kind, red, QString(r.text) + " (" + r.source + ")");
                  }
            }
      }

//---------------------------------------------------------
//   checkChimes (P4, owner-approved 2026-10-11)
//---------------------------------------------------------

constexpr int CHIMES_MAX_NOTES = 2;     // Adler p. 442; Sevsay p. 155: two players can take two notes each

static bool isChimes(const QString& id, const QString& name)
      {
      static const QRegularExpression NAME("tubular|\\bchimes?\\b", QRegularExpression::CaseInsensitiveOption);
      if (!id.isEmpty())
            return id == "pitched-percussion.tubular-bells" || id == "tubular-bells" || id == "chimes";
      return NAME.match(name).hasMatch() && !name.contains("wind", Qt::CaseInsensitive);
      }

// a moment where a note starts and more than two different pitches sound (held and tied-over notes count)
void Pass::checkChimes(Part* part, const QString& staffName)
      {
      QString id, name;
      partIdName(part, _span.start(), &id, &name);
      if (!isChimes(id, name))
            return;
      const std::vector<PartMoment> moments = partMoments(part);
      std::vector<const PartNote*> on;          // sounding, in the order they were struck
      for (const PartMoment& m : moments) {
            if (m.sub != 0)
                  continue;
            on.erase(std::remove_if(on.begin(), on.end(), [&](const PartNote* pn) { return pn->end <= m.tick; }), on.end());
            for (const PartNote& pn : m.notes)
                  if (pn.end > m.tick)
                        on.push_back(&pn);
            if (!m.attack())
                  continue;
            std::set<int> pitches;
            for (const PartNote* pn : on)
                  pitches.insert(pn->note->ppitch());
            if (int(pitches.size()) > CHIMES_MAX_NOTES)
                  momentRow(m, on, staffName, "chimes", false,
                            "more than two chime notes at once (two players can take two each) (solo and section) (Adler p. 442; Sevsay p. 155)");
            }
      }

//---------------------------------------------------------
//   checkLedgerLines (G7, SPEC-g7g8, owner-approved 2026-10-11)
//    ledger lines from the note's displayed line (Note::line(): after clef and ottava), counted
//    exactly as Chord::addLedgerLines draws them, on 5-line pitched staves only. Instruments
//    that read one clef: more than LEDGER_OTTAVA_MAX, 8va / 15ma / 8vb (Adler p. 767); the
//    multi-clef instruments (C1_MULTI_CLEF_IDS) are left to C1-CLEF-CHANGE (SPEC-c1c3, which
//    replaced the double-bass rule). Grace and small notes count.
//    One row per chord and rule, kind "ledger".
//---------------------------------------------------------

static int ledgerLines(const Note* n, int stepOffset)
      {
      const int lineBelow = 8;                  // a 5-line staff's bottom line
      int l = n->line() + stepOffset;
      if (l < -1)
            return (-l) / 2;                    // -2/-3: one line, -4/-5: two, ...
      if (l > lineBelow + 1)
            return (l - lineBelow) / 2;         // 10/11: one line, 12/13: two, ...
      return 0;
      }

void Pass::checkLedgerLines(Part* part, const QString& staffName)
      {
      for (Segment* s = _score->firstSegment(SegmentType::ChordRest); s; s = s->next1(SegmentType::ChordRest)) {
            for (int track = part->startTrack(); track < part->endTrack(); ++track) {
                  Element* el = s->element(track);
                  if (!el || !el->isChord())
                        continue;
                  Chord* main = toChord(el);
                  Fraction tick = s->tick();
                  if (multiClefAt(part, tick))
                        continue;                     // C1-CLEF-CHANGE covers it
                  auto check = [&](Chord* c, int grace) {
                        Staff* st = _score->staff(c->staffIdx() + c->staffMove());
                        if (!st || st->lines(tick) != 5)
                              return;
                        const StaffType* type = st->staffType(tick);
                        if (!type || type->group() != StaffGroup::STANDARD)
                              return;
                        std::vector<Note*> hits;
                        for (Note* n : c->notes()) {
                              int k = ledgerLines(n, type->stepOffset());
                              if (k > LEDGER_OTTAVA_MAX)
                                    hits.push_back(n);
                              }
                        if (hits.empty())
                              return;
                        std::stable_sort(hits.begin(), hits.end(), [](const Note* a, const Note* b) { return a->ppitch() < b->ppitch(); });
                        QStringList names;
                        for (Note* n : hits) {
                              warnNote(n, "ledger");
                              QString nm = tpcName(n->tpc1(), n->ppitch());
                              if (!names.contains(nm))
                                    names << nm;
                              }
                        QString reason = QString("more than %1 ledger lines: consider 8va / 15ma / 8vb (solo and section) (Adler p. 767)")
                                         .arg(LEDGER_OTTAVA_MAX);
                        addRow(tick.ticks(), tick.ticks(), track, staffName, "ledger", "risky", reason, names.join(" + "));
                        _res.rows.back().grace = grace;
                        countLast();
                        };
                  const QVector<Chord*>& graces = main->graceNotes();
                  for (int g = 0; g < graces.size(); ++g)
                        check(graces[g], g);
                  check(main, -1);
                  }
            }
      }

//---------------------------------------------------------
//   checkWindDivisi (G8, SPEC-g7g8, owner-approved 2026-10-11)
//    a staff or system text on a woodwind or brass staff (windAt) with "div.", "div" or "divisi"
//    as a whole word (also in "non div."): divisi is for strings (Adler p. 179). A text cannot be
//    coloured, so the first chord on the staff at (else after) its tick is marked.
//---------------------------------------------------------

void Pass::checkWindDivisi(Part* part, const QString& staffName)
      {
      static const QRegularExpression DIV(WIND_DIVISI_WORDS, QRegularExpression::CaseInsensitiveOption);
      for (Segment* s = firstCR(); s; s = nextCR(s)) {
            for (Element* e : s->annotations()) {
                  if (!(e->isStaffText() || e->isSystemText()))
                        continue;
                  int st = e->staffIdx();
                  if (st < 0 || _score->staff(st)->part() != part)
                        continue;
                  int tick = s->tick().ticks();
                  QString text = plainText(toTextBase(e)->xmlText()).simplified();
                  QString reason;
                  if (!windAt(part, tick).isEmpty()) {
                        if (!DIV.match(text).hasMatch())
                              continue;
                        reason = "divisi is for strings; use a 2 / 1. / 2. (solo and section) (Adler p. 179)";
                        }
                  else {
                        // a single string player: divisi splits a section's players (Kennan & Grantham p. 31; Adler p. 12)
                        const StringInstrument& in = instrumentAt(part, Fraction::fromTicks(tick));
                        if (!in.valid() || in.section || divState(text) != 1)
                              continue;
                        reason = "div. in a part named as one player: one player cannot divide; name the part as a section, "
                                 "or the notes are a multiple stop (solo) (Kennan & Grantham p. 31; Adler p. 12)";
                        }
                  Chord* chord = nullptr;
                  for (Segment* t = s; t && !chord; t = t->next1(SegmentType::ChordRest))
                        for (int v = 0; v < VOICES && !chord; ++v) {
                              Element* c = t->element(st * VOICES + v);
                              if (c && c->isChord() && !toChord(c)->notes().empty())
                                    chord = toChord(c);
                              }
                  if (chord)
                        for (Note* n : chord->notes())
                              warnNote(n, "divisi");
                  addRow(tick, tick, chord ? chord->track() : st * VOICES, staffName, "divisi", "risky", reason, "\"" + text + "\"");
                  countLast();
                  }
            }
      }

//---------------------------------------------------------
//   N1 uncancelled techniques, N2 shared-staff accidentals, T1 stopped horn, T2 left-hand pizz.,
//   T3 timpani pedal glissando, T4 flutter-tongue on double reeds (SPEC-n1n2t, owner-approved
//   2026-10-11). Word lists in playabilityrules.h; every row "risky" (dark yellow).
//---------------------------------------------------------

// a word list as whole words, any case
static QRegularExpression wordList(const QString& alternatives)
      {
      return QRegularExpression("(?<!\\w)(?:" + alternatives + ")(?!\\w)",
                                QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption);
      }

// the instrument families of the wind passes (windAt): woodwinds and saxophones; every other id is brass
static QString windFamily(const Part* part, int tick)
      {
      QString id = windAt(part, tick);
      auto wd = windData().find(id);
      return wd == windData().end() ? QString() : QString(wd->second.family);
      }

static bool isWoodwindFamily(const QString& f)
      {
      return f == "Flutes" || f == "Oboes" || f == "Clarinets" || f == "Bassoons" || f == "Saxophones";
      }

static bool isBrassAt(Part* part, int tick)
      {
      if (!windAt(part, tick).isEmpty())
            return !isWoodwindFamily(windFamily(part, tick));
      QString id, name;
      partIdName(part, tick, &id, &name);
      return brassType(id, name) != Brass::NONE;
      }

static bool isHornAt(Part* part, int tick)
      {
      if (windAt(part, tick) == "horn")
            return true;
      QString id, name;
      partIdName(part, tick, &id, &name);
      return windAt(part, tick).isEmpty() && brassType(id, name) == Brass::HORN;
      }

const InstrumentFacts& Pass::facts(const Part* cpart, int tick) const
      {
      std::vector<InstrumentFacts>& list = _facts[cpart];
      if (list.empty()) {
            Part* part = const_cast<Part*>(cpart);
            for (const Stretch& st : stretches(part)) {
                  InstrumentFacts f;
                  const int t = st.start();
                  f.span = st;
                  Playability::partIdName(part, t, &f.id, &f.name);
                  f.names = Playability::nameList(part, t);
                  f.joined = Playability::partNames(part, t);
                  f.family = Playability::familyOf(part, t);
                  f.organSkip = Playability::organSkip(part, t);
                  f.wind = Playability::windAt(part, t);
                  f.windFamily = Playability::windFamily(part, t);
                  f.brass = Playability::isBrassAt(part, t);
                  f.horn = Playability::isHornAt(part, t);
                  list.push_back(f);
                  }
            }
      const Fraction at = Fraction::fromTicks(std::max(tick, 0));
      for (const InstrumentFacts& f : list)
            if (f.span.has(at))
                  return f;
      return list.front();
      }

static bool hasArticulation(const Chord* c, SymId id)
      {
      for (const Articulation* a : c->articulations())
            if (a->symId() == id)
                  return true;
      return false;
      }

// a staff's staff and system texts, in score order
std::vector<Pass::TechText> Pass::techTexts(int st) const
      {
      std::vector<TechText> out;
      for (Segment* s = firstCR(); s; s = nextCR(s))
            for (Element* e : s->annotations()) {
                  if (!(e->isStaffText() || e->isSystemText()) || e->staffIdx() != st)
                        continue;
                  QString text = plainText(toTextBase(e)->xmlText()).simplified();
                  if (!text.isEmpty())
                        out.push_back({ s->tick().ticks(), s, text });
                  }
      return out;
      }

// the first chord on the staff at (else after) the segment: where a text's mark goes (G8)
Chord* Pass::firstChordFrom(Segment* s, int st) const
      {
      for (Segment* t = s; t; t = t->next1(SegmentType::ChordRest))
            for (int v = 0; v < VOICES; ++v) {
                  Element* c = t->element(st * VOICES + v);
                  if (c && c->isChord() && !toChord(c)->notes().empty())
                        return toChord(c);
                  }
      return nullptr;
      }

// a row for a text, its first chord marked
void Pass::textRow(const TechText& t, int st, const QString& staffName, const QString& kind, const QString& reason)
      {
      Chord* chord = firstChordFrom(t.seg, st);
      if (chord)
            for (Note* n : chord->notes())
                  warnNote(n, kind);
      addRow(t.tick, t.tick, chord ? chord->track() : st * VOICES, staffName, kind, "risky", reason, "\"" + t.text + "\"");
      countLast();
      }

// a technique's text state: 1 on, 0 cancelled, -1 neither (cancel words first: "sans sourdine" is not "sourdine")
static std::function<int(const QString&)> wordState(const QString& on, const QString& off)
      {
      const QRegularExpression ON = wordList(on), OFF = wordList(off);
      return [ON, OFF](const QString& t) { return OFF.match(t).hasMatch() ? 0 : ON.match(t).hasMatch() ? 1 : -1; };
      }

static int hornStopState(const QString& t)
      {
      static const std::function<int(const QString&)> f = wordState(N1_HORN_STOP_ON, N1_HORN_STOP_OFF);
      return f(t);
      }

//---------------------------------------------------------
//   checkTechniqueCancels (N1)
//    per staff, a technique switched on again by a text while it is still on (no cancel word in
//    between): the player was never told to go back. The second "on" text is marked. A technique
//    still on at the end, a cancel with nothing to cancel, a second text saying the same at the
//    very tick it was switched on, a repeat in parentheses and a repeat with no note since the first
//    text, are not marked.
//---------------------------------------------------------

void Pass::checkTechniqueCancels(Part* part, const QString& staffName)
      {
      enum Scope { PITCHED, STRINGS, BRASS, TRUMPET_BRASS, HORN };
      struct Technique {
            Scope scope;
            const char* label;
            const char* cancel;
            const char* sources;
            std::function<int(const QString&)> state;
            };
      static const QString ord = N1_ORD_WORDS;
      static const std::function<int(const QString&)> special = wordState(N1_SPECIAL_PIZZ_ON, QString(N1_SPECIAL_PIZZ_OFF) + "|" + ord);
      static const std::vector<Technique> TECHNIQUES = {
            { PITCHED, "senza / non vibrato", "con vibrato / normale / ord.",
              "Adler p. 171; Kennan & Grantham p. 66; Sevsay pp. 32, 122; Blatter p. 40",
              wordState(N1_VIB_ON, QString(N1_VIB_OFF) + "|" + ord) },
            { STRINGS, "con sordino", "senza sordino", "Kennan & Grantham p. 64; Sevsay p. 47; Blatter p. 36",
              wordState(N1_STR_MUTE_ON, N1_STR_MUTE_OFF) },
            { BRASS, "con sordino", "senza sordino / open", "Adler pp. 322, 333-334; Kennan & Grantham p. 133; Blatter p. 143",
              wordState(N1_BRASS_MUTE_ON, N1_BRASS_MUTE_OFF) },
            { TRUMPET_BRASS, "con sordino / gestopft", "senza sordino / open / offen",
              "Adler pp. 322, 333-334; Kennan & Grantham p. 133; Blatter p. 143",
              wordState(QString(N1_BRASS_MUTE_ON) + "|" + N1_TRUMPET_MUTE_ON, N1_BRASS_MUTE_OFF) },
            // plain pizz.: the strings pass's pizzState, a special pizzicato is its own technique
            { STRINGS, "pizz.", "arco", "Adler p. 34; Kennan & Grantham p. 8; Sevsay p. 41; Blatter p. 27; Jacob p. 16",
              [](const QString& t) { return special(t) == 1 ? -1 : pizzState(t); } },
            { STRINGS, "special pizzicato", "arco / ord.", "Kennan & Grantham p. 66", special },
            { STRINGS, "col legno", "ord. / naturale / normale", "Adler p. 33; Sevsay p. 41; Blatter pp. 37-38",
              wordState(N1_COL_LEGNO_ON, ord) },
            { STRINGS, "sul ponticello", "ord. / naturale / normale", "Adler p. 33; Blatter pp. 37-38",
              wordState(N1_PONT_ON, ord) },
            { STRINGS, "sul tasto", "ord. / naturale / normale", "Adler p. 33; Blatter pp. 37-38",
              wordState(N1_TASTO_ON, ord) },
            { HORN, "stopped", "open / offen / aperto", "Adler p. 323", hornStopState },
            };
      for (int si = 0; si < part->nstaves(); ++si) {
            int st = part->staff(si)->idx();
            Staff* staff = _score->staff(st);
            std::vector<int> onBar(TECHNIQUES.size(), -1), onTick(TECHNIQUES.size(), -1);
            std::vector<Segment*> onSeg(TECHNIQUES.size(), nullptr);
            for (const TechText& t : techTexts(st)) {
                  const Fraction tick = Fraction::fromTicks(t.tick);
                  const bool trumpet = windFamily(part, t.tick) == "Trumpets";
                  const bool brass = isBrassAt(part, t.tick);
                  for (size_t k = 0; k < TECHNIQUES.size(); ++k) {
                        const Technique& tq = TECHNIQUES[k];
                        bool applies = false;
                        switch (tq.scope) {
                              case PITCHED: applies = !staff->isDrumStaff(tick); break;
                              case STRINGS: applies = instrumentAt(part, tick).valid(); break;
                              case BRASS: applies = brass && !trumpet; break;
                              case TRUMPET_BRASS: applies = brass && trumpet; break;
                              case HORN: applies = isHornAt(part, t.tick); break;
                              }
                        if (!applies)
                              continue;
                        int v = tq.state(t.text);
                        if (v == 0)
                              onBar[k] = -1;
                        else if (v == 1) {
                              if (onBar[k] >= 0 && t.tick == onTick[k])
                                    continue;           // two texts saying it at the same moment: one instruction
                              // a reminder in parentheses, or with no note since the first text, cancels nothing
                              const Chord* since = onBar[k] >= 0 ? firstChordFrom(onSeg[k], st) : nullptr;
                              const bool reminder = t.text.startsWith('(') && t.text.endsWith(')');
                              if (onBar[k] >= 0 && (reminder || !since || since->tick().ticks() >= t.tick))
                                    continue;
                              if (onBar[k] >= 0)
                                    textRow(t, st, staffName, "technique",
                                            QString("\"%1\" again with no \"%2\" since bar %3: the player was never told to go back "
                                                    "(solo and section) (%4)").arg(tq.label, tq.cancel).arg(onBar[k]).arg(tq.sources));
                              else {
                                    onBar[k] = barOf(tick);
                                    onTick[k] = t.tick;
                                    onSeg[k] = t.seg;
                                    }
                              }
                        }
                  }
            }
      }

//---------------------------------------------------------
//   checkFlutterTies (N1, flutter-tongue: owner 2026-10-11, the tied case only)
//    woodwind and brass staves: a note with single-note tremolo strokes under a flutter text (in
//    force since the last cancel word, or at the note) tied into a note without strokes, with no
//    ord. / nat. / norm. text at the plain note's tick: the plain note is marked (Gould, Behind
//    Bars p. 247; cancel words p. 495). Untied plain notes after flutter notes need no word.
//---------------------------------------------------------

void Pass::checkFlutterTies(Part* part, const QString& staffName)
      {
      static const QRegularExpression ON = wordList(N1_FLUTTER_ON), OFF = wordList(N1_FLUTTER_OFF);
      for (int si = 0; si < part->nstaves(); ++si) {
            int st = part->staff(si)->idx();
            StateList flutter;
            std::set<int> cancelTicks;
            for (const TechText& t : techTexts(st)) {
                  if (OFF.match(t.text).hasMatch()) {
                        flutter.changes.push_back({ t.tick, 0 });
                        cancelTicks.insert(t.tick);
                        }
                  else if (ON.match(t.text).hasMatch())
                        flutter.changes.push_back({ t.tick, 1 });
                  }
            if (flutter.changes.empty())
                  continue;
            auto strokes = [](const Chord* c) { return c->tremolo() && !c->tremolo()->twoNotes(); };
            for (Segment* s = firstCR(); s; s = nextCR(s)) {
                  int tick = s->tick().ticks();
                  if (windAt(part, tick).isEmpty() && !isBrassAt(part, tick))
                        continue;
                  for (int track = st * VOICES; track < st * VOICES + VOICES; ++track) {
                        Element* e = s->element(track);
                        if (!e || !e->isChord() || !strokes(toChord(e)) || !flutter.on(tick))
                              continue;
                        for (Note* n : toChord(e)->notes()) {
                              Note* plain = n->tieFor() ? n->tieFor()->endNote() : nullptr;
                              if (!plain || strokes(plain->chord()))
                                    continue;
                              int pt = plain->chord()->tick().ticks();
                              if (cancelTicks.count(pt))
                                    continue;
                              warnNote(plain, "technique");
                              addRow(pt, pt, plain->chord()->track(), staffName, "technique", "risky",
                                     "flutter-tongue tied into a plain note with no \"ord.\": mark where the flutter ends "
                                     "(solo and section) (Gould, Behind Bars p. 247)", tpcName(plain->tpc1(), plain->ppitch()));
                              countLast();
                              }
                        }
                  }
            }
      }

//---------------------------------------------------------
//   checkSharedAccidentals (N2)
//    woodwind and brass staves with two players: two voices (voice 1 the 1st player, voice 2 the
//    2nd), or one voice with two-note chords (upper note 1st, lower 2nd; a single note both, a2;
//    3+ notes skipped). In each bar each player shows its own accidental the first time it plays
//    an altered note (alteration differs from the key signature) on a staff line, even when the
//    other player already showed it there (Adler pp. 768-769; Sevsay p. 118). Same line only;
//    tied continuations skipped; grace notes not read.
//---------------------------------------------------------

void Pass::checkSharedAccidentals(Part* part, const QString& staffName)
      {
      for (int si = 0; si < part->nstaves(); ++si) {
            int st = part->staff(si)->idx();
            Staff* staff = _score->staff(st);
            for (Measure* m = _score->firstMeasure(); m; m = m->nextMeasure()) {
                  if (!_span.has(m->tick()))
                        continue;
                  if (windAt(part, m->tick().ticks()).isEmpty() && !isBrassAt(part, m->tick().ticks()))
                        continue;
                  bool used[VOICES] = {};
                  for (Segment* s = m->first(SegmentType::ChordRest); s; s = s->next(SegmentType::ChordRest))
                        for (int v = 0; v < VOICES; ++v) {
                              Element* e = s->element(st * VOICES + v);
                              if (e && e->isChord())
                                    used[v] = true;
                              }
                  if (used[2] || used[3])
                        continue;
                  const bool twoVoices = used[0] && used[1];
                  AccidentalState key;
                  key.init(staff->keySigEvent(m->tick()), staff->clef(m->tick()));
                  std::map<int, int> last[2];               // per player: line -> its last alteration there
                  for (Segment* s = m->first(SegmentType::ChordRest); s; s = s->next(SegmentType::ChordRest))
                        for (int v = 0; v < 2; ++v) {
                              Element* e = s->element(st * VOICES + v);
                              if (!e || !e->isChord())
                                    continue;
                              Chord* c = toChord(e);
                              std::vector<std::pair<Note*, std::vector<int>>> assigned;
                              const std::vector<Note*>& ns = c->notes();
                              if (twoVoices) {
                                    if (ns.size() == 1)
                                          assigned.push_back({ ns[0], { v } });
                                    }
                              else if (ns.size() == 1)
                                    assigned.push_back({ ns[0], { 0, 1 } });
                              else if (ns.size() == 2) {
                                    bool firstHigher = ns[0]->ppitch() > ns[1]->ppitch();
                                    assigned.push_back({ firstHigher ? ns[0] : ns[1], { 0 } });
                                    assigned.push_back({ firstHigher ? ns[1] : ns[0], { 1 } });
                                    }
                              for (auto& a : assigned) {
                                    Note* n = a.first;
                                    if (n->tieBack())
                                          continue;
                                    const int line = absStep(n->tpc(), n->epitch());
                                    const int alter = int(tpc2alter(n->tpc()));
                                    const int keyAlter = int(key.accidentalVal(line));
                                    const bool own = n->accidental() && n->accidental()->visible();
                                    QStringList missing;
                                    for (int p : a.second) {
                                          auto i = last[p].find(line);
                                          int prev = i == last[p].end() ? keyAlter : i->second;
                                          if (alter != keyAlter && alter != prev && !own)
                                                missing << (p == 0 ? "1st" : "2nd");
                                          last[p][line] = alter;
                                          }
                                    if (missing.isEmpty())
                                          continue;
                                    warnNote(n, "accidental");
                                    int tick = s->tick().ticks();
                                    addRow(tick, tick, c->track(), staffName, "accidental", "risky",
                                           QString("the %1 player's first %2 in the bar has no accidental of its own: its part "
                                                   "would lack it (solo and section) (Adler pp. 768-769; Sevsay p. 118)")
                                           .arg(missing.join(" and ")).arg(tpcName(n->tpc1(), n->ppitch())),
                                           tpcName(n->tpc1(), n->ppitch()));
                                    countLast();
                                    }
                              }
                  }
            }
      }

//---------------------------------------------------------
//   checkStoppedHorn (T1)
//    horn notes played stopped (the "+" articulation, or inside a "stopped" / "gestopft" / "chiuso"
//    / "bouché" text passage until open / offen / aperto) whose written pitch, as in F, is below
//    G♭3: a stopping mute is needed (Kennan & Grantham p. 134). None while a "stopping mute" /
//    "Stopfdämpfer" text is in force (until open, offen, aperto, senza sordino).
//---------------------------------------------------------

void Pass::checkStoppedHorn(Part* part, const QString& staffName)
      {
      static const std::function<int(const QString&)> muteState = wordState(T1_STOPPING_MUTE_ON, T1_STOPPING_MUTE_OFF);
      bool any = false;
      for (const Stretch& st : stretches(part))
            any |= isHornAt(part, st.start());
      if (!any)
            return;
      const int tr = windData().at("horn").tr;
      for (int si = 0; si < part->nstaves(); ++si) {
            int st = part->staff(si)->idx();
            StateList stopped, mute;
            for (const TechText& t : techTexts(st)) {
                  if (!isHornAt(part, t.tick))
                        continue;
                  int v;
                  if ((v = hornStopState(t.text)) >= 0)
                        stopped.changes.push_back({ t.tick, v });
                  if ((v = muteState(t.text)) >= 0)
                        mute.changes.push_back({ t.tick, v });
                  }
            for (Segment* s = firstCR(); s; s = nextCR(s)) {
                  int tick = s->tick().ticks();
                  if (!isHornAt(part, tick) || mute.on(tick))
                        continue;
                  for (int track = st * VOICES; track < st * VOICES + VOICES; ++track) {
                        Element* el = s->element(track);
                        if (!el || !el->isChord())
                              continue;
                        Chord* main = toChord(el);
                        auto check = [&](Chord* c, int grace) {
                              if (!hasArticulation(c, SymId::brassMuteClosed) && !stopped.on(tick))
                                    return;
                              QStringList names;
                              for (Note* n : c->notes()) {
                                    int written = n->ppitch() - tr;
                                    if (n->tieBack() || written >= STOPPED_HORN_LOW)
                                          continue;
                                    markOver(n, PlayMark::OUT_OF_REACH);
                                    names << "written " + tpcName(n->tpc1() + 1, written);
                                    }
                              if (names.isEmpty())
                                    return;
                              addRow(tick, tick, track, staffName, "stopped", "risky",
                                     "stopped below written G♭3: lower notes need a stopping mute (solo and section) "
                                     "(Kennan & Grantham p. 134)", names.join(" + "));
                              _res.rows.back().grace = grace;
                              _res.outOfReach++;
                              };
                        const QVector<Chord*>& graces = main->graceNotes();
                        for (int g = 0; g < graces.size(); ++g)
                              check(graces[g], g);
                        check(main, -1);
                        }
                  }
            }
      }

//---------------------------------------------------------
//   checkLeftHandPizz (T2)
//    string notes with the left-hand pizzicato "+" articulation. Sections: on an open string of the
//    instrument (its tuning in force) only (Kennan & Grantham p. 9). Soloists: a run (consecutive
//    single left-hand pizz. notes in one voice; a bowed note or a chord ends it) spans at most a
//    perfect 4th (Sevsay p. 42; Adler p. 35 Ex 2-56).
//---------------------------------------------------------

void Pass::checkLeftHandPizz(Part* part, const QString& staffName)
      {
      for (int si = 0; si < part->nstaves(); ++si) {
            int st = part->staff(si)->idx();
            bool any = false;
            for (auto i = part->instruments()->begin(); i != part->instruments()->end(); ++i)
                  any |= instrumentAt(part, Fraction::fromTicks(i->first)).valid();
            if (!any)
                  return;
            StaffTexts tx = staffTexts(st);
            for (int v = 0; v < VOICES; ++v) {
                  const int track = st * VOICES + v;
                  std::vector<Note*> run;
                  auto flush = [&]() {
                        if (run.size() >= 2) {
                              auto lo = std::min_element(run.begin(), run.end(), [](Note* a, Note* b) { return a->ppitch() < b->ppitch(); });
                              auto hi = std::max_element(run.begin(), run.end(), [](Note* a, Note* b) { return a->ppitch() < b->ppitch(); });
                              int span = (*hi)->ppitch() - (*lo)->ppitch();
                              if (span > LH_PIZZ_RUN_MAX) {
                                    for (Note* n : run)
                                          markOver(n, PlayMark::OUT_OF_REACH);
                                    addRow(run.front()->chord()->tick().ticks(), run.back()->chord()->tick().ticks(), track, staffName,
                                           "lhPizz", "risky",
                                           QString("left-hand pizz. run spans a %1, more than a perfect 4th (solo) (Sevsay p. 42; Adler p. 35)")
                                           .arg(intervalName(span)),
                                           tpcName((*lo)->tpc1(), (*lo)->ppitch()) + QChar(0x2013) + tpcName((*hi)->tpc1(), (*hi)->ppitch()));
                                    _res.outOfReach++;
                                    }
                              }
                        run.clear();
                        };
                  for (Segment* s = firstCR(); s; s = nextCR(s)) {
                        Element* e = s->element(track);
                        if (!e || !e->isChord())
                              continue;
                        Chord* c = toChord(e);
                        const StringInstrument in = tunedAt(part, s->tick(), tx);
                        if (!in.valid() || !hasArticulation(c, SymId::pluckedLeftHandPizzicato)) {
                              flush();
                              continue;
                              }
                        if (!in.section) {
                              if (c->notes().size() == 1)
                                    run.push_back(c->notes().front());
                              else
                                    flush();
                              continue;
                              }
                        QStringList names;
                        for (Note* n : c->notes()) {
                              if (n->tieBack() || std::find(in.strings.begin(), in.strings.end(), n->ppitch()) != in.strings.end())
                                    continue;
                              markOver(n, PlayMark::OUT_OF_REACH);
                              names << tpcName(n->tpc1(), n->ppitch());
                              }
                        if (names.isEmpty())
                              continue;
                        int tick = s->tick().ticks();
                        addRow(tick, tick, track, staffName, "lhPizz", "risky",
                               "left-hand pizz. on a stopped note: a section uses it on open strings only (section) "
                               "(Kennan & Grantham p. 9)", names.join(" + "));
                        _res.outOfReach++;
                        }
                  flush();
                  }
            }
      }

//---------------------------------------------------------
//   checkTimpaniGliss (T3)
//    a glissando between two timpani notes: one drum must hold both ends, the P1 planner's drum
//    ranges (timpaniDrums; Kennan & Grantham p. 232; Sevsay p. 170). Both notes marked.
//---------------------------------------------------------

void Pass::checkTimpaniGliss(Part* part, const QString& staffName)
      {
      if (familyOf(part, _span.start()) != Family::TIMPANI)
            return;
      const std::vector<TimpaniDrum> drums = timpaniDrums(timpaniFifth(part));
      for (int si = 0; si < part->nstaves(); ++si) {
            int st = part->staff(si)->idx();
            for (Segment* s = firstCR(); s; s = nextCR(s))
                  for (int track = st * VOICES; track < st * VOICES + VOICES; ++track) {
                        Element* e = s->element(track);
                        if (!e || !e->isChord())
                              continue;
                        for (Note* n : toChord(e)->notes())
                              for (Spanner* sp : n->spannerFor()) {
                                    if (!sp->isGlissando() || !sp->endElement() || !sp->endElement()->isNote())
                                          continue;
                                    Note* to = toNote(sp->endElement());
                                    int lo = std::min(n->ppitch(), to->ppitch()), hi = std::max(n->ppitch(), to->ppitch());
                                    bool ok = false;
                                    for (const TimpaniDrum& d : drums)
                                          ok |= d.lo <= lo && hi <= d.hi;
                                    if (ok)
                                          continue;
                                    markOver(n, PlayMark::OUT_OF_REACH);
                                    markOver(to, PlayMark::OUT_OF_REACH);
                                    int tick = s->tick().ticks();
                                    addRow(tick, to->chord()->tick().ticks(), track, staffName, "timpaniGliss", "risky",
                                           "pedal glissando: no drum's range holds both ends (solo and section) "
                                           "(Kennan & Grantham p. 232; Sevsay p. 170)",
                                           tpcName(n->tpc1(), n->ppitch()) + QChar(0x2013) + tpcName(to->tpc1(), to->ppitch()));
                                    _res.outOfReach++;
                                    }
                        }
            }
      }

//---------------------------------------------------------
//   checkDoubleReedFlutter (T4)
//    a flutter-tongue text on an oboe, English horn, bassoon or contrabassoon staff (the Oboes and
//    Bassoons families of the wind passes) (Adler p. 174; Kennan & Grantham p. 109; Sevsay p. 121;
//    Blatter p. 80). The first chord at the text is marked.
//---------------------------------------------------------

void Pass::checkDoubleReedFlutter(Part* part, const QString& staffName)
      {
      static const QRegularExpression FLZ = wordList(T4_FLUTTER_WORDS);
      for (int si = 0; si < part->nstaves(); ++si) {
            int st = part->staff(si)->idx();
            for (const TechText& t : techTexts(st)) {
                  QString f = windFamily(part, t.tick);
                  if ((f == "Oboes" || f == "Bassoons") && FLZ.match(t.text).hasMatch())
                        textRow(t, st, staffName, "flutter",
                                "flutter-tongue on a double reed: very hard, many players cannot (solo and section) "
                                "(Adler p. 174; Kennan & Grantham p. 109; Sevsay p. 121; Blatter p. 80)");
                  }
            }
      }

//---------------------------------------------------------
//   R1 mallet chords, R2 clarinet key choice, R3 string glissando, R4 vocal notation (SPEC-r1r4,
//   owner-approved 2026-10-11). Limits and word lists in playabilityrules.h; every row "risky".
//---------------------------------------------------------

// a row at the first chord on the staff at (else after) a segment, its notes marked (as G8)
void Pass::chordRow(Segment* s, int st, const QString& staffName, const QString& kind, const QString& reason, const QString& notes)
      {
      Chord* chord = firstChordFrom(s, st);
      if (chord)
            for (Note* n : chord->notes())
                  warnNote(n, kind);
      int tick = chord ? chord->tick().ticks() : s->tick().ticks();
      addRow(tick, tick, chord ? chord->track() : st * VOICES, staffName, kind, "risky", reason, notes);
      countLast();
      }

//---------------------------------------------------------
//   checkMalletChords (R1)
//    marimba, vibraphone, xylophone, glockenspiel (R1_MALLET_IDS; the name when there is no id), one
//    player, every staff and voice of the part together: the different pitches struck at one moment
//    (partMoments; tied continuations are not struck). R1-COUNT: more than R1_MAX_NOTES. R1-SPAN, a
//    chord of 2-4 not marked by R1-COUNT: the lower notes to the left hand, the upper to the right, at
//    most R1_MAX_PER_HAND each; marked when every such split has a hand spanning more than
//    R1_HAND_SPAN_MAX. Crossed hands are not tried: a crossed split always needs a wider hand.
//---------------------------------------------------------

void Pass::checkMalletChords(Part* part, const QString& staffName)
      {
      static const QRegularExpression ID(R1_MALLET_IDS);
      static const QRegularExpression NAME(R1_MALLET_NAMES, QRegularExpression::CaseInsensitiveOption);
      QString id, name;
      partIdName(part, _span.start(), &id, &name);
      if (!(id.isEmpty() ? NAME.match(name).hasMatch() : ID.match(id).hasMatch()))
            return;
      for (const PartMoment& m : partMoments(part)) {
            std::vector<const PartNote*> on;
            std::set<int> struck;
            for (const PartNote& pn : m.notes)
                  if (pn.attack) {
                        on.push_back(&pn);
                        struck.insert(pn.note->ppitch());
                        }
            const int n = int(struck.size());
            if (n > R1_MAX_NOTES) {
                  momentRow(m, on, staffName, "malletChord", false,
                            QString("%1 notes struck at once: more than 4, two mallets in each hand (solo and section) "
                                    "(Adler pp. 437-441; Blatter pp. 200, 204; Kennan & Grantham pp. 235-241; Sevsay pp. 147-153)").arg(n));
                  continue;
                  }
            if (n < 2)
                  continue;
            const std::vector<int> p(struck.begin(), struck.end());
            int best = -1;
            for (int left = 0; left <= n; ++left) {
                  const int right = n - left;
                  if (left > R1_MAX_PER_HAND || right > R1_MAX_PER_HAND)
                        continue;
                  const int l = left >= 2 ? p[left - 1] - p[0] : 0;
                  const int r = right >= 2 ? p[n - 1] - p[left] : 0;
                  const int wider = std::max(l, r);
                  if (best < 0 || wider < best)
                        best = wider;
                  }
            if (best > R1_HAND_SPAN_MAX)
                  momentRow(m, on, staffName, "malletChord", false,
                            QString("however the hands share this chord, one hand spans more than an octave (at best %1) "
                                    "(solo and section) (Kennan & Grantham p. 238; Sevsay p. 147)").arg(intervalName(best)));
            }
      }

//---------------------------------------------------------
//   checkClarinetKey (R2)
//    each key signature on the staff (not the ones layout repeats), as the part shows it: written
//    (with concert pitch on, the concert key transposed back as MuseScore does), on an instrument
//    whose transposition changes the key. R2-RESPELL-7: 7 sharps or flats, the 5-accidental key
//    (Gould p. 252; Kennan & Grantham p. 90). R2-BB-TO-A / R2-A-TO-BB (not on a key marked by
//    R2-RESPELL-7): a B♭ clarinet (B♭ soprano clarinet ids, transposition a major 2nd down) with 5+
//    sharps or 6+ flats, an A clarinet (minor 3rd down) with 6+ of either (Kennan & Grantham pp. 89-90,
//    118, 209; the A to B♭ switch p. 90). R2-RESPELL-6: instruments in A, D, G with 6 flats, in B♭, F, E♭ with 6 sharps (Gould
//    p. 252). Marked on the first chord after the key signature.
//---------------------------------------------------------

static QString keyName(int fifths)
      {
      static const char* const NAMES[] = { "C♭", "G♭", "D♭", "A♭", "E♭", "B♭", "F", "C", "G", "D", "A", "E", "B", "F♯", "C♯" };
      return fifths < -7 || fifths > 7 ? QString() : QString::fromUtf8(NAMES[fifths + 7]) + " major";
      }

static QString accidentalCount(int fifths)
      {
      int n = std::abs(fifths);
      return QString("%1 %2%3").arg(n).arg(fifths > 0 ? "sharp" : "flat").arg(n == 1 ? "" : "s");
      }

void Pass::checkClarinetKey(Part* part, const QString& staffName)
      {
      static const QRegularExpression CLARINET_NAME("clarinet", QRegularExpression::CaseInsensitiveOption);
      static const QRegularExpression OTHER_CLARINET("bass|alto|contra|basset|piccolo|sopranino", QRegularExpression::CaseInsensitiveOption);
      for (int si = 0; si < part->nstaves(); ++si) {
            const int st = part->staff(si)->idx();
            for (Segment* s = _score->firstSegment(SegmentType::KeySig); s; s = s->next1(SegmentType::KeySig)) {
                  if (!_span.has(s->tick()))
                        continue;
                  Element* e = s->element(st * VOICES);
                  if (!e || !e->isKeySig() || e->generated())
                        continue;
                  KeySig* ks = toKeySig(e);
                  if (ks->isCustom() || ks->isAtonal())
                        continue;
                  const Instrument* in = part->instrument(s->tick());
                  Interval iv = in->transpose();
                  const int inKey = ((iv.chromatic % 12) + 12) % 12;
                  if (inKey == 0)
                        continue;                     // C, or octaves only: the key is the concert key
                  Key k = ks->key();
                  if (_score->styleB(Sid::concertPitch)) {
                        iv.flip();
                        k = transposeKey(k, iv, part->preferSharpFlat());
                        }
                  const int fifths = int(k);
                  const QString written = keyName(fifths) + " (" + accidentalCount(fifths) + ")";
                  QString id, name;
                  partIdName(part, s->tick().ticks(), &id, &name);
                  const bool clarinet = id.isEmpty() ? (CLARINET_NAME.match(name).hasMatch() && !OTHER_CLARINET.match(name).hasMatch())
                                                     : (id == "wind.reed.clarinet" || id == "wind.reed.clarinet.bflat" || id == "wind.reed.clarinet.a");
                  const bool bb = clarinet && in->transpose().chromatic == -2;
                  const bool a = clarinet && in->transpose().chromatic == -3;
                  if (std::abs(fifths) >= R2_RESPELL_7) {
                        const int other = fifths > 0 ? fifths - 12 : fifths + 12;
                        chordRow(s, st, staffName, "clarinetKey",
                                 QString("written in %1: write it as %2 (%3) (solo and section) (Gould p. 252; Kennan & Grantham p. 90)")
                                 .arg(written, keyName(other), accidentalCount(other)), accidentalCount(fifths));
                        }
                  else {
                        if (bb && (fifths >= R2_BB_TO_A_SHARPS || -fifths >= R2_BB_TO_A_FLATS))
                              chordRow(s, st, staffName, "clarinetKey",
                                       QString::fromUtf8("B♭ clarinet written in %1: the A clarinet is the better choice (solo and section) "
                                                         "(Kennan & Grantham pp. 89-90, 118, 209)").arg(written), accidentalCount(fifths));
                        if (a && std::abs(fifths) >= R2_A_TO_BB)
                              chordRow(s, st, staffName, "clarinetKey",
                                       QString::fromUtf8("A clarinet written in %1: the B♭ clarinet is the better choice (solo and section) "
                                                         "(Kennan & Grantham p. 90)").arg(written), accidentalCount(fifths));
                        }
                  // instruments in sharp keys (A 9, D 2, G 7) read sharps, in flat keys (B♭ 10, F 5, E♭ 3) flats
                  const bool sharpKey = inKey == 9 || inKey == 2 || inKey == 7;
                  const bool flatKey = inKey == 10 || inKey == 5 || inKey == 3;
                  if ((sharpKey && fifths == -R2_RESPELL_6) || (flatKey && fifths == R2_RESPELL_6)) {
                        static const char* const IN_KEY[] = { "", "", "D", "E♭", "", "F", "", "G", "", "A", "B♭", "" };
                        chordRow(s, st, staffName, "clarinetKey",
                                 QString::fromUtf8("instrument in %1 written in %2: an instrument in a %3 key reads %4 (%5) "
                                                   "(solo and section) (Gould p. 252)")
                                 .arg(QString::fromUtf8(IN_KEY[inKey]), written, sharpKey ? "sharp" : "flat", keyName(-fifths), accidentalCount(-fifths)),
                                 accidentalCount(fifths));
                        }
                  }
            }
      }

//---------------------------------------------------------
//   checkStringGliss (R3)
//    bowed strings (instrumentAt, the tuning in force: tunedAt). R3-STRING-NAME: a "sul X" text (X a
//    note letter) naming no string of the instrument (Gould p. 394; Adler p. 54). R3-CONTRARY: a
//    violin or viola chord whose notes' glissandos go up and down (Sevsay p. 39). R3-HARM-STRING: a
//    glissando from or to a harmonic (diamond notehead, or the harmonic circle) with no string
//    indication in force: "sul X" / "sul I-IV", a text led by a roman numeral I-IV, or a string number
//    on the note; it lasts until an ord. / naturale / normale word or the next indication (Gould
//    p. 423). R3-HARM-ART: an artificial harmonic (two notes, one a diamond) with a glissando on only
//    one of them (Gould p. 424). One row per chord and rule.
//---------------------------------------------------------

static bool isHarmonicNote(const Note* n)
      {
      if (n->headGroup() == NoteHead::Group::HEAD_DIAMOND || n->headGroup() == NoteHead::Group::HEAD_DIAMOND_OLD)
            return true;
      for (const Articulation* a : n->chord()->articulations())
            if (isHarmonicCircle(a->symId()))
                  return true;
      for (const Element* x : n->el())
            if (x->isSymbol() && isHarmonicCircle(toSymbol(x)->sym()))
                  return true;
      return false;
      }

static Note* glissandoTo(const Note* n)
      {
      for (Spanner* sp : n->spannerFor())
            if (sp->isGlissando() && sp->endElement() && sp->endElement()->isNote())
                  return toNote(sp->endElement());
      return nullptr;
      }

static bool hasStringNumber(const Note* n)
      {
      for (const Element* e : n->el())
            if (e->isFingering() && toTextBase(e)->tid() == Tid::STRING_NUMBER)
                  return true;
      return false;
      }

void Pass::checkStringGliss(Part* part, const QString& staffName)
      {
      bool any = false;
      for (auto i = part->instruments()->begin(); i != part->instruments()->end(); ++i)
            any |= instrumentAt(part, Fraction::fromTicks(i->first)).valid();
      if (!any)
            return;
      static const QRegularExpression LETTER(R3_STRING_LETTER);
      static const QRegularExpression SUL("\\b[Ss]ul(?:la)?\\s+(?:the\\s+)?([A-G]|IV|I{1,3})(?![A-Za-z])");
      static const QRegularExpression ROMAN(R3_STRING_ROMAN);
      static const QRegularExpression OFF = wordList(N1_ORD_WORDS);
      for (int si = 0; si < part->nstaves(); ++si) {
            const int st = part->staff(si)->idx();
            const StaffTexts tx = staffTexts(st);
            StateList indication;
            for (const TechText& t : techTexts(st)) {
                  const Fraction tick = Fraction::fromTicks(t.tick);
                  if (SUL.match(t.text).hasMatch() || ROMAN.match(t.text).hasMatch())
                        indication.changes.push_back({ t.tick, 1 });
                  else if (OFF.match(t.text).hasMatch())
                        indication.changes.push_back({ t.tick, 0 });
                  QRegularExpressionMatch m = LETTER.match(t.text);
                  const StringInstrument in = tunedAt(part, tick, tx);
                  if (!m.hasMatch() || !in.valid())
                        continue;
                  bool found = false;
                  for (int k = 0; k < int(in.strings.size()); ++k)
                        found |= stringName(in, k).startsWith(m.captured(1));
                  if (!found)
                        textRow(t, st, staffName, "stringName",
                                QString("\"sul %1\": the %2 has no %1 string (solo and section) (Gould p. 394; Adler p. 54)")
                                .arg(m.captured(1), in.name.toLower()));
                  }
            for (Segment* s = firstCR(); s; s = nextCR(s))
                  for (int track = st * VOICES; track < st * VOICES + VOICES; ++track) {
                        Element* e = s->element(track);
                        if (!e || !e->isChord())
                              continue;
                        const StringInstrument in = tunedAt(part, s->tick(), tx);
                        if (!in.valid())
                              continue;
                        Chord* main = toChord(e);
                        std::vector<Chord*> chords(main->graceNotes().begin(), main->graceNotes().end());
                        chords.push_back(main);
                        const int tick = s->tick().ticks();
                        for (Chord* c : chords) {
                              std::vector<std::pair<Note*, Note*>> gl;
                              for (Note* n : c->notes())
                                    if (Note* to = glissandoTo(n))
                                          gl.push_back({ n, to });
                              if (gl.empty())
                                    continue;
                              auto names = [&](const std::vector<std::pair<Note*, Note*>>& v) {
                                    QStringList out;
                                    for (const auto& g : v)
                                          out << tpcName(g.first->tpc1(), g.first->ppitch()) + QChar(0x2013) + tpcName(g.second->tpc1(), g.second->ppitch());
                                    return out.join(" + ");
                                    };
                              auto row = [&](const char* kind, const std::vector<Note*>& marked, const QString& reason, const QString& notes) {
                                    for (Note* n : marked)
                                          warnNote(n, kind);
                                    addRow(tick, tick, track, staffName, kind, "risky", reason, notes);
                                    if (c->isGrace())
                                          _res.rows.back().grace = main->graceNotes().indexOf(c);
                                    countLast();
                                    };
                              // R3-CONTRARY
                              bool up = false, down = false;
                              for (const auto& g : gl) {
                                    up |= g.second->ppitch() > g.first->ppitch();
                                    down |= g.second->ppitch() < g.first->ppitch();
                                    }
                              if (up && down && (in.name == "Violin" || in.name == "Viola")) {
                                    std::vector<Note*> marked;
                                    for (const auto& g : gl)
                                          marked.insert(marked.end(), { g.first, g.second });
                                    row("stringGliss", marked, QString("double-stop glissandos in contrary motion: only cellos and double basses play them "
                                                        "(solo and section) (Sevsay p. 39)"), names(gl));
                                    }
                              // R3-HARM-STRING
                              bool harmonic = false, numbered = false;
                              for (const auto& g : gl) {
                                    harmonic |= isHarmonicNote(g.first) || isHarmonicNote(g.second);
                                    numbered |= hasStringNumber(g.first);
                                    }
                              if (harmonic && !numbered && !indication.on(tick)) {
                                    std::vector<Note*> marked;
                                    for (const auto& g : gl)
                                          marked.push_back(g.first);
                                    row("harmonicString", marked, QString("harmonic glissando with no string named (\"sul G\", I-IV): the harmonics depend on "
                                                        "the string (solo and section) (Gould p. 423)"), names(gl));
                                    }
                              // R3-HARM-ART
                              const std::vector<Note*>& ns = c->notes();
                              if (ns.size() == 2 && isHarmonicNote(ns[0]) != isHarmonicNote(ns[1])
                                  && ns[0]->headGroup() != ns[1]->headGroup() && gl.size() == 1)
                                    row("harmonicLine", { ns[0], ns[1] }, QString("artificial harmonic glissando with a line on only one note: draw it on both "
                                                                  "the stopped note and the diamond (solo and section) (Gould p. 424)"), names(gl));
                              }
                        }
            }
      }

//---------------------------------------------------------
//   checkVocalNotation (R4)
//    voice staves (R4_VOICE_IDS; the name when there is no id), each voice's chords and rests in
//    order. A syllable's span: its chord and the chords without a lyric after it, up to the next
//    chord with one (rests passed over). R4-MELISMA-SLUR: one or more of them not tied
//    continuations, no rest before the last, and no slur from the syllable's chord to the last
//    (Gould p. 435; a slur beginning on a tie continuation of the syllable's note counts). R4-EXTENDER: a lyric whose syllabic is single or end held over more than one
//    written note (its chord and the chords after it before a rest, ties included) with no extender
//    (Lyrics::ticks(), the melisma line) (Gould p. 447). R4-HYPHEN: an extender on a begin or middle
//    syllable (Gould p. 448). R4-TENOR-CLEF: a tenor staff (R4_TENOR_ID) with a treble clef, not
//    treble 8vb (Gould p. 433). The syllable's (or the clef's first) chord is marked.
//---------------------------------------------------------

void Pass::checkVocalNotation(Part* part, const QString& staffName)
      {
      static const QRegularExpression ID(R4_VOICE_IDS);
      static const QRegularExpression NAME(R4_VOICE_NAMES, QRegularExpression::CaseInsensitiveOption);
      static const QRegularExpression NOT_VOICE("sax|trombone|tuba|clarinet|flute|oboe|recorder|guitar|viol|horn|trumpet|"
                                                "bassoon|drum|gamba|ukulele|banjo|balalaika|crumhorn|cornet|bugle|sackbut",
                                                QRegularExpression::CaseInsensitiveOption);
      QString id, name;
      partIdName(part, _span.start(), &id, &name);
      const bool voice = id.isEmpty() ? NAME.match(name).hasMatch() && !NOT_VOICE.match(name).hasMatch() : ID.match(id).hasMatch();
      if (!voice)
            return;
      const bool tenor = id == R4_TENOR_ID;
      collectSpanners();
      for (int si = 0; si < part->nstaves(); ++si) {
            const int st = part->staff(si)->idx();
            // R4-TENOR-CLEF
            if (tenor) {
                  bool atStart = _span.from <= 0;           // the staff's first clef is an element
                  for (Segment* s = _score->firstSegment(SegmentType::HeaderClef | SegmentType::Clef); s;
                       s = s->next1(SegmentType::HeaderClef | SegmentType::Clef)) {
                        if (!_span.has(s->tick()))
                              continue;
                        Element* e = s->element(st * VOICES);
                        atStart |= e && e->isClef() && !e->generated() && s->tick().ticks() == _span.from;
                        if (e && e->isClef() && !e->generated() && toClef(e)->clefType() == ClefType::G)
                              chordRow(s, st, staffName, "vocal", "tenor in a plain treble clef: use treble 8vb (solo and section) (Gould p. 433)",
                                       "treble clef");
                        }
                  // a tenor taking over (an instrument change) under a clef written before
                  if (!atStart && firstCR() && part->staff(si)->clef(Fraction::fromTicks(_span.from)) == ClefType::G)
                        chordRow(firstCR(), st, staffName, "vocal", "tenor in a plain treble clef: use treble 8vb (solo and section) (Gould p. 433)",
                                 "treble clef");
                  }
            for (int v = 0; v < VOICES; ++v) {
                  const int track = st * VOICES + v;
                  std::vector<ChordRest*> crs;
                  for (Segment* s = firstCR(); s; s = nextCR(s)) {
                        Element* e = s->element(track);
                        if (e && (e->isChord() || e->isRest()))
                              crs.push_back(toChordRest(e));
                        }
                  for (size_t i = 0; i < crs.size(); ++i) {
                        if (!crs[i]->isChord() || crs[i]->lyrics().empty())
                              continue;
                        Chord* c = toChord(crs[i]);
                        Chord* last = c;
                        int held = 1;
                        bool rest = false, restInside = false, melisma = false;
                        for (size_t j = i + 1; j < crs.size(); ++j) {
                              if (crs[j]->isRest()) {
                                    rest = true;
                                    continue;
                                    }
                              Chord* d = toChord(crs[j]);
                              if (!d->lyrics().empty())
                                    break;
                              last = d;
                              restInside |= rest;
                              if (!rest)
                                    ++held;
                              bool tied = true;
                              for (Note* n : d->notes())
                                    tied &= n->tieBack() != nullptr;
                              melisma |= !tied;
                              }
                        const int tick = c->tick().ticks();
                        auto row = [&](const Lyrics* l, const QString& reason) {
                              for (Note* n : c->notes())
                                    warnNote(n, "vocal");
                              addRow(tick, last->tick().ticks(), track, staffName, "vocal", "risky", reason, "\"" + l->plainText() + "\"");
                              countLast();
                              };
                        const Lyrics* first = c->lyrics().front();
                        for (const Lyrics* l : c->lyrics())
                              if (l->no() < first->no())
                                    first = l;
                        // the slur may begin on a tie continuation of the syllable's own note
                        const int tiedTo = c->notes().empty() ? tick : c->notes().front()->lastTiedNote()->chord()->tick().ticks();
                        if (melisma && !restInside && !slurredOver(track, tick, last->tick().ticks())
                            && !slurredOver(track, tiedTo, last->tick().ticks()))
                              row(first, "melisma with no slur: slur the notes of one syllable (solo and section) (Gould p. 435)");
                        for (const Lyrics* l : c->lyrics()) {
                              const bool extender = l->ticks() > Fraction(0, 1);
                              const Lyrics::Syllabic sy = l->syllabic();
                              if ((sy == Lyrics::Syllabic::SINGLE || sy == Lyrics::Syllabic::END) && held > 1 && !extender)
                                    row(l, "final syllable held over more than one note with no extender line (solo and section) (Gould p. 447)");
                              if ((sy == Lyrics::Syllabic::BEGIN || sy == Lyrics::Syllabic::MIDDLE) && extender)
                                    row(l, "extender line after a syllable the word goes on from: use a hyphen (solo and section) (Gould p. 448)");
                              }
                        }
                  }
            }
      }

//---------------------------------------------------------
//   Shared choir staves (gaps-plan-v2, G-CH1 / G-CH2): on a PAIR NAME staff (pairVoices: "Sopranos/Altos")
//   a note is given to a voice by its voice track, never by its pitch: stems up = the upper part, stems
//   down = the lower part, whatever the pitches (Sevsay p. 31; the stems also Kennan & Grantham p. 31; for string
//   divisi on one staff, Blatter p. 18; applying them to SA / TB choir staves is OUR READING). A one-note
//   chord in voice 1 is the first-named voice when voice 2 holds a chord or a visible rest at that moment,
//   a one-note chord in voice 2 the second-named when voice 1 does; everything else (a chord of 2+ notes in
//   one track: divisi or a hymnal's one-stem S+A; a note with no partner line; voices 3-4) is UNION: both
//   voices, inside if inside either range.
//---------------------------------------------------------

enum class SharedVoice { UPPER, LOWER, UNION };

struct TrackPresence {
      std::map<int, std::pair<int, bool>> spans;   // tick -> [end, a chord or a visible rest]
      bool at(int tick) const
            {
            auto it = spans.upper_bound(tick);
            if (it == spans.begin())
                  return false;
            --it;
            return tick < it->second.first && it->second.second;
            }
      };

static std::map<int, TrackPresence> trackPresence(Score* score, Part* part)
      {
      std::map<int, TrackPresence> out;
      for (Segment* s = score->firstSegment(SegmentType::ChordRest); s; s = s->next1(SegmentType::ChordRest))
            for (int track = part->startTrack(); track < part->endTrack(); ++track) {
                  Element* e = s->element(track);
                  if (!e || !e->isChordRest())
                        continue;
                  ChordRest* cr = toChordRest(e);
                  const int tick = cr->tick().ticks();
                  bool present = e->visible();
                  if (e->isChord()) {
                        present = false;            // a chord of hidden notes only is no line (critic 2026-12-23)
                        for (const Note* n : toChord(e)->notes())
                              present |= n->visible();
                        }
                  out[track].spans[tick] = { tick + cr->actualTicks().ticks(), present };
                  }
      return out;
      }

static SharedVoice sharedVoice(const Chord* c, const std::map<int, TrackPresence>& presence)
      {
      if (c->notes().size() != 1)
            return SharedVoice::UNION;
      const int v = c->track() % VOICES, base = c->track() - v, tick = c->tick().ticks();
      auto present = [&](int track) { auto p = presence.find(track); return p != presence.end() && p->second.at(tick); };
      if (v == 0 && present(base + 1))
            return SharedVoice::UPPER;
      if (v == 1 && present(base))
            return SharedVoice::LOWER;
      return SharedVoice::UNION;
      }

//---------------------------------------------------------
//   checkVocalTessitura (R5)
//    voice parts with a central pitch (R5_CENTRES by voice id; others not checked): every staff and
//    voice of the part, each sung (visible) note's time in seconds (the tempo map, secondsBetween; ties
//    merged, rests left out, grace notes not counted) at its sounding pitch, inside the band (central pitch
//    ± R5_BAND, both ends inside) or outside. Under R5_MIN_SHARE inside, every chord with notes
//    outside is a row and those notes are marked (Blatter p. 380).
//    G-CH2: a staff with a MULTI-PART NAME ("TENOR\nLEAD", "BARI\nBASS") is skipped, except a PAIR NAME:
//    there each voice's notes (sharedVoice) count towards its own centre; a UNION note inside either band
//    counts as inside for both voices, one outside both bands for neither; a row per voice under R5_MIN_SHARE.
//    A pair of one voice ("Altos/Contraltos") is one part.
//---------------------------------------------------------

void Pass::checkVocalTessitura(Part* part, const QString& staffName)
      {
      QString id, name;
      partIdName(part, _span.start(), &id, &name);
      auto centreOf = [](const QString& vid) -> const VoiceCentre* {
            for (const VoiceCentre& c : R5_CENTRES)
                  if (vid == c.id)
                        return &c;
            return nullptr;
            };
      VoiceWord up, low;
      const bool anyPair = pairVoices(name, id, &up, &low);
      const bool pair = anyPair && QString(up.id) != low.id;
      const bool samePair = anyPair && !pair;           // "Altos/Contraltos": one voice, one centre
      if (!anyPair && isMultiPartName(name))
            return;                     // a staff for several parts: one centre would measure the others' notes
      const VoiceCentre* centres[2] = { pair ? centreOf(up.id) : samePair ? centreOf(up.id) : centreOf(id),
                                        pair ? centreOf(low.id) : nullptr };
      if (!centres[0] || (pair && !centres[1]))
            return;
      struct Tally { double inside = 0, outside = 0; std::vector<std::pair<Chord*, std::vector<Note*>>> out; };
      Tally tally[2];
      auto inBand = [&](int v, int p) { return p >= centres[v]->pitch - R5_BAND && p <= centres[v]->pitch + R5_BAND; };
      const std::map<int, TrackPresence> presence = pair ? trackPresence(_score, part) : std::map<int, TrackPresence>();
      for (Segment* s = firstCR(); s; s = nextCR(s))
            for (int track = part->startTrack(); track < part->endTrack(); ++track) {
                  Element* e = s->element(track);
                  if (!e || !e->isChord())
                        continue;
                  Chord* c = toChord(e);
                  const SharedVoice sv = pair ? sharedVoice(c, presence) : SharedVoice::UPPER;
                  std::vector<Note*> farNotes;
                  double in = 0, outSecs = 0;
                  for (Note* n : c->notes()) {
                        if (n->tieBack() || !n->visible())
                              continue;           // G-R5V: a hidden note is not sung
                        const Chord* lc = n->lastTiedNote()->chord();
                        const double secs = secondsBetween(c->tick().ticks(), (lc->tick() + lc->actualTicks()).ticks());
                        const int p = n->ppitch();
                        const bool inside = sv == SharedVoice::UPPER ? inBand(0, p)
                                          : sv == SharedVoice::LOWER ? inBand(1, p)
                                          : (inBand(0, p) || inBand(1, p));
                        if (!inside && sv == SharedVoice::UNION)
                              continue;           // a note of either voice outside both bands: whose it is is unknown, so
                                                  // it counts for neither (critic 2026-12-23: else the basses' low notes
                                                  // came back as tenor rows and again as bass rows)
                        if (inside)
                              in += secs;
                        else {
                              outSecs += secs;
                              farNotes.push_back(n);
                              }
                        }
                  for (int v = 0; v < (pair ? 2 : 1); ++v) {
                        if ((sv == SharedVoice::UPPER && v != 0) || (sv == SharedVoice::LOWER && v != 1))
                              continue;
                        tally[v].inside += in;
                        tally[v].outside += outSecs;
                        if (!farNotes.empty())
                              tally[v].out.push_back({ c, farNotes });
                        }
                  }
      for (int v = 0; v < (pair ? 2 : 1); ++v) {
            const Tally& t = tally[v];
            const VoiceCentre* centre = centres[v];
            if (t.inside + t.outside <= 0 || t.inside / (t.inside + t.outside) >= R5_MIN_SHARE)
                  continue;
            const int lo = centre->pitch - R5_BAND, hi = centre->pitch + R5_BAND;
            const int pct = int(std::floor(100 * t.inside / (t.inside + t.outside)));
            QString voice = QString(centre->id).mid(6);
            if (voice == "child")
                  voice = "boy soprano";
            const QString reason = QString::fromUtf8("only %1 % of the sung time lies within a 5th of the %2 central pitch %3 (%4–%5); "
                                                     "most of it should (75-80 %), trained singers may go beyond it (solo and section) "
                                                     "(Blatter p. 380)")
                                   .arg(pct).arg(voice, tpcName(centre->tpc, centre->pitch),
                                                 tpcName(centre->tpc - 1, lo), tpcName(centre->tpc + 1, hi));
            for (const auto& o : t.out) {
                  QStringList names;
                  for (Note* n : o.second) {
                        markOver(n, PlayMark::OUT_OF_REACH);
                        names << tpcName(n->tpc1(), n->ppitch());
                        }
                  const int tick = o.first->tick().ticks();
                  addRow(tick, tick, o.first->track(), staffName, "tessitura", "risky", reason, names.join(" + "));
                  _res.outOfReach++;
                  }
            }
      }

//---------------------------------------------------------
//   checkChoirRange (R6, playabilityrules.h): one row per chord with notes outside the chorus range
//    G-CH1: on a PAIR NAME staff each note is tested against its voice's range (sharedVoice; UNION: marked
//    only when outside both). G-CH1b: a choir part with no voice word ("Chorus") that ever has a chord of
//    2+ notes or uses more than one voice track holds several lines: skipped whole. G-GR1: the visible grace
//    notes of each main chord are tested too, with the main chord's voice; a grace note 1 or 2 semitones
//    below a main-chord note inside the range is a scoop or lower neighbour and is not marked (a developer
//    guard that only declines to mark, not a sourced number).
//---------------------------------------------------------

void Pass::checkChoirRange(Part* part, const QString& staffName)
      {
      QString id, name;
      partIdName(part, _span.start(), &id, &name);
      if (!isChoirName(name))
            return;
      auto rangeOf = [](const QString& vid) -> const ChoirRange* {
            for (const ChoirRange& c : R6_RANGES)
                  if (vid == c.id)
                        return &c;
            return nullptr;
            };
      VoiceWord up, low;
      const bool pair = pairVoices(name, id, &up, &low);
      const int words = voiceWords(name);
      if (!pair && words > 1)
            return;                     // a staff for several voices of unknown assignment ("Sopranos/Tenors", "Altos/Sopranos")
      struct Band { int lo, loTpc, hi, hiTpc; QString voice, sources; };
      auto band = [](const ChoirRange* r) { return Band { r->lo, r->loTpc, r->hi, r->hiTpc, r->voice, r->sources }; };
      Band bands[3];                    // UPPER, LOWER, UNION
      if (pair) {
            const ChoirRange* ru = rangeOf(up.id);
            const ChoirRange* rl = rangeOf(low.id);
            if (!ru || !rl)
                  return;
            bands[0] = band(ru);
            bands[1] = band(rl);
            Band& u = bands[2];
            u = bands[0];
            if (rl->lo < u.lo) {
                  u.lo = rl->lo;
                  u.loTpc = rl->loTpc;
                  }
            if (rl->hi > u.hi) {
                  u.hi = rl->hi;
                  u.hiTpc = rl->hiTpc;
                  }
            if (ru != rl) {
                  u.voice = QString(ru->voice) + " or " + rl->voice;
                  QStringList src = QString(ru->sources).split("; ");
                  for (const QString& x : QString(rl->sources).split("; "))
                        if (!src.contains(x))
                              src << x;
                  u.sources = src.join("; ");
                  }
            }
      else {
            const ChoirRange* rg = rangeOf(id);
            if (!rg)
                  return;
            bands[0] = bands[1] = bands[2] = band(rg);
            }
      if (!pair && words == 0) {
            // G-CH1b: "Chorus" / "Choir" / "Coro" holding several lines (an SATB reduction): one voice's range is unknown
            std::set<int> tracks;
            bool chords = false;
            for (Segment* s = firstCR(); s; s = nextCR(s))
                  for (int track = part->startTrack(); track < part->endTrack(); ++track) {
                        Element* e = s->element(track);
                        if (!e || !e->isChord())
                              continue;
                        tracks.insert(track);
                        chords |= toChord(e)->notes().size() > 1;
                        }
            if (chords || tracks.size() > 1)
                  return;
            }
      auto reason = [](const Band& b) {
            return QString::fromUtf8("outside every chorus range the sources give for a %1 section, %2–%3; Kennan & Grantham "
                                     "p. 394: the outer limits suit professional choruses, church and civic choirs keep to the "
                                     "practical range; Blatter p. 314: a professional choir may follow the solo voice ranges "
                                     "(section) (%4)")
                   .arg(b.voice, tpcName(b.loTpc, b.lo), tpcName(b.hiTpc, b.hi), b.sources);
            };
      const std::map<int, TrackPresence> presence = pair ? trackPresence(_score, part) : std::map<int, TrackPresence>();
      for (Segment* s = firstCR(); s; s = nextCR(s))
            for (int track = part->startTrack(); track < part->endTrack(); ++track) {
                  Element* e = s->element(track);
                  if (!e || !e->isChord())
                        continue;
                  Chord* c = toChord(e);
                  const Band& b = bands[pair ? int(sharedVoice(c, presence)) : 0];
                  auto inside = [&](int p) { return p >= b.lo && p <= b.hi; };
                  const int tick = s->tick().ticks();
                  // MuseScore's range colours: the R6 band of the note's voice (union: either)
                  for (const Chord* g : c->graceNotes())
                        for (const Note* n : g->notes())
                              inRange(n, n->ppitch() >= b.lo, n->ppitch() <= b.hi);
                  for (const Note* n : c->notes())
                        inRange(n, n->ppitch() >= b.lo, n->ppitch() <= b.hi);
                  const QVector<Chord*>& graces = c->graceNotes();
                  for (int g = 0; g < graces.size(); ++g) {
                        QStringList names;
                        for (Note* n : graces[g]->notes()) {
                              const int p = n->ppitch();
                              if (!n->visible() || n->tieBack() || inside(p))
                                    continue;
                              bool scoop = false;
                              for (Note* m : c->notes())
                                    if (inside(m->ppitch()) && (m->ppitch() - p == 1 || m->ppitch() - p == 2))
                                          scoop = true;
                              if (scoop)
                                    continue;
                              markOver(n, PlayMark::OUT_OF_REACH);
                              names << tpcName(n->tpc1(), p);
                              }
                        if (names.isEmpty())
                              continue;
                        addRow(tick, tick, track, staffName, "choirRange", "risky", reason(b), names.join(" + "));
                        _res.rows.back().grace = g;
                        _res.outOfReach++;
                        }
                  QStringList names;
                  for (Note* n : c->notes()) {
                        if (!n->visible() || n->tieBack() || inside(n->ppitch()))
                              continue;
                        markOver(n, PlayMark::OUT_OF_REACH);
                        names << tpcName(n->tpc1(), n->ppitch());
                        }
                  if (names.isEmpty())
                        continue;
                  addRow(tick, tick, track, staffName, "choirRange", "risky", reason(b), names.join(" + "));
                  _res.outOfReach++;
                  }
      }

//---------------------------------------------------------
//   rangeBands: MuseScore's range colours (PLAYABILITY.md › MuseScore's range colours). Per note, the
//   ends of the checker's own range it lies inside, for the families whose range is read here: woodwinds
//   and brass with a T1 range (windData's rangeLo-rangeHi, the instrument in force at the chord), timpani
//   (P1: the lowest drum's bottom to the highest drum's top, the piccolo drum when the part names one), harp
//   (H1: a string for the pitch, C1-G7).
//   The bowed strings (lowest string), guitar (G3 / G4), accordion (A1 / A6), choir parts (R6 with G-CH1's
//   voice per note) and recorders (REC_RANGES, settled octave) are read in their own passes.
//---------------------------------------------------------

void Pass::rangeBands(Part* part)
      {
      // choir parts: set in checkChoirRange, where the voice of each note on a shared staff is known (G-CH1)
      // one stretch of the part (_span): the limits are its instrument's
      const Family f = familyOf(part, _span.start());
      int timpLo = std::numeric_limits<int>::max(), timpHi = std::numeric_limits<int>::min();
      if (f == Family::TIMPANI)
            for (const TimpaniDrum& d : timpaniDrums(timpaniFifth(part))) {
                  timpLo = std::min(timpLo, d.lo);
                  timpHi = std::max(timpHi, d.hi);
                  }
      const bool organ = organSkip(part, _span.start());
      std::map<const Instrument*, const WindData*> winds;      // the T1 range of the instrument in force, or none
      auto windOf = [&](int tick) -> const WindData* {
            if (organ)
                  return nullptr;           // a split organ "Pedal" part with a wind id: the organ's bands (checkOrgan)
            const Instrument* in = part->instrument(Fraction::fromTicks(tick));
            auto i = winds.find(in);
            if (i != winds.end())
                  return i->second;
            auto wd = windData().find(windAt(part, tick));
            return winds[in] = (wd != windData().end() && wd->second.hasRange) ? &wd->second : nullptr;
            };
      auto judge = [&](const Note* n, const WindData* wd) {
            const int p = n->ppitch();
            if (wd)
                  inRange(n, p >= wd->rangeLo, p <= wd->rangeHi);
            if (timpHi >= timpLo)
                  inRange(n, p >= timpLo, p <= timpHi);
            if (f == Family::HARP) {
                  const int i = harpStringIndex(harpResolve(harpNote(n->tpc1(), p)));      // the string that has the pitch
                  inRange(n, i >= 0, i <= 46);                  // harpHasString: C1 (0) to G7 (46)
                  }
            };
      for (Segment* s = firstCR(); s; s = nextCR(s))
            for (int track = part->startTrack(); track < part->endTrack(); ++track) {
                  Element* e = s->element(track);
                  if (!e || !e->isChord())
                        continue;
                  const WindData* wd = windOf(s->tick().ticks());
                  for (const Chord* g : toChord(e)->graceNotes())
                        for (const Note* n : g->notes())
                              judge(n, wd);
                  for (const Note* n : toChord(e)->notes())
                        judge(n, wd);
                  }
      }

//---------------------------------------------------------
//   checkRecorder (REC-*, research/plan-sax-recorders-v2.md section 3, owner-approved 2026-12-22)
//    The size by id, else by name (recorderSize); the books' SOUNDING band from REC_RANGES, MuseScore's ranges from
//    the Instrument. Every attacked visible note (grace notes too, tied continuations not again), on ppitch()
//    (sounding, ottava lines included). Stretch = the notes between two instrument changes of the part.
//    The octave is SETTLED at a note when the clef in force carries the size's octave sign (G8va / F8va for the
//    sizes sounding an octave up; none for alto, tenor, contrabass) or the instrument transposes by that octave.
//    Settled:   below the books' bottom and MuseScore's professional bottom: red (REC-LOW; no source names a lower
//               note); below the books' bottom only (the alto's E4): dark yellow (Sevsay p. 137: auxiliary keys);
//               above the books' top: dark yellow (REC-HIGH, inside MuseScore's professional range; REC-HIGH-BOTH
//               above it too: the books give a "typical" range, so dark yellow, never red); inside the books' band
//               but outside MuseScore's professional range: dark yellow (REC-MSRANGE).
//    Unsettled: per stretch the shift (0, +12, -12, ties 0) leaving the fewest notes outside the books' band; with a
//               shift, a teal notation row (recorderOctave) on the notes MuseScore colours that fit after it; notes
//               outside even then dark yellow (REC-OCT-OUT), never red (the octave is assumed).
//    Generic recorder (no size): teal (recorderSize) on the notes outside MuseScore's amateur range that lie inside
//    the union of the sizes (REC_UNION_LO-HI), one row per stretch.
//---------------------------------------------------------

void Pass::checkRecorder(Part* part, const QString& staffName)
      {
      // byName: the size read from the name on a generic (or no) id: the Instrument then carries MuseScore's generic
      // recorder range, not the size's, so MuseScore's ranges are not used for it (sweep 2026-12-23: "Treble Recorder"
      // and "Alto Recorder" imports on the generic id)
      // clash: the id gives one size, the name another (the rows say so)
      struct Stretch { const Instrument* ins; int size; bool byName; QString clash;
                       std::vector<std::pair<const PartMoment*, const PartNote*>> notes; };
      const QString partNames = plainText(part->longName()) + " | " + plainText(part->partName());
      bool anyRecorder = false;
      for (auto i = part->instruments()->begin(); i != part->instruments()->end(); ++i) {
            QString id, name;
            partIdName(part, i->first, &id, &name);
            anyRecorder |= id.startsWith(REC_GENERIC_ID) || (id.isEmpty() && recorderSize(id, name + " | " + partNames) != REC_SIZE_NONE);
            }
      if (!anyRecorder)
            return;
      const std::vector<PartMoment> moments = partMoments(part);
      std::vector<Stretch> stretches;
      for (const PartMoment& m : moments) {
            const Instrument* ins = part->instrument(Fraction::fromTicks(m.tick));
            if (stretches.empty() || stretches.back().ins != ins) {
                  QString id, name;
                  partIdName(part, m.tick, &id, &name);
                  int size = recorderSize(id, name);
                  if (size == REC_SIZE_GENERIC || (size == REC_SIZE_NONE && id.isEmpty()))
                        size = std::max(size, recorderSize(id, name + " | " + partNames));
                  bool byId = false;
                  for (const RecorderRange& r : REC_RANGES)
                        byId |= id == r.id;
                  QString clash;
                  // the instrument in force's own name; the part's names only when it has none
                  const int named = recorderSize(REC_GENERIC_ID, name.trimmed().isEmpty() ? partNames : name);
                  if (byId && named >= 0 && named != size)
                        clash = QString("; the part is set up as the %1 recorder, its name says %2").arg(REC_RANGES[size].size, REC_RANGES[named].size);
                  stretches.push_back({ ins, size, !byId, clash, {} });
                  }
            for (const PartNote& pn : m.notes)
                  if (pn.attack)
                        stretches.back().notes.push_back({ &m, &pn });
            }
      const int first = part->staff(0)->idx(), nst = part->nstaves();
      auto clefOctave = [&](const PartNote* pn) {
            const int vs = std::min(std::max(pn->chord->vStaffIdx() - first, 0), nst - 1);
            const ClefType ct = part->staff(vs)->clef(pn->chord->tick());
            return ct == ClefType::INVALID ? 0 : ClefInfo::octChng(ct);
            };
      // a row per moment for the notes of one finding
      auto rowsOf = [&](const std::vector<std::pair<const PartMoment*, const PartNote*>>& hits, const QString& kind, bool red,
                      const QString& reason) {
            std::map<const PartMoment*, std::vector<const PartNote*>> by;
            std::vector<const PartMoment*> order;
            for (const auto& h : hits) {
                  if (!by.count(h.first))
                        order.push_back(h.first);
                  by[h.first].push_back(h.second);
                  }
            for (const PartMoment* m : order)
                  momentRow(*m, by[m], staffName, kind, red, reason);
            };
      // one notation row for a whole stretch, every note marked teal
      auto stretchRow = [&](const std::vector<const PartNote*>& on, const QString& kind, const QString& reason) {
            if (on.empty())
                  return;
            int lo = on.front()->note->ppitch(), hi = lo;
            const PartNote* l = on.front();
            const PartNote* h = on.front();
            for (const PartNote* pn : on) {
                  warnNote(pn->note, kind);
                  if (pn->note->ppitch() < lo) { lo = pn->note->ppitch(); l = pn; }
                  if (pn->note->ppitch() > hi) { hi = pn->note->ppitch(); h = pn; }
                  }
            const QString nl = tpcName(l->note->tpc1(), lo), nh = tpcName(h->note->tpc1(), hi);
            const QString names = on.size() == 1 ? nl : QString("%1 %2 %3 (%4 notes)").arg(nl, QString(QChar(0x2026)), nh).arg(on.size());
            const int tick = on.front()->chord->tick().ticks();
            const int end = on.back()->chord->tick().ticks();
            addRow(tick, end, on.front()->chord->track(), staffName, kind, "risky", reason, names);
            _res.rows.back().grace = on.front()->grace;
            countLast();
            };
      for (const Stretch& st : stretches) {
            if (st.size == REC_SIZE_NONE || st.notes.empty())
                  continue;
            const Instrument* ins = st.ins;
            const int aLo = ins->minPitchA(), aHi = ins->maxPitchA(), pLo = ins->minPitchP(), pHi = ins->maxPitchP();
            if (st.size == REC_SIZE_GENERIC) {
                  std::vector<const PartNote*> on;
                  for (const auto& x : st.notes) {
                        const int p = x.second->note->ppitch();
                        if ((p < aLo || p > aHi) && p >= REC_UNION_LO && p <= REC_UNION_HI)
                              on.push_back(x.second);
                        }
                  stretchRow(on, "recorderSize", QString("recorder size not set: MuseScore checks this part with its generic "
                                                         "(soprano-like) range; choose the size in the Instruments dialog "
                                                         "(Sevsay p. 137, Blatter p. 301: each size has its own range)"));
                  continue;
                  }
            const RecorderRange& rr = REC_RANGES[st.size];
            auto rows = [&](const std::vector<std::pair<const PartMoment*, const PartNote*>>& hits, const QString& kind, bool red,
                            const QString& reason) { rowsOf(hits, kind, red, reason + st.clash); };
            const QString band = QString::fromUtf8("%1–%2, %3").arg(tpcName(rr.loTpc, rr.lo), tpcName(rr.hiTpc, rr.hi), rr.sources);
            const bool transposed = rr.octave != 0 && ins->transpose().chromatic == 12 * rr.octave;
            std::vector<std::pair<const PartMoment*, const PartNote*>> settled, unsettled;
            for (const auto& x : st.notes)
                  (transposed || clefOctave(x.second) == rr.octave ? settled : unsettled).push_back(x);

            // settled
            std::vector<std::pair<const PartMoment*, const PartNote*>> low, below, high, highBoth, msRange, nameLow, nameHigh,
                                                                       nameGeneric;
            for (const auto& x : settled) {
                  const int p = x.second->note->ppitch();
                  inRange(x.second->note, p >= rr.lo, p <= rr.hi);     // MuseScore's range colours: the books' band
                  if (st.byName) {
                        // the books alone: dark yellow outside their band, never red (MuseScore's own range for the size
                        // is not known here); inside it, a note MuseScore's generic range colours gets a teal row
                        if (p < rr.lo)
                              nameLow.push_back(x);
                        else if (p > rr.hi)
                              nameHigh.push_back(x);
                        else if (p < aLo || p > aHi)
                              nameGeneric.push_back(x);
                        continue;
                        }
                  if (p < std::min(rr.lo, pLo))
                        low.push_back(x);
                  else if (p < rr.lo)
                        below.push_back(x);
                  else if (p > rr.hi)
                        (p <= pHi ? high : highBoth).push_back(x);
                  else if (p < pLo || p > pHi)
                        msRange.push_back(x);
                  }
            rows(low, "recorderRange", true,
                 QString("below every source's range for the %1 recorder: the books' (%2) and MuseScore's professional range "
                         "(from %3); no source names a lower note (solo and section)").arg(rr.size, band, plainName(pLo)));
            rows(below, "recorderRange", false,
                 QString("below the books' range for the %1 recorder (%2), inside MuseScore's professional range: some "
                         "instruments have auxiliary keys (Sevsay p. 137) (solo and section)").arg(rr.size, band));
            rows(high, "recorderRange", false,
                 QString("above the books' typical range for the %1 recorder (%2), inside MuseScore's professional range: the "
                         "sources disagree (solo and section)").arg(rr.size, band));
            rows(highBoth, "recorderRange", false,
                 QString("above the books' typical range for the %1 recorder (%2) and MuseScore's professional range "
                         "(solo and section)").arg(rr.size, band));
            rows(msRange, "recorderRange", false,
                 QString("inside the books' range for the %1 recorder (%2), outside MuseScore's professional range "
                         "(solo and section)").arg(rr.size, band));
            rows(nameLow, "recorderRange", false,
                 QString("below the books' range for the %1 recorder (%2); the size is read from the part's name and the part "
                         "has MuseScore's generic recorder range: choose the size in the Instruments dialog (solo and section)")
                 .arg(rr.size, band));
            // one teal row per stretch (a row per run of notes gave 174 rows on one real part: alarm fatigue), written
            // after the unsettled notes read as stored have joined it
            std::vector<const PartNote*> nameTeal;
            for (const auto& x : nameGeneric)
                  nameTeal.push_back(x.second);
            auto nameTealRow = [&]() {
                  stretchRow(nameTeal, "recorderSize",
                             QString("size read from the name (%1 recorder): MuseScore checks the part with its generic "
                                     "recorder range; choose the size in the Instruments dialog").arg(rr.size));
                  };
            rows(nameHigh, "recorderRange", false,
                 QString("above the books' typical range for the %1 recorder (%2); the size is read from the part's name and "
                         "the part has MuseScore's generic recorder range: choose the size in the Instruments dialog (solo and "
                         "section)").arg(rr.size, band));

            // unsettled: the octave assumed
            if (unsettled.empty()) {
                  nameTealRow();
                  continue;
                  }
            int best = 0, bestOut = -1;
            for (int shift : { 0, 12, -12 }) {
                  int out = 0;
                  for (const auto& x : unsettled) {
                        const int p = x.second->note->ppitch() + shift;
                        out += p < rr.lo || p > rr.hi;
                        }
                  if (bestOut < 0 || out < bestOut) {
                        best = shift;
                        bestOut = out;
                        }
                  }
            std::vector<const PartNote*> teal;
            std::vector<std::pair<const PartMoment*, const PartNote*>> outside;
            for (const auto& x : unsettled) {
                  const int stored = x.second->note->ppitch(), p = stored + best;
                  if (best == 0)
                        inRange(x.second->note, p >= rr.lo, p <= rr.hi);     // read as stored: the band applies
                  if (p < rr.lo || p > rr.hi)
                        outside.push_back(x);
                  else if (best != 0 && (stored < aLo || stored > aHi))
                        teal.push_back(x.second);
                  else if (best == 0 && st.byName && (stored < aLo || stored > aHi))
                        nameTeal.push_back(x.second);     // read as stored, a size from the name: as the settled notes
                  }
            nameTealRow();
            if (best != 0)
                  stretchRow(teal, "recorderOctave",
                             QString("the clef does not give the %1 recorder's octave (Blatter p. 301: it %4): MuseScore reads "
                                     "and plays the part an octave %2; %3")
                             .arg(rr.size, best > 0 ? "low" : "high",
                                  rr.octave ? QString("use the %1 8va clef").arg(QString(rr.lo >= 60 ? "treble" : "bass"))
                                            : QString("use a clef without an octave sign"),
                                  rr.octave ? QString("sounds an octave above the written note") : QString("sounds as written")));
            rows(outside, "recorderRange", false,
                 QString("outside the books' range for the %1 recorder (%2), the octave assumed (the clef does not settle it) "
                         "(solo and section)").arg(rr.size, band));
            }
      }

//---------------------------------------------------------
//   C1 clefs, C2 tempo marking, C3 slur over repeated notes (SPEC-c1c3, owner-approved
//   2026-10-13). Ids, limits and word lists in playabilityrules.h; every row "risky" (the kinds
//   "clef", "tempo", "slurRepeat" are notation: NOTATION_KINDS).
//---------------------------------------------------------

// a clef as the books name them: 'G' treble (and its octave clefs), 'F' bass (and its octave clefs),
// 'A' alto, 'T' tenor, 'P' percussion, 'X' anything else (soprano, baritone, French violin, TAB)
static char clefFamily(ClefType t)
      {
      if (t == ClefType::INVALID || t >= ClefType::MAX)
            return 'X';
      const QString sign = ClefInfo::sign(t);
      const int line = ClefInfo::line(t);
      if (sign == "G" && line == 2)
            return 'G';
      if (sign == "F" && line == 4)
            return 'F';
      if (sign == "C" && line == 3)
            return 'A';
      if (sign == "C" && line == 4)
            return 'T';
      if (sign == "percussion")
            return 'P';
      return 'X';
      }

static QString clefName(ClefType t)
      {
      return QString(ClefInfo::name(t)).toLower();
      }

// the multi-clef instruments (C1_MULTI_CLEF_IDS; with no id, the bowed strings by name)
bool Pass::multiClefAt(Part* part, const Fraction& tick)
      {
      const Instrument* in = part->instrument(tick);
      auto found = _multiClef.find(in);
      if (found != _multiClef.end())
            return found->second;
      static const QRegularExpression MULTI(C1_MULTI_CLEF_IDS);
      QString id, name;
      partIdName(part, tick.ticks(), &id, &name);
      const QString s = id.isEmpty() ? instrumentAt(part, tick).name : QString();
      return _multiClef[in] = id.isEmpty() ? s == "Viola" || s == "Cello" || s == "Double bass" : MULTI.match(id).hasMatch();
      }

// the first ChordRest segment at or after a tick
static Segment* crSegmentFrom(Score* score, int tick)
      {
      for (Segment* s = score->firstSegment(SegmentType::ChordRest); s; s = s->next1(SegmentType::ChordRest))
            if (s->tick().ticks() >= tick)
                  return s;
      return nullptr;
      }

//---------------------------------------------------------
//   checkClefs (C1)
//    each staff of the part. C1-CLEF-SET: the clef at the start and at every change in the staff's
//    clef list (the written one, which the player reads, with Concert Pitch on too), when its family
//    differs from the clef before it: treble-only instruments (C1_TREBLE_ONLY_IDS) in any clef but treble, the tuba
//    (C1_BASS_ONLY_IDS) in any but bass, the cello in alto, glockenspiel / vibraphone in bass, an
//    unpitched (drumset) instrument in treble or bass (Gould pp. 253, 260, 262, 276, 279; Kennan &
//    Grantham p. 22); marked on the first chord under that clef (none: no row).
//    C1-CLEF-CHANGE: multi-clef instruments (multiClefAt), the staff's onsets in order (all voices
//    together, a chord's grace notes before it; rests skipped): C1_CLEF_RUN_MIN or more in a row each
//    with a note of C1_CLEF_LEDGER_MIN or more ledger lines, those notes marked, one row a run
//    (Sevsay p. 6; Adler p. 84; Gould pp. 7, 393). C1-HORN-BASS: a horn note (written pitch: the
//    concert pitch less the transposition) in a bass clef (the part's written clef) above
//    C1_HORN_BASS_MAX (Blatter p. 152). C1-TIE-CLEF: a clef change after a tie's first note, at or
//    before its last (Gould p. 9). One row per chord and rule.
//---------------------------------------------------------

void Pass::checkClefs(Part* part, const QString& staffName)
      {
      const std::vector<OrganRegion> regions = organRegions(part);
      auto organAt = [&](const Fraction& tick) {
            for (const OrganRegion& r : regions)
                  if (r.span.has(tick))
                        return r.organ;
            return regions.front().organ;
            };
      static const QRegularExpression TREBLE_ONLY(C1_TREBLE_ONLY_IDS);
      static const QRegularExpression BASS_ONLY(C1_BASS_ONLY_IDS);
      static const QRegularExpression NO_ALTO(C1_NO_ALTO_IDS);
      static const QRegularExpression NO_BASS(C1_NO_BASS_IDS);
      static const QRegularExpression OUTER_CLEF(C1_OUTER_CLEF_IDS);
      for (int si = 0; si < part->nstaves(); ++si) {
            Staff* staff = part->staff(si);
            const int st = staff->idx();
            std::vector<int> clefTicks { 0 };
            for (const auto& c : staff->clefList())
                  if (c.first > 0)
                        clefTicks.push_back(c.first);
            // the clef in the player's part, whatever Concert Pitch shows
            auto writtenClef = [&](const Fraction& tick) { return staff->clefType(tick)._transposingClef; };
            // C1-CLEF-SET
            char before = 0;
            for (size_t i = 0; i < clefTicks.size(); ++i) {
                  const Fraction tick = Fraction::fromTicks(clefTicks[i]);
                  const ClefType ct = writtenClef(tick);
                  const char fam = clefFamily(ct);
                  if (fam == before)
                        continue;
                  before = fam;
                  QString id, name;
                  partIdName(part, tick.ticks(), &id, &name);
                  if (organAt(tick))
                        id = "keyboard.organ";        // N5: no tuba / brass clef rule on an organ part with such an id
                  QString why;
                  if (part->instrument(tick)->useDrumset()) {
                        if (fam == 'G' || fam == 'F')
                              why = QString("unpitched percussion in a %1: a pitched clef suggests definite pitches; use the percussion clef "
                                            "(solo and section) (Gould p. 279)").arg(clefName(ct));
                        }
                  else if (TREBLE_ONLY.match(id).hasMatch()) {
                        if (fam != 'G')
                              why = QString("%1 in a %2: it reads only the treble clef (solo and section) (Gould pp. 253, 260)")
                                    .arg(name.isEmpty() ? QString("this instrument") : name, clefName(ct));
                        }
                  else if (BASS_ONLY.match(id).hasMatch()) {
                        if (fam != 'F')
                              why = QString("tuba in a %1: it reads only the bass clef (solo and section) (Gould p. 262)").arg(clefName(ct));
                        }
                  else if (NO_ALTO.match(id).hasMatch()) {
                        if (fam == 'A')
                              why = QString("cello in the alto clef: the cello does not read it; use bass, tenor or treble "
                                            "(solo and section) (Kennan & Grantham p. 22)");
                        }
                  else if (NO_BASS.match(id).hasMatch()) {
                        if (fam == 'F')
                              why = QString("%1 in a %2: it reads the treble clef (solo and section) (Gould p. 276)")
                                    .arg(name.isEmpty() ? QString("this instrument") : name, clefName(ct));
                        }
                  if (why.isEmpty())
                        continue;
                  Segment* s = crSegmentFrom(_score, clefTicks[i]);
                  Chord* chord = s ? firstChordFrom(s, st) : nullptr;
                  const int next = i + 1 < clefTicks.size() ? clefTicks[i + 1] : std::numeric_limits<int>::max();
                  if (!chord || chord->tick().ticks() >= next)
                        continue;
                  chordRow(s, st, staffName, "clef", why, clefName(ct));
                  }
            // C1-TIE-CLEF
            auto clefChangeIn = [&](int from, int to) {     // a change after `from`, at or before `to`
                  for (int t : clefTicks)
                        if (t > from && t <= to && writtenClef(Fraction::fromTicks(t)) != writtenClef(Fraction::fromTicks(t - 1)))
                              return true;
                  return false;
                  };
            // walk the staff's onsets
            struct Onset { int tick; int grace; std::vector<Chord*> chords; };
            std::vector<Onset> onsets;
            for (Segment* s = _score->firstSegment(SegmentType::ChordRest); s; s = s->next1(SegmentType::ChordRest)) {
                  std::vector<Chord*> mains;
                  int maxGrace = 0;
                  for (int v = 0; v < VOICES; ++v) {
                        Element* e = s->element(st * VOICES + v);
                        if (e && e->isChord() && !toChord(e)->notes().empty()) {
                              mains.push_back(toChord(e));
                              maxGrace = std::max(maxGrace, int(toChord(e)->graceNotes().size()));
                              }
                        }
                  if (mains.empty())
                        continue;
                  for (int g = 0; g < maxGrace; ++g) {
                        Onset o { s->tick().ticks(), g, {} };
                        for (Chord* c : mains)
                              if (g < c->graceNotes().size())
                                    o.chords.push_back(c->graceNotes()[g]);
                        onsets.push_back(o);
                        }
                  onsets.push_back({ s->tick().ticks(), -1, mains });
                  }
            std::map<QString, bool> outerClef;        // id -> C1_OUTER_CLEF_IDS
            std::vector<std::pair<const Onset*, std::vector<Note*>>> run;
            auto closeRun = [&]() {
                  if (int(run.size()) >= C1_CLEF_RUN_MIN) {
                        QStringList names;
                        for (const auto& r : run)
                              for (Note* n : r.second) {
                                    warnNote(n, "clef");
                                    QString nm = tpcName(n->tpc1(), n->ppitch());
                                    if (!names.contains(nm))
                                          names << nm;
                                    }
                        const Onset* first = run.front().first;
                        addRow(first->tick, run.back().first->tick, first->chords.front()->track(), staffName, "clef", "risky",
                               QString("%1 notes in a row with %2 or more ledger lines: change clef (one or two such notes need not) "
                                       "(solo and section) (Sevsay p. 6; Adler p. 84; Gould pp. 7, 393)")
                               .arg(run.size()).arg(C1_CLEF_LEDGER_MIN), names.join(" + "));
                        _res.rows.back().grace = first->grace;
                        countLast();
                        }
                  run.clear();
                  };
            for (const Onset& o : onsets) {
                  const Fraction tick = Fraction::fromTicks(o.tick);
                  if (!multiClefAt(part, tick)) {
                        closeRun();
                        continue;
                        }
                  std::vector<Note*> farNotes;
                  for (Chord* c : o.chords) {
                        Staff* ds = _score->staff(c->staffIdx() + c->staffMove());
                        if (!ds || ds->lines(tick) != 5)
                              continue;
                        const StaffType* type = ds->staffType(tick);
                        if (!type || type->group() != StaffGroup::STANDARD)
                              continue;
                        QString oid, oname;
                        partIdName(part, tick.ticks(), &oid, &oname);
                        if (organAt(tick))
                              oid = "keyboard.organ";
                        auto known = outerClef.find(oid);
                        if (known == outerClef.end())
                              known = outerClef.insert({ oid, OUTER_CLEF.match(oid).hasMatch() }).first;
                        const bool outer = known->second;
                        const char fam = clefFamily(ds->clef(tick));
                        for (Note* n : c->notes()) {
                              if (ledgerLines(n, type->stepOffset()) < C1_CLEF_LEDGER_MIN)
                                    continue;
                              const bool above = n->line() + type->stepOffset() < 0;
                              if (outer && (above ? fam == 'G' : fam == 'F'))
                                    continue;
                              farNotes.push_back(n);
                              }
                        }
                  if (farNotes.empty())
                        closeRun();
                  else
                        run.push_back({ &o, farNotes });
                  }
            closeRun();
            // C1-HORN-BASS and C1-TIE-CLEF, chord by chord
            for (const Onset& o : onsets)
                  for (Chord* c : o.chords) {
                        const Fraction tick = Fraction::fromTicks(o.tick);
                        auto row = [&](const std::vector<Note*>& marked, const QString& why, const QString& notes, int tickEnd) {
                              for (Note* n : marked)
                                    warnNote(n, "clef");
                              addRow(o.tick, tickEnd, c->track(), staffName, "clef", "risky", why, notes);
                              _res.rows.back().grace = o.grace;
                              countLast();
                              };
                        if (!organAt(tick) && isHornAt(part, o.tick) && c->staffMove() == 0) {
                              if (clefFamily(writtenClef(tick)) == 'F') {
                                    const int tr = part->instrument(tick)->transpose().chromatic;
                                    Interval up = part->instrument(tick)->transpose();
                                    up.flip();                    // concert -> written
                                    std::vector<Note*> high;
                                    QStringList names;
                                    for (Note* n : c->notes())
                                          if (n->pitch() - tr > C1_HORN_BASS_MAX) {
                                                high.push_back(n);
                                                names << tpcName(Ms::transposeTpc(n->tpc1(), up, true), n->pitch() - tr);
                                                }
                                    if (!high.empty())
                                          row(high, QString("horn in bass clef above written G3: write it in the treble clef "
                                                            "(solo and section) (Blatter p. 152)"), names.join(" + "), o.tick);
                                    }
                              }
                        std::vector<Note*> tied;
                        QStringList names;
                        int end = o.tick;
                        for (Note* n : c->notes()) {
                              Note* to = n->tieFor() ? n->tieFor()->endNote() : nullptr;
                              if (!to || to->chord()->staffIdx() != c->staffIdx())
                                    continue;
                              const int t2 = to->chord()->tick().ticks();
                              if (clefChangeIn(o.tick, t2)) {
                                    tied.insert(tied.end(), { n, to });
                                    names << tpcName(n->tpc1(), n->ppitch());
                                    end = std::max(end, t2);
                                    }
                              }
                        if (!tied.empty())
                              row(tied, QString("clef change inside a tie: change clef before the tied note or after it "
                                                "(solo and section) (Gould p. 9)"), names.join(" + "), end);
                        }
            }
      }

//---------------------------------------------------------
//   checkTempoMarks (C2)
//    the whole score. C2-NO-TEMPO: no tempo text (TempoText, or a staff / system text in the
//    tempo style) in the first measure: a row on the top staff's first chord (Kennan & Grantham
//    pp. 223, 370; Adler p. 758; Blatter p. 22). C2-TEMPO-I: the first text with "Tempo I" /
//    "Tempo 1" / "Tempo primo" (C2_TEMPO_I_WORDS), when it shows no metronome mark (a note symbol
//    and a number): a row on the first chord on its staff at it (Gould p. 184).
//---------------------------------------------------------

static bool hasMetronomeMark(const QString& xml)
      {
      static const QRegularExpression NOTE("<sym>met|[\\x{2669}-\\x{266C}\\x{1D15D}-\\x{1D164}\\x{ECA0}-\\x{ECB7}\\x{E1D0}-\\x{E1EF}]",
                                           QRegularExpression::UseUnicodePropertiesOption);
      static const QRegularExpression NUMBER("\\d");
      return NOTE.match(xml).hasMatch() && NUMBER.match(plainText(xml)).hasMatch();
      }

void Pass::checkTempoMarks()
      {
      Measure* firstMeasure = _score->firstMeasure();
      if (!firstMeasure || _score->nstaves() == 0)
            return;
      static const QRegularExpression TEMPO_I = wordList(C2_TEMPO_I_WORDS);
      auto isTempo = [](const Element* e) {
            return e->isTempoText() || ((e->isStaffText() || e->isSystemText()) && toTextBase(e)->tid() == Tid::TEMPO);
            };
      auto staffNameOf = [&](int st) {
            Part* part = _score->staff(st)->part();
            QString n = plainText(part->longName()).simplified();
            if (n.isEmpty())
                  n = plainText(part->partName()).simplified();
            return n.isEmpty() ? QString("staff %1").arg(st + 1) : n;
            };
      bool tempo = false, tempoI = false;
      for (Segment* s = _score->firstSegment(SegmentType::ChordRest); s; s = s->next1(SegmentType::ChordRest))
            for (Element* e : s->annotations()) {
                  if (!(e->isTempoText() || e->isStaffText() || e->isSystemText()))
                        continue;
                  if (isTempo(e) && s->measure() == firstMeasure)
                        tempo = true;
                  const QString xml = toTextBase(e)->xmlText();
                  if (tempoI || !TEMPO_I.match(plainText(xml).simplified()).hasMatch())
                        continue;
                  tempoI = true;
                  bool marked = hasMetronomeMark(xml);
                  for (Element* o : s->annotations())       // the metronome mark may be a text of its own at the tick
                        if (o != e && (o->isTempoText() || o->isStaffText() || o->isSystemText()) && hasMetronomeMark(toTextBase(o)->xmlText()))
                              marked = true;
                  if (marked)
                        continue;
                  const int st = std::max(0, e->staffIdx());
                  chordRow(s, st, staffNameOf(st), "tempo",
                           "\"Tempo I\" with no metronome mark: give the metronome mark where it first returns (solo and section) (Gould p. 184)",
                           "\"" + plainText(xml).simplified() + "\"");
                  }
      // the first measure of a damaged file may have no chord or rest segment: the first one there is
      Segment* start = _score->firstSegment(SegmentType::ChordRest);
      if (!tempo && start)
            chordRow(start, 0, staffNameOf(0), "tempo",
                     "no tempo marking at the start: mark it above the top staff (solo and section) "
                     "(Kennan & Grantham pp. 223, 370; Adler p. 758; Blatter p. 22)", "no tempo");
      }

//---------------------------------------------------------
//   checkSlurRepeats (C3)
//    woodwinds and saxophones (windFamily) and bowed strings (instrumentAt), each slur on the part
//    by its track: every chord after the slur's first, up to its last, on that track; a note whose
//    sounding pitch (ppitch: enharmonic spellings are equal) is in the previous chord of the voice
//    (no rest between), not tied from it, the chord with no rearticulating mark (C3_ARTIC_NAMES)
//    and no "legato" text (C3_LEGATO_WORDS) on the staff from the slur's start up to it: marked, one
//    row a chord (Gould pp. 245, 401, 403; Kennan & Grantham p. 108). The same mark on the previous
//    chord, grace notes between the two chords, or another slur beginning at the chord or ending on
//    the previous one also rearticulate it; a chord of several notes is flagged only when every
//    note repeats. Brass, voices, keyboards, harp, percussion are not checked. Grace notes are not
//    checked.
//---------------------------------------------------------

void Pass::checkSlurRepeats(Part* part, const QString& staffName)
      {
      static const QRegularExpression ARTIC(C3_ARTIC_NAMES);
      static const QRegularExpression LEGATO = wordList(C3_LEGATO_WORDS);
      auto checkedAt = [&](int tick) {
            return isWoodwindFamily(windFamily(part, tick)) || instrumentAt(part, Fraction::fromTicks(tick)).valid();
            };
      bool any = false;
      for (auto i = part->instruments()->begin(); i != part->instruments()->end(); ++i)
            any |= checkedAt(i->first);
      if (!any)
            return;
      std::map<int, std::vector<int>> legatoTicks;      // staff -> the ticks of its "legato" texts
      for (int si = 0; si < part->nstaves(); ++si) {
            const int st = part->staff(si)->idx();
            for (const TechText& t : techTexts(st))
                  if (LEGATO.match(t.text).hasMatch())
                        legatoTicks[st].push_back(t.tick);
            }
      for (int track = part->startTrack(); track < part->endTrack(); ++track) {
            auto sl = _slurs.find(track);
            if (sl == _slurs.end())
                  continue;
            std::vector<ChordRest*> crs;
            for (Segment* s = firstCR(); s; s = nextCR(s)) {
                  Element* e = s->element(track);
                  if (e && (e->isChord() || e->isRest()))
                        crs.push_back(toChordRest(e));
                  }
            std::vector<int> ticks;
            for (const ChordRest* cr : crs)
                  ticks.push_back(cr->tick().ticks());
            std::set<int> slurStarts, slurEnds;
            for (const auto& slur : sl->second) {
                  slurStarts.insert(slur.first);
                  slurEnds.insert(slur.second);
                  }
            std::set<const Chord*> done;
            for (const auto& slur : sl->second)
                  for (size_t i = std::max<size_t>(1, std::upper_bound(ticks.begin(), ticks.end(), slur.first) - ticks.begin());
                       i < crs.size() && ticks[i] <= slur.second; ++i) {
                        const int tick = ticks[i];
                        if (!crs[i]->isChord() || !crs[i - 1]->isChord())
                              continue;
                        Chord* c = toChord(crs[i]);
                        Chord* prev = toChord(crs[i - 1]);
                        if (done.count(c) || !checkedAt(tick))
                              continue;
                        bool articulated = false;
                        for (const Articulation* a : c->articulations())
                              articulated |= ARTIC.match(Sym::id2name(a->symId())).hasMatch();
                        // a mark on the previous chord, grace notes between, or an inner slur beginning at the
                        // chord or ending on the previous one, say it is struck again
                        for (const Articulation* a : prev->articulations())
                              articulated |= ARTIC.match(Sym::id2name(a->symId())).hasMatch();
                        articulated |= !c->graceNotesBefore().empty() || !prev->graceNotesAfter().empty();
                        articulated |= slurStarts.count(tick) || slurEnds.count(ticks[i - 1]);
                        if (articulated)
                              continue;
                        const std::vector<int>& lt = legatoTicks[c->staffIdx()];
                        const auto from = std::lower_bound(lt.begin(), lt.end(), slur.first);
                        if (from != lt.end() && *from <= tick)
                              continue;                 // a "legato" text from the slur's start up to the note
                        std::vector<Note*> repeated;
                        QStringList names;
                        for (Note* n : c->notes()) {
                              if (n->tieBack() && n->tieBack()->startNote() && n->tieBack()->startNote()->chord() == prev)
                                    continue;
                              bool same = false;
                              for (Note* p : prev->notes())
                                    same |= p->ppitch() == n->ppitch();
                              if (same) {
                                    repeated.push_back(n);
                                    names << tpcName(n->tpc1(), n->ppitch());
                                    }
                              }
                        if (repeated.empty() || repeated.size() < size_t(c->notes().size()))     // a double stop shares a common tone
                              continue;
                        done.insert(c);
                        for (Note* n : repeated)
                              warnNote(n, "slurRepeat");
                        addRow(tick, tick, track, staffName, "slurRepeat", "risky",
                               "repeated note under a slur with no articulation: add tenuto lines or staccato dots under the slur so "
                               "it is rearticulated (solo and section) (Gould pp. 245, 401, 403; Kennan & Grantham p. 108)",
                               names.join(" + "));
                        countLast();
                        }
            }
      }

//---------------------------------------------------------
//   checkWindTrills
//    W5, the owner's spec SPEC-w5: woodwind trills and two-note tremolos the books call hard (dark
//    yellow) or impossible (red), or a note for the panel only (playabilitywindtrills.h, generated
//    from tools/playability/w5_rules.py). A trill is a Trill spanner of any type over the chord, or
//    an ornament playback plays as main note and the note above (isUpperNeighbourTrill); its upper
//    note is the main note + articulationExcursion(n, n, 1), as playback computes it (key signature,
//    accidentals earlier in the bar). A tremolo is a two-note tremolo between two single notes.
//    Pitches compare by MIDI number; written = sounding - the instrument's transposition. Tied
//    continuations are not checked again. One row per trill or tremolo and rule.
//---------------------------------------------------------

struct WindTrillEvent {
      bool tremolo { false };
      Note* a { nullptr };          // trill: the main note; tremolo: chord1's note
      Note* b { nullptr };          // tremolo: chord2's note
      int pa { 0 }, pb { 0 };       // sounding: trill main, upper; tremolo a, b
      int tick { 0 }, tickEnd { 0 };
      QString name;
      };

// a Trill spanner over the chord (as playback's findFirstTrill, whatever its play setting), or an
// upper-neighbour trill ornament on it
static bool isTrilled(Chord* c)
      {
      int t = c->tick().ticks();
      auto spanners = c->score()->spannerMap().findOverlapping(t + 1, t + c->actualTicks().ticks() - 1);
      for (auto i : spanners)
            if (i.value->isTrill() && i.value->track() == c->track())
                  return true;
      for (Articulation* a : c->articulations())
            if (isUpperNeighbourTrill(a->symId(), a->ornamentStyle()))
                  return true;
      return false;
      }

// the upper note's name: the next letter up (a second), else the nearest spelling
static QString upperName(const Note* n, int upper)
      {
      int tpc = n->tpc1() + 2 + 7 * (upper - n->ppitch() - 2);
      if (tpc < Tpc::TPC_MIN || tpc > Tpc::TPC_MAX)
            tpc = pitch2tpc(upper, Key::C, Prefer::NEAREST);
      return tpcName(tpc, upper);
      }

// the trills (one per note not tied from before) and the two-note tremolo starting on a chord
static std::vector<WindTrillEvent> windTrillEvents(Chord* c, bool tremolosEndingHere)
      {
      std::vector<WindTrillEvent> out;
      if (c->isGrace())
            return out;
      int tick = c->tick().ticks();
      if (isTrilled(c)) {
            for (Note* n : c->notes()) {
                  if (n->tieBack())
                        continue;
                  WindTrillEvent e;
                  e.a = n;
                  e.pa = n->ppitch();
                  e.pb = e.pa + articulationExcursion(n, n, 1);
                  e.tick = e.tickEnd = tick;
                  e.name = tpcName(n->tpc1(), e.pa) + " tr " + upperName(n, e.pb);
                  out.push_back(e);
                  }
            }
      Tremolo* t = c->tremolo();
      if (t && t->twoNotes() && t->chord1() && t->chord2() && (t->chord1() == c || (tremolosEndingHere && t->chord2() == c))) {
            Chord* c1 = t->chord1();
            Chord* c2 = t->chord2();
            if (c1->notes().size() == 1 && c2->notes().size() == 1) {
                  WindTrillEvent e;
                  e.tremolo = true;
                  e.a = c1->notes()[0];
                  e.b = c2->notes()[0];
                  e.pa = e.a->ppitch();
                  e.pb = e.b->ppitch();
                  e.tick = c1->tick().ticks();
                  e.tickEnd = c2->tick().ticks();
                  e.name = tpcName(e.a->tpc1(), e.pa) + " " + QChar(0x2194) + " " + tpcName(e.b->tpc1(), e.pb);
                  out.push_back(e);
                  }
            }
      return out;
      }

static bool inBand(int p, int lo, int hi)
      {
      return p >= lo && p <= hi;
      }

static bool windTrillClauseHolds(const WindTrillClause& c, bool tremolo, int x, int y)
      {
      if (tremolo ? !c.tremolo : !c.trill)
            return false;
      if (c.pairA >= 0 && !(x == c.pairA && y == c.pairB) && !(tremolo && x == c.pairB && y == c.pairA))
            return false;
      if (c.mainLo >= 0 && !inBand(x, c.mainLo, c.mainHi))
            return false;
      if (c.mainPcs && !(c.mainPcs & (1 << (x % 12))))
            return false;
      if (c.noteLo >= 0 && !inBand(x, c.noteLo, c.noteHi) && !inBand(y, c.noteLo, c.noteHi))
            return false;
      if (c.wider >= 0 && std::abs(x - y) <= c.wider)
            return false;
      if (c.lowerLo >= 0 && !inBand(std::min(x, y), c.lowerLo, c.lowerHi))
            return false;
      return true;
      }

// does a W5 rule hit this trill or tremolo on this instrument? *message: its text and source
static bool windTrillHits(const WindTrillRule& r, const QString& id, int tr, const WindTrillEvent& e, QString* message)
      {
      bool inst = false;
      for (const char* i : r.instruments)
            if (id == QLatin1String(i))
                  inst = true;
      if (!inst || (r.written && tr == NO_WRITTEN))
            return false;
      int x = r.written ? e.pa - tr : e.pa;
      int y = r.written ? e.pb - tr : e.pb;
      if (!e.tremolo)
            for (const auto& p : r.except)
                  if (x == p.first && y == p.second)
                        return false;
      bool hit = false;
      for (const WindTrillClause& c : r.clauses)
            hit |= windTrillClauseHolds(c, e.tremolo, x, y);
      if (!hit)
            return false;
      QString text = r.text;
      if (r.pairText && ((x == r.notePairA && y == r.notePairB) || (e.tremolo && x == r.notePairB && y == r.notePairA)))
            text += QString("; ") + r.pairText;
      *message = text + " (" + r.source + ")";
      return true;
      }

// every rule a trill or tremolo falls under, in the table's order, until an exclusive rule hits
static std::vector<std::pair<const WindTrillRule*, QString>> windTrillRulesFor(const QString& id, int tr, const WindTrillEvent& e)
      {
      std::vector<std::pair<const WindTrillRule*, QString>> out;
      for (const WindTrillRule& r : windTrillRules()) {
            QString msg;
            if (!windTrillHits(r, id, tr, e, &msg))
                  continue;
            out.push_back({ &r, msg });
            if (r.exclusive)
                  break;
            }
      return out;
      }

void Pass::checkWindTrills(Part* part, const QString& staffName)
      {
      bool any = false;
      for (auto i = part->instruments()->begin(); i != part->instruments()->end(); ++i)
            if (!windAt(part, i->first).isEmpty())
                  any = true;
      if (!any)
            return;
      for (Segment* s = firstCR(); s; s = nextCR(s)) {
            for (int track = part->startTrack(); track < part->endTrack(); ++track) {
                  Element* el = s->element(track);
                  if (!el || !el->isChord())
                        continue;
                  Chord* c = toChord(el);
                  QString id = windAt(part, c->tick().ticks());
                  auto wd = windData().find(id);
                  if (wd == windData().end())
                        continue;
                  const int tr = writtenTranspose(part, c->tick().ticks(), id, wd->second.tr);
                  for (const WindTrillEvent& e : windTrillEvents(c, false)) {
                        for (const auto& hit : windTrillRulesFor(id, tr, e)) {
                              const WindTrillRule& r = *hit.first;
                              if (r.kind == WindTrillKind::NOTE)
                                    continue;
                              bool red = r.kind == WindTrillKind::RED;
                              for (Note* n : { e.a, e.b }) {
                                    if (!n)
                                          continue;
                                    if (red)
                                          mark(n, PlayMark::IMPOSSIBLE);
                                    else
                                          markOver(n, PlayMark::OUT_OF_REACH);
                                    }
                              addRow(e.tick, e.tickEnd, track, staffName, e.tremolo ? "tremolo" : "trill", red ? "impossible" : "risky",
                                     hit.second, e.name);
                              (red ? _res.impossible : _res.outOfReach)++;
                              }
                        }
                  }
            }
      }

//---------------------------------------------------------
//   checkBrassTrills
//    B8, the owner's spec SPEC-b8: brass trills and two-note tremolos (playabilitybrasstrills.h,
//    generated from tools/playability/b8_rules.py), read exactly as W5 reads them (windTrillEvents).
//    Groups: trumpets in C and Bb, cornet, flugelhorn and the horn by their playabilitywinds.h id
//    (windAt); euphonium, tubas and trombones by the diagrams' Brass type (brassPart). Written =
//    sounding - the WindData transposition (the horn read as in F). The valve rules count the valves
//    whose state differs between a fingering of the main note and one of the upper note, from the
//    valve diagrams' lists (valveEntries: Blatter's charts and the approved derivation, the part's
//    valves as the diagrams take them, "N valves" texts included), every entry the instrument can
//    play; the horn's F and Bb sides both, the thumb a valve; the smallest count over all pairs
//    (B8-D2). One row per trill or tremolo and rule; a warning marks the trill's main note or both
//    tremolo notes dark yellow.
//---------------------------------------------------------

static bool listed(const std::vector<const char*>& ids, const QString& id)
      {
      for (const char* i : ids)
            if (id == QLatin1String(i))
                  return true;
      return false;
      }

// the B8 groups of the instrument at the tick; *tr its written-pitch transposition (writtenTranspose; 0 if no wind data)
static int brassTrillGroups(const Part* part, int tick, Brass type, int* tr)
      {
      QString id = windAt(part, tick);
      auto wd = windData().find(id);
      *tr = wd == windData().end() ? 0 : writtenTranspose(part, tick, id, wd->second.tr);
      int g = 0;
      if (wd != windData().end() && listed(b8TrumpetIds(), id))
            g |= B8_TRUMPETS;
      if (wd != windData().end() && listed(b8HornIds(), id))
            g |= B8_HORN;
      if (std::find(b8LowTypes().begin(), b8LowTypes().end(), type) != b8LowTypes().end())
            g |= B8_LOW;
      if (std::find(b8TromboneTypes().begin(), b8TromboneTypes().end(), type) != b8TromboneTypes().end())
            g |= B8_TROMBONES;
      return g;
      }

// the fewest valves (the horn's thumb one of them) that change between a fingering of each sounding
// pitch, over the fingerings the instrument can play; -1 when a pitch has none
static int trillValveChanges(const BrassPart& bp, int transposeChromatic, int a, int b)
      {
      auto masks = [&](int sounding) {
            std::vector<int> out;
            for (const BrassEntry& e : valveEntries(bp.type, bp.valves, brassChartPitch(bp.type, sounding, transposeChromatic)))
                  if (e.playable && !e.extra)
                        out.push_back(e.mask);
            return out;
            };
      std::vector<int> ma = masks(a), mb = masks(b);
      int best = -1;
      for (int x : ma)
            for (int y : mb) {
                  int n = 0;
                  for (int d = (x ^ y) & 0x3f; d; d &= d - 1)
                        ++n;
                  if (best < 0 || n < best)
                        best = n;
                  }
      return best;
      }

// does a B8 rule hit this trill or tremolo? *changes: the valve count, worked out once (-2 = not yet)
static bool brassTrillHits(const BrassTrillRule& r, int groups, int tr, const BrassPart& bp, int tc,
                           const WindTrillEvent& e, int* changes)
      {
      if (!(r.groups & groups) || (e.tremolo ? !r.tremolo : !r.trill) || (r.written && tr == NO_WRITTEN))
            return false;
      int x = r.written ? e.pa - tr : e.pa;
      int y = r.written ? e.pb - tr : e.pb;
      if (!r.pairs.empty()) {
            bool hit = false;
            for (const auto& p : r.pairs)
                  hit |= (x == p.first && y == p.second) || (e.tremolo && x == p.second && y == p.first);
            if (!hit)
                  return false;
            }
      if (r.atLeast >= 0 && std::abs(x - y) < r.atLeast)
            return false;
      if (r.valvesLo >= 0) {
            if (bp.type == Brass::NONE || isTrombone(bp.type))
                  return false;
            if (*changes == -2)
                  *changes = trillValveChanges(bp, tc, e.pa, e.pb);
            if (*changes < r.valvesLo || (r.valvesHi >= 0 && *changes > r.valvesHi))
                  return false;
            }
      return true;
      }

// every B8 rule a trill or tremolo falls under, in the table's order, with its message
static std::vector<std::pair<const BrassTrillRule*, QString>> brassTrillRulesFor(int groups, int tr, const BrassPart& bp, int tc,
                                                                                 const WindTrillEvent& e)
      {
      std::vector<std::pair<const BrassTrillRule*, QString>> out;
      std::vector<bool> hit(brassTrillRules().size(), false);
      int changes = -2;
      for (size_t k = 0; k < brassTrillRules().size(); ++k) {
            const BrassTrillRule& r = brassTrillRules()[k];
            bool skip = false;
            for (int u : r.unless)
                  skip |= hit[u];
            if (skip || !brassTrillHits(r, groups, tr, bp, tc, e, &changes))
                  continue;
            hit[k] = true;
            out.push_back({ &r, QString(r.text) + " (" + r.source + ")" });
            }
      return out;
      }

void Pass::checkBrassTrills(Part* part, const QString& staffName)
      {
      QString id, name;
      partIdName(part, _span.start(), &id, &name);
      int tr;                                   // one instrument: one group and one transposition
      const int groups = brassTrillGroups(part, _span.start(), brassType(id, name), &tr);
      if (!groups)
            return;
      const BrassPart bp = brassPart(part, _span.start());
      for (Segment* s = firstCR(); s; s = nextCR(s)) {
            for (int track = part->startTrack(); track < part->endTrack(); ++track) {
                  Element* el = s->element(track);
                  if (!el || !el->isChord())
                        continue;
                  Chord* c = toChord(el);
                  int tc = part->instrument(c->tick())->transpose().chromatic;
                  for (const WindTrillEvent& e : windTrillEvents(c, false)) {
                        for (const auto& hit : brassTrillRulesFor(groups, tr, bp, tc, e)) {
                              if (hit.first->kind == BrassTrillKind::NOTE)
                                    continue;
                              for (Note* n : { e.a, e.b })
                                    if (n)
                                          markOver(n, PlayMark::OUT_OF_REACH);
                              addRow(e.tick, e.tickEnd, track, staffName, e.tremolo ? "tremolo" : "trill", "risky",
                                     hit.second, e.name);
                              _res.outOfReach++;
                              }
                        }
                  }
            }
      }

// B8 for the panel: the chord's trills and the two-note tremolo it is part of, every rule (panel notes too)
void Pass::brassTrillNotes(Chord* chord, ChordInfo& info)
      {
      Part* part = chord->part();
      Chord* main = chord->isGrace() ? toChord(chord->parent()) : chord;
      const BrassPart bp = brassPart(part, main->tick().ticks());
      int tr;
      int groups = brassTrillGroups(part, main->tick().ticks(), bp.type, &tr);
      if (!groups)
            return;
      int tc = part->instrument(main->tick())->transpose().chromatic;
      for (const WindTrillEvent& e : windTrillEvents(chord, true))
            for (const auto& hit : brassTrillRulesFor(groups, tr, bp, tc, e))
                  info.windNotes << e.name + ": " + hit.second;
      }

//---------------------------------------------------------
//   checkBrassEntries
//    B3, the owner's spec SPEC-b3: brass entrances above the safe limits (dark yellow), trumpet slurred
//    leaps (dark yellow), tuba low notes reached by a leap (red) and the horn's wide leaps (panel only)
//    (playabilitybrassentry.h, generated from tools/playability/b3_rules.py). An entrance (B3-D1) is the
//    first note of a staff or the first note after a rest: nothing sounds on the staff, in any voice, just
//    before it (checkEntrance's first note is one); with grace notes before it, the first grace chord
//    enters. Tied continuations never enter. A leap is two consecutive notes of a voice (grace notes
//    included) with no rest or gap between them; between chords, the top notes and the bottom notes are
//    compared. Pitches compare by MIDI number; written = sounding - writtenTranspose (the horn read as in F;
//    unknown where the part's transposition is not the instrument's: no rule on a written pitch there). One row per entering chord and rule, or per leap and rule.
//---------------------------------------------------------

struct BrassEntryEvent {
      bool leap { false };
      Chord* chord { nullptr };     // entrance: the chord entering; leap: the chord reached
      std::vector<Note*> notes;     // entrance: its notes not tied from before
      Note* from { nullptr };       // leap: the note left ...
      Note* to { nullptr };         // ... and the note reached
      bool slurred { false };       // leap: both notes under one slur
      int tick { 0 }, tickEnd { 0 };
      int track { 0 };
      QString id;                   // the instrument (playabilitywinds.h id) and its writtenTranspose
      int tr { 0 };
      };

static bool brassEntryInstrument(const BrassEntryRule& r, const QString& id)
      {
      for (const char* i : r.instruments)
            if (id == QLatin1String(i))
                  return true;
      return false;
      }

static bool brassEntryAnyRule(const QString& id)
      {
      for (const BrassEntryRule& r : brassEntryRules())
            if (brassEntryInstrument(r, id))
                  return true;
      return false;
      }

// a chord's tick for slurs: a grace chord's main chord's
static int mainTick(const Chord* c)
      {
      return (c->isGrace() ? toChord(c->parent()) : c)->tick().ticks();
      }

// is there a slur on this track from at or before `from` to at or after `to`? (a slur's tick2 is its
// last chord's tick, as checkSlurs reads it)
bool Pass::slurredOver(int track, int from, int to) const
      {
      auto sl = _slurs.find(track);
      if (sl == _slurs.end())
            return false;
      for (const auto& x : sl->second)
            if (x.first <= from && to <= x.second)
                  return true;
      return false;
      }

std::vector<BrassEntryEvent> Pass::brassEntryEvents(int st)
      {
      std::vector<BrassEntryEvent> out;
      Part* part = _score->staff(st)->part();
      bool any = false;
      for (auto i = part->instruments()->begin(); i != part->instruments()->end(); ++i)
            if (brassEntryAnyRule(windAt(part, i->first)))
                  any = true;
      if (!any)
            return out;
      collectSpanners();
      int staffEnd = -1;                  // the latest end of a chord on the staff so far
      Chord* prev[VOICES] = {};           // the voice's last chord (grace chords included); none after a rest
      int prevEnd[VOICES];
      std::fill(prevEnd, prevEnd + VOICES, -1);
      auto leap = [&](Chord* a, Chord* b, int track, const QString& id, int tr) {
            auto low = [](Chord* c) { Note* x = c->notes().front(); for (Note* n : c->notes()) if (n->ppitch() < x->ppitch()) x = n; return x; };
            auto high = [](Chord* c) { Note* x = c->notes().front(); for (Note* n : c->notes()) if (n->ppitch() > x->ppitch()) x = n; return x; };
            std::vector<std::pair<Note*, Note*>> pairs { { high(a), high(b) } };
            if (low(a) != high(a) || low(b) != high(b))
                  pairs.push_back({ low(a), low(b) });
            for (const auto& p : pairs) {
                  if (p.first->ppitch() == p.second->ppitch())
                        continue;
                  BrassEntryEvent e;
                  e.leap = true;
                  e.chord = b;
                  e.from = p.first;
                  e.to = p.second;
                  e.tick = mainTick(a);
                  e.tickEnd = mainTick(b);
                  e.slurred = slurredOver(track, e.tick, e.tickEnd);
                  e.track = track;
                  e.id = id;
                  e.tr = tr;
                  out.push_back(e);
                  }
            };
      for (Segment* s = firstCR(); s; s = nextCR(s)) {
            int tick = s->tick().ticks();
            bool entrance = staffEnd < tick;          // nothing sounds on the staff just before
            int newEnd = staffEnd;
            for (int v = 0; v < VOICES; ++v) {
                  int track = st * VOICES + v;
                  Element* el = s->element(track);
                  if (!el)
                        continue;
                  if (el->isRest()) {
                        prev[v] = nullptr;
                        continue;
                        }
                  if (!el->isChord() || toChord(el)->notes().empty())
                        continue;
                  Chord* c = toChord(el);
                  int end = tick + c->actualTicks().ticks();
                  newEnd = std::max(newEnd, end);
                  if (prevEnd[v] < tick)
                        prev[v] = nullptr;            // a gap in the voice
                  prevEnd[v] = end;
                  QString id = windAt(part, tick);
                  auto wd = windData().find(id);
                  if (wd == windData().end() || !brassEntryAnyRule(id)) {
                        prev[v] = nullptr;
                        continue;
                        }
                  const int tr = writtenTranspose(part, tick, id, wd->second.tr);
                  std::vector<Chord*> seq;
                  for (Chord* g : c->graceNotesBefore())
                        seq.push_back(g);
                  seq.push_back(c);
                  for (Chord* g : c->graceNotesAfter())
                        seq.push_back(g);
                  if (entrance) {
                        BrassEntryEvent e;
                        e.chord = seq.front();
                        for (Note* n : e.chord->notes())
                              if (!n->tieBack())
                                    e.notes.push_back(n);
                        e.tick = e.tickEnd = tick;
                        e.track = track;
                        e.id = id;
                        e.tr = tr;
                        if (!e.notes.empty())
                              out.push_back(e);
                        }
                  for (Chord* x : seq) {
                        if (prev[v])
                              leap(prev[v], x, track, id, tr);
                        prev[v] = x;
                        }
                  }
            staffEnd = newEnd;
            }
      return out;
      }

// does a B3 rule hit this event? *on: the notes it hits (entrance) or the note reached (leap);
// *name: what the row and the panel name; *message: its text and source
static bool brassEntryHits(const BrassEntryRule& r, const BrassEntryEvent& e, std::vector<Note*>* on, QString* name, QString* message)
      {
      if (!brassEntryInstrument(r, e.id) || r.leap != e.leap)
            return false;
      on->clear();
      if (!e.leap) {
            if (r.written && e.tr == NO_WRITTEN)
                  return false;
            QStringList names;
            for (Note* n : e.notes) {
                  int p = r.written ? n->ppitch() - e.tr : n->ppitch();
                  if (p > r.above) {
                        on->push_back(n);
                        names << tpcName(n->tpc1(), n->ppitch());
                        }
                  }
            if (on->empty())
                  return false;
            *name = names.join(" + ");
            }
      else {
            int d = e.to->ppitch() - e.from->ppitch();
            if (!((d > 0 && r.up >= 0 && d >= r.up) || (d < 0 && r.down >= 0 && -d >= r.down)))
                  return false;
            if (r.slurred && !e.slurred)
                  return false;
            if (r.written && r.toLo >= 0 && e.tr == NO_WRITTEN)
                  return false;
            int p = r.written ? e.to->ppitch() - e.tr : e.to->ppitch();
            if (r.toLo >= 0 && !(p >= r.toLo && p <= r.toHi))
                  return false;
            on->push_back(e.to);
            *name = tpcName(e.from->tpc1(), e.from->ppitch()) + " " + QChar(0x2192) + " " + tpcName(e.to->tpc1(), e.to->ppitch());
            }
      *message = QString(r.text) + " (" + r.source + ")";
      return true;
      }

void Pass::checkBrassEntries(int st, const QString& staffName)
      {
      for (const BrassEntryEvent& e : brassEntryEvents(st)) {
            for (const BrassEntryRule& r : brassEntryRules()) {
                  std::vector<Note*> on;
                  QString name, msg;
                  if (r.kind == BrassEntryKind::NOTE || !brassEntryHits(r, e, &on, &name, &msg))
                        continue;
                  bool red = r.kind == BrassEntryKind::RED;
                  for (Note* n : on) {
                        if (red)
                              mark(n, PlayMark::IMPOSSIBLE);
                        else
                              markOver(n, PlayMark::OUT_OF_REACH);
                        }
                  addRow(e.tick, e.tickEnd, e.track, staffName, e.leap ? "leap" : "entrance", red ? "impossible" : "risky", msg, name);
                  (red ? _res.impossible : _res.outOfReach)++;
                  }
            }
      }

// does an arpeggio sign reach the hand's staff at this moment?
static bool arpeggioOver(const PartMoment& m, int hand)
      {
      for (const PartNote& n : m.notes) {
            const Arpeggio* a = n.chord->arpeggio();
            if (!a)
                  continue;
            int from = n.hand;
            if (from <= hand && hand < from + std::max(1, a->span()))
                  return true;
            }
      return false;
      }

static QString handName(int hand)
      {
      return hand == 0 ? QString("right hand") : QString("left hand");
      }

//---------------------------------------------------------
//   checkHarp
//    H1: one pedal per letter, every octave (Adler p. 90); its setting before the letter's first
//    note is the key signature's there (K&G p. 278); a note needing another setting is a pedal
//    change just before it (Adler p. 92), any time is enough (K&G p. 277). Red: a pitch without a
//    string, and two settings of a letter sounding together that no respelling resolves. Teal, with
//    the spelling to write: double sharps and flats, a pitch whose string is the next letter's
//    (B0 = Cb1, Adler p. 90 Ex 4-1), a clash a respelling resolves (Blatter p. 256). Warning: two
//    changes at once on one foot (Adler p. 91, Blatter p. 256), and a new setting for C1 or D1,
//    which are retuned by hand (Adler p. 90). Changes for the part's first notes are the harpist's preset: no "between two notes" there.
//    H2 (main chords): upper staff right hand, lower left (Blatter p. 256: usually); a staff with
//    more than four notes is shared by the hands; more than four in a hand red unless arpeggiated,
//    more than a 10th a warning, the right hand in the lowest octave a warning.
//---------------------------------------------------------

std::vector<HarpPlan> Pass::checkHarp(Part* part, const QString& staffName)
      {
      const std::vector<PartMoment> moments = partMoments(part);
      std::vector<HarpPlan> plans;
      auto group = [](const HarpNote& h) { return harpHandTuned(h) ? 7 + h.letter : h.letter; };
      auto groupName = [](int g, int alter) {
            return g >= 7 ? letterName(g - 7, alter) + "1" : letterName(g, alter);
            };
      auto fifthsAt = [&](int tick) { return int(part->staff(0)->key(Fraction::fromTicks(tick))); };

      // the spellings first, so that the pedals below follow the final ones: a clash may be resolved by the spelling a note
      // still sounding was struck with
      struct Sound { const PartNote* pn; int end; int from; int to; };     // from, to: its first and last moment so far
      std::vector<Sound> sounds;
      std::vector<size_t> sounding;
      std::map<const PartNote*, HarpNote> played;                           // the notes with a string, as finally spelled
      std::vector<bool> unresolved(moments.size(), false);
      for (int mi = 0; mi < int(moments.size()); ++mi) {
            const PartMoment& m = moments[mi];
            sounding.erase(std::remove_if(sounding.begin(), sounding.end(), [&](size_t k) { return sounds[k].end <= m.tick; }), sounding.end());
            const size_t nHeld = sounding.size();
            for (size_t k : sounding)
                  sounds[k].to = mi;
            for (const PartNote& pn : m.notes) {
                  if (!pn.attack)
                        continue;
                  const HarpNote written = harpNote(pn.note->tpc1(), pn.note->ppitch());
                  const HarpNote h = harpResolve(written);        // H1a, H1c
                  QString nm = tpcName(pn.note->tpc1(), pn.note->ppitch());
                  if (!harpHasString(h)) {
                        momentRow(m, { &pn }, staffName, "pedals", true, "no string for " + nm + " (strings C1" + QChar(0x2013) + "G7)");
                        continue;
                        }
                  if (std::abs(written.alter) > 1)
                        momentRow(m, { &pn }, staffName, "harpSpelling", false,
                                  QString(written.alter > 0 ? "double sharp" : "double flat") + ": no pedal setting for " + nm + ", write "
                                  + harpNoteName(h) + " (three settings, Adler p. 90)");
                  else if (h.letter != written.letter)
                        momentRow(m, { &pn }, staffName, "harpSpelling", false,
                                  nm + " has no string of its own; the " + harpNoteName({ h.letter, 0, h.octave }) + " string gives it, write "
                                  + harpNoteName(h) + " (Adler p. 90)");
                  played[&pn] = h;
                  sounding.push_back(sounds.size());
                  sounds.push_back({ &pn, pn.end, mi, mi });
                  }
            // H1d: one letter in two settings at once. The harpist respells the chord when some spelling gives every pitch a
            // string with one setting a letter (Blatter p. 256; Adler p. 90): then teal, with the respelling; red when none does
            std::set<int> alters[9];
            std::vector<const PartNote*> struck[9];
            for (size_t k = 0; k < sounding.size(); ++k) {
                  const PartNote* pn = sounds[sounding[k]].pn;
                  const int g = group(played[pn]);
                  alters[g].insert(played[pn].alter);
                  if (k >= nHeld)
                        struck[g].push_back(pn);
                  }
            bool anyClash = false;
            for (int g = 0; g < 9; ++g)
                  anyClash |= !struck[g].empty() && alters[g].size() > 1;
            if (!anyClash)
                  continue;
            // the notes still sounding keep the spelling they were struck with; when that fails, they may have been struck in
            // another, if the notes that sounded with them since allow it too (moments already red left out)
            QStringList respellings;
            std::vector<size_t> who;
            std::vector<HarpSounding> notes;
            std::vector<HarpNote> to;
            for (size_t k = nHeld; k < sounding.size(); ++k)
                  who.push_back(sounding[k]);
            who.insert(who.end(), sounding.begin(), sounding.begin() + nHeld);
            for (size_t k : who)
                  notes.push_back({ played[sounds[k].pn], 0, 0, sounds[k].from != mi });
            HarpRespelling answer = harpRespellOver(notes, &to);
            if (answer != HarpRespelling::FOUND && nHeld) {
                  int first = mi;
                  for (size_t k : sounding)
                        first = std::min(first, sounds[k].from);
                  std::vector<int> open;                    // the moments from there on that are not red
                  for (int k = first; k <= mi; ++k)
                        if (!unresolved[k])
                              open.push_back(k);
                  for (size_t k = sounds.size(); k-- > 0; )
                        if (sounds[k].to >= first && std::find(who.begin(), who.end(), k) == who.end())
                              who.push_back(k);
                  std::vector<size_t> kept;
                  notes.clear();
                  for (size_t k : who) {
                        const auto lo = std::lower_bound(open.begin(), open.end(), sounds[k].from);
                        const auto hi = std::upper_bound(open.begin(), open.end(), sounds[k].to);
                        if (lo >= hi)
                              continue;
                        kept.push_back(k);
                        notes.push_back({ played[sounds[k].pn], int(lo - open.begin()), int(hi - open.begin()) - 1, sounds[k].from < first });
                        }
                  who = kept;
                  answer = harpRespellOver(notes, &to);
                  }
            const bool respelled = answer == HarpRespelling::FOUND;
            unresolved[mi] = !respelled;
            if (respelled)
                  for (size_t k = 0; k < who.size(); ++k) {
                        const Sound& s = sounds[who[k]];
                        if (to[k].letter == played[s.pn].letter)
                              continue;
                        const QString t = harpNoteName(played[s.pn]) + (s.from != mi ? ", struck before," : "") + " as " + harpNoteName(to[k]);
                        if (!respellings.contains(t))
                              respellings << t;
                        }
            for (int g = 0; g < 9; ++g) {
                  if (struck[g].empty() || alters[g].size() < 2)
                        continue;
                  QStringList spell;
                  for (int x : alters[g])
                        spell << groupName(g, x);
                  QString r = spell.join(" and ") + " together: one " + (g >= 7 ? "string" : "pedal") + " for every " + groupName(g, 0);
                  if (respelled)
                        r += "; playable respelled, " + respellings.join(", ") + ", if there is time to move the pedals (Blatter p. 256)";
                  else if (answer == HarpRespelling::NONE)
                        r += ", and no respelling gives every note a string";
                  else
                        r += "; too many notes sound together to try every respelling";
                  momentRow(m, struck[g], staffName, respelled ? "harpSpelling" : "pedals", answer == HarpRespelling::NONE, r);
                  }
            if (respelled)
                  for (size_t k = 0; k < who.size(); ++k)
                        played[sounds[who[k]].pn] = to[k];
            }

      // the presets: each pedal (and hand-tuned string) as the key signature at its first note
      int state[9];
      bool seen[9] = {};
      for (int g = 0; g < 9; ++g)
            state[g] = keyAlter(fifthsAt(_span.start()), g >= 7 ? g - 7 : g);
      for (const PartMoment& m : moments)
            for (const PartNote& pn : m.notes) {
                  if (!played.count(&pn))
                        continue;
                  const HarpNote h = played[&pn];
                  int g = group(h);
                  if (!seen[g]) {
                        seen[g] = true;
                        state[g] = keyAlter(fifthsAt(m.tick), h.letter);
                        }
                  }

      struct Held { HarpNote h; int end; };
      std::vector<Held> held;
      bool oneStaff = part->nstaves() < 2;
      for (size_t mi = 0; mi < moments.size(); ++mi) {
            const PartMoment& m = moments[mi];
            HarpPlan plan;
            plan.tick = m.tick;
            plan.sub = m.sub;
            held.erase(std::remove_if(held.begin(), held.end(), [&](const Held& x) { return x.end <= m.tick; }), held.end());
            std::vector<const PartNote*> byGroup[9];
            std::vector<int> alters[9];
            for (const Held& x : held)
                  alters[group(x.h)].push_back(x.h.alter);
            for (const PartNote& pn : m.notes)
                  if (played.count(&pn)) {
                        byGroup[group(played[&pn])].push_back(&pn);
                        alters[group(played[&pn])].push_back(played[&pn].alter);
                        }
            QStringList leftChanges, rightChanges;
            std::vector<const PartNote*> leftNotes, rightNotes;
            for (int g = 0; g < 9; ++g) {
                  if (byGroup[g].empty())
                        continue;
                  std::vector<int> a = alters[g];
                  std::sort(a.begin(), a.end());
                  a.erase(std::unique(a.begin(), a.end()), a.end());
                  // the pedal's new setting: kept if a note needs it, else the lowest new note's
                  const PartNote* low = byGroup[g].front();
                  for (const PartNote* pn : byGroup[g])
                        if (pn->note->ppitch() < low->note->ppitch())
                              low = pn;
                  int want = std::find(a.begin(), a.end(), state[g]) != a.end() ? state[g]
                             : played[low].alter;
                  if (want == state[g])
                        continue;
                  state[g] = want;
                  plan.changed[g] = true;
                  if (mi == 0)
                        continue;                     // the preset
                  if (g >= 7) {
                        momentRow(m, byGroup[g], staffName, "pedals", false,
                                  "retune " + groupName(g, 0) + " by hand (no pedal): " + groupName(g, want));
                        continue;
                        }
                  (harpLeftFoot(g) ? leftChanges : rightChanges) << letterName(g, want);
                  for (const PartNote* pn : byGroup[g])
                        (harpLeftFoot(g) ? leftNotes : rightNotes).push_back(pn);
                  }
            // in pedal order
            auto ordered = [](QStringList l) {
                  std::stable_sort(l.begin(), l.end(), [](const QString& a, const QString& b) {
                        auto slot = [](const QString& x) {
                              int letter = QString("CDEFGAB").indexOf(x.at(0));
                              return int(std::find(HARP_PEDAL_ORDER, HARP_PEDAL_ORDER + 7, letter) - HARP_PEDAL_ORDER);
                              };
                        return slot(a) < slot(b);
                        });
                  return l;
                  };
            if (leftChanges.size() > 1)
                  momentRow(m, leftNotes, staffName, "pedals", false,
                            QString("%1 pedal changes at once on the left foot (%2)").arg(leftChanges.size()).arg(ordered(leftChanges).join(", ")));
            if (rightChanges.size() > 1)
                  momentRow(m, rightNotes, staffName, "pedals", false,
                            QString("%1 pedal changes at once on the right foot (%2)").arg(rightChanges.size()).arg(ordered(rightChanges).join(", ")));
            for (int g = 0; g < 9; ++g)
                  plan.setting[g] = state[g];
            plans.push_back(plan);
            for (int g = 0; g < 9; ++g)
                  for (const PartNote* pn : byGroup[g])
                        held.push_back({ played[pn], pn->end });

            // H2: the hands, main chords
            if (m.sub != 0 || oneStaff || !m.attack())
                  continue;
            // more than four notes on a staff need both hands (Blatter p. 256): the strings struck now, counted once each, split
            // by pitch into two hands of at most four. Red only when that cannot be done and the chord is not rolled; a rolled
            // staff's notes need fingers too, so with them more than eight is dark yellow. The staff's own hand is kept when
            // neither staff has more than four
            std::set<int> allStrings;                                   // the rolled ones too
            std::map<int, std::vector<const PartNote*>> struck;         // string -> its notes
            std::set<int> onStaff[2];
            std::set<int> given[2];             // the strings a hand text gives each hand
            for (const PartNote& pn : m.notes) {
                  if (!played.count(&pn) || pn.hand > 1)
                        continue;
                  if (pn.pinned && !arpeggioOver(m, pn.hand))
                        given[pn.hand].insert(harpStringIndex(played[&pn]));
                  onStaff[pn.hand].insert(harpStringIndex(played[&pn]));
                  allStrings.insert(harpStringIndex(played[&pn]));
                  if (!arpeggioOver(m, pn.hand))
                        struck[harpStringIndex(played[&pn])].push_back(&pn);
                  }
            bool crowded = false;
            for (int hand = 0; hand < 2; ++hand)
                  crowded |= int(onStaff[hand].size()) > HARP_HAND_NOTES && !arpeggioOver(m, hand);
            if (crowded) {
                  std::vector<int> str(allStrings.begin(), allStrings.end());
                  std::vector<const PartNote*> all;
                  for (const auto& s : struck)
                        all.insert(all.end(), s.second.begin(), s.second.end());
                  const int n = int(struck.size());
                  const bool pinned = int(std::max(given[0].size(), given[1].size())) > HARP_HAND_NOTES;
                  if (n > 2 * HARP_HAND_NOTES || pinned) {
                        momentRow(m, all, staffName, "harp hand", true,
                                  pinned ? QString("more than %1 notes given to one hand: a hand has four fingers for them, unless rolled "
                                                   "(Kennan & Grantham p. 282)").arg(HARP_HAND_NOTES)
                                         : QString("%1 notes at once: two hands take %2 each, more need a roll (Kennan & Grantham p. 282)")
                                           .arg(n).arg(HARP_HAND_NOTES));
                        continue;
                        }
                  const int total = int(str.size());
                  if (total > 2 * HARP_HAND_NOTES) {
                        momentRow(m, all, staffName, "harp hand", false,
                                  QString("%1 notes struck together while the other hand rolls: %2 notes in all, two hands take %3 each, so all "
                                          "of it needs a roll (Kennan & Grantham p. 282)").arg(n).arg(total).arg(HARP_HAND_NOTES));
                        continue;
                        }
                  int best = -1, width = 0;           // the notes of the left hand; the wider hand's strings
                  for (int k = std::max(0, total - HARP_HAND_NOTES); k <= std::min(total, HARP_HAND_NOTES); ++k) {
                        const int w = std::max(k ? str[k - 1] - str[0] + 1 : 0, k < total ? str[total - 1] - str[k] + 1 : 0);
                        if (best < 0 || w < width) {
                              best = k;
                              width = w;
                              }
                        }
                  if (width > HARP_HAND_STRINGS)
                        momentRow(m, all, staffName, "harp hand", false,
                                  QString("shared between the hands, one hand still spans %1 strings, more than a 10th").arg(width));
                  continue;
                  }
            for (int hand = 0; hand < 2; ++hand) {
                  std::vector<const PartNote*> notes, low;
                  int lo = 1000, hi = -1000;
                  for (const PartNote& pn : m.notes) {
                        if (pn.hand != hand)
                              continue;
                        notes.push_back(&pn);
                        const HarpNote h = played.count(&pn) ? played[&pn] : harpResolve(harpNote(pn.note->tpc1(), pn.note->ppitch()));
                        if (!harpHasString(h))
                              continue;
                        lo = std::min(lo, harpStringIndex(h));
                        hi = std::max(hi, harpStringIndex(h));
                        if (hand == 0 && harpLowestOctave(h))
                              low.push_back(&pn);
                        }
                  if (notes.empty())
                        continue;
                  if (hi - lo + 1 > HARP_HAND_STRINGS)
                        momentRow(m, notes, staffName, "harp hand", false,
                                  QString("the %1 spans %2 strings, more than a 10th").arg(handName(hand)).arg(hi - lo + 1));
                  if (!low.empty())
                        momentRow(m, low, staffName, "harp hand", false, "right hand in the lowest octave");
                  }
            }
      return plans;
      }

//---------------------------------------------------------
//   checkTimpani (P1)
//    every moment's pitches planned onto the drums (planTimpani); seconds from the tempo marks
//---------------------------------------------------------

// a fifth drum when the part names one: the names of its timpani, or a text on its staves while they play (P1)
bool Pass::timpaniFifth(Part* part) const
      {
      auto timpaniAt = [&](int tick) {
            QString id, name;
            partIdName(part, tick, &id, &name);
            return isTimpani(id, name);
            };
      bool fifth = false;
      for (const Stretch& st : stretches(part)) {
            if (!timpaniAt(st.start()))
                  continue;
            for (const QString& n : nameList(part, st.start()))
                  fifth |= timpaniFifthDrum(n);
            for (const StaffName& sn : st.in->longNames())
                  fifth |= timpaniFifthDrum(sn.name());
            }
      int st0 = part->staff(0)->idx();
      for (Segment* s = _score->firstSegment(SegmentType::ChordRest); s && !fifth; s = s->next1(SegmentType::ChordRest))
            for (Element* e : s->annotations())
                  if (e->isTextBase() && e->staffIdx() >= st0 && e->staffIdx() < st0 + part->nstaves()
                     && timpaniFifthDrum(plainText(toTextBase(e)->xmlText())) && timpaniAt(s->tick().ticks()))
                        fifth = true;
      return fifth;
      }

TimpaniPlan Pass::checkTimpani(Part* part, const QString& staffName, std::vector<PartMoment>* momentsOut, bool* fifthOut)
      {
      bool fifth = timpaniFifth(part);

      std::vector<PartMoment> all = partMoments(part), moments;
      std::vector<TimpaniMoment> tm;
      for (const PartMoment& m : all) {
            if (!m.attack())
                  continue;
            TimpaniMoment t;
            t.start = secondsBetween(0, m.tick);
            std::map<int, int> ends;
            for (const PartNote& pn : m.notes)
                  if (pn.attack)
                        ends[pn.note->ppitch()] = std::max(ends.count(pn.note->ppitch()) ? ends[pn.note->ppitch()] : 0, pn.end);
            for (const auto& e : ends) {
                  t.pitches.push_back(e.first);
                  t.ends.push_back(secondsBetween(0, std::max(e.second, m.tick)));
                  }
            tm.push_back(t);
            moments.push_back(m);
            }
      TimpaniPlan plan = planTimpani(tm, fifth);
      const std::vector<TimpaniDrum> drums = timpaniDrums(fifth);
      std::map<int, QString> spelled;               // pitch -> its last spelling, for "from"
      typedef TimpaniNotePlan::Problem P;
      for (size_t mi = 0; mi < moments.size(); ++mi) {
            const PartMoment& m = moments[mi];
            auto notesOf = [&](int pitch) {
                  std::vector<const PartNote*> v;
                  for (const PartNote& pn : m.notes)
                        if (pn.attack && (pitch < 0 || pn.note->ppitch() == pitch))
                              v.push_back(&pn);
                  return v;
                  };
            auto nameOf = [&](int pitch) {
                  for (const PartNote& pn : m.notes)
                        if (pn.note->ppitch() == pitch)
                              return tpcName(pn.note->tpc1(), pitch);
                  return spelled.count(pitch) ? spelled[pitch] : plainName(pitch);
                  };
            const std::vector<TimpaniNotePlan>& np = plan.moments[mi];
            if (!np.empty() && np.front().problem == P::TOO_MANY)
                  momentRow(m, notesOf(-1), staffName, "timpani", true,
                            QString("%1 pitches at once, %2 drums").arg(np.size()).arg(drums.size()));
            else
                  for (const TimpaniNotePlan& n : np) {
                        if (n.problem == P::RANGE)
                              momentRow(m, notesOf(n.pitch), staffName, "timpani", true,
                                        nameOf(n.pitch) + " is below every drum (the lowest note is " + plainName(TIMPANI_LOWEST)
                                        + ", Adler p. 445)");
                        else if (n.problem == P::ABOVE)
                              momentRow(m, notesOf(n.pitch), staffName, "timpani", false,
                                        nameOf(n.pitch) + " is above " + plainName(TIMPANI_HIGHEST) + ", the piccolo timpano's top (Adler p. 445): "
                                        "needs a smaller special drum; Adler has a tuned tom-tom or roto tom stand in for a missing piccolo timpano");
                        else if (n.problem == P::LOW)
                              momentRow(m, notesOf(n.pitch), staffName, "timpani", false,
                                        nameOf(n.pitch) + " is below D2, the 32″ drum's usual lowest note; Adler p. 445 gives the 32″ C2 in brackets");
                        else if (n.problem == P::PICCOLO)
                              momentRow(m, notesOf(n.pitch), staffName, "timpani", false,
                                        nameOf(n.pitch) + " needs a piccolo timpano, above the four usual drums (Adler p. 445; Kennan & Grantham p. 228)");
                        else if (n.problem == P::NO_DRUM)
                              momentRow(m, notesOf(n.pitch), staffName, "timpani", false,
                                        "no drum left for " + nameOf(n.pitch) + ": no way to give each note of this moment one of the "
                                        + QString::number(drums.size()) + " drums; needs another drum or a second player, to be marked in "
                                        "the part (Kennan & Grantham p. 229)");
                        else if (n.problem == P::RETUNE)
                              momentRow(m, notesOf(n.pitch), staffName, "timpani", false,
                                        QString("the %1 retunes from %2 to %3 in %4 (%5 s needed)").arg(drums[n.drum].size)
                                        .arg(nameOf(n.from), nameOf(n.pitch), fmtSeconds(n.seconds)).arg(TIMPANI_RETUNE_SECONDS));
                        }
            for (const PartNote& pn : m.notes)
                  spelled[pn.note->ppitch()] = tpcName(pn.note->tpc1(), pn.note->ppitch());
            }
      if (momentsOut)
            *momentsOut = moments;
      if (fifthOut)
            *fifthOut = fifth;
      return plan;
      }

//---------------------------------------------------------
//   checkKeyboard (K1)
//    the notes the hands strike at once (main chords, all voices, both staves; organ pedals left
//    out): more than a 9th a warning, more than a 10th red, unless arpeggiated (Blatter p. 244). No
//    note count: a finger can take two neighbouring keys. The staves do not decide the hands: every
//    division of the struck notes by pitch into a lower (left) and an upper (right) hand is tried,
//    one hand may take them all, and the moment is marked only when no division keeps both hands
//    within a 9th; a note under a hand text (L.H. / R.H.) stays in its hand. The marks and the
//    colour are the best division's (the one whose wider hand is narrowest).
//---------------------------------------------------------

static QString spanName(int semitones)
      {
      static const char* const NAMES[5] = { "octave", "minor 9th", "major 9th", "minor 10th", "major 10th" };
      return semitones >= 12 && semitones <= 16 ? QString(NAMES[semitones - 12]) : intervalName(semitones);
      }

// "an octave", "a minor 9th", "18 semitones"
static QString spanPhrase(int semitones)
      {
      QString n = spanName(semitones);
      if (n.at(0).isDigit())
            return n;
      return (n.startsWith("o") ? "an " : "a ") + n;
      }

// the hands that are over the warning limit when the notes are given to the staff they are shown on
// (own false) or to the staff they are written on (own true): hand, notes, span
struct HandSpan {
      int hand;
      std::vector<const PartNote*> notes;
      int span;
      };

static std::vector<HandSpan> overspans(const PartMoment& m, bool own)
      {
      std::vector<HandSpan> out;
      for (int hand = 0; hand < 2; ++hand) {
            HandSpan h { hand, {}, 0 };
            int lo = 1000, hi = -1000;
            for (const PartNote& pn : m.notes)
                  if (pn.attack && (own ? pn.own : pn.hand) == hand) {
                        h.notes.push_back(&pn);
                        lo = std::min(lo, pn.note->ppitch());
                        hi = std::max(hi, pn.note->ppitch());
                        }
            h.span = hi - lo;
            if (h.notes.size() >= 2 && !arpeggioOver(m, hand) && h.span > KEYBOARD_NINTH)
                  out.push_back(h);
            }
      return out;
      }

// one division of a moment's struck notes between the hands: the hands over the warning limit
struct HandSplit {
      std::vector<HandSpan> over;
      int worst { 0 };              // the wider of the two hands' spans counted (an arpeggiated hand counts 0)
      int moved { 0 };              // notes given to the other staff's hand than the one they are shown on
      };

// lower notes (pitch order) [0, cut) to the left hand (1), the rest to the right hand (0)
static HandSplit splitAt(const PartMoment& m, const std::vector<const PartNote*>& struck, size_t cut)
      {
      HandSplit out;
      for (int hand = 0; hand < 2; ++hand) {
            HandSpan h { hand, {}, 0 };
            for (size_t i = hand == 1 ? 0 : cut; i < (hand == 1 ? cut : struck.size()); ++i)
                  h.notes.push_back(struck[i]);
            if (h.notes.size() < 2)
                  continue;
            h.span = h.notes.back()->note->ppitch() - h.notes.front()->note->ppitch();
            bool arp = true;                        // every staff the hand's notes are shown on arpeggiated
            for (const PartNote* pn : h.notes)
                  arp &= arpeggioOver(m, pn->hand);
            if (arp)
                  continue;
            out.worst = std::max(out.worst, h.span);
            if (h.span > KEYBOARD_NINTH)
                  out.over.push_back(h);
            }
      for (size_t i = 0; i < struck.size(); ++i)
            out.moved += struck[i]->hand != (i < cut ? 1 : 0);
      return out;
      }

// the best division by pitch of the struck notes (ascending) between the hands, keeping the hand texts' notes in their
// hands (the one whose wider hand is narrowest, then the fewest notes moved); false when no division keeps them
static bool bestHands(const PartMoment& m, const std::vector<const PartNote*>& struck, HandSplit* best)
      {
      bool found = false;
      for (size_t cut = 0; cut <= struck.size(); ++cut) {
            bool keeps = true;
            for (size_t i = 0; i < struck.size(); ++i)
                  if (struck[i]->pinned && struck[i]->hand != (i < cut ? 1 : 0))
                        keeps = false;
            if (!keeps)
                  continue;
            HandSplit sp = splitAt(m, struck, cut);
            if (!found || sp.worst < best->worst || (sp.worst == best->worst && sp.moved < best->moved)) {
                  *best = sp;
                  found = true;
                  }
            }
      return found;
      }

// K1's rows: over a 10th red (piano and organ; the owner, confirmed 2026-12-24), over a 9th dark yellow
void Pass::keyboardRows(const PartMoment& m, const std::vector<HandSpan>& over, const QString& staffName)
      {
      for (const HandSpan& h : over) {
            if (h.span > KEYBOARD_TENTH)
                  momentRow(m, h.notes, staffName, "span", true,
                            QString("the %1 spans %2 semitones, more than a 10th").arg(handName(h.hand)).arg(h.span));
            else
                  momentRow(m, h.notes, staffName, "span", false,
                            QString("the %1 spans %2, more than a 9th").arg(handName(h.hand), spanPhrase(h.span)));
            }
      }

void Pass::checkKeyboard(Part* part, const QString& staffName)
      {
      for (const PartMoment& m : partMoments(part)) {
            if (m.sub != 0 || !m.attack())
                  continue;
            std::vector<const PartNote*> struck;
            for (const PartNote& pn : m.notes)
                  if (pn.attack && pn.hand >= 0 && pn.hand < 2)     // a third staff left out (organs: checkOrgan)
                        struck.push_back(&pn);
            std::stable_sort(struck.begin(), struck.end(), [](const PartNote* a, const PartNote* b) {
                  return a->note->ppitch() < b->note->ppitch(); });
            // the best division by pitch that keeps the hand texts' notes in their hands
            HandSplit best;
            const bool found = bestHands(m, struck, &best);
            std::vector<HandSpan> over;
            if (found)
                  over = best.over;
            else {
                  // the hand texts cross by pitch: the staves as shown, and moved notes on their own staff
                  over = overspans(m, false);
                  if (!over.empty() && overspans(m, true).empty())
                        continue;
                  }
            keyboardRows(m, over, staffName);
            }
      }

//---------------------------------------------------------
//   checkAccordion
//    A1-A7 (owner-approved 2026-11-13, revised after the critic review the same day; PLAYABILITY.md "Accordion").
//    Hands: a note belongs to the staff it is written on (cross-staff moves do not change its hand, as MuseScore keeps
//    it in its own staff's track), or to the hand an L.H. / R.H. text gives it. The first staff is the right hand,
//    with two staves the second is the left; with three or more, each later staff is the left hand only if it starts in a bass clef. A one-staff part
//    is the left hand when it starts in a bass clef or is named for the bass (bassAccordionName), else the right.
//    Red only where no accordion can play it: A1 outside every model's keys. Everything a player could do some way is
//    dark yellow (A2 over a 10th, A3, A5, A6, A7) or a notation row (A4). Only notes struck count (tied
//    continuations do not); hidden notes are not played (partMoments leaves them out).
//---------------------------------------------------------

// The part's bass from each tick on (true: free bass), the start at tick -1: the score's switch, or a part name
// that marks the bass (freeBassText; a name naming the standard bass wins over the switch). A staff text in the part
// switches it from its tick: a free-bass text to free bass, a negation ("converter off", "Stradella") back to the
// standard bass.
std::map<int, bool> Pass::accordionBass(Part* part) const
      {
      int named = 0;
      for (const QString& n : nameList(part, _span.start())) {
            const int k = freeBassText(n);
            if (k < 0 || (k > 0 && named == 0))
                  named = k;
            }
      std::map<int, bool> out;
      out[-1] = named ? named > 0 : _score->masterScore()->metaTag(ACCORDION_FREE_BASS_TAG) == "1";
      for (Segment* s = _score->firstSegment(SegmentType::ChordRest); s; s = s->next1(SegmentType::ChordRest))
            for (Element* e : s->annotations()) {
                  if (!e->isStaffText() || e->track() < part->startTrack() || e->track() >= part->endTrack())
                        continue;
                  const int k = freeBassText(plainText(toTextBase(e)->xmlText()));
                  if (k)
                        out[s->tick().ticks()] = k > 0;
                  }
      return out;
      }

static bool freeBassAt(const std::map<int, bool>& bass, int tick)
      {
      return std::prev(bass.upper_bound(tick))->second;
      }

static QString pcSetNames(const std::vector<const PartNote*>& notes)
      {
      QStringList names;
      std::vector<const PartNote*> sorted = notes;
      std::stable_sort(sorted.begin(), sorted.end(), [](const PartNote* a, const PartNote* b) { return a->note->ppitch() < b->note->ppitch(); });
      for (const PartNote* n : sorted) {
            QString nm = tpcName(n->note->tpc1(), n->note->ppitch());
            if (!names.contains(nm))
                  names << nm;
            }
      return names.join(" + ");
      }

void Pass::checkAccordion(Part* part, const QString& staffName)
      {
      const std::map<int, bool> bass = accordionBass(part);
      const int nst = part->nstaves();
      const int first = part->staff(0)->idx();
      const int dStep = absStep(16, ACCORDION_D_LINE_PITCH);
      auto bassClef = [&](int si) {
            const ClefType ct = part->staff(si)->clef(Fraction::fromTicks(_span.start()));
            return ct != ClefType::INVALID && ClefInfo::sign(ct)[0] == 'F';
            };
      std::vector<bool> leftStaff(nst, false);
      if (nst == 1) {
            leftStaff[0] = bassClef(0);
            for (const QString& n : nameList(part, _span.start()))
                  leftStaff[0] = leftStaff[0] || bassAccordionName(n);
            }
      for (int si = 1; si < nst; ++si)
            leftStaff[si] = nst == 2 || bassClef(si);     // two staves: the lower; three or more: the bass-clef ones
      std::vector<PartMoment> moments = partMoments(part);
      for (PartMoment& m : moments)
            for (PartNote& pn : m.notes)
                  pn.hand = (pn.pinned ? pn.own >= 1 : leftStaff[std::min(std::max(pn.own, 0), nst - 1)]) ? 1 : 0;
      // the clef in force where a note is shown (cross-staff moves followed)
      auto clefOf = [&](const PartNote& pn) {
            const int vs = std::min(std::max(pn.chord->vStaffIdx() - first, 0), nst - 1);
            return part->staff(vs)->clef(pn.chord->tick());
            };
      // the written pitch: pitch() less the clef's octave sign (G8va, G8vb, F8vb, ...: MuseScore keeps the sounding
      // pitch under an octave clef, as MusicXML's clef-octave-change asks); an ottava line is already out of pitch()
      auto writtenShift = [&](const PartNote& pn) {
            const ClefType ct = clefOf(pn);
            return ct == ClefType::INVALID ? 0 : 12 * ClefInfo::octChng(ct);
            };
      // F4: a left-hand note shown in a G clef is not read as a Stradella bass (the D-line convention is the bass
      // clef's, Blatter p. 297): A3 and A4 skip it while that clef is in force
      auto trebleClef = [&](const PartNote& pn) {
            const ClefType ct = clefOf(pn);
            return ct != ClefType::INVALID && ClefInfo::sign(ct)[0] == 'G';
            };
      // A4 runs end at a section break (the end ticks of measures carrying one)
      std::set<int> sectionEnds;
      for (MeasureBase* mb = _score->first(); mb; mb = mb->next())
            if (mb->sectionBreak())
                  sectionEnds.insert(mb->endTick().ticks());

      // A3 / A4 chord symbols: a chord symbol anywhere in the part, or a staff text on a left-hand staff that reads as
      // one (chordSymbolText). One stays in force until the next, or until the left hand stops sounding.
      std::set<int> symbols;
      for (Segment* s = _score->firstSegment(SegmentType::ChordRest); s; s = s->next1(SegmentType::ChordRest))
            for (Element* e : s->annotations()) {
                  if (e->track() < part->startTrack() || e->track() >= part->endTrack())
                        continue;
                  if (e->isHarmony()
                      || (e->isStaffText() && leftStaff[e->staffIdx() - first] && chordSymbolText(plainText(toTextBase(e)->xmlText()))))
                        symbols.insert(s->tick().ticks());
                  }

      int lastSymbolSet = 0;                    // A4: the chord-button notes first written under the last chord symbol
      int symbolUsed = -1;                      // that symbol's tick
      int lhUntil = -1, silenceFrom = -1;       // the end of the left hand's sounding so far; the start of its last silence
      int barSilenceFrom = -1;                  // the start of its last silence of a whole bar or longer
      // A4 is reported once per passage (a run): one row from the run's first moment to its last, its notes the first
      // moment's, every note of the run marked. A run ends at a left-hand silence of a whole bar or longer (shorter
      // rests are the off-beat gaps of an oom-pah), a chord symbol or a section break
      struct NotationRun {
            int count { 0 }, first { 0 }, last { 0 }, track { 0 }, grace { -1 };
            QString names;
            QString reason;
            };
      NotationRun chordRun, octaveRun;
      chordRun.reason = "notes above the D line of a Stradella bass staff are chord buttons and need a chord symbol "
                        "(M, m, 7, d); a single bass note goes on or below the D line (Blatter p. 297, Ex. 6.36-6.37)";
      octaveRun.reason = "one bass note written in two octaves: a bass button sounds its note in several octaves at once, the "
                         "octave is the bass shift's, not the player's (Sevsay p. 136; Blatter p. 296); a notation row "
                         "(derived: no source calls it an error)";
      auto addToRun = [&](NotationRun& run, const PartMoment& m, const std::vector<const PartNote*>& on, const char* kind) {
            if (on.empty())
                  return;
            std::vector<const PartNote*> sorted = on;
            std::stable_sort(sorted.begin(), sorted.end(), [](const PartNote* a, const PartNote* b) { return a->note->ppitch() < b->note->ppitch(); });
            QStringList names;
            for (const PartNote* n : sorted) {
                  const QString nm = tpcName(n->note->tpc1(), n->note->ppitch());
                  if (!names.contains(nm))
                        names << nm;
                  warnNote(n->note, kind);
                  }
            if (!run.count) {
                  run.first = m.tick;
                  run.track = on.front()->chord->track();
                  run.grace = on.front()->grace;
                  run.names = names.join(" + ");
                  }
            run.last = m.tick;
            ++run.count;
            };
      auto flushRun = [&](NotationRun& run) {
            if (!run.count)
                  return;
            const int bars = barOf(run.last) - barOf(run.first) + 1;
            QString reason = run.reason;
            if (run.count > 1)
                  reason += QString(" (%1 times in %2 bar%3 from bar %4)").arg(run.count).arg(bars).arg(bars == 1 ? "" : "s")
                                  .arg(barOf(run.first));
            addRow(run.first, run.last, run.track, staffName, "accordionNotation", "risky", reason,
                   run.names + (run.count > 1 ? QString(" ") + QChar(0x2026) : QString()));
            _res.rows.back().grace = run.grace;
            countLast();
            run.count = 0;
            };
      for (const PartMoment& m : moments) {
            const bool freeBass = freeBassAt(bass, m.tick);
            std::vector<const PartNote*> rh, lh, rhRed, rhBayan, rhWarn, lhWarn;
            for (const PartNote& pn : m.notes) {
                  // MuseScore's range colours: A1's concert piano accordion F3-A6 on the key (right hand), A6's free-bass
                  // register on the sound (left hand); a standard bass has no range of the checker's
                  if (pn.hand == 0) {
                        const int key = pn.note->pitch() - writtenShift(pn);
                        inRange(pn.note, key >= ACCORDION_RH_CONCERT_LO, key <= ACCORDION_RH_CONCERT_HI);
                        }
                  else if (freeBass)
                        inRange(pn.note, pn.note->ppitch() >= ACCORDION_FREE_LO, pn.note->ppitch() <= ACCORDION_FREE_HI);
                  if (!pn.attack)
                        continue;
                  if (pn.hand == 0) {
                        // A1 (grace notes too) on the key: pitch() leaves ottava lines out (the accordion does not transpose),
                        // and an octave clef's sign is taken off like an ottava line (both change the sound, not the key)
                        const int key = pn.note->pitch() - writtenShift(pn);
                        if (key < ACCORDION_RH_LO || key > ACCORDION_RH_BAYAN_HI)
                              rhRed.push_back(&pn);
                        else if (key > ACCORDION_RH_HI)
                              rhBayan.push_back(&pn);
                        else if (key < ACCORDION_RH_CONCERT_LO || key > ACCORDION_RH_CONCERT_HI)
                              rhWarn.push_back(&pn);
                        if (m.sub == 0)
                              rh.push_back(&pn);
                        }
                  else {
                        const int p = pn.note->ppitch();     // A6 on the sound: ottava lines and octave clefs count
                        if (freeBass && (p < ACCORDION_FREE_LO || p > ACCORDION_FREE_HI))
                              lhWarn.push_back(&pn);          // A6, on the sound
                        if (m.sub == 0)
                              lh.push_back(&pn);
                        }
                  }
            momentRow(m, rhRed, staffName, "accordionRange", true,
                      "outside every accordion's right-hand range, E2-G7 (piano accordion F3-A6 and E3-C7, button accordion "
                      "A3-E7 and E2-C#7, Sevsay p. 136; 64-note bayans E2-G7)");
            momentRow(m, rhBayan, staffName, "accordionRange", false,
                      "above E7, the highest key of the models in Sevsay p. 136: needs a 64-note bayan, E2-G7");
            momentRow(m, rhWarn, staffName, "accordionRange", false,
                      "outside the concert piano accordion's 41 keys, F3-A6 (Sevsay p. 136; Blatter p. 295); larger piano and "
                      "button accordions reach E2-E7 (Sevsay p. 136)");
            momentRow(m, lhWarn, staffName, "accordionFreeBass", false,
                      "outside the free-bass register of the one model in the sources, E1-C#6 (Sevsay p. 136: the 185-button "
                      "combination model); other free-bass models may reach further");

            // A2 span and A7 notes at once, the right hand alone (no division with the left); an arpeggio or a cluster
            // (3+ notes, every neighbouring gap 2 semitones or less: Sevsay p. 136's cluster chords) exempts
            if (rh.size() >= 2 && !arpeggioOver(m, 0)) {
                  std::set<int> pitches;
                  for (const PartNote* pn : rh)
                        pitches.insert(pn->note->pitch());
                  bool cluster = int(pitches.size()) >= ACCORDION_CLUSTER_NOTES;
                  for (auto i = pitches.begin(); cluster && std::next(i) != pitches.end(); ++i)
                        cluster = *std::next(i) - *i <= ACCORDION_CLUSTER_GAP;
                  const int span = *pitches.rbegin() - *pitches.begin();
                  if (!cluster && span > ACCORDION_SPAN_WARN)
                        momentRow(m, rh, staffName, "accordionSpan", false,
                                  QString("the right hand spans %1, more than a 10th (Blatter p. 296: a 10th is playable on "
                                          "the accordion's smaller keys)").arg(spanPhrase(span)));
                  if (!cluster && int(pitches.size()) > ACCORDION_RH_FINGERS)
                        momentRow(m, rh, staffName, "accordionNotes", false,
                                  QString("%1 notes at once in the right hand: more than one per finger, a thumb must take two "
                                          "adjacent keys (derived: five fingers)").arg(int(pitches.size())));
                  }

            // the left hand's silences, for a chord symbol's reach; one of a whole bar or longer ends an A4 run
            if (m.sub == 0 && !lh.empty()) {
                  if (m.tick > lhUntil) {
                        silenceFrom = lhUntil;
                        const Measure* sm = _score->tick2measure(Fraction::fromTicks(std::max(lhUntil, 0)));
                        if (sm && m.tick - lhUntil >= sm->ticks().ticks())
                              barSilenceFrom = lhUntil;
                        }
                  for (const PartNote* pn : lh)
                        lhUntil = std::max(lhUntil, pn->end);
                  }
            if (freeBass) {
                  flushRun(chordRun);
                  flushRun(octaveRun);
                  }
            if (freeBass || lh.empty() || m.sub != 0)
                  continue;
            // A3, A4: the Stradella bass, as written on the left-hand staff (Blatter p. 297); notes shown in a G clef
            // are not read as one (F4)
            std::vector<const PartNote*> chordNotes, bassNotes;
            int chordSet = 0;
            for (const PartNote* pn : lh) {
                  if (trebleClef(*pn))
                        continue;
                  if (absStep(pn->note->tpc(), pn->note->epitch() - writtenShift(*pn)) > dStep) {
                        chordNotes.push_back(pn);
                        chordSet |= 1 << (pn->note->epitch() % 12);
                        }
                  else
                        bassNotes.push_back(pn);
                  }
            if (chordNotes.empty() && bassNotes.empty()) {
                  flushRun(chordRun);           // the whole left hand in a G clef here: a run ends
                  flushRun(octaveRun);
                  continue;
                  }
            // the chord symbol in force: the last one at or before this moment, with no left-hand silence after it
            int symTick = -1;
            auto after = symbols.upper_bound(m.tick);
            if (after != symbols.begin())
                  symTick = *std::prev(after);
            const bool symbol = symTick >= 0 && silenceFrom <= symTick;
            // an A4 run ends at a left-hand silence of a bar or more, a chord symbol or a section break after its last moment
            for (NotationRun* run : { &chordRun, &octaveRun })
                  if (run->count && (barSilenceFrom > run->last
                                     || symbols.upper_bound(run->last) != symbols.upper_bound(m.tick)
                                     || sectionEnds.upper_bound(run->last) != sectionEnds.upper_bound(m.tick)))
                        flushRun(*run);
            if (!chordNotes.empty()) {
                  if (symbol) {
                        if (symTick != symbolUsed) {
                              lastSymbolSet = chordSet;
                              symbolUsed = symTick;
                              }
                        }
                  else if (chordSet != lastSymbolSet) {
                        // a repeated note alone repeats the last chord (Blatter p. 297, Ex. 6.37); anything else needs a symbol
                        addToRun(chordRun, m, chordNotes, "accordionNotation");
                        int pcs = 0;
                        for (int b = chordSet; b; b &= b - 1)
                              ++pcs;
                        if (pcs >= ACCORDION_CHORD_MIN_PCS && stradellaChord(chordSet) == StradellaChord::NONE)
                              momentRow(m, chordNotes, staffName, "accordionChord", false,
                                        pcSetNames(chordNotes) + " is no single chord button (no subset of a major or minor "
                                        "triad, dominant 7th or diminished 7th): the player must combine buttons "
                                        "(Blatter pp. 296-297; Sevsay p. 136)");
                        }
                  }
            // A4: one bass button sounds its note in several octaves at once (Sevsay p. 136; Blatter p. 296)
            std::vector<const PartNote*> doubled;
            for (const PartNote* a : bassNotes)
                  for (const PartNote* b : bassNotes)
                        if (a != b && a->note->tpc() == b->note->tpc() && a->note->epitch() != b->note->epitch()) {
                              doubled.push_back(a);
                              break;
                              }
            addToRun(octaveRun, m, doubled, "accordionNotation");
            }
      flushRun(chordRun);
      flushRun(octaveRun);
      checkBellows(part, staffName, moments, bass, dStep);
      }

//---------------------------------------------------------
//   checkBellows
//    A5 (Blatter p. 298): at full loudness with full chords one bellows stroke lasts about four seconds,
//    and the direction cannot change without re-attacking the notes. A passage is a stretch in which the part
//    plays at f or louder (the louder of its staves' dynamics and hairpins, levelAt) with 3+ notes sounding in the
//    right hand (derived) and a left-hand chord sounding (a chord button, above the D line, on a Stradella bass; 3+
//    notes on a free bass). It ends at a break (nothing sounding in either hand), at a re-attack (a moment where
//    every note sounding is struck anew: none is held or tied across it; a staccato chord sounds half its value, so
//    staccato chords leave gaps), or where the music is no longer loud with full chords. Longer than 4 s (the tempo
//    map): dark yellow; the chords struck after the 4 s are marked (the passage's first chord if none is). The
//    loudness is read where notes start and end (a dynamic inside a held chord is not seen).
//---------------------------------------------------------

void Pass::checkBellows(Part* part, const QString& staffName, const std::vector<PartMoment>& moments,
                        const std::map<int, bool>& bass, int dStep)
      {
      // per tick: the change in right-hand notes, left-hand notes and chord buttons sounding; notes struck, notes ending
      struct Change {
            std::array<int, 3> d { { 0, 0, 0 } };
            int struck { 0 };
            int ended { 0 };
            };
      std::map<int, Change> delta;
      for (const PartMoment& m : moments)
            for (const PartNote& pn : m.notes) {
                  if (!pn.attack || pn.grace >= 0 || pn.end <= m.tick)
                        continue;
                  int end = pn.end;
                  if (hasStaccato(pn.chord))
                        end = std::min(end, m.tick + std::max(1, pn.chord->actualTicks().ticks() / 2));
                  const bool left = pn.hand >= 1;
                  const bool button = left && absStep(pn.note->tpc(), pn.note->epitch()) > dStep;
                  Change& a = delta[m.tick];
                  Change& b = delta[end];
                  (left ? a.d[1] : a.d[0])++;
                  (left ? b.d[1] : b.d[0])--;
                  if (button) {
                        a.d[2]++;
                        b.d[2]--;
                        }
                  a.struck++;
                  b.ended++;
                  }
      std::vector<StaffTexts> texts;
      std::vector<int> staves;
      for (int si = 0; si < part->nstaves(); ++si) {
            staves.push_back(part->staff(si)->idx());
            texts.push_back(staffTexts(staves.back()));
            }
      auto report = [&](int from, int to) {
            const double secs = secondsBetween(from, to);
            if (secs <= ACCORDION_BELLOWS_SECONDS)
                  return;
            std::vector<const PartNote*> marked, firsts;
            for (const PartMoment& m : moments) {
                  if (m.tick < from || m.tick >= to)
                        continue;
                  const bool late = secondsBetween(from, m.tick) > ACCORDION_BELLOWS_SECONDS;
                  for (const PartNote& pn : m.notes) {
                        if (!pn.attack || pn.grace >= 0)
                              continue;
                        if (m.tick == from)
                              firsts.push_back(&pn);
                        if (late)
                              marked.push_back(&pn);
                        }
                  }
            if (marked.empty())
                  marked = firsts;
            for (const PartNote* pn : marked)
                  warnNote(pn->note, "accordionBellows");
            addRow(from, to, part->startTrack(), staffName, "accordionBellows", "risky",
                   QString("full chords in both hands at f or louder for %1 s, held without a break or a re-attack of every "
                           "note: one bellows stroke lasts about 4 s at full loudness with full chords, and its direction "
                           "cannot change without re-attacking the notes (Blatter p. 298)").arg(secs, 0, 'f', 1),
                   pcSetNames(firsts) + (QString(" ") + QChar(0x2026)));
            countLast();
            };
      std::array<int, 3> on { { 0, 0, 0 } };
      int sounding = 0;
      int runFrom = -1, runTo = -1;
      for (auto i = delta.begin(); i != delta.end(); ++i) {
            const Change& c = i->second;
            const bool reattack = c.struck > 0 && sounding - c.ended == 0;     // nothing held across this tick
            for (int k = 0; k < 3; ++k)
                  on[k] += c.d[k];
            sounding += c.struck - c.ended;
            if (reattack && runFrom >= 0) {
                  report(runFrom, runTo);
                  runFrom = -1;
                  }
            auto next = std::next(i);
            if (next == delta.end())
                  break;
            const bool freeBass = freeBassAt(bass, i->first);
            bool full = on[0] >= ACCORDION_FULL_RH && (freeBass ? on[1] >= ACCORDION_FULL_RH : on[2] > 0);
            if (full) {
                  double level = 0;
                  for (size_t k = 0; k < staves.size(); ++k)
                        level = std::max(level, levelAt(texts[k].dyn, _hairpins[staves[k]], i->first));
                  full = isLoud(level);
                  }
            if (full) {
                  if (runFrom < 0)
                        runFrom = i->first;
                  runTo = next->first;
                  }
            else if (runFrom >= 0) {
                  report(runFrom, runTo);
                  runFrom = -1;
                  }
            }
      if (runFrom >= 0)
            report(runFrom, runTo);
      }

//---------------------------------------------------------
//   Guitar, G1-G8 (PLAYABILITY.md "Guitar"; limits and sources in playabilityrules.h)
//    The tuning in force (guitarTuning): the instrument's String Data (MuseScore keeps it at written pitch: + the
//    transposition is the sound; then moved by octaves until its lowest string lies in B1-A2, since a MusicXML import
//    can leave it an octave off; no octave fits: standard tuning and no red from G2 / G3), else the standard tuning;
//    then the tuning texts in order (staff texts of the part, system texts, frame texts, the part's names):
//    guitarStringText retunes those strings from the tuning in force, a scordatura text naming six strings retunes
//    all six, "normal tuning" / "accord." / "scord. off" go back to the String Data. The tuning is STATED when the
//    String Data differs from the standard tuning or a tuning text is in force: only then is G3 red. A String Data of
//    other than six strings, or an instrument change to an instrument that is not a guitar: not checked.
//    Per moment (partMoments: every staff and voice of the part, a chord's grace notes before or after it): red only
//    from the notes STRUCK. Notes held from before (tied, or still sounding by their written value) are added to find
//    out whether they can be held: if not, a dark-yellow row on the held note. The best string assignment is searched
//    anew at every moment; the same pitch in two voices is one note. G5 / G6 count the struck notes plus held open
//    strings. Harmonics (a diamond head, a harmonic circle) are G7 / G8's and are left out of G2-G6; a stopped note
//    with a diamond 12, 5, 4 or 3 frets above is an artificial harmonic, any other diamond a natural one and the
//    chord's other notes ordinary notes.
//---------------------------------------------------------

Pass::GuitarTuning Pass::guitarTuning(Part* part, int tick)
      {
      auto found = _guitarTexts.find(part);
      if (found == _guitarTexts.end()) {
            std::vector<GuitarTuningText>& list = _guitarTexts[part];
            auto take = [&](const QString& text, int t, bool scordToo) {
                  GuitarTuningText g;
                  g.tick = t;
                  if (guitarStringText(text, &g.strings))
                        list.push_back(g);
                  else if (scordToo && scordaturaText(text, &g.scord))
                        list.push_back(g);
                  };
            // staff texts of the part, and system texts wherever they are (they sit on the top staff)
            for (Segment* s = _score->firstSegment(SegmentType::ChordRest); s; s = s->next1(SegmentType::ChordRest))
                  for (Element* e : s->annotations()) {
                        if (!e->isTextBase())
                              continue;
                        if (!e->isSystemText() && (e->track() < part->startTrack() || e->track() >= part->endTrack()))
                              continue;
                        take(plainText(toTextBase(e)->xmlText()), s->tick().ticks(), true);
                        }
            // texts in frames (a tuning printed under the title)
            for (MeasureBase* mb = _score->first(); mb; mb = mb->next())
                  if (mb->isBox())
                        for (Element* e : mb->el())
                              if (e->isTextBase())
                                    take(plainText(toTextBase(e)->xmlText()), mb->tick().ticks(), true);
            // the part's names ("Guitar (Drop D)"), each instrument's from where it comes in
            for (const Stretch& st : stretches(part))
                  for (const QString& n : nameList(part, st.start()))
                        take(n, st.start(), false);
            std::stable_sort(list.begin(), list.end(), [](const GuitarTuningText& a, const GuitarTuningText& b) { return a.tick < b.tick; });
            found = _guitarTexts.find(part);
            }
      GuitarTuning g;
      const Instrument* ins = part->instrument(Fraction::fromTicks(tick));
      StringInstrument base = guitarInstrument();
      // a notation part whose tablature is a separate part (Soundslice and similar exporters): the TAB part's tuning
      Part* tabPart = guitarTabPartner(part);
      const Instrument* src = tabPart ? tabPart->instrument(Fraction::fromTicks(tick)) : ins;
      const size_t come = std::upper_bound(found->second.begin(), found->second.end(), tick,
                                           [](int t, const GuitarTuningText& x) { return t < x.tick; }) - found->second.begin();
      const TuningKey key(part, ins, src, come);
      auto known = _guitarTunings.find(key);
      if (known != _guitarTunings.end())
            return known->second;
      const QList<instrString>& data = src->stringData()->stringList();
      if (!data.isEmpty()) {
            if (data.size() != GUITAR_STRINGS)
                  return g;                     // not a six-string guitar
            std::vector<int> lowToHigh;
            for (const instrString& s : data)
                  lowToHigh.push_back(s.pitch + src->transpose().chromatic);
            const int low = *std::min_element(lowToHigh.begin(), lowToHigh.end());
            int shift = -1000;
            for (int k : { 0, -12, 12, -24, 24 })
                  if (low + k >= GUITAR_LOW_WINDOW_LO && low + k <= GUITAR_LOW_WINDOW_HI) {
                        shift = k;
                        break;
                        }
            if (shift == -1000)
                  g.noRed = true;               // no octave brings it in: the standard tuning, no red
            else {
                  for (int& p : lowToHigh)
                        p += shift;
                  base = withStrings(base, lowToHigh);
                  }
            }
      g.stated = (tabPart && !g.noRed) || base.strings != guitarInstrument().strings;
      g.in = base;
      const Stretch now = stretchAt(part, tick);
      for (const GuitarTuningText& t : found->second) {
            if (t.tick > tick)
                  break;
            if (t.tick < now.from)
                  continue;                     // it tuned the instrument before the change
            if (!t.strings.empty())
                  g.in = retuneGuitarStrings(g.in, t.strings, &base);
            else if (t.scord.reset)
                  g.in = base;
            else if (t.scord.strings.size() == g.in.strings.size())
                  g.in = retune(base, t.scord);
            else
                  continue;
            g.stated = true;
            }
      _guitarTunings[key] = g;
      return g;
      }

// a part whose every staff is tablature
static bool allTab(const Part* p)
      {
      if (p->nstaves() == 0)
            return false;
      for (int i = 0; i < p->nstaves(); ++i)
            if (!p->staff(i)->isTabStaff(Fraction(0, 1)))
                  return false;
      return true;
      }

// A notation part's tablature written as a separate part (Soundslice and similar exporters write notation and TAB as two
// parts with the same name; only the TAB part carries the tuning): a six-string, all-TAB part with the same name, else
// the part right after it with the same instrument id (exporters put the TAB under its notation). Null when there is none (MuseScore's own linked TAB staff is
// a staff of the same part and needs nothing)
Part* Pass::guitarTabPartner(Part* part)
      {
      auto cached = _tabPartners.find(part);
      if (cached != _tabPartners.end())
            return cached->second;
      Part* found = nullptr;
      const int strings = expectedStrings(part, 0);
      if (!allTab(part)) {
            const QList<Part*>& parts = contextParts(_score);
            const Part* self = part->masterPart();
            const int idx = parts.indexOf(part->masterPart());
            const QString name = plainText(part->partName()).simplified();
            const QString lname = plainText(part->longName()).simplified();
            const QString id = part->instrument()->instrumentId();
            for (int pass = 0; pass < 2 && !found; ++pass)
                  for (int i = 0; i < parts.size() && !found; ++i) {
                        Part* q = parts[i];
                        if (q == self || !allTab(q) || q->instrument()->stringData()->stringList().size() != strings)
                              continue;
                        const bool same = pass == 0
                                          ? ((!name.isEmpty() && plainText(q->partName()).simplified() == name)
                                             || (!lname.isEmpty() && plainText(q->longName()).simplified() == lname))
                                          : (idx >= 0 && i == idx + 1 && !id.isEmpty() && q->instrument()->instrumentId() == id);
                        if (same)
                              found = q;
                        }
            }
      return _tabPartners[part] = found;
      }

// the TAB half of such a pair whose notation half is checked as a guitar: not checked again
bool Pass::pairedTab(Part* part)
      {
      if (!allTab(part))
            return false;
      const Part* self = part->masterPart();
      for (Part* p : contextParts(_score))
            if (p != self && guitarTabPartner(p) == self && (familyOf(p, 0) == Family::GUITAR || familyOf(p, 0) == Family::FRETTED))
                  return true;
      return false;
      }

// a slash / rhythm note (Tools > Fill with slashes: HEAD_SLASH, play off; chord.cpp's slash commands set play false):
// no pitch to check
static bool slashNote(const Note* n)
      {
      return n->headGroup() == NoteHead::Group::HEAD_SLASH || !n->play();
      }

// a chord's harmonic notation, as the bowed strings read it (handle): diamond heads, harmonic circles; the notes in
// the same order
static std::vector<HarmonicNote> harmonicNotes(const Chord* chord, bool* any, std::vector<const Note*>* notes = nullptr)
      {
      std::vector<HarmonicNote> hl;
      bool chordCircle = false;
      for (const Articulation* a : chord->articulations())
            if (isHarmonicCircle(a->symId()))
                  chordCircle = true;
      *any = chordCircle;
      for (Note* n : chord->notes()) {
            if (!n->visible())
                  continue;
            bool d = n->headGroup() == NoteHead::Group::HEAD_DIAMOND;
            bool c = chordCircle;
            for (const Element* e : n->el())
                  if (e->isSymbol() && isHarmonicCircle(toSymbol(e)->sym()))
                        c = true;
            *any |= d || c;
            hl.push_back({ fretPitch(n), d, c });
            if (notes)
                  notes->push_back(n);
            }
      return hl;
      }

// a stopped note and a diamond 12, 5, 4 or 3 frets above it, alone in the chord: an artificial harmonic
static bool guitarArtificialPair(const std::vector<HarmonicNote>& hl)
      {
      if (hl.size() != 2 || hl[0].diamond == hl[1].diamond)
            return false;
      const HarmonicNote& d = hl[0].diamond ? hl[0] : hl[1];
      const HarmonicNote& p = hl[0].diamond ? hl[1] : hl[0];
      return d.pitch > p.pitch && guitarArtificialTouch(d.pitch - p.pitch);
      }

// "D A D G B E": the tuning's strings low to high
static QString guitarTuningName(const StringInstrument& in)
      {
      QStringList names;
      for (int i = int(in.strings.size()) - 1; i >= 0; --i)
            names << stringName(in, i);
      return names.join(" ");
      }

void Pass::checkGuitar(Part* part, const QString& staffName)
      {
      static const QString SIX = "six strings (Blatter pp. 278, 445; Sevsay p. 224; Adler p. 102), one note per string (derived)";
      struct Held { PartNote pn; int end; bool harmonic; };
      std::vector<Held> held;
      std::set<const Note*> heldReported;
      std::map<int, int> highRun;               // G4: per track, the high note of the run in progress
      const bool section = isGuitarSection(partNames(part, _span.start()));
      const StateList nonDiv = staffTexts(part->staff(0)->idx()).nonDiv;
      std::vector<PartMoment> moments = partMoments(part);
      for (const PartMoment& m : moments) {
            held.erase(std::remove_if(held.begin(), held.end(), [&](const Held& h) { return h.end <= m.tick; }), held.end());
            const GuitarTuning gt = guitarTuning(part, m.tick);
            const StringInstrument& in = gt.in;
            std::vector<const PartNote*> struck;
            for (const PartNote& pn : m.notes)
                  if (pn.attack && !slashNote(pn.note))         // F-b: slash / rhythm notes have no pitch to check
                        struck.push_back(&pn);
            if (!in.valid())
                  continue;
            const int lowest = *std::min_element(in.strings.begin(), in.strings.end());
            // a capo takes its frets from the top; frets, strings and names count from it (fretPitch)
            const int capo = capoAt(part, m.tick);
            const int lastFret = std::max(0, GUITAR_MAX_FRET - capo);
            const int top = *std::max_element(in.strings.begin(), in.strings.end()) + GUITAR_FRETS - capo;
            // MuseScore's range colours: G3's lowest string and G4's top as tuned are the checker's limits (a
            // harmonic, judged by G7 instead, gets both below, once the harmonics are known)
            for (const PartNote& pn : m.notes)
                  inRange(pn.note, fretPitch(pn.note) >= lowest, fretPitch(pn.note) <= top);
            if (struck.empty())
                  continue;
            // a section staff (Guitars, I/II): players may divide a chord one player cannot play (as the bowed sections)
            const bool divisible = section && !nonDiv.on(m.tick);
            const QString spell = guitarTuningName(in) + (capo ? QString(", capo %1").arg(capo) : QString());

            // harmonics, per chord (G7)
            std::set<const Note*> harmonic;
            std::set<const Chord*> chords;
            for (const PartNote* pn : struck)
                  chords.insert(pn->chord);
            for (const Chord* c : chords) {
                  bool any = false;
                  std::vector<const Note*> cn;
                  std::vector<HarmonicNote> hl = harmonicNotes(c, &any, &cn);
                  if (!any)
                        continue;
                  std::vector<SpelledNote> spelled;
                  for (const Note* n : c->notes())
                        spelled.push_back({ fretPitch(n), n->tpc1(), 0.0 });
                  Spelling sp(spelled, int(c->staff()->key(c->tick())));
                  std::vector<HarmonicNote> sub;
                  std::vector<const Note*> subNotes;
                  const bool pair = guitarArtificialPair(hl);
                  for (size_t i = 0; i < hl.size(); ++i) {
                        bool h = pair || hl[i].diamond;
                        if (!h && hl[i].circle)       // a circle that is not the open-string sign
                              h = classifyHarmonic(in, { hl[i] }, sp).harmonic;
                        if (h) {
                              sub.push_back(hl[i]);
                              subNotes.push_back(cn[i]);
                              }
                        }
                  if (sub.empty())
                        continue;
                  HarmonicResult h = classifyHarmonic(in, sub, sp);
                  if (!h.harmonic)
                        continue;
                  std::vector<const PartNote*> on;
                  for (const PartNote* pn : struck)
                        if (pn->chord == c && std::find(subNotes.begin(), subNotes.end(), pn->note) != subNotes.end()) {
                              harmonic.insert(pn->note);
                              inRange(pn->note, true, true);
                              on.push_back(pn);
                              }
                  if (h.verdict == HarmonicVerdict::OK)
                        continue;
                  momentRow(m, on, staffName, "guitarHarmonic", false,
                            h.reason + (pair ? QString() : QString(" (tuning %1; natural harmonics: partials 2-5, Sevsay p. 225, "
                                                                   "Blatter p. 283; 6 and 8, Blatter pp. 445-446)").arg(spell)));
                  }

            // G1: more notes struck than strings
            std::set<int> struckPitches;
            bool rolled = false;
            for (const PartNote* pn : struck) {
                  struckPitches.insert(fretPitch(pn->note));
                  rolled |= pn->chord->arpeggio() != nullptr;
                  }
            if (int(struckPitches.size()) > GUITAR_STRINGS) {
                  const bool red = !rolled && !divisible;
                  momentRow(m, struck, staffName, "guitarNotes", red,
                            QString("%1 notes struck at once: %2").arg(struckPitches.size()).arg(SIX)
                            + (rolled ? QString("; a rolled chord can let a note go as it goes (dark yellow)")
                                      : divisible ? QString("; a section may divide them (dark yellow; red under \"non div.\")")
                                                  : QString()));
                  }
            // G3 below the lowest string, G4 above the 19th fret of the highest
            std::vector<const PartNote*> below, above, ordinary;
            std::map<int, int> highNow;         // per track: the highest note above the top struck now
            for (const PartNote* pn : struck) {
                  if (harmonic.count(pn->note))
                        continue;
                  const int p = fretPitch(pn->note);
                  const int track = pn->chord->track();
                  if (p < lowest)
                        below.push_back(pn);
                  else {
                        ordinary.push_back(pn);
                        if (p > top) {
                              highNow[track] = std::max(highNow.count(track) ? highNow[track] : 0, p);
                              auto run = highRun.find(track);
                              if (run == highRun.end() || run->second != p)
                                    above.push_back(pn);      // not a repeat of the same high note (a tremolo: one row)
                              }
                        }
                  }
            for (const PartNote* pn : struck) {
                  const int track = pn->chord->track();
                  highRun[track] = highNow.count(track) ? highNow[track] : -1;
                  }
            if (gt.stated && !gt.noRed)
                  momentRow(m, below, staffName, "guitarLow", true,
                            QString("below the lowest string, %1, of the tuning the score gives (%2): no string has this note; "
                                    "retune a string (Sevsay p. 225: the strings can be tuned higher or lower)").arg(plainName(lowest), spell));
            else
                  momentRow(m, below, staffName, "guitarLow", false,
                            QString("below %1, the lowest string of %2%3: needs a retuned string (Sevsay p. 225); say so with a "
                                    "staff text such as \"6=D\" or in the String Data")
                            .arg(plainName(lowest), spell,
                                 gt.noRed ? QString(" (the String Data's octave is unclear)") : QString(" (the score states no tuning)")));
            momentRow(m, above, staffName, "guitarHigh", false,
                      QString("above %1 (written %2), the 20th fret of the highest string (Sevsay p. 224: the concert guitar to "
                              "written c'''', sounding C6; Blatter pp. 278, 282: 19 frets, the top varies)")
                      .arg(plainName(top), plainName(top + 12))
                      + (capo ? QString("; the pitches as fretted from the capo at fret %1").arg(capo) : QString()));

            if (int(struckPitches.size()) <= GUITAR_STRINGS && !ordinary.empty()) {
                  // G2 on the notes struck (red), then whether the notes held from before can keep sounding
                  std::set<int> struckSet;
                  for (const PartNote* pn : ordinary)
                        struckSet.insert(fretPitch(pn->note));
                  std::vector<int> pitches(struckSet.begin(), struckSet.end());
                  GuitarFit fit = fitGuitar(in, pitches, lastFret, -1, capo);
                  if (pitches.size() >= 2 && !fit.assignable) {
                        // red only in a tuning the score states (as G3) and when not rolled (as G1)
                        const bool red = !divisible && !gt.noRed && gt.stated && !rolled;
                        momentRow(m, ordinary, staffName, "guitarStrings", red,
                                  QString("these notes cannot each have a string of their own in the tuning in force (%1, frets 0-%2): %3")
                                  .arg(spell).arg(lastFret).arg(SIX)
                                  + (divisible ? QString("; a section may divide them (dark yellow; red under \"non div.\")")
                                               : gt.noRed ? QString("; the String Data's octave is unclear (dark yellow)")
                                               : rolled ? QString("; rolled, the notes can follow one another (dark yellow)")
                                               : gt.stated ? QString()
                                               : QString("; the score states no tuning, and a player can retune the strings "
                                                         "(Sevsay p. 225): dark yellow")));
                        }
                  else {
                        std::vector<const PartNote*> heldOn;
                        std::set<int> all = struckSet;
                        std::set<int> withOpen = struckSet;
                        QStringList openNames;
                        for (const Held& h : held) {
                              const int p = fretPitch(h.pn.note);
                              if (h.harmonic || p < lowest || struckSet.count(p))
                                    continue;
                              if (all.insert(p).second)
                                    heldOn.push_back(&h.pn);
                              if (std::find(in.strings.begin(), in.strings.end(), p) != in.strings.end() && withOpen.insert(p).second)
                                    openNames << plainName(p);
                              }
                        if (!heldOn.empty() && !fitGuitar(in, std::vector<int>(all.begin(), all.end()), lastFret, -1, capo).assignable) {
                              // let go the fewest held notes so that the rest fit, the lower first among equals; only
                              // those are marked
                              std::stable_sort(heldOn.begin(), heldOn.end(),
                                               [](const PartNote* x, const PartNote* y) { return fretPitch(x->note) < fretPitch(y->note); });
                              const int nh = std::min(int(heldOn.size()), 12);
                              unsigned release = (1u << nh) - 1;
                              bool found = false;
                              for (int k = 1; k <= nh && !found; ++k)
                                    for (unsigned mask = 1; mask < (1u << nh) && !found; ++mask) {
                                          int bits = 0;
                                          for (unsigned x = mask; x; x >>= 1)
                                                bits += int(x & 1u);
                                          if (bits != k)
                                                continue;
                                          std::set<int> rest = struckSet;
                                          for (int i = 0; i < nh; ++i)
                                                if (!(mask & (1u << i)))
                                                      rest.insert(fretPitch(heldOn[i]->note));
                                          if (fitGuitar(in, std::vector<int>(rest.begin(), rest.end()), lastFret, -1, capo).assignable) {
                                                release = mask;
                                                found = true;
                                                }
                                          }
                              std::vector<const PartNote*> fresh;
                              for (int i = 0; i < nh; ++i)
                                    if ((release & (1u << i)) && heldReported.insert(heldOn[i]->note).second)
                                          fresh.push_back(heldOn[i]);
                              QStringList now;
                              for (int p : struckSet)
                                    now << plainName(p);
                              momentRow(m, fresh, staffName, "guitarHeld", false,
                                        QString("held from before, it cannot keep a string while %1 is struck (%2): written longer than "
                                                "it can ring, players let it go here (a notation habit, not a playing risk); %3")
                                        .arg(now.join(" + "), spell, SIX));
                              }
                        // G5, G6: the notes struck plus held open strings (a held stopped note can be let go)
                        GuitarFit hand = fit;
                        if (withOpen.size() > struckSet.size()) {
                              GuitarFit f2 = fitGuitar(in, std::vector<int>(withOpen.begin(), withOpen.end()), lastFret, -1, capo);
                              // a held open string that widens the hand or needs more fingers is let go instead
                              if (f2.assignable && f2.excess <= fit.excess + 1e-9 && f2.fingers <= fit.fingers)
                                    hand = f2;
                              else
                                    openNames.clear();
                              }
                        else
                              openNames.clear();
                        const QString withHeld = openNames.isEmpty() ? QString() : QString(" (with open %1 held)").arg(openNames.join(" + "));
                        if (hand.assignable && hand.excess > 1e-9)
                              momentRow(m, ordinary, staffName, "guitarSpan", false,
                                        QString("stopped notes%1 %2 frets apart at best (frets %3-%4): from fret %3 the hand "
                                                "covers %5, the length of a position with one extension, fret 1 to 5 in "
                                                "position I (Blatter p. 445; more frets higher up by the frets' geometry, derived)")
                                        .arg(withHeld).arg(hand.highFret - hand.lowFret).arg(hand.lowFret).arg(hand.highFret)
                                        .arg(fmtReach(hand.allowed)));
                        if (hand.assignable && hand.fingers > GUITAR_FINGERS)
                              momentRow(m, ordinary, staffName, "guitarFingers", false,
                                        QString("%1 left-hand fingers needed at best%2 (the index barring the lowest fret, derived): "
                                                "the left hand stops with four (Sevsay p. 225; Blatter p. 445; the barre: Blatter p. 285)")
                                        .arg(hand.fingers).arg(withHeld));
                        }
                  }
            for (const PartNote* pn : struck)
                  if (pn->end > m.tick)
                        held.push_back({ *pn, pn->end, harmonic.count(pn->note) > 0 });
            }

      // G8: artificial harmonics (a stopped note and a diamond 12, 5, 4 or 3 frets above) one after another in a voice,
      // closer than eighths at quarter = 90 (Blatter p. 283). One row per moment (a linked TAB staff repeats the notes)
      std::set<int> reported;
      for (int track = part->startTrack(); track < part->endTrack(); ++track) {
            const Chord* prev = nullptr;
            bool prevArtificial = false;
            for (Segment* s = firstCR(); s; s = nextCR(s)) {
                  Element* e = s->element(track);
                  if (!e || !e->isChord())
                        continue;
                  Chord* c = toChord(e);
                  bool any = false;
                  const bool artificial = guitarArtificialPair(harmonicNotes(c, &any));
                  if (artificial && prevArtificial && prev && !reported.count(c->tick().ticks())) {
                        const double secs = secondsBetween(prev->tick().ticks(), c->tick().ticks());
                        if (secs < GUITAR_ARTIFICIAL_SECONDS - 1e-6) {
                              reported.insert(c->tick().ticks());
                              std::vector<Note*> ns(c->notes().begin(), c->notes().end());
                              std::stable_sort(ns.begin(), ns.end(), [](const Note* a, const Note* b) { return fretPitch(a) < fretPitch(b); });
                              QStringList names;
                              for (Note* n : ns) {
                                    warnNote(n, "guitarHarmonicSpeed");
                                    names << tpcName(n->tpc1(), fretPitch(n));
                                    }
                              addRow(c->tick().ticks(), c->tick().ticks(), track, staffName, "guitarHarmonicSpeed", "risky",
                                     QString("artificial harmonics %1 apart: faster than moving eighths at quarter = about 90, "
                                             "%2, the fastest Blatter p. 283 gives")
                                     .arg(QString::number(secs, 'f', 2) + " s", QString::number(GUITAR_ARTIFICIAL_SECONDS, 'f', 2) + " s"),
                                     names.join(" + "));
                              countLast();
                              }
                        }
                  prev = c;
                  prevArtificial = artificial;
                  }
            }
      }

//---------------------------------------------------------
//   Organ, O1-O6 and K1 on organ parts (owner-approved 2026-12-22; PLAYABILITY.md "Organ")
//    Which staff is the pedal: exactly 3 staves, the 3rd (whatever its clef: a 4' cantus firmus may start in treble);
//    4 or more, the lowest staff whose first clef is a bass clef, else the last; a one-staff part named for the pedal
//    (organPedalName). No pedal staff (1-2 staves): a "Ped." text, or a Pedal spanner that is only its begin text (no
//    line, no hook, no end text: what MusicXML's <pedal type="start"> with no stop imports as), puts the voice it is
//    attached to on FEET DUTY (moved to the lowest staff of the part when attached higher) from its tick until "man." /
//    "manualiter" / a hand text in that voice or a rest longer than a measure: the lowest struck note of each of its
//    chords is the feet's. On every organ part the lowest one or two notes of the lowest manual staff whose key is
//    <= G4 may go to the feet in K1 (the best division wins, two feet in all), unless "manualiter" is in force (until
//    the next "Ped." / "pedaliter"). O1-O6 need pipe-organ evidence (organPart) and the part's organ in force (an
//    instrument change to a piano ends them). Notes are read on the KEY (written: pitch() less the octave clef's sign;
//    ottava lines left out, O3 is theirs).
//---------------------------------------------------------

// the octave a note's clef adds (G8va, G8vb, F8vb, ...: MuseScore keeps the sounding pitch under an octave clef, as
// MusicXML's clef-octave-change asks), on the staff the note is shown on; an ottava line is already out of pitch()
static int clefOctaveShift(Part* part, const PartNote& pn)
      {
      const int nst = part->nstaves();
      const int vs = std::min(std::max(pn.chord->vStaffIdx() - part->staff(0)->idx(), 0), nst - 1);
      const ClefType ct = part->staff(vs)->clef(pn.chord->tick());
      return ct == ClefType::INVALID ? 0 : 12 * ClefInfo::octChng(ct);
      }

// a Pedal spanner that is only its begin text: the organist's "Ped." (feet), not a damper line
static bool textOnlyPedal(const Pedal* p)
      {
      return !p->lineVisible() && p->beginHookType() == HookType::NONE && p->endHookType() == HookType::NONE
             && p->endText().isEmpty() && !p->beginText().isEmpty();
      }

Pass::OrganPart Pass::organPart(Part* part)
      {
      OrganPart op;
      const int nst = part->nstaves();
      op.pedalStaff.assign(nst, false);
      QString id, name;
      partIdName(part, _span.start(), &id, &name);
      const QString names = partNames(part, _span.start());
      op.pedalPart = nst == 1 && organPedalName(names);
      if (op.pedalPart)
            op.pedalStaff[0] = true;
      else if (nst == 3)
            op.pedalStaff[2] = true;
      else if (nst >= 4) {
            int ped = nst - 1;
            for (int si = nst - 1; si >= 0; --si) {
                  const ClefType ct = part->staff(si)->clef(Fraction::fromTicks(_span.start()));
                  if (ct != ClefType::INVALID && ClefInfo::sign(ct)[0] == 'F' && ClefInfo::octChng(ct) <= 0) {
                        ped = si;
                        break;
                        }
                  }
            op.pedalStaff[ped] = true;
            }
      for (int si = nst - 1; si >= 0 && op.lowestManual < 0; --si)
            if (!op.pedalStaff[si])
                  op.lowestManual = si;
      const bool hasPedalStaff = op.pedalPart || nst >= 3;
      // a split pedal part right after this one
      const QList<Part*>& parts = contextParts(_score);
      const int idx = parts.indexOf(part->masterPart());
      bool pedalAfter = false;
      if (!op.pedalPart && idx >= 0 && idx + 1 < parts.size()) {
            Part* next = parts[idx + 1];
            pedalAfter = next->nstaves() == 1 && organPedalName(partNames(next, 0)) && familyOf(next, 0) == Family::ORGAN;
            }
      // texts: "Ped." starts feet duty in its voice, "man." / "manualiter" / a hand text ends it; "manualiter" is in
      // force until the next "Ped.". An organist's text (and a text-only Pedal start) belongs to the lowest staff of
      // the part, whichever staff it is attached to: on an upper staff it would put the soprano on the feet
      const int lowestTrack0 = part->staff(nst - 1)->idx() * VOICES;
      auto lowestTrack = [&](int track) { return lowestTrack0 + track % VOICES; };
      static const QRegularExpression HAND_TEXT("^(?:[rl]\\.?\\s?h\\.?|m\\.?\\s?[ds]\\.?)$", QRegularExpression::CaseInsensitiveOption);
      std::map<int, std::vector<std::pair<int, int>>> events;     // track -> [tick, 1 feet / 0 hands]
      bool feetText = false;
      for (Segment* s = _score->firstSegment(SegmentType::ChordRest); s; s = s->next1(SegmentType::ChordRest)) {
            for (Element* e : s->annotations()) {
                  if (!e->isStaffText() || e->track() < part->startTrack() || e->track() >= part->endTrack())
                        continue;
                  const QString t = plainText(toTextBase(e)->xmlText()).simplified();
                  const int k = organFeetText(t);
                  const int tick = s->tick().ticks();
                  if (k == 1) {
                        events[lowestTrack(e->track())].push_back({ tick, 1 });
                        op.manualiterAt.changes.push_back({ tick, 0 });
                        feetText = true;
                        }
                  else if (k < 0 || HAND_TEXT.match(t).hasMatch()) {
                        events[k < 0 ? lowestTrack(e->track()) : e->track()].push_back({ tick, 0 });
                        if (k == -2)
                              op.manualiterAt.changes.push_back({ tick, 1 });
                        }
                  }
            }
      for (const auto& sp : _score->spanner()) {
            Spanner* s = sp.second;
            if (!s->isPedal() || s->track() < part->startTrack() || s->track() >= part->endTrack())
                  continue;
            if (textOnlyPedal(toPedal(s))) {
                  events[lowestTrack(s->track())].push_back({ s->tick().ticks(), 1 });
                  feetText = true;
                  }
            else
                  op.sustainPedals.push_back(s);
            }
      std::stable_sort(op.manualiterAt.changes.begin(), op.manualiterAt.changes.end(),
                       [](const std::pair<int, int>& a, const std::pair<int, int>& b) { return a.first < b.first; });
      // "manualiter" ends at the next "Ped." / "pedaliter" (the critic, 2026-12-23: one at the start used to rule out
      // every later "Ped.")
      if (!hasPedalStaff) {
            for (auto& ev : events) {
                  std::stable_sort(ev.second.begin(), ev.second.end(),
                                   [](const std::pair<int, int>& a, const std::pair<int, int>& b) { return a.first < b.first; });
                  size_t next = 0;
                  bool on = false;
                  int end = -1;
                  for (Segment* s = _score->firstSegment(SegmentType::ChordRest); s; s = s->next1(SegmentType::ChordRest)) {
                        Element* e = s->element(ev.first);
                        if (!e || !e->isChord())
                              continue;
                        const int tick = s->tick().ticks();
                        if (on && end >= 0 && tick - end > s->measure()->ticks().ticks())
                              on = false;       // a rest longer than a measure
                        while (next < ev.second.size() && ev.second[next].first <= tick)
                              on = ev.second[next++].second == 1;
                        if (on) {
                              op.feet.insert(toChord(e));
                              for (Chord* g : toChord(e)->graceNotes())
                                    op.feet.insert(g);
                              }
                        end = tick + toChord(e)->actualTicks().ticks();
                        }
                  }
            }
      op.pipe = id == "keyboard.organ.pipe" || pipeOrganName(names) || hasPedalStaff || pedalAfter || feetText;
      return op;
      }

// The notes of a moment the feet play (a pedal staff or part, the lowest note of each chord on feet duty), and the
// candidates K1 may also give them (the second-lowest of a feet-duty chord, or on a 2-staff part the lowest one or
// two notes of the lower staff), each with a key <= G4, lowest first
void Pass::organFeet(Part* part, const OrganPart& op, const PartMoment& m, std::set<const PartNote*>* feet,
                     std::vector<const PartNote*>* candidates)
      {
      const int nst = part->nstaves();
      auto key = [&](const PartNote* pn) { return pn->note->pitch() - clefOctaveShift(part, *pn); };
      auto byKey = [&](const PartNote* a, const PartNote* b) { return key(a) < key(b); };
      std::map<const Chord*, std::vector<const PartNote*>> duty;
      for (const PartNote& pn : m.notes) {
            if (!pn.attack)
                  continue;
            if (op.pedalStaff[std::min(std::max(pn.own, 0), nst - 1)])
                  feet->insert(&pn);
            else if (op.feet.count(pn.chord))
                  duty[pn.chord].push_back(&pn);
            }
      const bool manualiter = op.manualiterAt.on(m.tick);
      auto addCandidate = [&](const PartNote* pn) {
            if (!feet->count(pn) && std::find(candidates->begin(), candidates->end(), pn) == candidates->end())
                  candidates->push_back(pn);
            };
      for (auto& d : duty) {
            std::stable_sort(d.second.begin(), d.second.end(), byKey);
            // the sweep (2026-12-23): an exported "Ped." often sits on the staff's first voice while the pedal line is
            // another voice of the staff; a lower note struck in another voice of the same staff means the duty
            // chord's lowest note is not surely the feet's: it becomes a candidate (the best division decides)
            bool lowerElsewhere = false;
            for (const PartNote& pn : m.notes)
                  if (pn.attack && pn.own == d.second.front()->own && pn.chord != d.first && key(&pn) < key(d.second.front()))
                        lowerElsewhere = true;
            if (lowerElsewhere) {
                  if (key(d.second.front()) <= ORGAN_PEDAL_HI && !manualiter)
                        addCandidate(d.second.front());
                  }
            else
                  feet->insert(d.second.front());
            if (d.second.size() >= 2 && key(d.second[1]) <= ORGAN_PEDAL_HI && !manualiter)
                  addCandidate(d.second[1]);
            }
      // every organ part (the critic, 2026-12-23: a 3-staff part with the pedal staff resting and the bass in the left
      // hand): the lowest one or two notes of the lowest manual staff; K1's room (two feet less the feet's notes) limits
      if (op.lowestManual >= 0 && !manualiter) {
            std::vector<const PartNote*> lower;
            for (const PartNote& pn : m.notes)
                  if (pn.attack && pn.own == op.lowestManual && !feet->count(&pn))
                        lower.push_back(&pn);
            std::stable_sort(lower.begin(), lower.end(), byKey);
            for (size_t i = 0; i < lower.size() && i < size_t(ORGAN_FEET); ++i) {
                  if (key(lower[i]) > ORGAN_PEDAL_HI)
                        break;
                  addCandidate(lower[i]);
                  }
            }
      std::stable_sort(candidates->begin(), candidates->end(), byKey);
      }

void Pass::checkOrgan(Part* part, const QString& staffName)
      {
      const OrganPart op = organPart(part);
      const std::vector<PartMoment> moments = partMoments(part);
      const int nst = part->nstaves();
      auto key = [&](const PartNote& pn) { return pn.note->pitch() - clefOctaveShift(part, pn); };
      // an organ in force, or (run) the keyboard an organ part changes to (S5: a piano has no O checks and no feet)
      const bool organ = familyOf(part, _span.start()) == Family::ORGAN;
      auto keyName = [&](const PartNote* pn) { return tpcName(pn->note->tpc1(), key(*pn)); };

      // O1, O2, O4: one row per run of such notes in a staff (a moment of that staff with struck notes and none of the
      // kind ends it, and so does a silence of the run's notes of a whole bar or longer); the row names the keys, written
      struct Run {
            int count { 0 }, first { 0 }, last { 0 }, track { 0 }, grace { -1 }, lastEnd { 0 };
            QString names;
            };
      std::map<std::pair<int, QString>, Run> runs;
      const std::map<QString, QString> REASON = {
            { "organLow", "below C2, the lowest key of every organ keyboard (Blatter p. 269): if this is the sound, write "
                          "it an octave up with +16' (two octaves: +32') (Adler p. 480)" },
            { "organHigh", "above C7, the top of a manual's 61 keys (Blatter p. 264: ranks of sixty-one pipes, from C2; "
                           "derived): if this is the sound, write it an octave down with +4' (two octaves: +2') (Adler p. 480)" },
            { "organPedalHigh", "above G4, the top of the standard 32-note pedal clavier (Blatter p. 265 fn, from C2; "
                                "derived; the pedal \"usually\" C2-G4, Blatter p. 264); some boards have only 25 notes" },
            { "organPedalNotes", "more than two keys at once on the pedals: more than two feet (derived); a cluster (3+ "
                                 "keys, gaps of 2 semitones or less) is left out: Sevsay pp. 250-251 shows clusters on the "
                                 "manuals, the pedal's is an extension (derived)" } };
      auto flush = [&](const std::pair<int, QString>& k) {
            Run& run = runs[k];
            if (!run.count)
                  return;
            const int bars = barOf(run.last) - barOf(run.first) + 1;
            QString reason = REASON.at(k.second);
            if (run.count > 1)
                  reason += QString(" (%1 times in %2 bar%3 from bar %4)").arg(run.count).arg(bars).arg(bars == 1 ? "" : "s")
                                  .arg(barOf(run.first));
            addRow(run.first, run.last, run.track, staffName, k.second, "risky", reason,
                   run.names + " (written)" + (run.count > 1 ? QString(" ") + QChar(0x2026) : QString()));
            _res.rows.back().grace = run.grace;
            countLast();
            run = Run();
            };
      auto add = [&](const std::pair<int, QString>& k, const PartMoment& m, std::vector<const PartNote*> on) {
            if (runs[k].count) {
                  const Measure* sm = _score->tick2measure(Fraction::fromTicks(runs[k].lastEnd));
                  if (sm && m.tick - runs[k].lastEnd >= sm->ticks().ticks())
                        flush(k);
                  }
            Run& run = runs[k];
            std::stable_sort(on.begin(), on.end(), [&](const PartNote* a, const PartNote* b) { return key(*a) < key(*b); });
            QStringList names;
            for (const PartNote* pn : on) {
                  if (!names.contains(keyName(pn)))
                        names << keyName(pn);
                  warnNote(pn->note, k.second);
                  }
            if (!run.count) {
                  run.first = m.tick;
                  run.track = on.front()->chord->track();
                  run.grace = on.front()->grace;
                  run.names = names.join(" + ");
                  }
            run.last = m.tick;
            for (const PartNote* pn : on)
                  run.lastEnd = std::max(run.lastEnd, std::max(pn->end, m.tick));
            ++run.count;
            };

      // O3: the ottava lines of each staff of the part
      std::vector<Spanner*> ottavas;
      for (const auto& sp : _score->spanner())
            if (sp.second->isOttava() && sp.second->track() >= part->startTrack() && sp.second->track() < part->endTrack())
                  ottavas.push_back(sp.second);
      std::set<const Spanner*> ottavaReported;

      // the feet's notes still sounding (N2): [start, end, key] of every feet note so far
      struct Sounding { int start, end, key; };
      std::vector<Sounding> sounding;
      for (const PartMoment& m : moments) {
            std::set<const PartNote*> feet;
            std::vector<const PartNote*> candidates;
            if (organ)
                  organFeet(part, op, m, &feet, &candidates);
            else
                  // the organ rows off (a piano, an electronic organ after a change, N1): the pedal staff is still the
                  // feet's, by role; no feet duty, no candidates
                  for (const PartNote& pn : m.notes)
                        if (pn.attack && op.pedalStaff[std::min(std::max(pn.own, 0), nst - 1)])
                              feet.insert(&pn);
            // N2: feet notes struck before and still sounding take a foot; N3b: a manual note whose key a sounding pedal
            // note plays is no feet candidate (the doubled-note rule below handles it)
            sounding.erase(std::remove_if(sounding.begin(), sounding.end(), [&](const Sounding& x) { return x.end <= m.tick; }),
                           sounding.end());
            int heldFeet = 0;
            std::set<int> pedalKeys;
            for (const Sounding& x : sounding)
                  if (x.start < m.tick) {
                        ++heldFeet;
                        pedalKeys.insert(x.key);
                        }
            for (const PartNote* pn : feet)
                  pedalKeys.insert(key(*pn));
            candidates.erase(std::remove_if(candidates.begin(), candidates.end(),
                                            [&](const PartNote* pn) { return pedalKeys.count(key(*pn)) > 0; }), candidates.end());
            for (const PartNote* pn : feet)
                  sounding.push_back({ m.tick, std::max(pn->end, m.tick + 1), key(*pn) });
            if (op.pipe && organ) {
                  std::map<int, std::map<QString, std::vector<const PartNote*>>> byStaff;      // staff -> kind -> notes
                  std::map<int, std::vector<const PartNote*>> pedalNotes;
                  for (const PartNote& pn : m.notes) {
                        if (!pn.attack)
                              continue;
                        const int staff = std::min(std::max(pn.own, 0), nst - 1);
                        auto& kinds = byStaff[staff];
                        const bool isFeet = feet.count(&pn) > 0;
                        const int k = key(pn);
                        // MuseScore's range colours: the band of the keyboard the note is played on, the ottava's
                        // octave counted (O3)
                        const RangeBand band = organRangeBand(isFeet || op.pedalStaff[staff]);
                        const int kb = pn.note->ppitch() - clefOctaveShift(part, pn);
                        inRange(pn.note, std::min(k, kb) >= band.lo, std::max(k, kb) <= band.hi);
                        if (k < ORGAN_KEY_LO)
                              kinds["organLow"].push_back(&pn);
                        else if (!isFeet && k > ORGAN_MANUAL_HI)
                              kinds["organHigh"].push_back(&pn);
                        else if (isFeet && k > ORGAN_PEDAL_HI)
                              kinds["organPedalHigh"].push_back(&pn);
                        else {
                              // O3: in range as written, an ottava line moves it past the keyboard
                              const int ko = pn.note->ppitch() - clefOctaveShift(part, pn);
                              if (ko != k && (ko < ORGAN_KEY_LO || ko > (isFeet ? ORGAN_PEDAL_HI : ORGAN_MANUAL_HI))) {
                                    const int t = pn.chord->tick().ticks();
                                    for (Spanner* o : ottavas) {
                                          if (o->staffIdx() != pn.chord->staffIdx() || t < o->tick().ticks() || t >= o->tick2().ticks())
                                                continue;
                                          warnNote(pn.note, "organOttava");
                                          if (ottavaReported.insert(o).second) {
                                                addRow(m.tick, o->tick2().ticks(), pn.chord->track(), staffName, "organOttava", "risky",
                                                       QString("the ottava line moves this key past the keyboard (%1): organ music "
                                                               "writes the octave as a stop instead, +16' / +32' below, +4' / +2' "
                                                               "above (Adler p. 480); one row per line")
                                                       .arg(isFeet ? QString("pedal C2-G4") : QString("manual C2-C7")),
                                                       keyName(&pn) + " (written)");
                                                _res.rows.back().grace = pn.grace;
                                                countLast();
                                                }
                                          break;
                                          }
                                    }
                              }
                        if (op.pedalStaff[staff])
                              pedalNotes[staff].push_back(&pn);
                        }
                  // O5: more than two keys at once on a pedal staff, unless a cluster; one row per run (the critic's
                  // review, 2026-12-23), as O1, O2, O4
                  for (auto& pd : pedalNotes) {
                        std::set<int> keys;
                        for (const PartNote* pn : pd.second)
                              keys.insert(key(*pn));
                        if (int(keys.size()) > ORGAN_FEET && !keyCluster(std::vector<int>(keys.begin(), keys.end())))
                              byStaff[pd.first]["organPedalNotes"] = pd.second;
                        }
                  for (auto& st : byStaff)
                        for (const char* kind : { "organLow", "organHigh", "organPedalHigh", "organPedalNotes" }) {
                              const std::pair<int, QString> rk { st.first, QString(kind) };
                              auto f = st.second.find(kind);
                              if (f == st.second.end() || f->second.empty())
                                    flush(rk);
                              else
                                    add(rk, m, f->second);
                              }
                  }
            // a tied continuation keeps its first note's range flags
            for (const PartNote& pn : m.notes)
                  if (!pn.attack && pn.note->tieBack()) {
                        const unsigned char b = _res.rangeInside.value(pn.note->firstTiedNote(), 0);
                        if (b)
                              _res.rangeInside[pn.note] |= b;
                        }

            // K1 on the hands: every staff but the pedal's; the feet candidates may leave the hands (best division wins)
            if (nst < 2 || op.pedalPart || m.sub != 0 || !m.attack())
                  continue;
            std::vector<const PartNote*> hands;
            for (const PartNote& pn : m.notes)
                  if (pn.attack && !feet.count(&pn))
                        hands.push_back(&pn);
            const int room = std::max(0, ORGAN_FEET - int(feet.size()) - heldFeet);
            bool fits = false, any = false;
            HandSplit best;
            for (int k = 0; k <= std::min(room, int(candidates.size())) && !fits; ++k) {
                  std::vector<const PartNote*> struck;
                  for (const PartNote* pn : hands)
                        if (std::find(candidates.begin(), candidates.begin() + k, pn) == candidates.begin() + k)
                              struck.push_back(pn);
                  std::stable_sort(struck.begin(), struck.end(), [](const PartNote* a, const PartNote* b) {
                        return a->note->ppitch() < b->note->ppitch(); });
                  HandSplit sp;
                  if (!bestHands(m, struck, &sp))
                        continue;
                  if (sp.over.empty())
                        fits = true;
                  else if (!any || sp.worst < best.worst) {
                        best = sp;
                        any = true;
                        }
                  }
            if (!fits && any) {
                  // a manual note whose key a sounding pedal note plays (the coordinator's decisions, 2026-12-23; keys,
                  // N3a: the pipe-organ template's F8vb pedal): left out, does the span fit? Then dark yellow with that
                  // remedy, not red
                  std::vector<const PartNote*> doubled, rest;
                  for (const PartNote* pn : hands)
                        (pedalKeys.count(key(*pn)) ? doubled : rest).push_back(pn);
                  // R1 (the critic's second review): with the doubled notes left out, the feet candidates may still
                  // leave the hands, as many as the room allows (the doubled notes are no candidates, N3b)
                  bool fitsWithout = false;
                  if (!doubled.empty() && !rest.empty()) {
                        for (int k = 0; k <= std::min(room, int(candidates.size())) && !fitsWithout; ++k) {
                              std::vector<const PartNote*> struck;
                              for (const PartNote* pn : rest)
                                    if (std::find(candidates.begin(), candidates.begin() + k, pn) == candidates.begin() + k)
                                          struck.push_back(pn);
                              if (struck.empty())
                                    continue;
                              std::stable_sort(struck.begin(), struck.end(), [](const PartNote* a, const PartNote* b) {
                                    return a->note->ppitch() < b->note->ppitch(); });
                              HandSplit sp;
                              fitsWithout = bestHands(m, struck, &sp) && sp.over.empty();
                              }
                        }
                  if (fitsWithout) {
                        QStringList dn;
                        for (const PartNote* pn : doubled)
                              if (!dn.contains(tpcName(pn->note->tpc1(), pn->note->ppitch())))
                                    dn << tpcName(pn->note->tpc1(), pn->note->ppitch());
                        momentRow(m, doubled, staffName, "span", false,
                                  QString("the hands reach this only without %1, which the pedal plays on the same key: "
                                          "leave out the %1 the pedal doubles").arg(dn.join(" + ")));
                        }
                  else
                        keyboardRows(m, best.over, staffName);
                  }
            }
      for (auto& r : runs)
            flush(r.first);

      // O6: a sustain-pedal line (a visible line, a hook or an end text): the organ has none (Sevsay p. 247)
      if (op.pipe)
            for (Spanner* s : op.sustainPedals) {
                  if (!organ || !_span.has(s->tick()))
                        continue;
                  Segment* seg = _score->tick2segment(s->tick(), true, SegmentType::ChordRest);
                  Chord* c = seg ? firstChordFrom(seg, s->staffIdx()) : nullptr;
                  QStringList names;
                  if (c)
                        for (Note* n : c->notes()) {
                              warnNote(n, "organSustain");
                              names << tpcName(n->tpc1(), n->ppitch());
                              }
                  const int tick = c ? c->tick().ticks() : s->tick().ticks();
                  addRow(tick, s->tick2().ticks(), c ? c->track() : s->track(), staffName, "organSustain", "risky",
                         "a sustain-pedal line: the organ has no pedal that holds a tone without a key held down (Sevsay "
                         "p. 247); write the held notes out (a \"Ped.\" text alone is read as the feet's entry)",
                         names.join(" + "));
                  countLast();
                  }
      }

//---------------------------------------------------------
//   Mandolin, 5-string banjo, tenor banjo, ukulele, baritone ukulele, P1-P7 (owner-approved 2026-12-22, option A;
//   PLAYABILITY.md "Mandolin, banjo, ukulele"). The guitar's pass, generalized: String Data in physical order,
//   the chosen template's octave window, tuning texts with the instrument's string count. Red only from struck notes
//   of one player: P1 more pitches than courses / strings; P2 no string for every note (the mandolin when settled,
//   banjo / ukulele only in a stated tuning); P3 below the lowest string of a stated tuning. Harmonic heads and
//   slash / rhythm notes are left out of every P check.
//---------------------------------------------------------

// the string count of a fretted part's tuning (a TAB partner must have as many): six for the guitar
int Pass::expectedStrings(Part* part, int tick)
      {
      QString id, name;
      partIdName(part, tick, &id, &name);
      const Fretted k = frettedKind(id, partNames(part, tick));
      if (k == Fretted::NONE)
            return GUITAR_STRINGS;
      const QString tid = k == Fretted::BARITONE_UKE ? QString("pluck.ukulele.tenor")
                          : frettedTemplates(id).empty() ? frettedDefaultId(k) : id;
      const std::vector<FrettedTemplate>& ts = frettedTemplates(tid);
      return ts.empty() ? GUITAR_STRINGS : int(ts.front().strings.size());
      }

// a system or frame tuning text applies to a fretted part when it names the part's instrument, or when the score has
// no other fretted instrument (guitars included) with that many strings; a string-number text ("③=G", "3 = G") only
// when the part is the score's one fretted part (N4: the string count alone does not say whose string ③ is). The
// instruments are those in force where the text stands
bool Pass::sharedTuningText(Part* self, Fretted kind, int strings, const QString& text, int tick)
      {
      static const QRegularExpression MANDOLIN("mandolin", QRegularExpression::CaseInsensitiveOption);
      static const QRegularExpression BANJO("banjo", QRegularExpression::CaseInsensitiveOption);
      static const QRegularExpression UKE("ukulele|\\buke\\b", QRegularExpression::CaseInsensitiveOption);
      // the word's instrument: mandolin, banjo (5-string and tenor), ukulele (and baritone)
      auto group = [](Fretted k) {
            return k == Fretted::MANDOLIN ? 0 : (k == Fretted::BANJO5 || k == Fretted::TENOR_BANJO) ? 1 : 2; };
      const QRegularExpression& own = group(kind) == 0 ? MANDOLIN : group(kind) == 1 ? BANJO : UKE;
      if (own.match(text).hasMatch())
            return true;
      static const QRegularExpression NUMBERED(QString::fromUtf8("[0-9\u2460-\u2468\u2776-\u277E\u278A-\u2792]\\s*="));
      const bool numbered = NUMBERED.match(text).hasMatch();
      self = self->masterPart();
      for (Part* p : contextParts(_score)) {
            if (pairedTab(p))
                  continue;
            const Family f = familyOf(p, tick);
            if (numbered && p != self && (f == Family::GUITAR || f == Family::FRETTED))
                  return false;
            int other = -1;                     // another kind's string count, -1 none
            if (f == Family::GUITAR)
                  other = GUITAR_STRINGS;
            else if (f == Family::FRETTED) {
                  QString id, name;
                  partIdName(p, tick, &id, &name);
                  if (group(frettedKind(id, partNames(p, tick))) != group(kind))
                        other = expectedStrings(p, tick);
                  }
            if (other == strings)
                  return false;
            }
      return true;
      }

bool Pass::mandolinOrchestra()
      {
      if (_mandolinOrchestra < 0) {
            int mandolins = 0;
            bool family = false;
            for (Part* p : contextParts(_score)) {
                  if (pairedTab(p))
                        continue;           // a TAB partner staff is the same player
                  bool mandolin = false;
                  for (const Stretch& st : stretches(p)) {
                        QString id, name;
                        partIdName(p, st.start(), &id, &name);
                        const QString names = partNames(p, st.start());
                        mandolin |= frettedKind(id, names) == Fretted::MANDOLIN;
                        if (mandolinFamilyName(names) || id.startsWith("pluck.mandola") || id == "pluck.mandolin.octave"
                            || id.startsWith("pluck.mandocello"))
                              family = true;
                        }
                  mandolins += mandolin;
                  }
            _mandolinOrchestra = mandolins >= 2 || family ? 1 : 0;
            }
      return _mandolinOrchestra == 1;
      }

// the tuning texts of a fretted part (staff texts of the part, system texts, frames, the part's names), in order: only
// texts that read as a tuning of one of the part's fretted instruments
const std::vector<Pass::PluckedText>& Pass::pluckedTexts(Part* part)
      {
      auto found = _pluckedTexts.find(part);
      if (found != _pluckedTexts.end())
            return found->second;
      std::vector<PluckedText>& list = _pluckedTexts[part];
      std::set<int> counts;                     // the string counts pluckedTuning reads a text for
      for (const Stretch& st : stretches(part))
            counts.insert(expectedStrings(part, st.start()));
      auto take = [&](int tick, const QString& text, bool shared, bool name) {
            std::vector<std::pair<int, int>> changes;
            ScordaturaText scord;
            bool tuning = !name && scordaturaText(text, &scord);
            for (int n : counts)
                  tuning = tuning || guitarStringText(text, &changes, n);
            if (tuning)
                  list.push_back({ tick, text, shared, name });
            };
      // the names, each instrument's from where it comes in: tuning strings only, no scordatura
      for (const Stretch& st : stretches(part))
            for (const QString& n : nameList(part, st.start()))
                  take(st.from <= 0 ? -1 : st.from, n, false, true);
      for (Segment* s = _score->firstSegment(SegmentType::ChordRest); s; s = s->next1(SegmentType::ChordRest))
            for (Element* e : s->annotations()) {
                  if (!e->isTextBase())
                        continue;
                  if (!e->isSystemText() && (e->track() < part->startTrack() || e->track() >= part->endTrack()))
                        continue;
                  take(s->tick().ticks(), plainText(toTextBase(e)->xmlText()), e->isSystemText(), false);
                  }
      for (MeasureBase* mb = _score->first(); mb; mb = mb->next())
            if (mb->isBox())
                  for (Element* e : mb->el())
                        if (e->isTextBase())
                              take(mb->tick().ticks(), plainText(toTextBase(e)->xmlText()), true, false);
      std::stable_sort(list.begin(), list.end(), [](const PluckedText& a, const PluckedText& b) { return a.tick < b.tick; });
      return list;
      }

Pass::PluckedTuning Pass::pluckedTuning(Part* part, int tick)
      {
      PluckedTuning g;
      const std::vector<PluckedText>& texts = pluckedTexts(part);
      const Instrument* ins = part->instrument(Fraction::fromTicks(tick));
      Part* tabPart = guitarTabPartner(part);
      const Instrument* src = tabPart ? tabPart->instrument(Fraction::fromTicks(tick)) : ins;
      const size_t come = std::upper_bound(texts.begin(), texts.end(), tick,
                                           [](int t, const PluckedText& x) { return t < x.tick; }) - texts.begin();
      const TuningKey key(part, ins, src, come);
      auto known = _pluckedTunings.find(key);
      if (known != _pluckedTunings.end())
            return known->second;
      QString id, name;
      partIdName(part, tick, &id, &name);
      const QString names = partNames(part, tick);
      // the kind and template of the instrument in force (S5: a mandolin changed to a ukulele is a ukulele)
      Fretted kind = frettedKind(id, names);
      if (kind == Fretted::NONE)
            return g;
      const QString tid = kind == Fretted::BARITONE_UKE ? QString("pluck.ukulele.tenor")
                          : frettedTemplates(id).empty() ? frettedDefaultId(kind) : id;
      const std::vector<FrettedTemplate>& ts = frettedTemplates(tid);
      if (ts.empty())
            return g;
      // the String Data (a TAB partner's when the exporter wrote the tuning there), at sounding pitch, physical order
      std::vector<int> data;
      for (const instrString& s : src->stringData()->stringList())
            data.push_back(s.pitch + src->transpose().chromatic);
      // the octave shift that brings the lowest string into template t's window (its lowest string +- 5), -1000 none
      auto shiftInto = [&](const std::vector<int>& v, size_t t) {
            const int low = *std::min_element(v.begin(), v.end());
            const int tlow = *std::min_element(ts[t].strings.begin(), ts[t].strings.end());
            for (int k : { 0, -12, 12, -24, 24 })
                  if (low + k >= tlow - FRETTED_WINDOW && low + k <= tlow + FRETTED_WINDOW)
                        return k;
            return -1000;
            };
      auto shifted = [](std::vector<int> v, int k) {
            for (int& p : v)
                  p += k;
            return v;
            };
      auto equalsTemplate = [&](const std::vector<int>& v, size_t t) {
            if (v.size() != ts[t].strings.size())
                  return false;
            const int k = shiftInto(v, t);
            return k != -1000 && shifted(v, k) == ts[t].strings;
            };
      const int byName = frettedTemplateByName(tid, names);
      int t = byName;
      std::vector<int> strings;
      bool fromTemplate = false;
      if (data.empty()) {
            t = std::max(t, 0);
            strings = ts[t].strings;
            fromTemplate = true;
            }
      else {
            if (t < 0) {
                  for (size_t i = 0; i < ts.size() && t < 0; ++i)
                        if (equalsTemplate(data, i))
                              t = int(i);
                  t = std::max(t, 0);
                  }
            else {
                  // a name word chose the template but the String Data is another template's (an import that took the
                  // first template of the id, e.g. "Baritone Ukulele" with the tenor ukulele's strings): the named one
                  for (size_t i = 0; i < ts.size(); ++i)
                        if (int(i) != t && equalsTemplate(data, i) && !equalsTemplate(data, t)) {
                              strings = ts[t].strings;
                              fromTemplate = true;
                              }
                  }
            if (!fromTemplate) {
                  if (data.size() != ts[t].strings.size())
                        return g;                     // another string count: not this instrument
                  const int k = shiftInto(data, t);
                  if (k == -1000) {
                        g.noRed = true;               // no octave brings it in: the template's tuning, no red, no P4
                        strings = ts[t].strings;
                        }
                  else
                        strings = shifted(data, k);
                  }
            }
      if (kind == Fretted::UKULELE && QString(ts[t].name) == "baritone-ukulele")
            kind = Fretted::BARITONE_UKE;
      g.kind = kind;
      g.templ = t;
      bool other = !fromTemplate && !g.noRed;
      for (size_t i = 0; i < ts.size() && other; ++i)
            if (strings == ts[i].strings)
                  other = false;
      g.stated = (tabPart && !g.noRed) || other;
      StringInstrument base;
      base.name = kind == Fretted::MANDOLIN ? "Mandolin" : kind == Fretted::BANJO5 ? "Banjo" : kind == Fretted::TENOR_BANJO
                  ? "Tenor banjo" : kind == Fretted::BARITONE_UKE ? "Baritone ukulele" : "Ukulele";
      base.fretted = true;
      base.strings.assign(strings.rbegin(), strings.rend());           // string I first
      if (strings != ts[t].strings) {
            QStringList nm;
            for (int p : strings)
                  nm << stringName(p);
            base.tuning = nm.join(" ");
            }
      g.in = base;
      // the tuning texts (staff texts of the part, system texts, frames, the part's names), in order
      const int n = int(base.strings.size());
      const Stretch now = stretchAt(part, tick);
      for (const PluckedText& tx : texts) {
            if (tx.tick > tick)
                  break;
            if (tx.tick < now.from)
                  continue;                     // it tuned the instrument before the change
            // a system text or a frame's (S4, the critic's review 2026-12-23: a ukulele's "Tuning: G C E A" subtitle
            // retuned a mandolin): only when it names this instrument or no other fretted kind has this string count
            if (tx.shared && !sharedTuningText(part, kind, n, tx.text, tx.tick))
                  continue;
            std::vector<std::pair<int, int>> changes;
            ScordaturaText scord;
            if (guitarStringText(tx.text, &changes, n))
                  g.in = retuneGuitarStrings(g.in, changes, &base);
            else if (!tx.name && scordaturaText(tx.text, &scord)) {
                  if (scord.reset) {
                        g.in = base;
                        g.pairsApart = false;
                        }
                  else if (int(scord.strings.size()) == n) {
                        g.in = retune(base, scord);
                        g.pairsApart = false;
                        }
                  else if (kind == Fretted::MANDOLIN && int(scord.strings.size()) == 2 * n) {
                        // the pairs of a course tuned apart (Sevsay p. 227): eight strings
                        StringInstrument doubled = base;
                        doubled.strings.clear();
                        for (int p : base.strings) {
                              doubled.strings.push_back(p);
                              doubled.strings.push_back(p);
                              }
                        g.in = retune(doubled, scord);
                        g.pairsApart = true;
                        }
                  else
                        continue;
                  }
            else
                  continue;
            g.stated = true;
            }
      g.settled = !g.noRed;
      _pluckedTunings[key] = g;
      return g;
      }

void Pass::checkPlucked(Part* part, const QString& staffName)
      {
      static const QString ONE = "one note per course / string (derived)";
      struct Held { PartNote pn; int end; };
      std::vector<Held> held;
      std::set<const Note*> heldReported;
      std::map<int, int> highRun;               // P4: per track, the high note of the run in progress
      std::map<int, int> trackEnd;              // per track, the tick its last struck note ended
      // P2 / P3: one row per run of moments with the same pitches, the same verdict and reason (the critic's review,
      // 2026-12-23: banjo strumming gave a row per chord); a moment without the row, or a silence of a measure or
      // longer, ends it. Every note keeps its mark
      struct Run {
            int count { 0 }, first { 0 }, last { 0 }, lastEnd { 0 }, track { 0 }, grace { -1 };
            bool red { false };
            QString reason, names;
            std::set<int> pitches;
            };
      std::map<QString, Run> runs;
      auto flush = [&](const QString& kind) {
            Run& run = runs[kind];
            if (!run.count)
                  return;
            const int bars = barOf(run.last) - barOf(run.first) + 1;
            QString reason = run.reason;
            if (run.count > 1)
                  reason += QString(" (%1 times in %2 bar%3 from bar %4)").arg(run.count).arg(bars).arg(bars == 1 ? "" : "s")
                                  .arg(barOf(run.first));
            addRow(run.first, run.last, run.track, staffName, kind, run.red ? "impossible" : "risky", reason,
                   run.names + (run.count > 1 ? QString(" ") + QChar(0x2026) : QString()));
            _res.rows.back().grace = run.grace;
            if (run.red)
                  _res.impossible++;
            else
                  countLast();
            run = Run();
            };
      auto runRow = [&](const PartMoment& m, std::vector<const PartNote*> on, const QString& kind, bool red,
                        const QString& reason) {
            if (on.empty())
                  return;
            std::stable_sort(on.begin(), on.end(), [](const PartNote* a, const PartNote* b) { return fretPitch(a->note) < fretPitch(b->note); });
            std::set<int> pitches;
            QStringList names;
            int end = m.tick;
            for (const PartNote* pn : on) {
                  pitches.insert(fretPitch(pn->note));
                  const QString nm = tpcName(pn->note->tpc1(), fretPitch(pn->note));
                  if (!names.contains(nm))
                        names << nm;
                  if (red)
                        mark(pn->note, PlayMark::IMPOSSIBLE);
                  else
                        warnNote(pn->note, kind);
                  end = std::max(end, pn->end);
                  }
            Run& run = runs[kind];
            if (run.count) {
                  const Measure* sm = _score->tick2measure(Fraction::fromTicks(run.lastEnd));
                  const bool gap = sm && m.tick - run.lastEnd >= sm->ticks().ticks();
                  if (gap || run.pitches != pitches || run.red != red || run.reason != reason)
                        flush(kind);
                  }
            if (!run.count) {
                  run.first = m.tick;
                  run.track = on.front()->chord->track();
                  run.grace = on.front()->grace;
                  run.red = red;
                  run.reason = reason;
                  run.names = names.join(" + ");
                  run.pitches = pitches;
                  }
            run.last = m.tick;
            run.lastEnd = std::max(run.lastEnd, end);
            ++run.count;
            };
      const QString names = partNames(part, _span.start());
      static const QRegularExpression FIVE("\\b(5|five)[\\s-]*string", QRegularExpression::CaseInsensitiveOption);
      const bool namedFive = FIVE.match(names).hasMatch();
      const StateList nonDiv = staffTexts(part->staff(0)->idx()).nonDiv;
      // P6: a pick in force, from the part's staff texts
      StateList pick;
      for (Segment* s = _score->firstSegment(SegmentType::ChordRest); s; s = s->next1(SegmentType::ChordRest))
            for (Element* e : s->annotations()) {
                  if (!e->isStaffText() || e->track() < part->startTrack() || e->track() >= part->endTrack())
                        continue;
                  const int k = pickText(plainText(toTextBase(e)->xmlText()));
                  if (k)
                        pick.changes.push_back({ s->tick().ticks(), k > 0 ? 1 : 0 });
                  }
      const std::vector<PartMoment> moments = partMoments(part);
      for (const PartMoment& m : moments) {
            held.erase(std::remove_if(held.begin(), held.end(), [&](const Held& h) { return h.end <= m.tick; }), held.end());
            const PluckedTuning pt = pluckedTuning(part, m.tick);
            const StringInstrument& in = pt.in;
            if (!in.valid())
                  continue;
            // a tied continuation keeps its first note's range flags (MuseScore's range colours)
            for (const PartNote& pn : m.notes)
                  if (!pn.attack && pn.note->tieBack()) {
                        const unsigned char b = _res.rangeInside.value(pn.note->firstTiedNote(), 0);
                        if (b)
                              _res.rangeInside[pn.note] |= b;
                        }
            const Fretted kind = pt.kind;
            const bool section = isPluckedSection(names) || (kind == Fretted::MANDOLIN && numberedMandolinName(names) && mandolinOrchestra());
            // the notes struck, without harmonic heads (no harmonic rule in the books for these) and slash notes
            std::set<const Note*> harmonic;
            std::set<const Chord*> chords;
            for (const PartNote& pn : m.notes)
                  chords.insert(pn.chord);
            for (const Chord* c : chords) {
                  bool any = false;
                  std::vector<const Note*> cn;
                  std::vector<HarmonicNote> hl = harmonicNotes(c, &any, &cn);
                  for (size_t i = 0; i < hl.size(); ++i)
                        if (hl[i].diamond || hl[i].circle)
                              harmonic.insert(cn[i]);
                  }
            std::vector<const PartNote*> struck;
            for (const PartNote& pn : m.notes)
                  if (pn.attack && !slashNote(pn.note) && !harmonic.count(pn.note))
                        struck.push_back(&pn);
            if (struck.empty())
                  continue;
            const bool divisible = section && !nonDiv.on(m.tick);
            bool rolled = false;
            std::set<int> pitchSet;
            for (const PartNote* pn : struck) {
                  pitchSet.insert(fretPitch(pn->note));
                  rolled |= pn->chord->arpeggio() != nullptr;
                  }
            const int count = int(pitchSet.size());
            const int nStrings = int(in.strings.size());
            const int lowest = *std::min_element(in.strings.begin(), in.strings.end());
            std::vector<int> physical(in.strings.rbegin(), in.strings.rend());
            const int capo = capoAt(part, m.tick);            // frets, strings and names count from it (fretPitch)
            const QString spell = guitarTuningName(in) + (capo ? QString(", capo %1").arg(capo) : QString());
            // MuseScore's range colours: pluckedRangeBand, the ends P3 / P4 check
            {
                  const RangeBand band = pluckedRangeBand(kind, physical, pt.settled);
                  for (const PartNote* pn : struck) {
                        const int p = fretPitch(pn->note);
                        inRange(pn->note, band.lo >= 0 && p >= band.lo, band.hi >= 0 && p + capo <= band.hi);
                        }
                  }
            // P4's run ends at a rest longer than a measure
            {
                  const Measure* mm = _score->tick2measure(Fraction::fromTicks(m.tick));
                  for (const PartNote* pn : struck) {
                        const int track = pn->chord->track();
                        auto te = trackEnd.find(track);
                        if (te != trackEnd.end() && mm && m.tick - te->second > mm->ticks().ticks())
                              highRun.erase(track);
                        }
                  }

            // P1: more pitches struck than courses / strings (derived: one note per course). A mandolin chord with more
            // than four pitches stays red: the owner's decision, 2026-12-23
            int redLimit = MANDOLIN_COURSES, warnLimit = MANDOLIN_COURSES;
            QString source = "four courses of identical pairs (Blatter p. 288; K&G p. 353; Sevsay p. 226)";
            if (kind == Fretted::MANDOLIN && pt.pairsApart) {
                  redLimit = 2 * MANDOLIN_COURSES;
                  source = "eight strings with the pairs tuned apart; one string of a pair alone is \"quite difficult\" (Sevsay p. 227)";
                  }
            else if (kind == Fretted::BANJO5) {
                  redLimit = namedFive ? FIVE_STRING_BANJO : 1000;
                  warnLimit = namedFive ? FIVE_STRING_BANJO : nStrings;
                  source = namedFive ? QString("five strings (Blatter pp. 290-291)")
                                     : QString("%1 strings in the String Data; banjos have 4 to 9 (Sevsay p. 227), the name "
                                               "does not say 5-string (dark yellow)").arg(nStrings);
                  }
            else if (kind == Fretted::TENOR_BANJO) {
                  redLimit = warnLimit = TENOR_BANJO_STRINGS;
                  source = "four strings (Blatter p. 291)";
                  }
            else if (kind == Fretted::UKULELE || kind == Fretted::BARITONE_UKE) {
                  redLimit = warnLimit = UKULELE_STRINGS;
                  source = "four strings (Blatter p. 289)";
                  }
            const bool tooMany = count > std::min(redLimit, warnLimit);
            if (tooMany) {
                  const bool red = count > redLimit && !rolled && !divisible;
                  momentRow(m, struck, staffName, "pluckedNotes", red,
                            QString("%1 notes struck at once: %2, %3").arg(count).arg(source, ONE)
                            + (rolled ? QString("; a rolled chord can let a note go as it goes (dark yellow)")
                                      : divisible ? QString("; a section may divide them (dark yellow; red under \"non div.\")")
                                                  : QString()));
                  }
            // P3 below the lowest string, P4 above the top
            const bool topOn = frettedTopShipped(kind) && pt.settled;
            const int top = frettedTop(kind, physical) - capo;
            std::vector<const PartNote*> below, above, ordinary;
            std::map<int, int> highNow;
            for (const PartNote* pn : struck) {
                  const int p = fretPitch(pn->note);
                  const int track = pn->chord->track();
                  if (p < lowest)
                        below.push_back(pn);
                  else {
                        ordinary.push_back(pn);
                        if (topOn && p > top) {
                              highNow[track] = std::max(highNow.count(track) ? highNow[track] : 0, p);
                              auto run = highRun.find(track);
                              if (run == highRun.end() || run->second != p)
                                    above.push_back(pn);
                              }
                        }
                  }
            for (const PartNote* pn : struck) {
                  const int track = pn->chord->track();
                  highRun[track] = highNow.count(track) ? highNow[track] : -1;
                  }
            if (below.empty())
                  flush("pluckedLow");
            else if (pt.stated && pt.settled)
                  runRow(m, below, "pluckedLow", true,
                            QString("below the lowest string, %1, of the tuning the score gives (%2): no %3 has this note")
                            .arg(plainName(lowest), spell, kind == Fretted::MANDOLIN ? QString("course") : QString("string")));
            else
                  runRow(m, below, "pluckedLow", false,
                            QString("below %1, the lowest string of %2%3: needs a retuned %4; say so in the String Data or "
                                    "with a tuning text (\"Tuning: %2\")")
                            .arg(plainName(lowest), spell,
                                 !pt.settled ? QString(" (the String Data's octave is unclear)") : QString(" (the score states no tuning)"),
                                 kind == Fretted::MANDOLIN ? QString("course") : QString("string")));
            if (topOn) {
                  QString src;
                  switch (kind) {
                        case Fretted::MANDOLIN: src = "the mandolin's top, A6 in the standard tuning: the highest course + 17 (Sevsay p. 226; Adler p. 104)"; break;
                        case Fretted::BANJO5:
                        case Fretted::TENOR_BANJO: src = "the highest string + a major 9th (Blatter p. 291: each string's range is a major ninth above it; Adler p. 107)"; break;
                        case Fretted::UKULELE: src = "the highest string + an octave (Blatter Ex. 6.29: one octave per string)"; break;
                        default: src = "the highest string + 18 frets (Blatter p. 289: 12 to 18 frets)"; break;
                        }
                  momentRow(m, above, staffName, "pluckedHigh", false, QString("above %1, %2; some instruments go higher").arg(plainName(top), src)
                            + (capo ? QString("; the pitches as fretted from the capo at fret %1").arg(capo) : QString()));
                  }

            bool p2 = false;
            if (!tooMany && !ordinary.empty()) {
                  std::set<int> struckSet;
                  for (const PartNote* pn : ordinary)
                        struckSet.insert(fretPitch(pn->note));
                  std::vector<int> pitches(struckSet.begin(), struckSet.end());
                  GuitarFit fit = fitGuitar(in, pitches, -1, -1, capo);
                  if (pitches.size() >= 2 && !fit.assignable) {
                        // P2: the mandolin red when settled (two pitches on one course, G3 + A3, stay red: the owner's
                        // decision, 2026-12-23); banjo / ukulele red only in a stated tuning (Blatter p. 291:
                        // "over twenty different tunings"; the ukulele's tuning differs between Blatter p. 289 and Sevsay p. 227)
                        const bool tuningKnown = kind == Fretted::MANDOLIN || pt.stated;
                        const bool red = !divisible && !rolled && pt.settled && tuningKnown && !pt.pairsApart;
                        p2 = true;
                        runRow(m, ordinary, "pluckedStrings", red,
                                  QString("these notes cannot each have a %1 of their own in the tuning in force (%2): %3")
                                  .arg(kind == Fretted::MANDOLIN ? QString("course") : QString("string"), spell, ONE)
                                  + (divisible ? QString("; a section may divide them (dark yellow; red under \"non div.\")")
                                     : rolled ? QString("; a rolled chord (dark yellow)")
                                     : !pt.settled ? QString("; the String Data's octave is unclear (dark yellow)")
                                     : !tuningKnown ? QString("; the score states no tuning: needs another tuning or voicing "
                                                              "(dark yellow; Blatter p. 291 gives over twenty tunings)")
                                     : pt.pairsApart ? QString("; the pairs are tuned apart (dark yellow)") : QString()));
                        }
                  else {
                        // held notes that can no longer keep a string: the guitar's let-go rule, a notation row
                        std::vector<const PartNote*> heldOn;
                        std::set<int> all = struckSet;
                        for (const Held& h : held) {
                              const int p = fretPitch(h.pn.note);
                              if (p < lowest || struckSet.count(p))
                                    continue;
                              if (all.insert(p).second)
                                    heldOn.push_back(&h.pn);
                              }
                        if (!heldOn.empty() && !fitGuitar(in, std::vector<int>(all.begin(), all.end()), -1, -1, capo).assignable) {
                              std::stable_sort(heldOn.begin(), heldOn.end(),
                                               [](const PartNote* x, const PartNote* y) { return fretPitch(x->note) < fretPitch(y->note); });
                              const int nh = std::min(int(heldOn.size()), 12);
                              unsigned release = (1u << nh) - 1;
                              bool found = false;
                              for (int k = 1; k <= nh && !found; ++k)
                                    for (unsigned mask = 1; mask < (1u << nh) && !found; ++mask) {
                                          int bits = 0;
                                          for (unsigned x = mask; x; x >>= 1)
                                                bits += int(x & 1u);
                                          if (bits != k)
                                                continue;
                                          std::set<int> rest = struckSet;
                                          for (int i = 0; i < nh; ++i)
                                                if (!(mask & (1u << i)))
                                                      rest.insert(fretPitch(heldOn[i]->note));
                                          if (fitGuitar(in, std::vector<int>(rest.begin(), rest.end()), -1, -1, capo).assignable) {
                                                release = mask;
                                                found = true;
                                                }
                                          }
                              std::vector<const PartNote*> fresh;
                              for (int i = 0; i < nh; ++i)
                                    if ((release & (1u << i)) && heldReported.insert(heldOn[i]->note).second)
                                          fresh.push_back(heldOn[i]);
                              QStringList now;
                              for (int p : struckSet)
                                    now << plainName(p);
                              momentRow(m, fresh, staffName, "pluckedHeld", false,
                                        QString("held from before, it cannot keep a %1 while %2 is struck (%3): written longer "
                                                "than it can ring, players let it go here (a notation habit, not a playing risk)")
                                        .arg(kind == Fretted::MANDOLIN ? QString("course") : QString("string"), now.join(" + "), spell));
                              }
                        // P6: the banjo's string V under a pick (Sevsay p. 227)
                        if (kind == Fretted::BANJO5 && nStrings == FIVE_STRING_BANJO && pick.on(m.tick) && pitches.size() >= 1
                            && !fitGuitar(in, pitches, -1, nStrings - 1, capo).assignable)
                              momentRow(m, ordinary, staffName, "banjoPick", false,
                                        QString("these notes need string V, the short high string, under a pick: \"when it is "
                                                "played with a plectrum, the high g-string cannot be used\" (Sevsay p. 227); a "
                                                "pick can still reach it (dark yellow)"));
                        // P5: the mandolin's stop reach between neighbouring courses (Blatter p. 289: the violin's cautions)
                        if (kind == Fretted::MANDOLIN && mandolinReachShipped() && !pt.pairsApart && pitches.size() >= 2) {
                              MandolinReach r = mandolinReach(in, pitches, capo);
                              if (r.over)
                                    momentRow(m, ordinary, staffName, "mandolinStretch", false,
                                              QString("stopped notes on neighbouring courses %1 frets apart at best, from fret %2 the "
                                                      "violin's hand reaches %3 (Blatter p. 289: chords follow the cautions for the "
                                                      "violin; the violin's reach, Forsyth p. 357, Adler p. 11)")
                                              .arg(fmtReach(r.worst)).arg(r.position).arg(fmtReach(r.allowed)));
                              }
                        }
                  }
            if (!p2)
                  flush("pluckedStrings");
            for (const PartNote* pn : struck) {
                  if (pn->end > m.tick)
                        held.push_back({ *pn, pn->end });
                  trackEnd[pn->chord->track()] = std::max(trackEnd[pn->chord->track()], pn->end);
                  }
            }
      for (auto& r : runs)
            flush(r.first);
      }

//---------------------------------------------------------
//   inspectFamily: a harp's pedals, the timpani's drums, a keyboard hand at the chord
//---------------------------------------------------------

ChordInfo Pass::inspectFamily(Chord* chord, Family f)
      {
      ChordInfo info;
      Chord* main = chord->isGrace() ? toChord(chord->parent()) : chord;
      int tick = main->tick().ticks();
      int sub = 0;
      if (chord->isGrace()) {
            int g = main->graceNotes().indexOf(chord);
            sub = chord->isGraceAfter() ? 1 + g : g - main->graceNotes().size();
            }
      Part* part = chord->part();
      QString staffName = plainText(part->longName()).simplified();
      const QString dash = QString(" ") + QChar(0x2014) + " ";
      QStringList names;
      {
      std::vector<std::pair<int, QString>> ps;
      for (const Note* n : chord->notes())
            ps.push_back({ n->ppitch(), tpcName(n->tpc1(), fretPitch(n)) });
      std::sort(ps.begin(), ps.end());
      for (const auto& p : ps)
            names << p.second;
      }
      info.text = names.join(" + ");
      if (f == Family::ACCORDION)
            return info;                // the notes only: no keyboard strip (the left hand is buttons)
      if (f == Family::GUITAR || f == Family::FRETTED) {
            // the strings and frets of the chord's notes, the assignment with the narrowest hand (G5)
            const StringInstrument in = f == Family::GUITAR ? guitarTuning(part, tick).in : pluckedTuning(part, tick).in;
            std::set<int> ps;
            for (const Note* n : chord->notes())
                  ps.insert(fretPitch(n));
            const int capo = capoAt(part, tick);
            std::vector<int> pitches(ps.begin(), ps.end());
            GuitarFit fit = in.valid() ? fitGuitar(in, pitches, f == Family::GUITAR ? std::max(0, GUITAR_MAX_FRET - capo) : -1, -1, capo) : GuitarFit();
            if (fit.assignable) {
                  QStringList where;
                  for (size_t i = 0; i < pitches.size(); ++i) {
                        const int s = fit.spanAssign[i];
                        const int fret = pitches[i] - in.strings[s];
                        where << plainName(pitches[i]) + QString(" (%1, %2)").arg(roman(s))
                                                                    .arg(fret ? QString("fret %1").arg(fret) : QString("open"));
                        }
                  info.text += "\n" + where.join(" + ");
                  }
            if (!in.tuning.isEmpty())
                  info.text += "\nTuning: " + in.tuning;
            if (capo)
                  info.text += QString("\nCapo at fret %1: strings and frets counted from it").arg(capo);
            return info;
            }

      if (f == Family::HARP) {
            std::vector<HarpPlan> plans = checkHarp(part, staffName);
            const HarpPlan* at = nullptr;
            for (const HarpPlan& p : plans)
                  if (p.tick == tick && p.sub == sub)
                        at = &p;
            if (!at)
                  return info;
            info.kind = ChordInfo::Kind::HARP;
            QStringList left, right, hand;
            for (int i = 0; i < 7; ++i) {
                  int letter = HARP_PEDAL_ORDER[i];
                  info.harp.letter[i] = letter;
                  info.harp.setting[i] = at->setting[letter];
                  info.harp.changed[i] = at->changed[letter];
                  if (at->changed[letter])
                        (harpLeftFoot(letter) ? left : right) << letterName(letter, at->setting[letter]);
                  }
            for (int g = 7; g < 9; ++g)
                  if (at->changed[g])
                        hand << letterName(g - 7, at->setting[g]) + "1";
            QStringList ch;
            if (!left.isEmpty())
                  ch << left.join(", ") + " (left foot)";
            if (!right.isEmpty())
                  ch << right.join(", ") + " (right foot)";
            if (!hand.isEmpty())
                  ch << hand.join(", ") + " (by hand)";
            info.text += dash + (ch.isEmpty() ? QString("no pedal change") : "pedal change: " + ch.join(", "));
            return info;
            }

      if (f == Family::TIMPANI) {
            std::vector<PartMoment> moments;
            bool fifth = false;
            TimpaniPlan plan = checkTimpani(part, staffName, &moments, &fifth);
            int mi = -1;
            for (size_t i = 0; i < moments.size(); ++i)
                  if (moments[i].tick < tick || (moments[i].tick == tick && moments[i].sub <= sub))
                        mi = int(i);
            if (mi < 0)
                  return info;
            info.kind = ChordInfo::Kind::TIMPANI;
            const std::vector<TimpaniDrum> drums = timpaniDrums(fifth);
            std::map<int, QString> spelled;
            for (const PartMoment& m : moments)
                  for (const PartNote& pn : m.notes)
                        if (!spelled.count(pn.note->ppitch()))
                              spelled[pn.note->ppitch()] = tpcName(pn.note->tpc1(), pn.note->ppitch());
            auto nameOf = [&](int p) { return spelled.count(p) ? spelled[p] : plainName(p); };
            QStringList on;
            bool here = moments[mi].tick == tick && moments[mi].sub == sub;
            for (int d = 0; d < int(drums.size()); ++d) {
                  TimpaniDrumInfo di;
                  di.size = drums[d].size;
                  di.lo = drums[d].lo;
                  di.hi = drums[d].hi;
                  di.range = plainName(di.lo) + QChar(0x2013) + plainName(di.hi);
                  di.pitch = plan.tuning[mi][d];
                  if (di.pitch >= 0)
                        di.name = nameOf(di.pitch);
                  if (here)
                        for (const TimpaniNotePlan& n : plan.moments[mi])
                              if (n.drum == d) {
                                    di.playing = true;
                                    di.retunedHere = n.from >= 0;
                                    on << nameOf(n.pitch) + " on the " + di.size;
                                    }
                  for (size_t k = mi + 1; k < plan.moments.size() && !di.hasNext; ++k)
                        for (const TimpaniNotePlan& n : plan.moments[k])
                              if (n.drum == d && n.from >= 0) {
                                    di.hasNext = true;
                                    di.nextFrom = nameOf(n.from);
                                    di.nextTo = nameOf(n.pitch);
                                    di.nextSeconds = n.seconds;
                                    di.nextBar = barOf(moments[k].tick);
                                    di.nextShort = n.problem == TimpaniNotePlan::Problem::RETUNE;
                                    }
                  info.drums.push_back(di);
                  }
            if (!on.isEmpty())
                  info.text += dash + on.join(", ");
            return info;
            }

      // KEYBOARD: the hand the chord is shown in, everything it strikes at this tick
      int hand = chord->vStaffIdx() - part->staff(0)->idx();
      if (hand < 0 || hand > 1 || chord->isGrace())
            return info;
      PartMoment at;
      for (const PartMoment& m : partMoments(part))
            if (m.tick == tick && m.sub == 0)
                  at = m;
      std::vector<std::pair<int, QString>> ps;
      for (const PartNote& pn : at.notes)
            if (pn.hand == hand)
                  ps.push_back({ pn.note->ppitch(), tpcName(pn.note->tpc1(), pn.note->ppitch()) });
      std::sort(ps.begin(), ps.end());
      ps.erase(std::unique(ps.begin(), ps.end()), ps.end());
      if (ps.empty())
            return info;
      info.kind = ChordInfo::Kind::KEYBOARD;
      info.hand.right = hand == 0;
      info.hand.arpeggio = arpeggioOver(at, hand);
      QStringList hn;
      for (const auto& p : ps) {
            info.hand.pitches.push_back(p.first);
            info.hand.names << p.second;
            hn << p.second;
            }
      int span = ps.back().first - ps.front().first;
      QString t = QString(hand == 0 ? "Right hand: " : "Left hand: ") + hn.join(" ");
      if (ps.size() > 1) {
            t += dash + QString("spans %1 (%2 semitones)").arg(spanPhrase(span)).arg(span);
            // the widest gap belongs at the thumb: lowest in the right hand, highest in the left (Blatter p. 244)
            int wi = 0, wg = -1;
            for (size_t k = 0; k + 1 < ps.size(); ++k)
                  if (ps[k + 1].first - ps[k].first > wg) {
                        wg = ps[k + 1].first - ps[k].first;
                        wi = int(k);
                        }
            t += "\nWidest gap " + ps[wi].second + QChar(0x2013) + ps[wi + 1].second + ": it goes at the thumb, "
                 + (hand == 0 ? "lowest in the right hand" : "highest in the left hand");
            }
      if (info.hand.arpeggio)
            t += " (arpeggiated)";
      info.text = t;
      return info;
      }

//---------------------------------------------------------
//   Brass: trombone slide positions (B4-B6) and valve fingerings, the owner's approved spec,
//   diagrams-spec-brass.md (2026-10-08). The lists are Blatter's charts (playabilitybrass.h),
//   derived outside them (playabilityrules.cpp).
//---------------------------------------------------------

// the brass instrument in force at a tick, with the attachments and valves the part names for it: the names of the part's
// instruments of that type (one it comes back to is the same trombone), or a text on its staves while one is in force
BrassPart Pass::brassPart(Part* part, int tick) const
      {
      BrassPart bp;
      auto typeAt = [&](int t) {          // a piccolo trumpet's valves are not the trumpet's
            QString id, name;
            partIdName(part, t, &id, &name);
            return std::make_pair(brassType(id, name), isPiccoloTrumpet(id, name));
            };
      const auto type = typeAt(tick);
      bp.type = type.first;
      bp.piccolo = type.second;
      QStringList texts;
      const std::vector<Stretch> all = stretches(part);
      for (const Stretch& st : all) {
            if (all.size() > 1 && typeAt(st.start()) != type)
                  continue;
            texts << nameList(part, st.start());
            for (const StaffName& sn : st.in->longNames())
                  texts << plainText(sn.name());
            }
      int st0 = part->staff(0)->idx();
      for (Segment* s = _score->firstSegment(SegmentType::ChordRest); s; s = s->next1(SegmentType::ChordRest))
            for (Element* e : s->annotations())
                  if (e->isTextBase() && e->staffIdx() >= st0 && e->staffIdx() < st0 + part->nstaves()
                      && (all.size() == 1 || typeAt(s->tick().ticks()) == type))
                        texts << plainText(toTextBase(e)->xmlText());
      for (const QString& t : texts) {
            bp.attachments |= brassAttachments(t);
            bp.noAttachment |= brassNoAttachment(t);
            if (!bp.valves)
                  bp.valves = brassValveText(t);
            }
      bp.valvesStated = bp.valves > 0;
      bp.noAttachment &= !bp.attachments;            // a text elsewhere names one: some of the part has it
      if (!bp.valves)
            bp.valves = bp.piccolo ? 4 : brassValves(bp.type);      // piccolo: usually four (Kennan & Grantham p. 350)
      return bp;
      }

std::vector<BrassEntry> Pass::noteEntries(const BrassPart& bp, const Note* n) const
      {
      int tc = n->part()->instrument(n->tick())->transpose().chromatic;
      return brassEntries(bp.type, bp.attachments, bp.valves, brassChartPitch(bp.type, n->ppitch(), tc));
      }

// the first entry a player takes: the chart's first that is no extra and playable, or -1
static int standardEntry(const std::vector<BrassEntry>& es)
      {
      for (size_t i = 0; i < es.size(); ++i)
            if (!es[i].extra && es[i].playable)
                  return int(i);
      return -1;
      }

static QString chartNoteName(const BrassPart& bp, const Note* n)
      {
      QString nm = tpcName(n->tpc1(), n->ppitch());
      int tc = n->part()->instrument(n->tick())->transpose().chromatic;
      int w = brassChartPitch(bp.type, n->ppitch(), tc);
      if (w != n->ppitch())
            nm += " (written " + plainName(w) + ")";
      return nm;
      }

//---------------------------------------------------------
//   checkBrass
//    B6: a note with no position or fingering the instrument has is red: outside every list, in
//    a gap of the chart, or needing a valve it lacks; dark yellow where a book has instruments or
//    players that reach it (brassCaution), the tenor's B1-E♭2 among them (the owner, 2026-12-24)
//    unless the part says it has no F attachment.
//    B5 (trombones): a glissando whose notes share no partial (Blatter p. 471), wider than a tritone
//    (Adler p. 347) or on the pedal partial is dark yellow (the owner, 2026-12-24; the first two red
//    before). B4 (no true legato) is information: the panel shows it.
//---------------------------------------------------------

void Pass::checkBrass(Part* part, const QString& staffName)
      {
      const BrassPart bp = brassPart(part, _span.start());
      if (bp.type == Brass::NONE)
            return;
      const bool slide = isTrombone(bp.type);
      const QString kind = slide ? "slide" : "valves";
      for (const PartMoment& m : partMoments(part)) {
            // MuseScore's range colours: a low note the positions or fingerings have (T1's band ends higher, e.g. the E♭
            // tuba's B0-A0)
            for (const PartNote& pn : m.notes) {
                  std::vector<BrassEntry> es = noteEntries(bp, pn.note);
                  if (standardEntry(es) >= 0)
                        inRange(pn.note, true, false);
                  if (!pn.attack)
                        continue;
                  QString nm = chartNoteName(bp, pn.note);
                  const int tc = part->instrument(pn.note->tick())->transpose().chromatic;
                  const QString caution = brassCaution(bp.type, bp.piccolo, bp.valvesStated, brassChartPitch(bp.type, pn.note->ppitch(), tc), es,
                                                       bp.noAttachment);
                  if (!caution.isEmpty())
                        momentRow(m, { &pn }, staffName, kind, false, nm + ": " + caution);
                  else if (standardEntry(es) < 0) {
                        bool extra = false;
                        int need = 0;                 // the fewest valves an entry needs
                        for (const BrassEntry& e : es) {
                              extra |= e.extra;
                              if (!e.playable) {
                                    int hi = (e.mask & 0x10) ? 5 : 4;
                                    need = need ? std::min(need, hi) : hi;
                                    }
                              }
                        QString r;
                        if (slide && extra)
                              r = "no slide position for " + nm + " without an F attachment";
                        else if (slide)
                              r = "no slide position for " + nm + " on the " + brassName(bp.type);
                        else if (need)
                              r = nm + QString(" needs a %1th valve (the %2 has %3)").arg(need).arg(brassName(bp.type)).arg(bp.valves);
                        else
                              r = "no fingering for " + nm + " on the " + brassName(bp.type);
                        momentRow(m, { &pn }, staffName, kind, true, r);
                        }
                  // B5: slide glissandos starting here
                  if (!slide)
                        continue;
                  for (Spanner* sp : pn.note->spannerFor()) {
                        if (!sp->isGlissando() || !sp->endElement() || !sp->endElement()->isNote())
                              continue;
                        const Note* to = toNote(sp->endElement());
                        QString why;
                        int v = slideGlissando(bp.type, bp.attachments, pn.note->ppitch(), to->ppitch(), &why);
                        if (v)
                              momentRow(m, { &pn }, staffName, "glissando", false,
                                        why + " (" + nm + QChar(0x2013) + tpcName(to->tpc1(), to->ppitch()) + ")");
                        }
                  }
            }
      }

//---------------------------------------------------------
//   inspectBrass: the selected chord's top note, every position or fingering with its labels;
//   a trombone's travel from the previous note and B4's "no true legato"
//---------------------------------------------------------

static const Note* topNote(const Chord* c)
      {
      const Note* t = nullptr;
      for (const Note* n : c->notes())
            if (!t || n->ppitch() > t->ppitch())
                  t = n;
      return t;
      }

ChordInfo Pass::inspectBrass(Chord* chord)
      {
      ChordInfo info;
      Part* part = chord->part();
      const BrassPart bp = brassPart(part, _span.start());
      const Note* n = topNote(chord);
      if (bp.type == Brass::NONE || !n)
            return info;
      const bool slide = isTrombone(bp.type);
      const QString dash = QString(" ") + QChar(0x2014) + " ";
      std::vector<BrassEntry> es = noteEntries(bp, n);
      BrassInfo& b = info.brass;
      b.instrument = brassName(bp.type);
      b.note = chartNoteName(bp, n);
      b.valves = slide ? 0 : bp.valves;
      b.horn = bp.type == Brass::HORN;
      int std0 = standardEntry(es);
      for (size_t i = 0; i < es.size(); ++i) {
            const BrassEntry& e = es[i];
            BrassEntryInfo bi;
            bi.name = e.name;
            bi.side = e.side;
            bi.position = e.position;
            bi.raised = e.raised;
            bi.slot = e.slot();
            bi.mask = e.mask;
            bi.standard = int(i) == std0;
            bi.extra = e.extra;
            bi.playable = e.playable;
            bi.labels = e.labels;
            b.entries.push_back(bi);
            }
      if (b.horn)                               // the B♭ side's first choice too: the player chooses
            for (BrassEntryInfo& bi : b.entries)
                  if (bi.mask & HORN_THUMB) {
                        bi.standard = bi.playable;
                        break;
                        }
      info.kind = slide ? ChordInfo::Kind::SLIDE : ChordInfo::Kind::VALVES;

      QStringList list;
      for (const BrassEntryInfo& bi : b.entries) {
            QString p = bi.labels.isEmpty() ? bi.name : bi.name + " (" + bi.labels.first() + ")";
            if (bi.extra)
                  p += " [extra]";
            list << p;
            }
      QString t = b.note + dash + b.instrument + ": " + (list.isEmpty() ? QString("none") : list.join(", "));
      const QString caution = brassCaution(bp.type, bp.piccolo, bp.valvesStated,
                                           brassChartPitch(bp.type, n->ppitch(), part->instrument(n->tick())->transpose().chromatic), es, bp.noAttachment);
      b.caution = !caution.isEmpty();
      if (b.caution)
            t += dash + caution;
      else if (std0 < 0)
            t += dash + "no " + (slide ? "position" : "fingering") + " the instrument has";

      // the previous note in the voice: the slide's travel, and B4
      if (slide && std0 >= 0) {
            Chord* main = chord->isGrace() ? toChord(chord->parent()) : chord;
            const Chord* prev = nullptr;
            for (Segment* s = main->segment()->prev1(SegmentType::ChordRest); s && !prev && _span.has(s->tick()); s = s->prev1(SegmentType::ChordRest)) {
                  Element* e = s->element(main->track());
                  if (e && e->isChord())
                        prev = toChord(e);
                  }
            const Note* pnote = prev ? topNote(prev) : nullptr;
            std::vector<BrassEntry> pe = pnote ? noteEntries(bp, pnote) : std::vector<BrassEntry>();
            int ps = standardEntry(pe);
            if (ps >= 0) {
                  b.hasPrevious = true;
                  b.previousSlot = pe[ps].slot();
                  b.previousName = pe[ps].name;
                  int t0 = prev->tick().ticks(), t1 = main->tick().ticks();
                  bool slurred = false;
                  if (_slurs.empty())
                        collectSpanners();          // the panel's own pass has not walked the spanners
                  auto sl = _slurs.find(main->track());
                  if (sl != _slurs.end())
                        for (const auto& r : sl->second)
                              if (r.first <= t0 && r.second >= t1)
                                    slurred = true;
                  int dp = n->ppitch() - pnote->ppitch();
                  double ds = es[std0].slot() - b.previousSlot;
                  // slide in (toward I) raises the pitch (Adler p. 342)
                  b.noTrueLegato = slurred && dp != 0 && std::fabs(ds) > 1e-9 && ((dp > 0) == (ds < 0));
                  t += "\nFrom " + b.previousName + " to " + es[std0].name;
                  if (b.noTrueLegato)
                        t += dash + "slurred with the slide moving with the pitch: no true legato";
                  }
            }
      info.text = t;
      return info;
      }

void Pass::run()
      {
      for (Measure* m = _score->firstMeasure(); m; m = m->nextMeasure())
            _barStarts.push_back({ m->tick(), m->no() + 1 });
      collectSpanners();

      for (int st = 0; st < _score->nstaves(); ++st) {
            Staff* staff = _score->staff(st);
            Part* part = staff->part();
            QString staffName = plainText(part->longName()).simplified();
            if (staffName.isEmpty())
                  staffName = plainText(part->partName()).simplified();
            if (staffName.isEmpty())
                  staffName = QString("staff %1").arg(st + 1);

            for (const OrganRegion& region : organRegions(part)) {
                  if (region.organ)
                        continue;                           // an organ part (a split "Pedal" with a cello id, S1, N7): no bowed checks
                  _span = region.span;
                  bool anyString = false;
                  for (auto i = part->instruments()->begin(); i != part->instruments()->end(); ++i)
                        if (_span.has(Fraction::fromTicks(i->first)) && instrumentAt(part, Fraction::fromTicks(i->first)).valid())
                              anyString = true;
                  if (!anyString)
                        continue;                           // never a bowed string staff
                  StaffTexts tx = staffTexts(st);
                  Walked walked[VOICES];
                  for (int v = 0; v < VOICES; ++v) {
                        int track = st * VOICES + v;
                        for (Segment* s = firstCR(); s; s = nextCR(s)) {
                              Element* e = s->element(track);
                              if (!e || !e->isChord())
                                    continue;
                              Chord* c = toChord(e);
                              Fraction tick = s->tick();
                              walked[v].ticks.push_back(tick.ticks());
                              walked[v].chords.push_back(c);
                              const StringInstrument in = tunedAt(part, tick, tx);
                              if (!in.valid())
                                    continue;               // a non-string instrument here
                              int fifths = int(staff->key(tick));
                              bool divOn = tx.div.on(tick.ticks());
                              bool div = divOn && in.section;            // one player cannot divide: checked as a multiple stop,
                              bool divSingle = divOn && !in.section;     // capped at dark yellow (the part may really be a section)
                              int noRed = divSingle ? 1 : (in.section && !divOn && !tx.nonDiv.on(tick.ticks())) ? 2 : 0;
                              const QVector<Chord*>& graces = c->graceNotes();
                              // MuseScore's range colours: the lowest string as tuned is the checker's low limit (S1's
                              // "below the lowest string"); the strings have none at the top
                              const int lowest = *std::min_element(in.strings.begin(), in.strings.end());
                              for (const Chord* ch : graces)
                                    for (const Note* n : ch->notes())
                                          inRange(n, n->ppitch() >= lowest, false);
                              for (const Note* n : c->notes())
                                    inRange(n, n->ppitch() >= lowest, false);
                              for (int g = 0; g < graces.size(); ++g)
                                    handle(graces[g], g, staffName, in, div, fifths, noRed);
                              handle(c, -1, staffName, in, div, fifths, noRed);
                              }
                        }
                  checkSlurs(st, part, staffName, tx, walked);
                  checkTremolos(st, part, staffName, tx, walked);
                  }
            _span = Stretch();
            }
      // the checks of the instrument in force: once per stretch of the part
      for (Part* part : _score->parts()) {
            QString staffName = plainText(part->longName()).simplified();
            if (staffName.isEmpty())
                  staffName = plainText(part->partName()).simplified();
            for (const Stretch& stretch : stretches(part)) {
                  _span = stretch;
                  const Family f = familyOf(part, _span.start());
                  if (f == Family::NONE)
                        continue;
                  if (f == Family::HARP)
                        checkHarp(part, staffName);
                  else if (f == Family::TIMPANI)
                        checkTimpani(part, staffName, nullptr, nullptr);
                  else if (f == Family::BRASS)
                        checkBrass(part, staffName);
                  else if (f == Family::ACCORDION)
                        checkAccordion(part, staffName);
                  else if (f == Family::GUITAR) {
                        if (!pairedTab(part))
                              checkGuitar(part, staffName);
                        }
                  else if (f == Family::FRETTED) {
                        if (!pairedTab(part))
                              checkPlucked(part, staffName);
                        }
                  else if (f == Family::ORGAN || familyOf(part, 0) == Family::ORGAN)
                        checkOrgan(part, staffName);  // a keyboard an organ part changes to: its pedal staff stays the feet's (N1)
                  else
                        checkKeyboard(part, staffName);
                  }
            _span = Stretch();
            }
      for (Part* part : _score->parts()) {
            QString staffName = plainText(part->longName()).simplified();
            if (staffName.isEmpty())
                  staffName = plainText(part->partName()).simplified();
            const std::vector<Stretch> all = stretches(part);
            // an organ part (S1, the critic's review 2026-12-23: a split "Pedal" part exported with a tuba id got the
            // tuba's red): none of the checks chosen by a wind, brass, bowed, mallet or voice id
            const std::vector<OrganRegion> regions = organRegions(part);
            auto perRegion = [&](const std::function<void()>& check) {
                  for (const OrganRegion& r : regions)
                        if (!r.organ) {
                              _span = r.span;
                              check();
                              }
                  _span = Stretch();
                  };
            // inside a region: once per stretch
            auto perStretch = [&](const std::function<void()>& check) {
                  const Stretch region = _span;
                  for (const Stretch& st : all)
                        if (st.start() >= region.from && st.start() < region.to) {
                              _span = st;
                              check();
                              }
                  _span = region;
                  };
            perStretch([&]() { rangeBands(part); });
            perRegion([&]() {
                  checkWindDynamics(part, staffName);
                  checkWindTrills(part, staffName);
                  perStretch([&]() {
                        checkBrassTrills(part, staffName);
                        checkChimes(part, staffName);
                        });
                  });
            checkLedgerLines(part, staffName);
            checkTechniqueCancels(part, staffName);       // N5: kept on organ parts (senza vibrato, teal)
            perRegion([&]() {
                  checkWindDivisi(part, staffName);
                  checkFlutterTies(part, staffName);
                  checkSharedAccidentals(part, staffName);
                  checkStoppedHorn(part, staffName);
                  checkLeftHandPizz(part, staffName);
                  perStretch([&]() { checkTimpaniGliss(part, staffName); });
                  checkDoubleReedFlutter(part, staffName);
                  perStretch([&]() { checkMalletChords(part, staffName); });
                  checkClarinetKey(part, staffName);
                  checkStringGliss(part, staffName);
                  perStretch([&]() {
                        checkVocalNotation(part, staffName);
                        checkVocalTessitura(part, staffName);
                        checkChoirRange(part, staffName);
                        });
                  checkRecorder(part, staffName);
                  });
            checkClefs(part, staffName);
            perRegion([&]() { checkSlurRepeats(part, staffName); });
            }
      checkTempoMarks();
      for (int st = 0; st < _score->nstaves(); ++st) {
            Part* part = _score->staff(st)->part();
            QString staffName = plainText(part->longName()).simplified();
            if (staffName.isEmpty())
                  staffName = plainText(part->partName()).simplified();
            if (staffName.isEmpty())
                  staffName = QString("staff %1").arg(st + 1);
            checkEntrance(st, staffName);
            for (const OrganRegion& region : organRegions(part))
                  if (!region.organ) {
                        _span = region.span;
                        checkBrassEntries(st, staffName);
                        }
            _span = Stretch();
            }
      for (PlayabilityRow& r : _res.rows)
            r.staffShort = shortStaffName(_score->staff(r.track / VOICES)->part(), r.staff, r.tick);
      // the counts are the panel's: every row once, by its verdict, whichever check added it
      _res.impossible = _res.outOfReach = _res.notation = 0;
      for (const PlayabilityRow& r : _res.rows)
            ++(r.error() ? _res.impossible : r.notation() ? _res.notation : _res.outOfReach);
      }

//---------------------------------------------------------
//   checkEntrance
//    the first sounding note of a staff with no dynamic in force there (a hairpin alone is none;
//    the same dynamics as levelAt reads; a dynamic on any staff of the part counts): Kennan & Grantham
//    p. 31 (a dynamic must be marked below each staff), p. 369. One row per staff, risky; the note's chord, grace notes included.
//---------------------------------------------------------

void Pass::checkEntrance(int st, const QString& staffName)
      {
      Chord* first = nullptr;
      for (Segment* s = _score->firstSegment(SegmentType::ChordRest); s && !first; s = s->next1(SegmentType::ChordRest))
            for (int v = 0; v < VOICES && !first; ++v) {
                  Element* e = s->element(st * VOICES + v);
                  if (e && e->isChord() && !toChord(e)->notes().empty())
                        first = toChord(e);
                  }
      if (!first)
            return;
      int tick = first->tick().ticks();
      // one dynamic covers the whole part: a grand staff's other staff counts
      Part* part = _score->staff(st)->part();
      for (int si = 0; si < part->nstaves(); ++si)
            if (staffTexts(part->staff(si)->idx()).dyn.index(tick) >= 0)
                  return;
      QStringList names;
      auto take = [&](Chord* c) {
            for (Note* n : c->notes()) {
                  warnNote(n, "firstDynamic");
                  QString nm = tpcName(n->tpc1(), n->ppitch());
                  if (!names.contains(nm))
                        names << nm;
                  }
            };
      for (Chord* g : first->graceNotes())
            take(g);
      take(first);
      addRow(tick, tick, first->track(), staffName, "firstDynamic", "risky",
             "no dynamic marked at the first entrance (solo and section) (Kennan & Grantham p. 31)", names.join(" + "));
      countLast();
      }

//---------------------------------------------------------
//   inspect
//    one chord, described for the panel by exactly the rules of the pass, so the readout cannot
//    disagree with the colours on the score
//---------------------------------------------------------

ChordInfo Pass::inspect(Chord* chord)
      {
      ChordInfo info = inspectBody(chord);
      _span = Stretch();
      if (!chord || chord->notes().empty())
            return info;
      Chord* main = chord->isGrace() ? toChord(chord->parent()) : chord;
      int tick = main->tick().ticks();
      QString id = windAt(chord->part(), tick);
      auto wd = windData().find(id);
      if (wd == windData().end()) {
            brassTrillNotes(chord, info);       // B8: the contrabass trombone has no wind data
            return info;
            }
      collectSpanners();
      std::vector<Note*> notes(chord->notes().begin(), chord->notes().end());
      std::stable_sort(notes.begin(), notes.end(), [](const Note* a, const Note* b) { return a->ppitch() < b->ppitch(); });
      const int wtr = writtenTranspose(chord->part(), tick, id, wd->second.tr);
      for (const Note* n : notes) {
            double level = windLevel(n, tick);
            for (const WindDynRule& r : windDynRules())
                  if (windRuleHits(r, id, wtr, n->ppitch(), level))
                        info.windNotes << tpcName(n->tpc1(), n->ppitch()) + ": " + r.text + " (" + r.source + ")";
            }
      // W5: the chord's trills and the two-note tremolo it is part of, every rule (panel notes too)
      for (const WindTrillEvent& e : windTrillEvents(chord, true))
            for (const auto& hit : windTrillRulesFor(id, wtr, e))
                  info.windNotes << e.name + ": " + hit.second;
      // B3: the chord's entrance and the leaps reaching it, every rule (panel notes too)
      for (const BrassEntryEvent& e : brassEntryEvents(chord->staffIdx()))
            if (e.chord == chord)
                  for (const BrassEntryRule& r : brassEntryRules()) {
                        std::vector<Note*> on;
                        QString name, msg;
                        if (brassEntryHits(r, e, &on, &name, &msg))
                              info.windNotes << name + ": " + msg;
                        }
      // B8: brass trills and two-note tremolos
      brassTrillNotes(chord, info);
      return info;
      }

ChordInfo Pass::inspectBody(Chord* chord)
      {
      ChordInfo info;
      if (!chord || chord->notes().empty())
            return info;
      Chord* main = chord->isGrace() ? toChord(chord->parent()) : chord;
      Fraction tick = main->tick();
      Staff* staff = chord->staff();
      Part* part = staff->part();
      _span = stretchAt(part, tick.ticks());                // the instrument the chord is played on
      Family family = familyOf(part, tick.ticks());
      if (family == Family::BRASS)
            return inspectBrass(chord);
      if (family != Family::NONE)
            return inspectFamily(chord, family);

      std::vector<SpelledNote> spelled;
      struct Item { int pitch; double sound; bool diamond; bool circle; };
      std::vector<Item> list;
      bool chordCircle = false;
      for (const Articulation* a : chord->articulations())
            if (isHarmonicCircle(a->symId()))
                  chordCircle = true;
      bool anyD = false, anyC = chordCircle;
      const bool anyVisible = std::any_of(chord->notes().begin(), chord->notes().end(), [](const Note* n) { return n->visible(); });
      for (Note* n : chord->notes()) {
            if (anyVisible && !n->visible())
                  continue;               // hidden notes are not checked (handle)
            bool d = n->headGroup() == NoteHead::Group::HEAD_DIAMOND;
            bool c = chordCircle;
            for (const Element* e : n->el())
                  if (e->isSymbol() && isHarmonicCircle(toSymbol(e)->sym()))
                        c = true;
            anyD |= d;
            anyC |= c;
            double cents = microCents(n);
            spelled.push_back({ n->ppitch(), n->tpc1(), cents });
            list.push_back({ n->ppitch(), soundingPitch(n->ppitch(), cents), d, c });
            }
      Spelling sp(spelled, int(staff->key(tick)));

      const StringInstrument in = tunedAt(part, tick, staffTexts(staff->idx()));
      if (!in.valid()) {                  // not a bowed string: name what is selected, low to high
            std::vector<double> ps;
            for (const Item& i : list)
                  ps.push_back(i.sound);
            std::sort(ps.begin(), ps.end());
            QStringList names;
            for (double p : ps)
                  names << sp.name(p);
            info.text = names.join(" + ");
            return info;
            }
      info.bowedString = true;
      info.instrument = in.name;
      info.strings = in.strings;
      for (int s = 0; s < int(in.strings.size()); ++s)
            info.stringNames << stringName(in, s);
      info.tuning = in.tuning;

      if (anyD || anyC) {
            std::vector<HarmonicNote> hl;
            for (const Item& i : list)
                  hl.push_back({ i.pitch, i.diamond, i.circle });
            HarmonicResult h = classifyHarmonic(in, hl, sp);
            if (h.harmonic) {
                  if (h.verdict != HarmonicVerdict::IMPOSSIBLE) {
                        bool atNode = false;
                        QString all = inspectNatural(in, hl, sp, &atNode);     // every string, node and sound
                        if (!all.isEmpty()) {
                              info.text = (h.verdict == HarmonicVerdict::OK ? QString("natural harmonic") : h.reason) + "\n" + all;
                              info.kind = ChordInfo::Kind::HARMONIC;
                              info.atNode = atNode;
                              for (const HarmonicNote& hn : hl) {
                                    HarmonicNoteInfo hi { hn.pitch, sp.name(hn.pitch), {} };
                                    for (const HarmonicOption& o : naturalOptions(in, hn.pitch, atNode)) {
                                          HarmonicOptionInfo oi { o.string, o.partial, o.sounds, sp.name(o.sounds), o.solo, {} };
                                          for (const HarmonicNode& nd : o.nodes)
                                                oi.nodes.push_back({ nd.pitch, sp.name(nd.pitch), nd.num, nd.den, nd.solo });
                                          hi.options.push_back(oi);
                                          }
                                    info.harmonics.push_back(hi);
                                    }
                              return info;
                              }
                        }
                  info.text = h.detail + " " + QChar(0x2014) + " " + (h.verdict == HarmonicVerdict::OK ? QString("valid harmonic") : h.reason);
                  return info;
                  }
            }
      if (list.size() == 1) {
            int o = openStringIndex(in, list[0].sound);
            info.text = sp.name(list[0].sound) + " " + QChar(0x2014) + (o >= 0 ? QString(" open string %1").arg(roman(o)) : QString(" stopped note"));
            return info;
            }
      if (staffTexts(staff->idx()).div.on(tick.ticks())) {
            info.text = QString("%1 notes ").arg(list.size()) + QChar(0x2014) + " div., not checked as a stop";
            return info;
            }
      std::vector<double> pitches;
      for (const Item& i : list)
            pitches.push_back(i.sound);
      std::sort(pitches.begin(), pitches.end(), std::greater<double>());
      QString needs;
      const StringInstrument reach = withBassExtension(in, pitches, !in.section && !chord->arpeggio(), &needs);        // S3b
      const bool extended = !needs.isEmpty();
      StopResult res = analyseStop(reach, pitches);
      info.text = describe(reach, pitches, res, sp) + " " + QChar(0x2014) + " " + (res.verdict == Verdict::PLAYABLE ? QString("playable") : res.reason);
      if (extended)
            info.text += "; needs " + needs;
      if (res.verdict != Verdict::PLAYABLE || extended)
            return info;
      // the fingerboard: a playable stop
      info.kind = ChordInfo::Kind::STOP;
      double lowest = -1;
      for (size_t k = 0; k < pitches.size(); ++k) {
            int s = res.assign[k];
            double off = pitches[k] - in.strings[s];
            info.notes.push_back({ pitches[k], sp.name(pitches[k]), s, off });
            if (off > 0) {
                  info.stopped++;
                  if (lowest < 0 || off < lowest)
                        lowest = off;
                  }
            }
      info.worst = res.worst;
      info.position = lowest < 0 ? 0 : lowest;
      info.reach = reachAt(in, info.position);
      return info;
      }

//---------------------------------------------------------
//   shifts
//    scordatura as fingered (see scordaturaShifts in the header)
//---------------------------------------------------------

// a note's place on the staff counted in diatonic steps, from its pitch and its letter's name
static int stepOf(int pitch, const QString& name)
      {
      static const QString LETTERS = "CDEFGAB";
      int letter = LETTERS.indexOf(name.at(0));
      int alter = name.count('#') - name.count('b');
      int octave = int(std::floor((pitch - alter) / 12.0)) - 1;
      return (octave + 1) * 7 + letter;
      }

// a string number on the note (the Fingering palette's circled number: 1 is string I), or -1
static int stringMark(const Note* n)
      {
      static const QStringList ROMANS = { "I", "II", "III", "IV", "V", "VI", "VII" };
      for (const Element* e : n->el()) {
            if (!e->isFingering() || toTextBase(e)->tid() != Tid::STRING_NUMBER)
                  continue;
            QString t = toTextBase(e)->plainText().trimmed().toUpper();
            bool ok = false;
            int v = t.toInt(&ok);
            if (ok && v >= 1)
                  return v - 1;
            if (ROMANS.contains(t))
                  return ROMANS.indexOf(t);
            }
      return -1;
      }

QHash<const Note*, std::pair<int, int>> Pass::shifts()
      {
      QHash<const Note*, std::pair<int, int>> out;
      static const QStringList ROMANS = { "I", "II", "III", "IV", "V", "VI", "VII" };
      for (int st = 0; st < _score->nstaves(); ++st) {
            Staff* staff = _score->staff(st);
            Part* part = staff->part();
            StaffTexts tx;
            bool texts = false;
            for (int v = 0; v < VOICES; ++v) {
                  int track = st * VOICES + v;
                  for (Segment* s = _score->firstSegment(SegmentType::ChordRest); s; s = s->next1(SegmentType::ChordRest)) {
                        Element* e = s->element(track);
                        if (!e || !e->isChord())
                              continue;
                        Fraction tick = s->tick();
                        StringInstrument standard = standardAt(part, tick);
                        if (!standard.valid())
                              continue;
                        if (!texts) {
                              tx = staffTexts(st);
                              texts = true;
                              }
                        StringInstrument in = tunedAt(part, tick, tx);
                        if (in.strings == standard.strings || in.strings.size() != standard.strings.size())
                              continue;               // not retuned, or no standard to write for
                        // the string named by a "sul" text in force
                        int sul = -1;
                        for (const auto& t : tx.sul) {
                              if (t.first > tick.ticks())
                                    break;
                              sul = -1;
                              if (ROMANS.contains(t.second))
                                    sul = ROMANS.indexOf(t.second);
                              else if (!t.second.isEmpty())
                                    for (int k = 0; k < int(standard.strings.size()); ++k)
                                          if (stringName(standard.strings[k]) == t.second)
                                                sul = k;
                              }
                        auto shiftFor = [&](int s) -> std::pair<int, int> {
                              int chromatic = standard.strings[s] - in.strings[s];
                              QString tunedName = stringName(in, s);
                              int diatonic = stepOf(standard.strings[s], stringName(standard.strings[s])) - stepOf(in.strings[s], tunedName);
                              return { diatonic, chromatic };
                              };
                        std::vector<Chord*> chords(toChord(e)->graceNotes().begin(), toChord(e)->graceNotes().end());
                        chords.push_back(toChord(e));
                        for (Chord* c : chords) {
                              bool harmonic = false;
                              for (const Articulation* a : c->articulations())
                                    harmonic |= isHarmonicCircle(a->symId());
                              std::vector<std::pair<Note*, double>> notes;
                              for (Note* n : c->notes()) {
                                    harmonic |= n->headGroup() == NoteHead::Group::HEAD_DIAMOND;
                                    for (const Element* x : n->el())
                                          harmonic |= x->isSymbol() && isHarmonicCircle(toSymbol(x)->sym());
                                    notes.push_back({ n, soundingPitch(n->ppitch(), microCents(n)) });
                                    }
                              if (harmonic)
                                    continue;
                              // the pass's strings for a chord
                              std::stable_sort(notes.begin(), notes.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
                              std::vector<int> assign(notes.size(), -1);
                              if (notes.size() > 1 && !tx.div.on(tick.ticks())) {
                                    std::vector<double> pitches;
                                    for (const auto& n : notes)
                                          pitches.push_back(n.second);
                                    assign = analyseStop(in, pitches).assign;
                                    assign.resize(notes.size(), -1);
                                    }
                              for (size_t k = 0; k < notes.size(); ++k) {
                                    double sound = notes[k].second;
                                    int s = stringMark(notes[k].first);
                                    if (s < 0 && sul >= 0 && sul < int(in.strings.size()) && sound >= in.strings[sul])
                                          s = sul;
                                    if (s < 0)
                                          s = assign[k];
                                    if (s < 0)                    // the highest string it lies on
                                          for (int i = 0; i < int(in.strings.size()) && s < 0; ++i)
                                                if (sound >= in.strings[i])
                                                      s = i;
                                    if (s < 0 || s >= int(in.strings.size()))
                                          continue;
                                    std::pair<int, int> sh = shiftFor(s);
                                    if (sh.second != 0 || sh.first != 0)
                                          out.insert(notes[k].first, sh);
                                    }
                              }
                        }
                  }
            }
      return out;
      }

QHash<const Note*, std::pair<int, int>> scordaturaShifts(Score* score)
      {
      PlayabilityResult res;
      return Pass(score, res).shifts();
      }

//---------------------------------------------------------
//   shortStaffName
//    MuseScore's short name when the part has one (Vlns., Vc., …), else an abbreviation of the
//    long name; a trailing number ("Violins I", "Violin 2") is kept
//---------------------------------------------------------

QString shortStaffName(const Part* part, const QString& longName, const Fraction& tick)
      {
      static const std::vector<std::pair<QRegularExpression, QString>> ABBR = [] {
            const std::vector<std::pair<const char*, const char*>> list = {
                  { "^violins\\b", "Vlns." }, { "^violin\\b", "Vln." }, { "^violas\\b", "Vlas." }, { "^viola\\b", "Vla." },
                  { "^(violoncellos|violoncelli|cellos|celli)\\b", "Vcs." }, { "^(violoncello|cello)\\b", "Vc." },
                  { "^(contrabasses|double\\s*basses|basses)\\b", "Cbs." }, { "^(contrabass|double\\s*bass)\\b", "Cb." },
                  // winds, for scores whose parts have no short name
                  { "^piccolo\\b", "Picc." }, { "^flutes?\\b", "Fl." }, { "^oboes?\\b", "Ob." }, { "^english horn\\b", "E.H." },
                  { "^bass clarinet\\b", "B. Cl." }, { "^clarinets?\\b", "Cl." }, { "^contrabassoon\\b", "Cbsn." }, { "^bassoons?\\b", "Bsn." },
                  { "^(\\w+) saxophone\\b", "Sax." }, { "^horns?\\b", "Hn." }, { "^trumpets?\\b", "Tpt." },
                  { "^bass trombone\\b", "B. Tbn." }, { "^trombones?\\b", "Tbn." }, { "^tubas?\\b", "Tba." } };
            std::vector<std::pair<QRegularExpression, QString>> out;
            for (const auto& a : list)
                  out.push_back({ QRegularExpression(a.first, QRegularExpression::CaseInsensitiveOption), a.second });
            return out;
            }();
      QString sn = part->shortName(tick);
      if (sn.isEmpty()) {
            const Instrument* in = part->instrument(tick);
            if (!in->shortNames().isEmpty())
                  sn = in->shortNames().front().name();
            }
      if (!sn.isEmpty())
            return sn;
      for (const auto& a : ABBR) {
            QRegularExpressionMatch m = a.first.match(longName);
            if (m.hasMatch())
                  return a.second + longName.mid(m.capturedLength());
            }
      return longName;
      }

//---------------------------------------------------------
//   selectedChord
//    walk up from whatever is selected: a note, or any part of a chord (accidental, stem, dot)
//---------------------------------------------------------

Chord* selectedChord(Score* score)
      {
      for (Element* e : score->selection().elements())
            for (int depth = 0; e && depth < 4; ++depth, e = e->parent())
                  if (e->isChord())
                        return toChord(e);
      return nullptr;
      }

ChordInfo inspect(Chord* chord)
      {
      if (!chord)
            return ChordInfo();
      PlayabilityResult res;
      return Pass(chord->score(), res).inspect(chord);
      }

//---------------------------------------------------------
//   analyse
//---------------------------------------------------------

bool hasAccordion(Score* score)
      {
      if (!score)
            return false;
      for (Part* part : score->parts())
            for (const Stretch& st : stretches(part))
                  if (familyOf(part, st.start()) == Family::ACCORDION)
                        return true;
      return false;
      }

PlayabilityResult analyse(Score* score)
      {
      PlayabilityResult res;
      Pass(score, res).run();
      return res;
      }

//---------------------------------------------------------
//   markColor
//    as MuseScore's range colours: red / dark yellow, darker when selected; an open string keeps
//    the selection's colour when selected
//---------------------------------------------------------

// the category of a row kind: NOTATION_KINDS (playabilityrules.h) is the one place that sets it
bool isNotationKind(const QString& kind)
      {
      for (const char* k : NOTATION_KINDS)
            if (kind == k)
                  return true;
      return false;
      }

QColor markColor(const Note* note, bool selected)
      {
      if (!enabled)
            return QColor();
      const PlayabilityResult* r = note->score()->playability();
      if (!r)
            return QColor();
      switch (r->marks.value(note, PlayMark::NONE)) {
            case PlayMark::IMPOSSIBLE:
                  return selected ? QColor(Qt::darkRed) : IMPOSSIBLE_COLOR;
            case PlayMark::OUT_OF_REACH:
                  return selected ? QColor(0x565600) : OUT_OF_REACH_COLOR;
            case PlayMark::NOTATION:
                  return selected ? QColor(0x00, 0x60, 0x6b) : NOTATION_COLOR;
            case PlayMark::OPEN:
                  return (openStringMarks && !selected) ? openStringColor : QColor();
            default:
                  return QColor();
            }
      }

//---------------------------------------------------------
//   MuseScore's range colours: stockRangeColor is Note::draw's stock code, moved here unchanged
//---------------------------------------------------------

QColor stockRangeColor(const Note* note, bool selected, bool* low)
      {
      const Chord* chord = note->chord();
      if (!MScore::warnPitchRange || !chord || !note->staff() || note->staff()->isDrumStaff(chord->tick()))
            return QColor();
      const Instrument* in = note->part()->instrument(chord->tick());
      const int i = note->ppitch();
      if (low)
            *low = i < std::max(in->minPitchP(), in->minPitchA());
      if (i < in->minPitchP() || i > in->maxPitchP())
            return selected ? QColor(Qt::darkRed) : QColor(Qt::red);
      if (i < in->minPitchA() || i > in->maxPitchA())
            return selected ? QColor(0x565600) : QColor(Qt::darkYellow);
      return QColor();
      }

// the owner, 2026-12-22 ("Red only"): only MuseScore's professional-range red is replaced (noteColor draws its
// amateur dark yellow instead: such a note is outside the amateur range too); its dark yellow stays as it is.
// stock: the colour stockRangeColor gave, low: its side
static bool hides(const Note* note, const QColor& stock, bool low)
      {
      if (!enabled || (stock != QColor(Qt::red) && stock != QColor(Qt::darkRed)))
            return false;
      const PlayabilityResult* r = note->score()->playability();
      if (!r)
            return false;
      return r->rangeInside.value(note, 0) & (low ? RANGE_LOW_INSIDE : RANGE_HIGH_INSIDE);
      }

bool hidesStockRange(const Note* note)
      {
      bool low = false;
      const QColor stock = stockRangeColor(note, false, &low);
      return hides(note, stock, low);
      }

QColor noteColor(const Note* note, bool selected)
      {
      const Chord* chord = note->chord();
      if (!chord || !chord->segment() || !note->staff() || note->score()->printing())
            return QColor();
      bool low = false;
      QColor c = stockRangeColor(note, selected, &low);
      if (hides(note, c, low)) {
            // MuseScore's amateur warning instead of its red, when the note is outside that range too (it always is
            // with a template whose amateur range lies inside the professional one)
            const Instrument* in = note->part()->instrument(chord->tick());
            const int i = note->ppitch();
            c = (i < in->minPitchA() || i > in->maxPitchA()) ? (selected ? QColor(0x565600) : QColor(Qt::darkYellow)) : QColor();
            }
      // the checker's marks, drawn over the range colours as the plugin drew them
      const QColor pc = markColor(note, selected);
      return pc.isValid() ? pc : c;
      }

}     // namespace Playability

//---------------------------------------------------------
//   Score::updatePlayability
//    after each layout while the checker is on
//---------------------------------------------------------

void Score::updatePlayability()
      {
      if (!Playability::enabled) {
            _playability.reset();
            return;
            }
      _playability = std::make_shared<PlayabilityResult>(Playability::analyse(this));
      }

//---------------------------------------------------------
//   scordatura shown as fingered
//    a view of this score only (a part can show it while the full score doesn't), not saved;
//    switched through the undo stack, as the accidentals the layout sets change with it
//---------------------------------------------------------

void Score::setScordaturaView(bool v)
      {
      _scordaturaView = v;
      updateScordaturaShifts();
      setLayoutAll();
      }

void Score::cmdToggleScordaturaView()
      {
      undo(new ChangeScordaturaView(this, !_scordaturaView));
      }

//---------------------------------------------------------
//   accordion free-bass switch
//    a metaTag of the master score (Playability::ACCORDION_FREE_BASS_TAG, "1" or absent), so the file
//    keeps it and MuseScore 3.6 reads the file unchanged; undoable
//---------------------------------------------------------

bool Score::accordionFreeBass() const
      {
      return masterScore()->metaTag(Playability::ACCORDION_FREE_BASS_TAG) == "1";
      }

void Score::setAccordionFreeBass(bool v)
      {
      if (v)
            masterScore()->setMetaTag(Playability::ACCORDION_FREE_BASS_TAG, "1");
      else
            masterScore()->metaTags().remove(Playability::ACCORDION_FREE_BASS_TAG);
      setLayoutAll();
      }

void Score::cmdToggleAccordionFreeBass()
      {
      undo(new ChangeAccordionFreeBass(this, !accordionFreeBass()));
      }

void Score::updateScordaturaShifts()
      {
      if (_scordaturaView)
            _scordaturaShifts = Playability::scordaturaShifts(this);
      else
            _scordaturaShifts.clear();
      }

bool Score::scordaturaShift(const Note* n, int* diatonic, int* chromatic) const
      {
      if (!_scordaturaView)
            return false;
      auto i = _scordaturaShifts.find(n);
      if (i == _scordaturaShifts.end())
            return false;
      *diatonic = i->first;
      *chromatic = i->second;
      return true;
      }

}     // namespace Ms
