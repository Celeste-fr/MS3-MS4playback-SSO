//=============================================================================
//  MuseScore
//  Music Composition & Notation
//
//  This program is free software; you can redistribute it and/or modify
//  it under the terms of the GNU General Public License version 3
//=============================================================================

// The built-in playability checker (libmscore/playability.h) against the Playability Checker
// plugin it replaces, on the plugin's own test scores (copied from its proto/ folder):
//   test-strings.mscx   stops, open strings, div./unis.; test-strings-plugin.json is the plugin's
//                       result in MuseScore 3.6.2 (run-check.qml: rows and note colours)
//   harm-tests.mscx     natural and artificial harmonics (harm-check.qml's rows, 3.6.2)
//   micro-tests.mscx    microtones in stops (micro-check.py's expectations, the plugin on the fork)
//   bow- jete- fast- tremolo-tests.mscx   bowing (S10–S13) with the rows of the plugin's Python
//                       models (gen_*_tests.py, <name>-expected.json), which the plugin matched

#include <QtTest/QtTest>
#include <functional>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include "libmscore/accidental.h"
#include "libmscore/chord.h"
#include "libmscore/instrument.h"
#include "libmscore/measure.h"
#include "libmscore/mscore.h"
#include "libmscore/note.h"
#include "libmscore/part.h"
#include "libmscore/playability.h"
#include "libmscore/playabilitydiagram.h"
#include "libmscore/playabilityrules.h"
#include "libmscore/playabilitybrass.h"
#include "libmscore/playabilitywindtrills.h"
#include "libmscore/playabilitywinds.h"
#include "libmscore/playabilitybrassentry.h"
#include "libmscore/playabilitybrasstrills.h"
#include "libmscore/score.h"
#include "libmscore/segment.h"
#include "libmscore/select.h"
#include "libmscore/staff.h"
#include "mtest/testutils.h"

#define DIR QString("libmscore/playability/")

using namespace Ms;

class TestPlayability : public QObject, public MTest
      {
      Q_OBJECT

   private slots:
      void initTestCase() { initMTest(); }
      void rules();
      void strings();
      void harmonics();
      void microtones();
      void microThreshold();
      void marksFollowSwitches();
      void roles();
      void inspectChords();
      void scordaturaText();
      void scordatura();
      void scordaturaView();
      void fingerboardLayouts_data();
      void fingerboardLayouts();
      void windLayouts();
      void bowing_data();
      void bowing();
      void speed();
      void htkRules();
      void harp();
      void timpani();
      void keyboard();
      void htkLayouts();
      void brassRules();
      void brass();
      void brassLayouts();
      void windDynRules();
      void windDynamics();
      void saxAltissimo();
      void recorders();
      void windTrillRules();
      void windTrills();
      void brassEntryRules();
      void brassEntries();
      void brassTrillRules();
      void brassTrills();
      void chimes();
      void ledgerLines();
      void windDivisi();
      void techniqueCancels();
      void sharedAccidentals();
      void stoppedHorn();
      void leftHandPizz();
      void timpaniGliss();
      void doubleReedFlutter();
      void n1n2tOnOldFixtures();
      void malletChords();
      void clarinetKey();
      void stringGliss();
      void vocalNotation();
      void vocalTessitura();
      void r1r4OnOldFixtures();
      void clefs();
      void tempoMarks();
      void bowLengths();
      void soloDivisi();
      void choirRange();
      void choirShared();
      void slurRepeats();
      void c1c3OnOldFixtures();
      void falseAlarms();
      void falseAlarms2();
      void noDynamic();
      void accordion();
      void redRules();
      void sweepHands();
      void sweepCue();
      void sweepTrumpets();
      void sweepEnglishHorn();
      void sweepRolls();
      void sweepDynamics();
      void sweepOrgan();
      void sweepNames();
      void guitar();
      void museScoreRangeColours();
      void organ();
      void plucked();
      void dump();
      };

static QString rowText(int bar, const QString& staff, const QString& verdict, const QString& reason, const QString& notes)
      {
      return QString("%1 | %2 | %3 | %4 | %5").arg(bar).arg(staff, verdict, reason, notes);
      }

static QStringList rows(const PlayabilityResult& r)
      {
      QStringList out;
      for (const PlayabilityRow& row : r.rows)
            out << rowText(row.bar, row.staff, row.verdict, row.reason, row.notes);
      out.sort();
      return out;
      }

// the playability rows alone (the plugin had no notation category)
static QStringList playRows(const PlayabilityResult& r)
      {
      QStringList out;
      for (const PlayabilityRow& row : r.rows)
            if (!row.notation())
                  out << rowText(row.bar, row.staff, row.verdict, row.reason, row.notes);
      out.sort();
      return out;
      }

static const char* markName(PlayMark m)
      {
      switch (m) {
            case PlayMark::OPEN: return "open";
            case PlayMark::OUT_OF_REACH: return "outOfReach";
            case PlayMark::IMPOSSIBLE: return "impossible";
            case PlayMark::NOTATION: return "notation";
            default: return "none";
            }
      }

// every marked note as "staff | tick | pitch | mark", tick of its chord's segment (grace notes too)
static QStringList marks(Score* score, const PlayabilityResult& r)
      {
      QStringList out;
      for (auto i = r.marks.begin(); i != r.marks.end(); ++i) {
            const Note* n = i.key();
            const Ms::Chord* c = n->chord();
            Fraction tick = c->isGrace() ? toChord(c->parent())->tick() : c->tick();
            out << QString("%1 | %2 | %3 | %4").arg(n->part()->longName()).arg(tick.ticks()).arg(n->pitch()).arg(markName(i.value()));
            }
      Q_UNUSED(score);
      out.sort();
      return out;
      }

static void compare(const QStringList& got, const QStringList& want)
      {
      for (const QString& s : want)
            if (!got.contains(s))
                  qWarning("missing: %s", qPrintable(s));
      for (const QString& s : got)
            if (!want.contains(s))
                  qWarning("extra:   %s", qPrintable(s));
      QCOMPARE(got, want);
      }

//---------------------------------------------------------
//   rules: a few checks of the rules alone
//---------------------------------------------------------

void TestPlayability::rules()
      {
      using namespace Playability;
      StringInstrument vn = lookup("strings.violin", "Violin", 40);
      QVERIFY(vn.valid());
      QVERIFY(!vn.section);
      QVERIFY(lookup("strings.group", "Violins", 48).section);
      QVERIFY(lookup("", "Violins I", -1).section);
      QCOMPARE(lookup("", "Violoncello", -1).name, QString("Cello"));
      QVERIFY(!lookup("wind.flutes.flute", "Flute", 73).valid());
      // F5 (2026-11-11): the name is read only for no id or a strings id, and "contrabass" in a wind's name is no double bass
      QVERIFY(!lookup("wind.reed.contrabassoon", "Bassoon III / Contrabassoon", 70).valid());
      QVERIFY(!lookup("brass.trombone.contrabass", "Contrabass Trombone", 57).valid());
      QVERIFY(!lookup("", "Contrabassoon", -1).valid());
      QVERIFY(!lookup("", "Contrabass Clarinet", -1).valid());
      QVERIFY(!lookup("", "Contrabass Tuba", -1).valid());
      QVERIFY(!lookup("", "Kontrabassklarinette", -1).valid());
      QCOMPARE(lookup("", "Contrabass", -1).name, QString("Double bass"));
      QCOMPARE(lookup("", "Kontrabass", -1).name, QString("Double bass"));
      QCOMPARE(lookup("", "Contrabasso", -1).name, QString("Double bass"));
      QCOMPARE(lookup("strings.group", "Contrabasses", 48).name, QString("Double bass"));

      QCOMPARE(spanAt(6, 0), 6.0);
      QCOMPARE(fmtReach(8.64), QString("8.6"));
      QCOMPARE(fmtReach(16), QString("16"));

      // G3 + D4: open G and open D, nothing stopped
      StopResult r = analyseStop(vn, { 62, 55 });
      QVERIFY(r.verdict == Verdict::PLAYABLE);
      QCOMPARE(r.assign, std::vector<int>({ 2, 3 }));
      // a quarter-flat G3 is below the G string
      r = analyseStop(vn, { 62, 54.5 });
      QVERIFY(r.verdict == Verdict::IMPOSSIBLE);
      QCOMPARE(r.reason, QString("below the lowest string"));

      QCOMPARE(Spelling({ { 68, 22, 0 } }, 0).name(68), QString("G#4"));      // tpc 22: G#
      QCOMPARE(Spelling({ { 68, 10, 0 } }, 0).name(68), QString("Ab4"));      // tpc 10: Ab
      QCOMPARE(Spelling({ { 68, 22, 0 } }, 0).name(80), QString("G#5"));      // same pitch class
      QCOMPARE(Spelling({}, -3).name(68), QString("Ab4"));                     // flat key
      QCOMPARE(Spelling({ { 55, 15, 50 } }, 0).name(55.5), QString("G3+50") + QChar(0x00a2));
      QCOMPARE(tpcName(26, 60), QString("B#3"));

      QCOMPARE(divState("div."), 1);
      QCOMPARE(divState("unis."), 0);
      QCOMPARE(divState("dolce"), -1);
      QCOMPARE(plainText("<sym>dynamicMezzo</sym><sym>dynamicForte</sym> div."), QString("mf div."));
      QCOMPARE(plainText("Sopranos &amp; Altos &lt;I&gt; &quot;a&quot; &apos;b&apos; &amp;lt;"), QString("Sopranos & Altos <I> \"a\" 'b' &lt;"));
      }

//---------------------------------------------------------
//   strings: rows and every note's mark as the plugin's
//---------------------------------------------------------

void TestPlayability::strings()
      {
      MasterScore* score = readScore(DIR + "test-strings.mscx");
      QVERIFY(score);
      PlayabilityResult r = Playability::analyse(score);

      QFile f(root + "/" + DIR + "test-strings-plugin.json");
      QVERIFY(f.open(QIODevice::ReadOnly));
      QJsonObject plugin = QJsonDocument::fromJson(f.readAll()).object();
      QStringList wantRows, wantMarks;
      for (const QJsonValue& v : plugin["rows"].toArray()) {
            QJsonObject o = v.toObject();
            wantRows << rowText(o["bar"].toInt(), o["staff"].toString(), o["verdict"].toString(), o["reason"].toString(), o["notes"].toString());
            }
      const QMap<QString, QString> colour = { { "#00a0b0", "open" }, { "#ff0000", "impossible" }, { "#808000", "outOfReach" } };
      for (const QJsonValue& v : plugin["marks"].toArray()) {
            QJsonObject o = v.toObject();
            wantMarks << QString("%1 | %2 | %3 | %4").arg(o["staff"].toString()).arg(o["tick"].toInt()).arg(o["pitch"].toInt())
                         .arg(colour.value(o["color"].toString().toLower(), "?"));
            }
      // C2: test-strings.mscx has no tempo marking; its notation mark covers the first note's open-string mark
      wantMarks.replaceInStrings(QRegularExpression("^Violin \\| 0 \\| 55 \\| open$"), "Violin | 0 | 55 | notation");
      wantRows.sort();
      wantMarks.sort();
      compare(playRows(r), wantRows);
      compare(marks(score, r), wantMarks);
      QCOMPARE(r.open, 45);
      QCOMPARE(r.playable, 23);
      // 2026-11-07: the nine same-string chords are dark yellow (sections: a section may divide them, Sevsay p. 21),
      // bar 8's D3 + D4 under div. is red and no longer counted as divided
      QCOMPARE(r.impossible, 3);
      QCOMPARE(r.outOfReach, 15);
      QCOMPARE(r.div, 2);
      delete score;
      }

//---------------------------------------------------------
//   harmonics: the plugin's rows in MuseScore 3.6.2 (harm-check.qml)
//---------------------------------------------------------

void TestPlayability::harmonics()
      {
      MasterScore* score = readScore(DIR + "harm-tests.mscx");
      QVERIFY(score);
      PlayabilityResult r = Playability::analyse(score);
      const QString dash = QChar(0x2014), arrow = QChar(0x2192);
      QString staff = score->staff(0)->part()->longName();
      QStringList want = {
            // S5 (2026-12-24): a node of a partial the books give no player of this instrument is not red
            rowText(1, staff, "risky", "a node of partial 8, above the 6 Adler (pp. 42-44) gives for "
                    "this instrument: fragile, needs a really slow tempo (Kennan & Grantham p. 69)",
                    "Bb4 (III) partial 8 " + arrow + " sounds D7"),
            rowText(1, staff, "risky", "2/5 node " + dash + " solo and chamber only", "E4 (IV) partial 5 " + arrow + " sounds B5"),
            rowText(2, staff, "risky", "touch 5th " + dash + " seldom used, risky", "stop C5 + touch G5 " + arrow + " sounds G6"),
            rowText(2, staff, "risky", "stopped above C6 " + dash + " insecure, may not speak", "stop D6 + touch G6 " + arrow + " sounds D8"),
            // S7: C5 stopped on the A string + Ab5, a node of the E string (partial 5): two strings, no row (red before)
            // S6: a circle over F6 is an artificial harmonic (stop F4, touch Bb4): a notation row, checked below (red before)
            };
      want.sort();
      compare(playRows(r), want);         // + C2's no-tempo row (notation)
      QCOMPARE(r.harmonics, 13);
      QStringList teal;
      for (const PlayabilityRow& row : r.rows)
            if (row.kind == "harmonicNotation")
                  teal << QString("%1 | %2 | %3 | %4").arg(row.bar).arg(row.verdict, row.notes, row.reason);
      QCOMPARE(teal, QStringList({ "3 | notation | F6 (" + dash + ") | no practical natural harmonic sounds this; as an artificial harmonic "
                                   "write how to play it: stop F4, touch Bb4 (Adler p. 46)" }));
      delete score;
      }

//---------------------------------------------------------
//   microThreshold: the smallest microtone by Wier, Jesteadt & Green 1977 at 40 dB SL (their Table
//   IV), held at its 200 Hz value below 200 Hz
//---------------------------------------------------------

void TestPlayability::microThreshold()
      {
      using namespace Playability;
      auto within = [](double a, double b) { return std::fabs(a - b) < 0.01; };
      QVERIFY(within(microMinCents(69), 4.04));               // A4, 440 Hz
      QVERIFY(within(microMinCents(83), 3.37));               // B5, 988 Hz: about the curve's minimum
      QVERIFY(within(microMinCents(57), 5.60));               // A3, 220 Hz
      QVERIFY(within(microMinCents(28), microMinCents(43)));  // E1 (41 Hz) and G2 (98 Hz): both held at 200 Hz
      QVERIFY(within(microMinCents(28), 5.91));
      QCOMPARE(soundingPitch(69, 4.5), 69.045);             // +4.5 cents at A4 is a microtone
      QCOMPARE(soundingPitch(40, 5.5), 40.0);               // +5.5 cents at E2 is not
      QCOMPARE(centsSuffix(4.4, 69), QString());            // shown rounded: 4 is under A4's 4.04
      QCOMPARE(centsSuffix(5.0, 69), QString("+5") + QChar(0x00a2));
      }

//---------------------------------------------------------
//   microtones: a quarter-sharp G3 is stopped, not the open string; a quarter-flat G3 is below
//   the G string (micro-check.py, the plugin on the fork)
//---------------------------------------------------------

void TestPlayability::microtones()
      {
      MasterScore* score = readScore(DIR + "micro-tests.mscx");
      QVERIFY(score);
      PlayabilityResult r = Playability::analyse(score);
      QStringList got;
      for (const PlayabilityRow& row : r.rows)
            if (!row.notation())          // C2's no-tempo row
                  got << QString("%1 %2 %3").arg(row.bar).arg(row.verdict, row.reason);
      got.sort();
      QCOMPARE(got, QStringList({ "3 impossible below the lowest string", "5 outOfReach stretch 6.5 st, max 6.4 here" }));
      bool named = false;
      for (const PlayabilityRow& row : r.rows)
            if (row.bar == 3)
                  named = row.notes == QString("G3") + QChar(0x2212) + "50" + QChar(0x00a2) + " (" + QChar(0x2014) + ") + D4 (IV)";
      QVERIFY(named);

      QStringList open;
      for (auto i = r.marks.begin(); i != r.marks.end(); ++i)
            if (i.value() == PlayMark::OPEN) {
                  const Ms::Chord* c = i.key()->chord();
                  open << QString("%1 %2").arg(c->measure()->no() + 1).arg(i.key()->pitch());
                  }
      open.sort();
      QCOMPARE(open, QStringList({ "2 62", "6 62" }));
      delete score;
      }

//---------------------------------------------------------
//   marksFollowSwitches: the colour Note::draw uses, and nothing when the checker is off
//---------------------------------------------------------

void TestPlayability::marksFollowSwitches()
      {
      MasterScore* score = readScore(DIR + "test-strings.mscx");
      QVERIFY(score);
      score->doLayout();                              // runs the checker (on by default)
      QVERIFY(score->playability());
      const Note* open = nullptr;
      const Note* bad = nullptr;
      for (auto i = score->playability()->marks.begin(); i != score->playability()->marks.end(); ++i) {
            if (i.value() == PlayMark::OPEN && !open)
                  open = i.key();
            if (i.value() == PlayMark::IMPOSSIBLE && !bad)
                  bad = i.key();
            }
      QVERIFY(open && bad);
      QCOMPARE(Playability::markColor(open, false), QColor(0x7d8791));
      QVERIFY(!Playability::markColor(open, true).isValid());         // selected: the selection's colour
      QCOMPARE(Playability::markColor(bad, false), QColor(Qt::red));

      Playability::openStringMarks = false;
      QVERIFY(!Playability::markColor(open, false).isValid());
      QCOMPARE(Playability::markColor(bad, false), QColor(Qt::red));
      Playability::openStringMarks = true;

      Playability::enabled = false;
      score->doLayout();
      QVERIFY(!score->playability());
      QVERIFY(!Playability::markColor(bad, false).isValid());
      Playability::enabled = true;
      delete score;
      }

//---------------------------------------------------------
//   speed: the pass runs after every layout. PLAYABILITY_BIG=<score> times it on a big score
//   (the plugin's proto/big-strings.mscx: 16 string staves, 300 bars); skipped when unset.
//---------------------------------------------------------

void TestPlayability::speed()
      {
      QString path = qEnvironmentVariable("PLAYABILITY_BIG");
      if (path.isEmpty())
            QSKIP("PLAYABILITY_BIG not set");
      MasterScore* score = readCreatedScore(path);
      QVERIFY(score);
      QElapsedTimer t;
      t.start();
      const int runs = 5;
      int rowCount = 0;
      for (int i = 0; i < runs; ++i)
            rowCount = int(Playability::analyse(score).rows.size());
      qInfo("analyse: %.1f ms per pass, %d rows", double(t.elapsed()) / runs, rowCount);
      delete score;
      }

//---------------------------------------------------------
//   roles: section or single player (the plugin's gen_role_tests.py cases)
//---------------------------------------------------------

void TestPlayability::roles()
      {
      struct Case { const char* name; const char* id; int program; const char* instrument; bool section; };
      const Case cases[] = {
            { "Violin", "strings.violin", 40, "Violin", false },
            { "Violins", "strings.group", 48, "Violin", true },
            { "Violin I", "strings.violin", 40, "Violin", false },
            { "Violins I", "strings.violin", 40, "Violin", true },          // plural name
            { "Violin II", "strings.violin", 48, "Violin", true },          // section sound
            { "Viola", "strings.viola", 41, "Viola", false },
            { "Violas", "strings.viola", 41, "Viola", true },
            { "Violoncello", "strings.cello", 42, "Cello", false },
            { "Violoncellos", "strings.group", 48, "Cello", true },
            { "Cellos", "strings.cello", 42, "Cello", true },
            { "Contrabass", "strings.contrabass", 43, "Double bass", false },
            { "Double Bass", "strings.contrabass", 43, "Double bass", false },
            { "Double Basses", "strings.contrabass", 43, "Double bass", true },
            { "Contrabasses", "strings.group", 48, "Double bass", true },
            { "Solo Violin", "strings.violin", 49, "Violin", true },        // String Ensemble 2 sound wins
            };
      for (const Case& c : cases) {
            Playability::StringInstrument in = Playability::lookup(c.id, c.name, c.program);
            QVERIFY2(in.name == c.instrument, c.name);
            QVERIFY2(in.section == c.section, c.name);
            }
      }

//---------------------------------------------------------
//   inspectChords: the panel's Selected line and fingerboard (the plugin's spell-check.py and
//   micro-check.py expectations)
//---------------------------------------------------------

static Ms::Chord* chordAt(Score* score, int tick, int track = 0)
      {
      Segment* s = score->tick2segment(Fraction::fromTicks(tick), true, SegmentType::ChordRest);
      Element* e = s ? s->element(track) : nullptr;
      return e && e->isChord() ? toChord(e) : nullptr;
      }

void TestPlayability::inspectChords()
      {
      const QString dash = QChar(0x2014), cent = QChar(0x00a2), minus = QChar(0x2212);
      MasterScore* score = readScore(DIR + "spell-tests.mscx");
      QVERIFY(score);
      QCOMPARE(Playability::inspect(chordAt(score, 0)).text, "G#4 " + dash + " stopped note");
      QCOMPARE(Playability::inspect(chordAt(score, 480)).text, "Ab4 " + dash + " stopped note");
      QCOMPARE(Playability::inspect(chordAt(score, 960)).text, "B#3 " + dash + " stopped note");
      QCOMPARE(Playability::inspect(chordAt(score, 1440)).text, "Cb4 " + dash + " stopped note");
      for (int tick : { 1920, 2880 }) {
            ChordInfo ci = Playability::inspect(chordAt(score, tick));
            QString want = tick == 1920 ? "G#4" : "Ab4";
            QVERIFY2(ci.text.contains(want), qPrintable(ci.text));
            QVERIFY(ci.kind == ChordInfo::Kind::STOP);
            bool named = false;
            for (const FingerNote& n : ci.notes)
                  named |= n.name == want;
            QVERIFY(named);
            }
      delete score;

      score = readScore(DIR + "micro-tests.mscx");
      QVERIFY(score);
      QCOMPARE(Playability::inspect(chordAt(score, 0)).text, "G3+50" + cent + " " + dash + " stopped note");
      QCOMPARE(Playability::inspect(chordAt(score, 1920)).text, "D4 (III) + A4+50" + cent + " (II) " + dash + " playable");
      QCOMPARE(Playability::inspect(chordAt(score, 3840)).text, "G3" + minus + "50" + cent + " (" + dash + ") + D4 (IV) " + dash + " below the lowest string");
      QCOMPARE(Playability::inspect(chordAt(score, 10560)).text, "D4 (III) + A4+50" + cent + " (II) " + dash + " playable");
      delete score;

      score = readScore(DIR + "harm-tests.mscx");
      QVERIFY(score);
      ChordInfo h = Playability::inspect(chordAt(score, 0));          // D5 diamond: D string, octave node
      QVERIFY(h.kind == ChordInfo::Kind::HARMONIC);
      QCOMPARE(h.text, QString("natural harmonic\nA string (II): node D5, sounds A6\nD string (III): node D5, sounds D5\n"
                               "G string (IV): node D5, sounds D5"));
      QCOMPARE(h.harmonics.size(), size_t(1));
      QCOMPARE(h.harmonics[0].options.size(), size_t(3));
      QCOMPARE(h.harmonics[0].options[1].nodes[0].num, 1);            // D string: half way
      QCOMPARE(h.harmonics[0].options[1].nodes[0].den, 2);
      delete score;
      }

//---------------------------------------------------------
//   diagram layouts against the plugin's display lists (its fingerboard-check.qml,
//   harm-board-check.qml and wind-check.qml, MuseScore 3.6.2). Each item is compared on the keys
//   the plugin wrote, numbers to 0.001; the open-string colour is set to the plugin's teal here.
//---------------------------------------------------------

static QJsonObject readJson(const QString& path)
      {
      QFile f(path);
      if (!f.open(QIODevice::ReadOnly))
            return QJsonObject();
      return QJsonDocument::fromJson(f.readAll()).object();
      }

static QJsonObject itemJson(const DrawItem& i)
      {
      static const char* const KIND[] = { "line", "rect", "circle", "text", "meta" };
      QJsonObject o;
      o["kind"] = KIND[int(i.kind)];
      o["x1"] = i.x1; o["y1"] = i.y1; o["x2"] = i.x2; o["y2"] = i.y2;
      o["x"] = i.x; o["y"] = i.y; o["w"] = i.w; o["h"] = i.h; o["r"] = i.r;
      o["width"] = i.width;
      o["opacity"] = i.opacity;
      auto col = [](const QColor& c) { return c.isValid() ? QJsonValue(c.name()) : QJsonValue(); };
      o["color"] = col(i.color);
      o["fill"] = col(i.fill);
      o["stroke"] = col(i.stroke);
      o["halo"] = col(i.halo);
      o["text"] = i.text;
      o["size"] = i.size;
      o["bold"] = i.bold;
      o["align"] = i.align < 0 ? "left" : i.align == 0 ? "center" : "right";
      o["smooth"] = i.smooth;
      o["namesShown"] = i.namesShown;
      return o;
      }

// an item as text: its kind's keys, the plugin's defaults where it left one out
static QString canon(const QJsonObject& o)
      {
      static const std::map<QString, std::vector<std::pair<QString, QJsonValue>>> KEYS = {
            { "line", { { "x1", 0 }, { "y1", 0 }, { "x2", 0 }, { "y2", 0 }, { "color", "" }, { "width", 1 }, { "opacity", 1 } } },
            { "rect", { { "x", 0 }, { "y", 0 }, { "w", 0 }, { "h", 0 }, { "fill", "" }, { "opacity", 1 }, { "smooth", false } } },
            { "circle", { { "x", 0 }, { "y", 0 }, { "r", 0 }, { "fill", "" }, { "stroke", "" }, { "width", 1 } } },
            { "text", { { "x", 0 }, { "y", 0 }, { "text", "" }, { "size", 10 }, { "color", "" }, { "bold", false }, { "align", "left" }, { "halo", "" } } },
            { "meta", { { "namesShown", false } } },
            };
      QString kind = o["kind"].toString();
      QStringList parts { kind };
      auto k = KEYS.find(kind);
      if (k == KEYS.end())
            return "?" + kind;
      for (const auto& key : k->second) {
            QJsonValue v = o.contains(key.first) && !o[key.first].isNull() ? o[key.first] : key.second;
            QString s;
            if (v.isDouble())
                  s = QString::number(std::round(v.toDouble() * 1000) / 1000, 'f', 3);
            else if (v.isBool())
                  s = v.toBool() ? "true" : "false";
            else
                  s = v.toString().toLower();
            parts << key.first + "=" + s;
            }
      return parts.join(" ");
      }

static void compareLayouts(const QJsonArray& want, const DisplayList& got, bool ordered, const QString& label)
      {
      QStringList w, g;
      for (const QJsonValue& v : want)
            w << canon(v.toObject());
      for (const DrawItem& i : got)
            g << canon(itemJson(i));
      if (!ordered) {
            w.sort();
            g.sort();
            }
      if (w != g)
            for (int i = 0; i < std::max(w.size(), g.size()); ++i)
                  if (w.value(i) != g.value(i)) {
                        qWarning("%s item %d\n want %s\n got  %s", qPrintable(label), i, qPrintable(w.value(i)), qPrintable(g.value(i)));
                        break;
                        }
      QCOMPARE(g.size(), w.size());
      QCOMPARE(g, w);
      }

static ChordInfo geomFromJson(const QJsonObject& o)
      {
      ChordInfo g;
      g.kind = o["kind"].toString() == "harmonic" ? ChordInfo::Kind::HARMONIC : ChordInfo::Kind::STOP;
      g.instrument = o["instrument"].toString();
      for (const QJsonValue& v : o["strings"].toArray())
            g.strings.push_back(v.toInt());
      for (const QJsonValue& v : o["stringNames"].toArray())
            g.stringNames << v.toString();
      if (g.kind == ChordInfo::Kind::STOP) {
            for (const QJsonValue& v : o["notes"].toArray()) {
                  QJsonObject n = v.toObject();
                  g.notes.push_back({ n["pitch"].toDouble(), n["name"].toString(), n["string"].toInt(), n["offset"].toDouble() });
                  }
            g.stopped = o["stopped"].toInt();
            g.worst = o["worst"].toDouble();
            g.position = o["position"].toDouble();
            g.reach = o["reach"].toDouble();
            }
      else {
            g.atNode = o["atNode"].toBool();
            for (const QJsonValue& v : o["notes"].toArray()) {
                  QJsonObject n = v.toObject();
                  HarmonicNoteInfo hn { n["pitch"].toInt(), n["name"].toString(), {} };
                  for (const QJsonValue& ov : n["options"].toArray()) {
                        QJsonObject op = ov.toObject();
                        HarmonicOptionInfo oi { op["string"].toInt(), op["partial"].toInt(), op["sounds"].toInt(),
                                                op["soundsName"].toString(), op["solo"].toBool(), {} };
                        for (const QJsonValue& nv : op["nodes"].toArray()) {
                              QJsonObject nd = nv.toObject();
                              oi.nodes.push_back({ nd["pitch"].toInt(), nd["name"].toString(), nd["num"].toInt(), nd["den"].toInt(), nd["solo"].toBool() });
                              }
                        hn.options.push_back(oi);
                        }
                  g.harmonics.push_back(hn);
                  }
            }
      return g;
      }

void TestPlayability::fingerboardLayouts_data()
      {
      QTest::addColumn<QString>("file");
      QTest::newRow("stops") << QString("fingerboard-layouts.json");
      QTest::newRow("harmonics") << QString("harm-board-layouts.json");
      }

void TestPlayability::fingerboardLayouts()
      {
      QFETCH(QString, file);
      QJsonObject ref = readJson(root + "/" + DIR + file);
      QVERIFY(!ref.isEmpty());
      QColor keep = Playability::openStringColor;
      Playability::openStringColor = QColor("#00a0b0");
      int n = 0;
      for (const QJsonValue& v : ref["layouts"].toArray()) {
            QJsonObject l = v.toObject();
            if (!l.contains("geom") || l["geom"].isNull())
                  continue;
            double w = l.contains("w") ? l["w"].toDouble() : ref["width"].toDouble();
            double h = l.contains("h") ? l["h"].toDouble() : ref["height"].toDouble();
            DisplayList items = Playability::layoutFingerboard(geomFromJson(l["geom"].toObject()), w, h);
            compareLayouts(l["items"].toArray(), items, true, l["label"].toString());
            ++n;
            }
      Playability::openStringColor = keep;
      QVERIFY(n > 10);
      }

void TestPlayability::windLayouts()
      {
      MasterScore* score = readScore(DIR + "wind-tests.mscx");
      QVERIFY(score);
      // The references came from the Playability Checker plugin until it was frozen (2026-10-06).
      // After a deliberate change to the wind data or drawing, rewrite them from this build with
      // PLAYABILITY_WRITE_WIND_REFS=1 ./tst_playability windLayouts, then check the diff.
      const bool writeRefs = qEnvironmentVariableIsSet("PLAYABILITY_WRITE_WIND_REFS");
      const QString refPath = root + "/" + DIR + "wind-layouts.json";
      QJsonObject ref = readJson(refPath);
      std::map<QString, QJsonObject> byLabel;
      for (const QJsonValue& v : ref["layouts"].toArray())
            byLabel[v.toObject()["label"].toString()] = v.toObject();

      // the chord at or after a tick in a staff's voice 1, as the harness's chordAt
      auto chordAtOrAfter = [&](int st, int tick) -> Ms::Chord* {
            for (Segment* s = score->firstSegment(SegmentType::ChordRest); s; s = s->next1(SegmentType::ChordRest))
                  if (s->tick().ticks() >= tick && s->element(st * VOICES) && s->element(st * VOICES)->isChord())
                        return toChord(s->element(st * VOICES));
            return nullptr;
            };
      auto run = [&](const QString& name, std::vector<std::pair<int, int>> sizes) -> int {
            Playability::WindModel m = Playability::windModel(score, false);
            int count = 0;
            for (size_t g = 0; g < m.graphs.size(); ++g)
                  for (const auto& sz : sizes) {
                        QString label = QString("%1 graph %2 @ %3x%4").arg(name).arg(g).arg(sz.first).arg(sz.second);
                        if (!byLabel.count(label)) {
                              qWarning("no plugin layout %s", qPrintable(label));
                              continue;
                              }
                        DisplayList items = Playability::layoutWindGraph(m, int(g), sz.first, sz.second);
                        if (writeRefs) {
                              QJsonArray a;
                              for (const DrawItem& i : items)
                                    a.append(itemJson(i));
                              byLabel[label]["items"] = a;
                              }
                        else
                              compareLayouts(byLabel[label]["items"].toArray(), items, false, label);
                        ++count;
                        }
            return count;
            };
      int total = 0;
      // a: one clarinet note, bar 2 beat 2 of staff 3
      score->deselectAll();
      score->select(chordAtOrAfter(2, 480)->notes()[0], SelectType::SINGLE);
      total += run("a", { { 320, 420 } });
      // b: bars 1-2 over every staff
      score->deselectAll();
      // as the harness's selection.selectRange(0, 2 * 1920, 0, 15), then its startCmd / endCmd
      score->selection().setRange(score->tick2leftSegmentMM(Fraction(0, 1)), score->tick2leftSegmentMM(Fraction::fromTicks(2 * 1920)),
                                  0, std::min(15, score->nstaves()));
      score->selection().updateSelectedElements();
      total += run("b", { { 320, 420 }, { 220, 260 } });
      // c: a violin note only: no graph
      score->deselectAll();
      score->select(chordAtOrAfter(6, 1920)->notes()[0], SelectType::SINGLE);
      QVERIFY(!Playability::windModel(score, false).valid());
      // e: flute 2 in bar 2 and the horn in bar 1
      score->deselectAll();
      score->select(chordAtOrAfter(1, 1920)->notes()[0], SelectType::SINGLE);
      score->select(chordAtOrAfter(3, 0)->notes()[0], SelectType::ADD);
      total += run("e", { { 320, 420 } });
      int want = 0;
      for (const auto& l : byLabel)
            want += !l.first.startsWith("d ");
      QCOMPARE(total, want);
      if (writeRefs) {
            QJsonArray layouts;
            for (const QJsonValue& v : ref["layouts"].toArray())
                  layouts.append(byLabel[v.toObject()["label"].toString()]);
            ref["layouts"] = layouts;
            QFile f(refPath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(QJsonDocument(ref).toJson(QJsonDocument::Indented));
            qWarning("wrote %s", qPrintable(refPath));
            }
      delete score;
      }

//---------------------------------------------------------
//   scordatura: the part's String Data, a "scord." text from its tick, "normal tuning" back
//   (scord-tests.mscx, tools/playability/gen_scord_tests.py)
//---------------------------------------------------------

void TestPlayability::scordaturaText()
      {
      using namespace Playability;
      ScordaturaText t;
      QVERIFY(Playability::scordaturaText("scord. F D A E", &t));
      QCOMPARE(t.strings.size(), size_t(4));
      QVERIFY(Playability::scordaturaText(QString::fromUtf8("Scordatura: G–D–A–E♭"), &t));
      QCOMPARE(t.strings[3].name, QString("Eb"));
      QVERIFY(Playability::scordaturaText("scord. G3 D4 A4 Eb5", &t));
      QCOMPARE(t.strings[3].octave, 5);
      QVERIFY(Playability::scordaturaText("normal tuning", &t) && t.reset);
      QVERIFY(Playability::scordaturaText("accord.", &t) && t.reset);
      QVERIFY(!Playability::scordaturaText("dolce", &t));
      QVERIFY(!Playability::scordaturaText("Scord.", &t));              // no strings named

      StringInstrument vn = lookup("strings.violin", "Violin", 40);
      Playability::scordaturaText("scord. F D A E", &t);
      QCOMPARE(retune(vn, t).strings, std::vector<int>({ 76, 69, 62, 53 }));    // G down to F, nearest
      Playability::scordaturaText("scord. G3 D4 A4 Eb5", &t);
      QCOMPARE(retune(vn, t).strings, std::vector<int>({ 75, 69, 62, 55 }));
      Playability::scordaturaText("scord. G D A", &t);                  // three names for four strings
      QCOMPARE(retune(vn, t).strings, vn.strings);
      StringInstrument cb = lookup("strings.contrabass", "Contrabass", 43);
      Playability::scordaturaText("scord. F# B E A", &t);               // the bass's solo tuning
      QCOMPARE(retune(cb, t).strings, std::vector<int>({ 45, 40, 35, 30 }));
      }

void TestPlayability::scordatura()
      {
      MasterScore* score = readScore(DIR + "scord-tests.mscx");
      QVERIFY(score);
      PlayabilityResult r = Playability::analyse(score);
      QStringList open;
      for (auto i = r.marks.begin(); i != r.marks.end(); ++i)
            if (i.value() == PlayMark::OPEN)
                  open << QString("%1:%2").arg(i.key()->chord()->tick().ticks()).arg(i.key()->pitch());
      open.sort();
      // Eb5 open (String Data), F3 open twice and E5 open under "scord. F D A E", Eb5 again after "normal tuning";
      // the first Eb5 carries C2's no-tempo notation mark instead
      QStringList want = { "1920:53", "2400:53", "2880:76", "3840:75" };
      want.sort();
      QCOMPARE(open, want);
      const QString dash = QChar(0x2014);
      QStringList rowsGot = playRows(r);
      QStringList rowsWant = {
            rowText(2, "Violin", "impossible", "same string (F)", "G3 (IV) + A3 (" + dash + ")"),
            rowText(3, "Violin", "impossible", "below the lowest string", "F3 (" + dash + ") + A4 (IV)"),
            };
      compare(rowsGot, rowsWant);

      ChordInfo a = Playability::inspect(chordAt(score, 0));
      QCOMPARE(a.text, "Eb5 " + dash + " open string I");
      QCOMPARE(a.tuning, QString("G D A Eb"));
      QCOMPARE(a.stringNames, QStringList({ "Eb", "A", "D", "G" }));
      ChordInfo b = Playability::inspect(chordAt(score, 1920));
      QCOMPARE(b.text, "F3 " + dash + " open string IV");
      QCOMPARE(b.tuning, QString("F D A E"));
      QCOMPARE(b.stringNames, QStringList({ "E", "A", "D", "F" }));
      ChordInfo c = Playability::inspect(chordAt(score, 2400));
      QVERIFY(c.kind == ChordInfo::Kind::STOP);
      delete score;
      }

//---------------------------------------------------------
//   scordaturaView: shown as fingered, each note on a retuned string is placed where it would be
//   fingered on the standard tuning; the file saved with the view on is the one saved without it
//---------------------------------------------------------

static QByteArray saved(Score* score)
      {
      QBuffer buf;
      buf.open(QIODevice::WriteOnly);
      score->Score::saveFile(&buf, false, false);
      return buf.data();
      }

static QString accidentalOf(const Note* n)
      {
      return n->accidental() ? Accidental::subtype2name(n->accidental()->accidentalType()) : QString("none");
      }

void TestPlayability::scordaturaView()
      {
      MasterScore* score = readScore(DIR + "scord-tests.mscx");
      QVERIFY(score);
      score->doLayout();
      QByteArray before = saved(score);
      Note* eb5 = chordAt(score, 0)->notes()[0];            // E-flat string open (String Data G D A Eb)
      Note* e5 = chordAt(score, 960)->notes()[0];           // stopped a semitone up on it
      Note* f3 = chordAt(score, 1920)->notes()[0];          // "scord. F D A E": the F string open
      Note* e5b = chordAt(score, 2880)->notes()[0];         // the E string, not retuned there
      QCOMPARE(accidentalOf(eb5), QString("accidentalFlat"));
      QCOMPARE(accidentalOf(e5), QString("accidentalNatural"));

      score->startCmd();
      score->cmdToggleScordaturaView();
      score->endCmd();
      QVERIFY(score->scordaturaView());
      QCOMPARE(tpc2name(eb5->displayTpc(), NoteSpellingType::STANDARD, NoteCaseType::AUTO), QString("E"));   // written E5
      QCOMPARE(eb5->displayEpitch(), 76);
      QCOMPARE(accidentalOf(eb5), QString("none"));
      QCOMPARE(tpc2name(e5->displayTpc(), NoteSpellingType::STANDARD, NoteCaseType::AUTO), QString("F"));    // written F5
      QCOMPARE(accidentalOf(e5), QString("none"));
      QCOMPARE(tpc2name(f3->displayTpc(), NoteSpellingType::STANDARD, NoteCaseType::AUTO), QString("G"));    // written G3
      QCOMPARE(f3->displayEpitch(), 55);
      QCOMPARE(e5b->displayEpitch(), 76);
      QCOMPARE(eb5->pitch(), 75);                           // sounds as before
      QCOMPARE(saved(score), before);                       // the file doesn't change

      score->undoRedo(true, nullptr);                       // undo: the sounding view again
      score->doLayout();
      QVERIFY(!score->scordaturaView());
      QCOMPARE(accidentalOf(eb5), QString("accidentalFlat"));
      QCOMPARE(eb5->displayEpitch(), 75);
      QCOMPARE(saved(score), before);
      delete score;
      }

//---------------------------------------------------------
//   bowing: slur timing, jeté and slurred staccato, fingered tremolo
//---------------------------------------------------------

void TestPlayability::bowing_data()
      {
      // the plugin's checkers compared the rows of these kinds only
      QTest::addColumn<QString>("name");
      QTest::addColumn<QStringList>("kinds");
      QTest::newRow("bow") << QString("bow") << QStringList({ "slur", "group", "jete" });
      QTest::newRow("jete") << QString("jete") << QStringList({ "jete", "group", "slur" });
      QTest::newRow("tremolo") << QString("tremolo") << QStringList({ "tremolo" });
      }

void TestPlayability::bowing()
      {
      QFETCH(QString, name);
      QFETCH(QStringList, kinds);
      MasterScore* score = readScore(DIR + name + "-tests.mscx");
      QVERIFY(score);
      PlayabilityResult r = Playability::analyse(score);
      QFile f(root + "/" + DIR + name + "-expected.json");
      QVERIFY(f.open(QIODevice::ReadOnly));
      QJsonArray expected = QJsonDocument::fromJson(f.readAll()).object()["rows"].toArray();
      bool withNotes = !expected.isEmpty() && expected[0].toObject().contains("notes");
      QStringList want, got;
      for (const QJsonValue& v : expected) {
            QJsonObject o = v.toObject();
            want << rowText(o["bar"].toInt(), o["staff"].toString(), o["verdict"].toString(), o["reason"].toString(),
                            withNotes ? o["notes"].toString() : QString());
            }
      for (const PlayabilityRow& row : r.rows)
            if (kinds.contains(row.kind))
                  got << rowText(row.bar, row.staff, row.verdict, row.reason, withNotes ? row.notes : QString());
      want.sort();
      got.sort();
      compare(got, want);
      delete score;
      }

//---------------------------------------------------------
//   harp, timpani, keyboard (H1, H2, P1, K1; tools/playability/gen_htk_tests.py)
//---------------------------------------------------------

void TestPlayability::htkRules()
      {
      using namespace Playability;
      QCOMPARE(harpEnharmonic(0, -1), QString("B"));        // Cb = B
      QCOMPARE(harpEnharmonic(0, 0), QString("B#"));        // C = B#
      QCOMPARE(harpEnharmonic(3, 1), QString("Gb"));        // F# = Gb
      QCOMPARE(harpEnharmonic(1, 0), QString());            // D natural: none
      QCOMPARE(harpEnharmonic(4, 0), QString());            // G
      QCOMPARE(harpEnharmonic(5, 0), QString());            // A
      QCOMPARE(keyAlter(2, 3), 1);                          // D major: F#
      QCOMPARE(keyAlter(2, 4), 0);                          // G
      QCOMPARE(keyAlter(-3, 5), -1);                        // Eb major: Ab
      QCOMPARE(keyAlter(-3, 1), 0);                         // D
      QVERIFY(timpaniFifthDrum("Timpani (5 drums)"));
      QVERIFY(timpaniFifthDrum("five timpani"));
      QVERIFY(timpaniFifthDrum("Piccolo timpano"));
      QVERIFY(!timpaniFifthDrum("Timpani"));
      QCOMPARE(timpaniDrums(false).size(), size_t(4));
      QCOMPARE(timpaniDrums(true).size(), size_t(5));

      // D2 (0-1 s) on the 32"; E2 at 7 s fits only the 32": a retune with 6 s
      TimpaniPlan p = planTimpani({ { 0, { 38 }, { 1 } }, { 7, { 40 }, { 8 } } }, false);
      QCOMPARE(p.moments[0][0].drum, 0);
      QCOMPARE(p.moments[1][0].drum, 0);
      QVERIFY(p.moments[1][0].problem == TimpaniNotePlan::Problem::RETUNE);
      QCOMPARE(p.moments[1][0].from, 38);
      QCOMPARE(p.moments[1][0].seconds, 6.0);
      // F2 at 5 s: nearer the 32"'s middle, but the 29" leaves the 32" its D2 (no retune)
      p = planTimpani({ { 0, { 38 }, { 1 } }, { 5, { 41 }, { 6 } } }, false);
      QCOMPARE(p.moments[1][0].drum, 1);
      QVERIFY(p.moments[1][0].problem == TimpaniNotePlan::Problem::NONE);
      // a lone F2: the drum whose middle is nearest (32" 41.5, 29" 44.5)
      p = planTimpani({ { 0, { 41 }, { 1 } } }, false);
      QCOMPARE(p.moments[0][0].drum, 0);
      // F6 (2026-11-11, Bartók's F#2 + B2, then D3 + A2 2.2 s later): the look-ahead puts B2 on the 26", so all four
      // pitches have a drum of their own and nothing retunes (B2 on the 29" left A2 only a 2.2 s retune)
      p = planTimpani({ { 0, { 42, 47 }, { 1, 1 } }, { 3.2, { 45, 50 }, { 4.2, 4.2 } } }, false);
      QCOMPARE(p.moments[0][0].drum, 0);                    // F#2 on the 32"
      QCOMPARE(p.moments[0][1].drum, 2);                    // B2 on the 26"
      QCOMPARE(p.moments[1][0].drum, 1);                    // A2 on the 29"
      QCOMPARE(p.moments[1][1].drum, 3);                    // D3 on the 23"
      for (const auto& mo : p.moments)
            for (const TimpaniNotePlan& n : mo)
                  QVERIFY(n.problem == TimpaniNotePlan::Problem::NONE && n.from < 0);
      // the control: five pitches within 15 s on four drums still retune (E2 fits only the 32", which holds D2)
      p = planTimpani({ { 0, { 38, 45 }, { 1, 1 } }, { 2, { 50, 57 }, { 3, 3 } }, { 4, { 40 }, { 5 } } }, false);
      QVERIFY(p.moments[2][0].problem == TimpaniNotePlan::Problem::RETUNE);
      QCOMPARE(p.moments[2][0].from, 38);
      // C4 needs the fifth drum; C2 is printed for the 32", B1 for no drum (Adler p. 445); above C4 a special drum
      typedef TimpaniNotePlan::Problem TP;
      auto alone = [](int pitch, bool fifth) { return planTimpani({ { 0, { pitch }, { 1 } } }, fifth).moments[0][0].problem; };
      QVERIFY(alone(60, false) == TP::PICCOLO && alone(58, false) == TP::PICCOLO && alone(57, false) == TP::NONE);
      QVERIFY(alone(36, false) == TP::LOW && alone(37, true) == TP::LOW && alone(38, false) == TP::NONE);
      QVERIFY(alone(35, false) == TP::RANGE && alone(61, false) == TP::ABOVE && alone(72, true) == TP::ABOVE);
      // P1c: F2 alone goes to the 32"; 30 s later D2 + F2 play on the 32" and the 29" (every assignment tried)
      p = planTimpani({ { 0, { 41 }, { 1 } }, { 30, { 38, 41 }, { 31, 31 } } }, false);
      QCOMPARE(p.moments[1][0].drum, 0);
      QCOMPARE(p.moments[1][1].drum, 1);
      QVERIFY(p.moments[1][0].problem == TP::NONE && p.moments[1][1].problem == TP::NONE);
      QCOMPARE(p.moments[1][0].from, 41);
      // D2 while E2's written note lasts: a retune with no time, not "no drum"; D2 + E2 together: one of them has no drum
      p = planTimpani({ { 0, { 40 }, { 4 } }, { 2, { 38 }, { 4 } } }, false);
      QVERIFY(p.moments[1][0].problem == TP::RETUNE && p.moments[1][0].seconds == 0.0);
      p = planTimpani({ { 0, { 38, 40 }, { 1, 1 } } }, false);
      QVERIFY((p.moments[0][0].problem == TP::NO_DRUM) != (p.moments[0][1].problem == TP::NO_DRUM));

      // the harp: a pitch on the string that has it; a clash respelled when any spelling works
      auto played = [](int tpc, int pitch) { return harpNoteName(harpResolve(harpNote(tpc, pitch))); };
      QCOMPARE(played(27, 67), QString("G4"));              // F##4
      QCOMPARE(played(19, 23), QString("Cb1"));             // B0
      QCOMPARE(played(15, 67), QString("G4"));
      QVERIFY(!harpHasString(harpResolve(harpNote(17, 21))));                                   // A0: no string
      std::vector<HarpNote> to;
      QVERIFY(harpRespell({ harpNote(7, 59), harpNote(14, 72) }, &to));                         // Cb4 + C5
      QCOMPARE(harpNoteName(to[0]) + " " + harpNoteName(to[1]), QString("B3 C5"));
      QVERIFY(!harpRespell({ harpNote(15, 67), harpNote(10, 68), harpNote(17, 69) }, &to));      // G4 + Ab4 + A4
      QCOMPARE(planTimpani({ { 0, { 60 }, { 1 } } }, true).moments[0][0].drum, 4);
      }

static QStringList markList(const PlayabilityResult& r)
      {
      QStringList out;
      for (auto i = r.marks.begin(); i != r.marks.end(); ++i)
            out << QString("%1 | %2 | %3").arg(i.key()->chord()->tick().ticks() / 1920 + 1).arg(i.key()->pitch()).arg(markName(i.value()));
      out.sort();
      return out;
      }

static QStringList htkRows(const PlayabilityResult& r, const QStringList& kinds)
      {
      QStringList out;
      for (const PlayabilityRow& row : r.rows)
            if (kinds.contains(row.kind))
                  out << rowText(row.bar, row.staff, row.verdict, row.reason, row.notes);
      out.sort();
      return out;
      }

void TestPlayability::harp()
      {
      MasterScore* score = readScore(DIR + "harp-tests.mscx");
      QVERIFY(score);
      PlayabilityResult r = Playability::analyse(score);
      QStringList got = htkRows(r, { "pedals", "harp hand", "harpSpelling" });
      QStringList m = markList(r);
      QVERIFY(m.contains("5 | 62 | notation"));              // Ebb4
      QVERIFY(m.contains("2 | 61 | outOfReach"));            // C#4
      for (const QString& x : m)                            // the clean bars have no playability mark (bar 1: C2's no tempo)
            QVERIFY2(!QRegularExpression("^(1|3|8|9|11|14) \\|").match(x).hasMatch() || x.endsWith("notation"), qPrintable(x));
      QStringList want = {
            QString::fromUtf8("10 | Harp | risky | the right hand spans 11 strings, more than a 10th | E4 + A5"),
            QString::fromUtf8("12 | Harp | risky | right hand in the lowest octave | E1"),
            QString::fromUtf8("13 | Harp | risky | right hand in the lowest octave | F#1"),
            QString::fromUtf8("2 | Harp | risky | 2 pedal changes at once on the left foot (D#, C#) | C#4 + D#4"),
            // 2026-12-24: playable respelled (bars 4-6) or shared between the hands (bar 8, clean), red before
            QString::fromUtf8("4 | Harp | notation | Cb and C together: one pedal for every C; playable respelled, Cb4 as B3, if there "
                              "is time to move the pedals (Blatter p. 256) | Cb4 + C5"),
            QString::fromUtf8("4 | Harp | risky | 2 pedal changes at once on the left foot (C, B) | Cb4 + C5"),    // from C# and Bb
            QString::fromUtf8("5 | Harp | notation | double flat: no pedal setting for Ebb4, write D4 (three settings, Adler p. 90) | Ebb4"),
            QString::fromUtf8("6 | Harp | notation | B0 has no string of its own; the C1 string gives it, write Cb1 (Adler p. 90) | B0"),
            QString::fromUtf8("6 | Harp | risky | retune C1 by hand (no pedal): Cb1 | B0"),
            QString::fromUtf8("7 | Harp | risky | retune D1 by hand (no pedal): Db1 | Db1") };
      compare(got, want);
      delete score;
      }

void TestPlayability::timpani()
      {
      MasterScore* score = readScore(DIR + "timp-tests.mscx");
      QVERIFY(score);
      PlayabilityResult r = Playability::analyse(score);
      QStringList got = htkRows(r, { "timpani" });
      QStringList want = {
            QString::fromUtf8("10 | Timpani | risky | C2 is below D2, the 32″ drum's usual lowest note; Adler p. 445 gives the 32″ C2 in brackets | C2"),
            QString::fromUtf8("14 | Timpani | risky | no drum left for D2: no way to give each note of this moment one of the 4 drums; "
                              "needs another drum or a second player, to be marked in the part (Kennan & Grantham p. 229) | D2"),
            QString::fromUtf8("3 | Timpani | risky | the 32″ retunes from D2 to E2 in 7 s (15 s needed) | E2"),
            QString::fromUtf8("9 | Timpani | impossible | 5 pitches at once, 4 drums | D2 + F2 + A2 + D3 + A3") };
      compare(got, want);
      delete score;
      }

void TestPlayability::keyboard()
      {
      MasterScore* score = readScore(DIR + "keys-tests.mscx");
      QVERIFY(score);
      PlayabilityResult r = Playability::analyse(score);
      QStringList got = htkRows(r, { "span" });
      QStringList want = {
            QString::fromUtf8("2 | Piano | risky | the right hand spans a minor 10th, more than a 9th | C4 + D#5"),
            QString::fromUtf8("3 | Piano | impossible | the left hand spans 17 semitones, more than a 10th | C3 + F4") };
      // bar 5 (C4 E4 in the upper staff, F5 written in the lower staff and moved up) is clean: the left hand takes
      // C4 E4, the right hand F5 (falseAlarms has the staffMove cases). Since 2026-11-11 the hands are any division of the
      // struck notes by pitch: bars 2-3 have notes in the other hand too (keys-tests.mscx regenerated), so these two
      // rows are the same as before

      compare(got, want);
      delete score;
      }

void TestPlayability::htkLayouts()
      {
      auto labels = [](const DisplayList& l, double size) {
            std::vector<std::pair<double, QString>> out;      // by x
            for (const DrawItem& i : l)
                  if (i.kind == DrawItem::Kind::LABEL && i.size == size)
                        out.push_back({ i.x, i.text });
            std::sort(out.begin(), out.end());
            QStringList t;
            for (const auto& p : out)
                  t << p.second;
            return t;
            };
      auto count = [](const DisplayList& l, std::function<bool(const DrawItem&)> f) {
            return int(std::count_if(l.begin(), l.end(), f));
            };
      auto meta = [](const DisplayList& l) {
            return !l.empty() && l.front().kind == DrawItem::Kind::META && !l.front().namesShown;
            };

      // harp, bar 2 (C#4 + D#4): pedals in the harpists' order, C and D changed (heavier, bold)
      MasterScore* score = readScore(DIR + "harp-tests.mscx");
      QVERIFY(score);
      ChordInfo ci = Playability::inspect(chordAt(score, 1920));
      QVERIFY(ci.kind == ChordInfo::Kind::HARP);
      DisplayList l = Playability::layoutDiagram(ci, 320, 260);
      QVERIFY(meta(l));
      QCOMPARE(labels(l, 11), QStringList({ "D#", "C#", "B", "E", "F", "G", "A" }));
      QCOMPARE(count(l, [](const DrawItem& i) { return i.kind == DrawItem::Kind::LINE && i.width == 5; }), 2);
      QCOMPARE(count(l, [](const DrawItem& i) { return i.kind == DrawItem::Kind::LABEL && i.bold; }), 2);
      // a sharp pedal is down: its line starts lower than a natural one's
      double yC = 0, yB = 0;
      for (const DrawItem& i : l)
            if (i.kind == DrawItem::Kind::LINE && (i.width == 4 || i.width == 5) && i.x1 == i.x2)
                  (i.width == 5 && !yC ? yC : yB) = i.y1;
      QVERIFY(yC > yB);
      QVERIFY(Playability::layoutDiagram(ci, 60, 260).empty());
      delete score;

      // timpani, bar 3 (E2): four drums, largest left, the 32" playing E2
      score = readScore(DIR + "timp-tests.mscx");
      QVERIFY(score);
      ci = Playability::inspect(chordAt(score, 2 * 1920));
      QVERIFY(ci.kind == ChordInfo::Kind::TIMPANI);
      l = Playability::layoutDiagram(ci, 400, 260);
      QVERIFY(meta(l));
      QCOMPARE(labels(l, 10).mid(0, 1), QStringList({ QString::fromUtf8("32″") }));
      QStringList sizes;
      for (const QString& t : labels(l, 10))
            if (t.endsWith(QString::fromUtf8("″")))
                  sizes << t;
      QCOMPARE(sizes, QStringList({ QString::fromUtf8("32″"), QString::fromUtf8("29″"), QString::fromUtf8("26″"), QString::fromUtf8("23″") }));
      QCOMPARE(labels(l, 13), QStringList({ "E2", "A2", "D3", "A3" }));
      QCOMPARE(count(l, [](const DrawItem& i) { return i.kind == DrawItem::Kind::CIRCLE && i.stroke.isValid() && i.width == 3; }), 1);
      double r0 = 0, r3 = 0;
      for (const DrawItem& i : l)
            if (i.kind == DrawItem::Kind::CIRCLE && i.stroke.isValid())
                  (r0 ? r3 : r0) = i.r;
      QVERIFY(r0 > r3);                                     // the 32" drawn larger than the 23"
      // the 32"'s next retune, to F2 in bar 8
      QVERIFY(labels(l, 10).contains(QString(QChar(0x2192)) + " F2"));
      delete score;

      // keyboard, bar 2 (C4 + D#5): the octave, 9th and 10th from C4, two note dots
      score = readScore(DIR + "keys-tests.mscx");
      QVERIFY(score);
      ci = Playability::inspect(chordAt(score, 1920));
      QVERIFY(ci.kind == ChordInfo::Kind::KEYBOARD);
      QVERIFY(ci.text.contains("thumb"));
      l = Playability::layoutDiagram(ci, 400, 260);
      QVERIFY(meta(l));
      QCOMPARE(labels(l, 9), QStringList({ "8ve", "9th", "10th" }));
      QCOMPARE(count(l, [](const DrawItem& i) { return i.kind == DrawItem::Kind::CIRCLE; }), 2);
      delete score;
      }

//---------------------------------------------------------
//   brass: trombone slide (B4-B6) and valve fingerings (tools/playability/gen_brass_tests.py)
//---------------------------------------------------------

void TestPlayability::brassRules()
      {
      using namespace Playability;
      const QString sharp = QChar(0x266F), flat = QChar(0x266D);
      // the instrument from its id and name
      QVERIFY(brassType("brass.trombone", "Trombone") == Brass::TENOR_TROMBONE);
      QVERIFY(brassType("brass.trombone", "Soprano Trombone") == Brass::NONE);
      QVERIFY(brassType("brass.trombone.bass", "Bass Trombone") == Brass::BASS_TROMBONE);
      QVERIFY(brassType("brass.french-horn", "Horn in F") == Brass::HORN);
      QVERIFY(brassType("brass.trumpet.piccolo", "Piccolo Trumpet") == Brass::TRUMPET);
      QVERIFY(brassType("brass.trumpet.baroque", "Baroque Trumpet") == Brass::NONE);
      QVERIFY(brassType("brass.flugelhorn", "Flugelhorn") == Brass::TRUMPET);
      QVERIFY(brassType("brass.tuba", "Tuba") == Brass::BBB_TUBA);
      QVERIFY(brassType("brass.tuba", "Tuba in F") == Brass::F_TUBA);
      QVERIFY(brassType("brass.tuba", "E" + flat + " Tuba") == Brass::EB_TUBA);
      QVERIFY(brassType("brass.tuba", "CC Tuba") == Brass::CC_TUBA);
      QVERIFY(brassType("", "Posaune 1") == Brass::TENOR_TROMBONE);
      QVERIFY(brassType("brass.tuba.subcontrabass", "Subcontrabass Tuba") == Brass::NONE);
      // attachments and valves the part names
      QCOMPARE(brassAttachments("Tenor Trombone with F"), ATTACH_F);
      QCOMPARE(brassAttachments("F trigger"), ATTACH_F);
      QCOMPARE(brassAttachments("E attachment"), ATTACH_E);
      QCOMPARE(brassAttachments("Trombone 1"), 0);
      // a text that denies it names none
      for (const char* t : { "Tenor Trombone without F attachment", "no F trigger", "without attachment", "without an F-attachment" })
            QVERIFY2(brassNoAttachment(t, true) && brassAttachments(t) == 0, t);
      for (const char* t : { "with F attachment", "Tenor Trombone", "without mute", "Trombone with or without F attachment", "without E attachment",
                             "Trombone with/without F attachment" })
            QVERIFY2(!brassNoAttachment(t, true) && !brassNoAttachment(t, false), t);
      QVERIFY(brassAttachments("without E attachment") == 0 && brassAttachments("F attachment, no E attachment") == ATTACH_F);
      QVERIFY(brassNoAttachment("Trombone without F or E attachment", true) && brassAttachments("Trombone without F or E attachment") == 0);
      // a text on the staff: only when it says nothing else, and not of a trigger or valve
      for (const char* t : { "without F attachment", "(no attachment)", "Without an F-attachment." })
            QVERIFY2(brassNoAttachment(t, false), t);
      for (const char* t : { "with or without F attachment", "If without F attachment, play an octave higher", "8va if no F attachment",
                             "without trigger", "no F trigger", "without valve" })
            QVERIFY2(!brassNoAttachment(t, false) && brassAttachments(t) == 0, t);
      QCOMPARE(brassValveText("Euphonium (5 valves)"), 5);
      QCOMPARE(brassValveText("four-valve tuba"), 4);
      QCOMPARE(brassValveText("Tuba"), 0);
      QCOMPARE(brassValves(Brass::BBB_TUBA), 4);
      QCOMPARE(brassValves(Brass::BARITONE), 3);
      QCOMPARE(brassValves(Brass::TRUMPET), 3);
      QVERIFY(!brassSpecialists(Brass::HORN) && !brassSpecialists(Brass::F_TUBA));
      QVERIFY(brassSpecialists(Brass::TRUMPET) && brassSpecialists(Brass::EUPHONIUM));
      // partials (equal temperament within a quarter tone) and raised positions
      QCOMPARE(partialOf(19), 3);
      QCOMPARE(partialOf(34), 7);
      QCOMPARE(raisedPartialOf(34), 7);                     // 33.69 lies under 34
      QCOMPARE(raisedPartialOf(20), 3);                     // 19.02 under 20
      QCOMPARE(raisedPartialOf(19), 0);                     // 19 lies under no partial by 0-1
      // D3: the F attachment's six positions as I II III IV VI VII; E keeps Blatter's numbers
      QCOMPARE(slidePositionName(1, 1, false), QString("F I"));
      QCOMPARE(slidePositionName(1, 4, false), QString("F IV"));
      QCOMPARE(slidePositionName(1, 5, false), QString("F VI"));
      QCOMPARE(slidePositionName(1, 6, false), QString("F VII"));
      QCOMPARE(slidePositionName(2, 3, false), QString("E 3"));
      QCOMPARE(slidePositionName(0, 4, true), sharp + "IV");
      QCOMPARE(fingeringName(0x05), QString("1+3"));
      QCOMPARE(fingeringName(0x20 | 0x02), QString("T2"));
      QCOMPARE(fingeringName(0), QString("0"));

      // chart cells round-trip (sounding pitch; positions in printed order; + 10 raised)
      const std::vector<SlideRow>& tenor = slideRows(SlideChart::TENOR);
      auto rowAt = [&](int pitch) { for (const SlideRow& r : tenor) if (r.pitch == pitch) return &r; return (const SlideRow*)nullptr; };
      QCOMPARE(rowAt(52)->side[0], std::vector<int>({ 2, 7 }));       // E3
      QCOMPARE(rowAt(57)->side[2], std::vector<int>({ 3, 16 }));      // A3, E attachment 3, ♯6
      QVERIFY(rowAt(35)->side[0].empty() && rowAt(35)->side[1].empty()); // B1: E attachment only
      QVERIFY(rowAt(34)->pedal);
      QCOMPARE(valveRows().front().rel, -6);
      QCOMPARE(valveRows().front().fingerings.front().mask, 0x07);
      QCOMPARE(hornRows().front().written, 36);
      QCOMPARE(hornRows().front().bb, std::vector<int>({ 0x25 }));
      QCOMPARE(valveFundamental(ValveColumn::BBB_TUBA), 22);

      // entries: chart list kept whole, standard first, labels
      std::vector<BrassEntry> e = slideEntries(Brass::TENOR_TROMBONE, 0, 53);        // F3
      QCOMPARE(int(e.size()), 4);
      QCOMPARE(e[0].name, QString("I"));
      QCOMPARE(e[1].name, QString("VI"));
      QVERIFY(!e[0].extra && e[2].extra && e[2].name == "F I");
      QVERIFY(e[0].labels.contains("partial 3"));
      e = slideEntries(Brass::BASS_TROMBONE, 0, 53);
      QVERIFY(!e[2].extra);                                  // the bass trombone's F attachment
      e = slideEntries(Brass::TENOR_TROMBONE, 0, 34);        // Bb1: pedal
      QVERIFY(e[0].labels.contains("pedal, difficult"));
      // above the chart: derived; raised positions on the out-of-tune partials, unlabelled
      e = slideEntries(Brass::TENOR_TROMBONE, 0, 76);        // E5
      QVERIFY(!e.empty());
      for (const BrassEntry& x : e) {
            QVERIFY(x.derived && x.partial >= BRASS_PARTIAL_LO && x.partial <= BRASS_PARTIAL_HI);
            QVERIFY(x.raised == outOfTunePartial(x.partial));
            QVERIFY(!x.labels.contains("out of tune"));
            }
      // valves: the 4th valve a perfect 4th, may be sharp, missing valves
      e = valveEntries(Brass::EUPHONIUM, 0, 35);             // B1: 1+2+3+4
      QCOMPARE(e[0].mask, 0x0f);
      QVERIFY(e[0].playable && e[0].labels.contains("may be sharp") && e[0].partial == 2);
      e = valveEntries(Brass::BBB_TUBA, 3, 23);              // B0 on a 3-valve tuba
      QVERIFY(!e[0].playable && e[0].labels.contains("needs 4th valve"));
      QVERIFY(e.back().labels.contains("needs 5th valve"));
      // derived above the treble chart (written G4): the octave below's pattern, 0 then 1+3 (G4)
      e = valveEntries(Brass::TRUMPET, 3, 79);               // written G5
      QVERIFY(e.size() >= 2);
      QCOMPARE(e[0].mask, 0);
      QCOMPARE(e[1].mask, 0x05);
      for (const BrassEntry& x : e)
            QVERIFY(x.derived && x.partial != 7 && x.partial <= BRASS_PARTIAL_HI && !(x.mask & 8));
      QVERIFY(valveEntries(Brass::TRUMPET, 3, 98).empty()); // written D7: above partial 16
      // E♭ tuba: E♭1 open fundamental, no chart column
      e = valveEntries(Brass::EB_TUBA, 3, 39);               // Eb2
      QVERIFY(e[0].mask == 0 && e[0].partial == 2 && e[0].derived);
      // the horn: both sides
      e = valveEntries(Brass::HORN, 0, 72);                  // written C5
      bool f = false, bb = false;
      for (const BrassEntry& x : e)
            (x.mask & HORN_THUMB ? bb : f) = true;
      QVERIFY(f && bb);
      for (const BrassEntry& x : valveEntries(Brass::HORN, 0, 86))  // written D6: partial 9+, no label
            QVERIFY(!x.labels.contains("specialists"));
      QCOMPARE(brassChartPitch(Brass::HORN, 65, -9), 72);    // any horn read as in F
      QCOMPARE(brassChartPitch(Brass::TRUMPET, 70, -2), 72);
      // B5
      QString why;
      QCOMPARE(slideGlissando(Brass::TENOR_TROMBONE, 0, 53, 58, &why), 0);
      QCOMPARE(slideGlissando(Brass::TENOR_TROMBONE, 0, 53, 60, &why), 1);              // wider than a tritone
      QCOMPARE(slideGlissando(Brass::TENOR_TROMBONE, 0, 46, 48, &why), 1);              // Bb2-C3: with an F attachment
      QCOMPARE(slideGlissando(Brass::TENOR_TROMBONE, ATTACH_F, 46, 48, &why), 0);
      QCOMPARE(slideGlissando(Brass::TENOR_TROMBONE, 0, 46, 52, &why), 1);              // Bb2-E3: no partial, with or without F
      // the pedals below the charts: the E flat and F tubas' own fundamentals, the horn's, the bass trombone's F side
      e = valveEntries(Brass::EB_TUBA, 4, 27);               // Eb1
      QVERIFY(!e.empty() && e[0].mask == 0 && e[0].partial == 1 && e[0].labels.contains("pedal, difficult"));
      QVERIFY(brassCaution(Brass::EB_TUBA, false, false, 27, e).isEmpty());
      e = valveEntries(Brass::F_TUBA, 4, 22);                // Bb0
      QVERIFY(!e.empty() && !brassCaution(Brass::F_TUBA, false, false, 22, e).isEmpty());
      QVERIFY(valveEntries(Brass::F_TUBA, 3, 22).empty());   // not with three valves
      QVERIFY(!valveEntries(Brass::HORN, 0, 35).empty() && valveEntries(Brass::HORN, 0, 34).empty());   // written B1, not Bb1
      QVERIFY(!valveEntries(Brass::EUPHONIUM, 4, 23).empty() && valveEntries(Brass::EUPHONIUM, 4, 22).empty());    // B0, all four valves
      QVERIFY(valveEntries(Brass::EUPHONIUM, 3, 27).empty());
      QVERIFY(slideEntries(Brass::BASS_TROMBONE, 0, 24)[0].partial == 1);                // C1, F VII
      for (const BrassEntry& x : slideEntries(Brass::TENOR_TROMBONE, ATTACH_F, 24))
            QVERIFY(x.partial != 1);                         // not on a tenor's F side (Sevsay p. 106)
      QVERIFY(isPiccoloTrumpet("brass.trumpet.piccolo", "Piccolo Trumpet") && !isPiccoloTrumpet("brass.trumpet.c", "Trumpet in C"));
      QCOMPARE(slideGlissando(Brass::TENOR_TROMBONE, 0, 34, 28, &why), 1);
      }

void TestPlayability::brass()
      {
      MasterScore* score = readScore(DIR + "brass-tests.mscx");
      QVERIFY(score);
      PlayabilityResult r = Playability::analyse(score);
      QStringList got = htkRows(r, { "slide", "valves", "glissando" });
      QStringList want = {
            QString::fromUtf8("1 | Alto Trombone | impossible | no slide position for F2 on the alto trombone | F2"),
            QString::fromUtf8("2 | Bass Trombone | risky | B1: needs a second valve (G-flat or E) beside the F attachment; newer "
                              "instruments mostly have one (Adler p. 344; Kennan & Grantham p. 151) | B1"),
            QString::fromUtf8("2 | Tenor Trombone | risky | C2: needs an F attachment, which the part does not name (Sevsay p. 105) | C2"),
            QString::fromUtf8("2 | Trumpet in Bb | impossible | B2 (written C#3) needs a 4th valve (the trumpet has 3) | B2"),
            QString::fromUtf8("2 | Tuba | impossible | B0 needs a 4th valve (the BB♭ tuba has 3) | B0"),
            QString::fromUtf8("3 | Tenor Trombone | risky | B1: needs an F attachment and a second one, in E (Sevsay p. 105) | B1"),
            QString::fromUtf8("4 | Trumpet in Bb | risky | C7 (written D7): above the 16th partial; Blatter p. 458 allows this for horn and tuba "
                              "players and high-note trumpeters, and names no top | C7"),
            QString::fromUtf8("5 | Tenor Trombone | risky | only an F attachment, which the part does not name, has a partial that holds both notes; "
                              "without it not one slide movement: needs a lip glissando or a break (Blatter p. 471) (Bb2–C3) | Bb2"),
            QString::fromUtf8("6 | Tenor Trombone | risky | a glissando of 7 semitones, wider than a tritone; not one slide movement: needs a lip "
                              "glissando or a break (Adler p. 347) (F3–C4) | F3"),
            QString::fromUtf8("7 | Tenor Trombone | risky | a slide glissando on the pedal partial (Bb1–E1) | Bb1") };
      compare(got, want);
      // the clean bars (Tenor 1, 4, 8; Bass 1; Trombone with F 1; Alto 2; Trumpet 1, 3; Horn; Tuba 1;
      // Euphonium; Tuba in F 1, 4th valve by default) carry no mark
      QStringList m = markList(r).filter(QRegularExpression("^(?!.*notation$)"));      // C2's no-tempo mark is notation
      QCOMPARE(m.size(), 10);
      for (const QString& x : m)
            QVERIFY2(x.endsWith("impossible") || QRegularExpression("^([3-7] \\||2 \\| (35|36))").match(x).hasMatch(), qPrintable(x));
      // B4: C3 to D3 slurred, VI to IV: the slide moves in with the rising pitch
      ChordInfo ci = Playability::inspect(chordAt(score, 7 * 1920 + 960));
      QVERIFY(ci.kind == ChordInfo::Kind::SLIDE);
      QVERIFY(ci.brass.noTrueLegato && ci.brass.hasPrevious);
      QCOMPARE(ci.brass.previousName, QString("VI"));
      QVERIFY(ci.text.contains("no true legato"));
      // F3 after C3 in bar 6, not slurred: VI to I, no B4 note
      ci = Playability::inspect(chordAt(score, 5 * 1920));
      QVERIFY(!ci.brass.noTrueLegato && ci.brass.hasPrevious);
      delete score;
      }

void TestPlayability::brassLayouts()
      {
      auto count = [](const DisplayList& l, std::function<bool(const DrawItem&)> f) {
            return int(std::count_if(l.begin(), l.end(), f));
            };
      auto has = [](const DisplayList& l, const QString& t) {
            for (const DrawItem& i : l)
                  if (i.kind == DrawItem::Kind::LABEL && i.text == t)
                        return true;
            return false;
            };
      MasterScore* score = readScore(DIR + "brass-tests.mscx");
      QVERIFY(score);
      // slide, tenor bar 4 (F3): I standard (filled), VI outlined, F I and F VI extras (faint); the
      // travel from bar 3's B1 has no position, so no arrow
      ChordInfo ci = Playability::inspect(chordAt(score, 3 * 1920));
      QVERIFY(ci.kind == ChordInfo::Kind::SLIDE);
      DisplayList l = Playability::layoutDiagram(ci, 400, 260);
      QVERIFY(!l.empty() && l.front().kind == DrawItem::Kind::META);
      for (const QString& t : { "I", "II", "III", "IV", "V", "VI", "VII", "F I", "F VI" })
            QVERIFY2(has(l, t), qPrintable(t));
      QCOMPARE(count(l, [](const DrawItem& i) { return i.kind == DrawItem::Kind::CIRCLE && !i.stroke.isValid(); }), 1);
      QCOMPARE(count(l, [](const DrawItem& i) { return i.kind == DrawItem::Kind::CIRCLE && i.stroke.isValid(); }), 3);
      // the standard's circle sits left of the VI alternative's (I is in)
      std::vector<double> xs;
      for (const DrawItem& i : l)
            if (i.kind == DrawItem::Kind::CIRCLE)
                  xs.push_back(i.x);
      QVERIFY(xs[0] < xs[1]);
      QVERIFY(Playability::layoutDiagram(ci, 60, 260).empty());
      // B4 bar 8, D3: the arrow from VI and the legato note
      ci = Playability::inspect(chordAt(score, 7 * 1920 + 960));
      l = Playability::layoutDiagram(ci, 400, 260);
      QVERIFY(has(l, QString(QChar(0x25C0))));               // moving in, toward I
      QVERIFY(has(l, "slurred, slide moving with the pitch: no true legato"));

      // valves, the horn (bar 1, written C5): F side and B♭ side large, thumb buttons
      int horn = 5;
      ci = Playability::inspect(chordAt(score, 0, score->parts().at(horn)->startTrack()));
      QVERIFY(ci.kind == ChordInfo::Kind::VALVES && ci.brass.horn);
      l = Playability::layoutDiagram(ci, 400, 260);
      QVERIFY(has(l, "F side") && has(l, QString("B") + QChar(0x266D) + " side"));
      // five sets of T + 3 valves = 20 buttons; the two large ones: 0 and T0, one button pressed (T)
      QCOMPARE(count(l, [](const DrawItem& i) { return i.kind == DrawItem::Kind::CIRCLE; }), 20);
      QCOMPARE(count(l, [](const DrawItem& i) { return i.kind == DrawItem::Kind::LABEL && i.text == "T"; }), 5);
      // the euphonium's B1: four valves all pressed, labelled may be sharp
      ci = Playability::inspect(chordAt(score, 0, score->parts().at(7)->startTrack()));
      QVERIFY(ci.kind == ChordInfo::Kind::VALVES && ci.brass.valves == 4);
      l = Playability::layoutDiagram(ci, 400, 260);
      QVERIFY(has(l, "partial 2, may be sharp"));
      delete score;
      }

//---------------------------------------------------------
//   W2/B1 woodwind and brass register x dynamic (SPEC-w2b1; tools/playability/gen_winddyn_tests.py)
//---------------------------------------------------------

static const WindDynRule* windRule(const char* id)
      {
      for (const WindDynRule& r : Ms::windDynRules())
            if (QString(r.id) == id)
                  return &r;
      return nullptr;
      }

void TestPlayability::windDynRules()
      {
      // the generated table: 11 W2/B1 marks, 8 SX register rows and 5 panel notes, the spec's bands
      int marks = 0, notes = 0, reg = 0;
      for (const WindDynRule& r : Ms::windDynRules()) {
            if (r.reg)
                  reg++;
            else
                  (r.kind == WindDynKind::NOTE ? notes : marks)++;
            }
      QCOMPARE(marks, 11);
      QCOMPARE(notes, 5);
      QCOMPARE(reg, 8);
      // F1 (plan-sax-recorders-v2, 2026-12-22): the saxophones' soft low notes are dark yellow (Blatter p. 127)
      QVERIFY(windRule("W2-SAX-LOW-B") && windRule("W2-SAX-LOW-B")->kind == WindDynKind::WARNING);
      const WindDynRule* r = windRule("W2-OB-HIGH");
      QVERIFY(r && r->lo == 89 && r->hi == 93 && r->level == WindLevel::FFF && r->kind == WindDynKind::RED && !r->written);
      // the owner, 2026-12-26: the trumpet's high pp is dark yellow; the other D16 reds stay
      r = windRule("B1-TPT-HIGH");
      QVERIFY(r && r->lo == 83 && r->hi == 86 && r->kind == WindDynKind::WARNING && QString(r->text).contains("very hard")
              && QString(r->text).contains("almost impossible at the very top (Sevsay p. 120), hard (Sevsay p. 102)") && QString(r->text).contains("Blatter p. 161"));
      QVERIFY(windRule("W2-OB-LOW-B")->kind == WindDynKind::RED);
      r = windRule("B1-TPT-LOW");
      QVERIFY(r && r->lo == 54 && r->hi == 59 && r->written && r->instruments.size() == 3);
      QVERIFY(!windRule("W2-CL-HIGH"));                                  // removed by the owner, 2026-10-10
      // levels: soft = pp or softer, p/mp = exactly p or mp, fff = 126 or more (MuseScore's fff)
      using Playability::windLevelMatches;
      for (int v : { 16, 33, 40 })
            QVERIFY(windLevelMatches(WindLevel::SOFT, v) && !windLevelMatches(WindLevel::P_MP, v));
      for (int v : { 41, 49, 64, 72 })
            QVERIFY(!windLevelMatches(WindLevel::SOFT, v) && windLevelMatches(WindLevel::P_MP, v));
      for (int v : { 73, 80, 96 })
            QVERIFY(!windLevelMatches(WindLevel::SOFT, v) && !windLevelMatches(WindLevel::P_MP, v) && !windLevelMatches(WindLevel::FFF, v));
      QVERIFY(!windLevelMatches(WindLevel::FFF, 112) && !windLevelMatches(WindLevel::FFF, 125));
      QVERIFY( windLevelMatches(WindLevel::FFF, 126) && windLevelMatches(WindLevel::FFF, 127));
      QVERIFY(windLevelMatches(WindLevel::ANY, 1) && windLevelMatches(WindLevel::ANY, 127));
      }

void TestPlayability::windDynamics()
      {
      MasterScore* score = readScore(DIR + "wind-dyn-tests.mscx");
      QVERIFY(score);
      PlayabilityResult r = Playability::analyse(score);
      auto row = [](int bar, const char* staff, const char* id, const char* notes) {
            const WindDynRule* w = windRule(id);
            return rowText(bar, staff, w->kind == WindDynKind::RED ? "impossible" : "risky",
                           QString(w->text) + " (" + w->source + ")", notes);
            };
      QStringList got = htkRows(r, { "dynamic" });
      QStringList want = {
            // flute B6-D7 soft: the band's edges (A#6, D#7 outside), p clean
            row(1, "Flute", "W2-FL-HIGH", "B6"), row(1, "Flute", "W2-FL-HIGH", "D7"),
            // oboe: Bb3-D4 red at pp, dark yellow at mp; Eb4-F4 soft only; F6-A6 at fff only
            row(1, "Oboe", "W2-OB-LOW-B", "Bb3"), row(1, "Oboe", "W2-OB-LOW-B", "D4"), row(1, "Oboe", "W2-OB-LOW-C", "Eb4"),
            row(2, "Oboe", "W2-OB-LOW-C", "F4"),
            row(3, "Oboe", "W2-OB-LOW-A", "Bb3"), row(3, "Oboe", "W2-OB-LOW-A", "D4"),
            row(5, "Oboe", "W2-OB-HIGH", "F6"), row(5, "Oboe", "W2-OB-HIGH", "A6"),
            // the diminuendo p -> pp: 49, 45, 41 (still p), 37 (pp)
            row(7, "Oboe", "W2-OB-LOW-A", "Bb3"), row(7, "Oboe", "W2-OB-LOW-A", "Bb3"), row(7, "Oboe", "W2-OB-LOW-A", "Bb3"),
            row(7, "Oboe", "W2-OB-LOW-B", "Bb3"),
            row(10, "Oboe", "W2-OB-LOW-B", "Bb3"),
            row(1, "Bassoon", "W2-BSN-LOW", "Bb1"), row(1, "Bassoon", "W2-BSN-LOW", "F2"),
            // saxophones by written pitch (Bb3-F4), named sounding
            row(1, "Alto Saxophone", "W2-SAX-LOW-B", "Db3"), row(1, "Alto Saxophone", "W2-SAX-LOW-B", "Ab3"),
            row(2, "Alto Saxophone", "W2-SAX-LOW-A", "Db3"), row(2, "Alto Saxophone", "W2-SAX-LOW-A", "Ab3"),
            row(1, "Tenor Saxophone", "W2-SAX-LOW-B", "Ab2"), row(1, "Tenor Saxophone", "W2-SAX-LOW-B", "Eb3"),
            row(2, "Tenor Saxophone", "W2-SAX-LOW-A", "Ab2"),
            row(1, "Baritone Saxophone", "W2-SAX-LOW-B", "Ab2"),
            row(2, "Baritone Saxophone", "W2-SAX-LOW-A", "Db2"),
            row(1, "Soprano Saxophone", "W2-SAX-LOW-B", "Ab3"),
            // horn D5-F5 sounding (written A5-C6)
            row(1, "Horn in F", "B1-HN-HIGH", "D5"), row(1, "Horn in F", "B1-HN-HIGH", "F5"),
            // trumpets by written pitch: B5-D6 (red until 2026-12-26) and F#3-B3 dark yellow, both soft only
            row(1, "Trumpet in Bb", "B1-TPT-HIGH", "A5"), row(1, "Trumpet in Bb", "B1-TPT-HIGH", "C6"),
            row(2, "Trumpet in Bb", "B1-TPT-LOW", "E3"), row(2, "Trumpet in Bb", "B1-TPT-LOW", "A3"),
            row(1, "Trumpet in C", "B1-TPT-HIGH", "B5"), row(1, "Trumpet in C", "B1-TPT-HIGH", "D6"),
            row(2, "Trumpet in C", "B1-TPT-LOW", "F#3"), row(2, "Trumpet in C", "B1-TPT-LOW", "B3") };
      want.sort();
      compare(got, want);
      QCOMPARE(got, want);

      // the marks of the woodwind staves (the brass staves also carry the valve check's)
      QStringList m;
      for (const QString& x : marks(score, r))
            if (!x.startsWith("Horn") && !x.startsWith("Trumpet") && !x.startsWith("Cornet"))
                  m << x;
      QStringList wantMarks = {
            "Flute | 480 | 95 | outOfReach", "Flute | 960 | 98 | outOfReach",
            "Oboe | 480 | 58 | impossible", "Oboe | 960 | 62 | impossible", "Oboe | 1440 | 63 | outOfReach",
            "Oboe | 1920 | 65 | outOfReach",
            "Oboe | 4320 | 58 | outOfReach", "Oboe | 4800 | 62 | outOfReach",
            "Oboe | 8160 | 89 | impossible", "Oboe | 8640 | 93 | impossible",
            "Oboe | 11520 | 58 | outOfReach", "Oboe | 12000 | 58 | outOfReach", "Oboe | 12480 | 58 | outOfReach",
            "Oboe | 12960 | 58 | impossible", "Oboe | 17280 | 58 | impossible",
            "Bassoon | 480 | 34 | outOfReach", "Bassoon | 960 | 41 | outOfReach",
            // W2-SAX-LOW-B dark yellow since F1 (2026-12-22)
            "Alto Saxophone | 480 | 49 | outOfReach", "Alto Saxophone | 960 | 56 | outOfReach",
            "Alto Saxophone | 2400 | 49 | outOfReach", "Alto Saxophone | 2880 | 56 | outOfReach",
            "Tenor Saxophone | 0 | 44 | outOfReach", "Tenor Saxophone | 480 | 51 | outOfReach",
            "Tenor Saxophone | 1920 | 44 | outOfReach",
            "Baritone Saxophone | 0 | 44 | outOfReach", "Baritone Saxophone | 2400 | 37 | outOfReach",
            "Soprano Saxophone | 0 | 56 | outOfReach",
            // G7 (notation): more than 4 ledger lines (flute B6-D#7, oboe A#6)
            "Flute | 1440 | 99 | notation", "Flute | 1920 | 95 | notation", "Flute | 2400 | 98 | notation", "Oboe | 9120 | 94 | notation",
            // C1-CLEF-CHANGE (notation, replaced G7 for the bassoon): G4 Ab4 Eb5 E5 in bass clef, 3+ ledger lines in a row
            "Bassoon | 3840 | 67 | notation", "Bassoon | 4320 | 68 | notation", "Bassoon | 4800 | 75 | notation",
            "Bassoon | 5280 | 76 | notation",
            // C2: no tempo marking, the top staff's first chord
            "Flute | 0 | 94 | notation" };
      wantMarks.sort();
      compare(m, wantMarks);
      QCOMPARE(m, wantMarks);
      // the brass staves: the W2/B1 marks are there; the cornet (not covered) has none
      QStringList all = marks(score, r);
      for (const char* x : { "Horn in F | 480 | 74 | outOfReach", "Horn in F | 960 | 77 | outOfReach",
                             "Trumpet in Bb | 480 | 81 | outOfReach", "Trumpet in Bb | 960 | 84 | outOfReach",
                             "Trumpet in Bb | 2400 | 52 | outOfReach", "Trumpet in Bb | 2880 | 57 | outOfReach",
                             "Trumpet in C | 480 | 83 | outOfReach", "Trumpet in C | 960 | 86 | outOfReach",
                             "Trumpet in C | 2400 | 54 | outOfReach", "Trumpet in C | 2880 | 59 | outOfReach" })
            QVERIFY2(all.contains(x), x);
      for (const QString& x : all)
            QVERIFY2(!x.startsWith("Cornet"), qPrintable(x));

      // the panel: every rule a note falls under, panel notes at any level unless the rule names one
      auto notesAt = [&](int staff, int tick) {
            return Playability::inspect(chordAt(score, tick, staff * VOICES)).windNotes;
            };
      auto line = [](const char* note, const char* id) {
            const WindDynRule* w = windRule(id);
            return QString(note) + ": " + w->text + " (" + w->source + ")";
            };
      const int BAR = 1920, Q = 480;
      // flute B3-B4 (A#3 and C5 outside)
      QVERIFY(notesAt(0, 2 * BAR).isEmpty());
      QCOMPARE(notesAt(0, 2 * BAR + Q), QStringList({ line("B3", "W2-FL-LOW") }));
      QCOMPARE(notesAt(0, 2 * BAR + 2 * Q), QStringList({ line("B4", "W2-FL-LOW") }));
      QVERIFY(notesAt(0, 2 * BAR + 3 * Q).isEmpty());
      // a marked note names its rule too (oboe Bb3 at pp)
      QCOMPARE(notesAt(1, Q), QStringList({ line("Bb3", "W2-OB-LOW-B") }));
      // bassoon Ab4-Eb5
      QVERIFY(notesAt(2, 2 * BAR).isEmpty());
      QCOMPARE(notesAt(2, 2 * BAR + Q), QStringList({ line("Ab4", "W2-BSN-TOP") }));
      QCOMPARE(notesAt(2, 2 * BAR + 2 * Q), QStringList({ line("Eb5", "W2-BSN-TOP") }));
      QVERIFY(notesAt(2, 2 * BAR + 3 * Q).isEmpty());
      // piccolo D5-E6 sounding (written D4-E5)
      QVERIFY(notesAt(11, 0).isEmpty());
      QCOMPARE(notesAt(11, Q), QStringList({ line("D5", "W2-PIC-LOW") }));
      QCOMPARE(notesAt(11, 2 * Q), QStringList({ line("E6", "W2-PIC-LOW") }));
      QVERIFY(notesAt(11, 3 * Q).isEmpty());
      // alto flute G3-F4 sounding
      QVERIFY(notesAt(12, 0).isEmpty());
      QCOMPARE(notesAt(12, Q), QStringList({ line("G3", "W2-AFL-LOW") }));
      QCOMPARE(notesAt(12, 2 * Q), QStringList({ line("F4", "W2-AFL-LOW") }));
      QVERIFY(notesAt(12, 3 * Q).isEmpty());
      // clarinet top: no rule (the owner removed the panel note, 2026-10-10)
      QVERIFY(notesAt(13, 0).isEmpty());
      QVERIFY(notesAt(13, Q).isEmpty());
      QVERIFY(notesAt(13, BAR).isEmpty());
      QVERIFY(notesAt(14, 0).isEmpty());
      // E-flat clarinet Ab6-C7 sounding (written F6-A6)
      QVERIFY(notesAt(15, 0).isEmpty());
      QCOMPARE(notesAt(15, Q), QStringList({ line("Ab6", "W2-ECL-TOP") }));
      QCOMPARE(notesAt(15, 2 * Q), QStringList({ line("C7", "W2-ECL-TOP") }));
      QVERIFY(notesAt(15, 3 * Q).isEmpty());
      // the cornet is not covered
      QVERIFY(notesAt(10, 0).isEmpty());
      // panel notes make no mark (the rows are all listed above)
      for (const QString& x : all)
            QVERIFY2(!x.startsWith("Piccolo") && !x.startsWith("Alto Flute") && !x.startsWith("Clarinet")
                     && !x.startsWith("Eb Clarinet"), qPrintable(x));
      delete score;
      }

//---------------------------------------------------------
//   SX saxophone altissimo and F2 (the written pitch from the part's transposition): research/plan-sax-recorders-v2.md
//   section 2; saxalt-tests.mscx from tools/playability/gen_saxalt_tests.py (its docstring lists every bar)
//---------------------------------------------------------

void TestPlayability::saxAltissimo()
      {
      MasterScore* score = readScore(DIR + "saxalt-tests.mscx");
      QVERIFY(score);
      PlayabilityResult r = Playability::analyse(score);
      auto row = [](int bar, const char* staff, const char* id, const char* notes) {
            const WindDynRule* w = windRule(id);
            return rowText(bar, staff, "risky", QString(w->text) + " (" + w->source + ")", notes);
            };
      const char* A = "Alto Saxophone";
      QStringList want = {
            row(1, A, "SX1-FSHARP", "A5"), row(1, A, "SX2-ALT-LOW", "Bb5"), row(1, A, "SX2-ALT-LOW", "Eb6"),
            row(2, A, "SX3-ALT-HIGH", "E6"), row(2, A, "SX3-ALT-HIGH", "G6"), row(2, A, "SX3-ALT-HIGH", "Bb6"),
            row(2, A, "SX3-ALT-HIGH", "A6"),
            row(3, A, "SX2-ALT-LOW", "Bb5"),                                   // written G5 under an 8va line
            row(5, A, "SX3-ALT-HIGH", "E6"),                                   // tied: one row
            row(6, A, "SX3-ALT-HIGH", "E6"), row(6, A, "SX2-ALT-LOW", "C6"),   // the grace note, then the main note
            row(7, A, "SX2-ALT-LOW", "Bb5"),                                   // eight G6: one row
            row(9, A, "SX2-ALT-LOW", "C6"), row(9, A, "SX2-ALT-LOW", "Bb5"),
            row(10, A, "SX3-ALT-HIGH", "E6"),                                  // pp: no soft-top row (D21)
            row(1, "Tenor Saxophone", "SX1-FSHARP", "E5"), row(1, "Tenor Saxophone", "SX2-ALT-LOW", "F5"),
            row(1, "Tenor Saxophone", "SX2-ALT-LOW", "Bb5"), row(1, "Tenor Saxophone", "SX3-ALT-HIGH", "B5"),
            // the generic id with the alto's transposition (F2): the alto's written pitches; W2 at its written Bb3
            row(1, "Alto Sax", "SX1-FSHARP", "A5"), row(1, "Alto Sax", "SX2-ALT-LOW", "Bb5"),
            row(2, "Alto Sax", "W2-SAX-LOW-B", "Db3"),
            // no transposition (F2): neither SX nor W2 on "Sax"
            row(1, "Baritone Saxophone", "SX1-FSHARP", "A4"), row(1, "Baritone Saxophone", "SX4-BAR", "Bb4"),
            row(1, "Baritone Saxophone", "SX4-BAR", "Eb5"), row(1, "Baritone Saxophone", "SX3-ALT-HIGH", "E5"),
            row(1, "Soprano Saxophone", "SX1-FSHARP", "E6"), row(1, "Soprano Saxophone", "SX4-SOP", "F6"),
            row(1, "Soprano Saxophone", "SX4-SOP", "A6"), row(1, "Soprano Saxophone", "SX4-SOP", "Bb6"),
            row(2, "Soprano Saxophone", "SX3-ALT-HIGH", "B6"),
            row(1, "Sopranino Saxophone", "SX5-SOPRANINO", "G6"), row(1, "Sopranino Saxophone", "SX5-SOPRANINO", "Bb6"),
            row(1, "Sopranino Saxophone", "SX5-SOPRANINO", "E7"),
            row(1, "Bass Saxophone", "SX6-BASS", "D4"), row(1, "Bass Saxophone", "SX6-BASS", "Bb4"),
            row(1, "Contrabass Saxophone", "SX7-CONTRABASS", "A3"),
            // critic 2026-12-23: a rest ends a run; the generic id sized by its transposition; an octave slip in the part's
            // transposition read with the alto's; a plural name; a trilled B6 (W5 too, kind "trill"); after a change to flute
            // nothing
            row(2, "Tenor Saxophone", "SX2-ALT-LOW", "F5"), row(2, "Tenor Saxophone", "SX2-ALT-LOW", "F5"),
            row(1, "Bari", "SX1-FSHARP", "A4"), row(1, "Bari", "SX4-BAR", "Bb4"),
            row(1, "Alto Saxophone 3", "SX1-FSHARP", "A5"), row(1, "Alto Saxophones 1-2", "SX1-FSHARP", "A5"),
            row(1, "Alto Saxophone 4", "SX2-ALT-LOW", "D6") };
      // nothing on "Trumpet in Bb 2" (-14) and "English Horn 2" (-19): a part transposition other than the wind data's
      // skips the written-pitch rules outside the saxophones
      // nothing on the contrabass's pp Bb3 (no W2-SAX-LOW for the new wind data) nor on the melody saxophone
      want.sort();
      QStringList got = htkRows(r, { "register", "dynamic" });
      compare(got, want);
      // marks: every note of the run, the grace note, written F#7 (sounding A6, above MuseScore's professional top):
      // dark yellow, never red
      QStringList m = marks(score, r);
      for (int t : { 11520, 12000, 12480, 12960, 13440, 13920, 14400, 14880 })
            QVERIFY2(m.contains(QString("Alto Saxophone | %1 | 82 | outOfReach").arg(t)), qPrintable(QString::number(t)));
      QVERIFY(m.contains("Alto Saxophone | 9600 | 88 | outOfReach"));
      QVERIFY(m.contains("Alto Saxophone | 3360 | 93 | outOfReach"));
      for (const QString& x : m)
            QVERIFY2(x.endsWith("notation") || (!x.startsWith("Sax |") && !x.startsWith("Melody") && !x.contains("impossible")),
                     qPrintable(x));
      bool trill = false;
      for (const PlayabilityRow& pr : r.rows)
            trill |= pr.kind == "trill" && pr.staff == "Alto Saxophone 4" && pr.reason.contains("above written A6");
      QVERIFY(trill);
      for (const PlayabilityRow& pr : r.rows)
            QVERIFY2((pr.staff != "Trumpet in Bb 2" && pr.staff != "English Horn 2")
                     || (pr.kind != "dynamic" && pr.kind != "register" && pr.kind != "trill"),
                     qPrintable(pr.staff + " | " + pr.kind + " | " + pr.reason));
      // concert pitch on: the same rows
      score->style().set(Sid::concertPitch, true);
      PlayabilityResult r2 = Playability::analyse(score);
      compare(htkRows(r2, { "register", "dynamic" }), want);
      // the rule table
      const WindDynRule* w = windRule("SX2-ALT-LOW");
      QVERIFY(w && w->reg && w->run && w->written && w->lo == 91 && w->hi == 96 && w->kind == WindDynKind::WARNING);
      w = windRule("SX3-ALT-HIGH");
      QVERIFY(w && w->reg && !w->run && w->lo == 97 && w->hi == 127);
      // F3 / F4: the graph's tops from Kennan & Grantham p. 357 n. 1 (sopranino, bass: written Eb6); the contrabass's
      // range from Sevsay p. 87 (written Bb3-F6); soprano to baritone keep Adler's G6
      using Playability::windData;
      QCOMPARE(windData().at("sopranino-saxophone").rangeHi, 90);
      QCOMPARE(windData().at("bass-saxophone").rangeHi, 61);
      QCOMPARE(windData().at("alto-saxophone").rangeHi, 82);
      QVERIFY(windData().at("contrabass-saxophone").rangeLo == 25 && windData().at("contrabass-saxophone").rangeHi == 56);
      delete score;
      }

//---------------------------------------------------------
//   recorders (REC-*): research/plan-sax-recorders-v2.md section 3; recorder-tests.mscx from
//   tools/playability/gen_recorder_tests.py (its docstring lists every bar)
//---------------------------------------------------------

void TestPlayability::recorders()
      {
      using namespace Playability;
      MasterScore* score = readScore(DIR + "recorder-tests.mscx");
      QVERIFY(score);
      PlayabilityResult r = Playability::analyse(score);
      const QString D = QString(QChar(0x2013)), E = QString(QChar(0x2026));
      auto band = [&](const char* lo, const char* hi, bool sevsay = true) {
            return QString(lo) + D + hi + ", " + (sevsay ? "Sevsay p. 137; " : "") + "Blatter p. 302 Ex. 6.42"; };
      auto low = [&](const char* size, const QString& b, const char* ms) {
            return QString("below every source's range for the %1 recorder: the books' (%2) and MuseScore's professional range "
                           "(from %3); no source names a lower note (solo and section)").arg(size, b, ms); };
      auto below = [&](const char* size, const QString& b) {
            return QString("below the books' range for the %1 recorder (%2), inside MuseScore's professional range: some "
                           "instruments have auxiliary keys (Sevsay p. 137) (solo and section)").arg(size, b); };
      auto high = [&](const char* size, const QString& b) {
            return QString("above the books' typical range for the %1 recorder (%2), inside MuseScore's professional range: the "
                           "sources disagree (solo and section)").arg(size, b); };
      auto both = [&](const char* size, const QString& b) {
            return QString("above the books' typical range for the %1 recorder (%2) and MuseScore's professional range "
                           "(solo and section)").arg(size, b); };
      auto ms = [&](const char* size, const QString& b) {
            return QString("inside the books' range for the %1 recorder (%2), outside MuseScore's professional range "
                           "(solo and section)").arg(size, b); };
      auto byName = [&](const char* size, const QString& b) {
            return QString("below the books' range for the %1 recorder (%2); the size is read from the part's name and the part "
                           "has MuseScore's generic recorder range: choose the size in the Instruments dialog (solo and section)")
                   .arg(size, b); };
      auto nameTeal = [&](const char* size) {
            return QString("size read from the name (%1 recorder): MuseScore checks the part with its generic recorder range; "
                           "choose the size in the Instruments dialog").arg(size); };
      auto out = [&](const char* size, const QString& b) {
            return QString("outside the books' range for the %1 recorder (%2), the octave assumed (the clef does not settle it) "
                           "(solo and section)").arg(size, b); };
      const QString sn = band("F5", "G7"), so = band("C5", "D7"), al = band("F4", "G6"), te = band("C4", "D6"),
                    ba = band("F3", "G5"), gb = band("C3", "D5"), cb = band("F2", "G4", false);
      auto red = [](int bar, const QString& staff, const QString& why, const char* n) { return rowText(bar, staff, "impossible", why, n); };
      auto dy = [](int bar, const QString& staff, const QString& why, const char* n) { return rowText(bar, staff, "risky", why, n); };
      QStringList want = {
            red(1, "Sopranino Recorder", low("sopranino", sn, "F5"), "E5"), dy(1, "Sopranino Recorder", both("sopranino", sn), "G#7"),
            red(1, "Soprano Recorder", low("soprano", so, "C5"), "B4"), dy(1, "Soprano Recorder", high("soprano", so), "D#7"),
            dy(2, "Soprano Recorder", both("soprano", so), "G#7"),
            red(3, "Soprano Recorder", low("soprano", so, "C5"), "B4"),        // a grace note
            red(4, "Soprano Recorder", low("soprano", so, "C5"), "B4"),        // tied: one row
            red(1, "Alto Recorder", low("alto", al, "E4"), "Eb4"), dy(1, "Alto Recorder", below("alto", al), "E4"),
            dy(2, "Alto Recorder", high("alto", al), "G#6"), dy(2, "Alto Recorder", high("alto", al), "C7"),
            dy(2, "Alto Recorder", both("alto", al), "C#7"),
            red(1, "Tenor Recorder", low("tenor", te, "C4"), "B3"), dy(1, "Tenor Recorder", high("tenor", te), "D#6"),
            dy(2, "Tenor Recorder", high("tenor", te), "G6"), dy(2, "Tenor Recorder", both("tenor", te), "G#6"),
            red(1, "Bass Recorder", low("bass", ba, "F3"), "E3"), dy(1, "Bass Recorder", ms("bass", ba), "F#5"),
            dy(1, "Bass Recorder", ms("bass", ba), "G5"), dy(2, "Bass Recorder", both("bass", ba), "G#5"),
            red(1, "Greatbass Recorder", low("great bass", gb, "C3"), "B2"), dy(1, "Greatbass Recorder", ms("great bass", gb), "C#5"),
            dy(1, "Greatbass Recorder", ms("great bass", gb), "D5"), dy(2, "Greatbass Recorder", both("great bass", gb), "D#5"),
            red(1, "Contrabass Recorder", low("contrabass", cb, "F2"), "E2"), dy(1, "Contrabass Recorder", ms("contrabass", cb), "F#4"),
            dy(1, "Contrabass Recorder", ms("contrabass", cb), "G4"), dy(2, "Contrabass Recorder", both("contrabass", cb), "G#4"),
            // the octave not settled: a shift, teal on the notes MuseScore colours that fit after it; the rest never red
            rowText(1, "Soprano Recorder 2", "notation",
                    "the clef does not give the soprano recorder's octave (Blatter p. 301: it sounds an octave above the written "
                    "note): MuseScore reads and plays the part an octave low; use the treble 8va clef", "C4 " + E + " B4 (2 notes)"),
            dy(2, "Soprano Recorder 2", out("soprano", so), "B3"),
            rowText(1, "Alto Recorder 2", "notation",
                    "the clef does not give the alto recorder's octave (Blatter p. 301: it sounds as written): MuseScore reads "
                    "and plays the part an octave high; use a clef without an octave sign", "G7"),
            // no size: MuseScore's generic range; E2 is outside every size
            rowText(1, "Recorder", "notation",
                    "recorder size not set: MuseScore checks this part with its generic (soprano-like) range; choose the size in "
                    "the Instruments dialog (Sevsay p. 137, Blatter p. 301: each size has its own range)", "F4 " + E + " B4 (2 notes)"),
            // the size by name on the generic id: the books alone, dark yellow (the part has MuseScore's generic range)
            dy(1, QString::fromUtf8("Altblockflöte"), byName("alto", al), "Eb4"),
            dy(1, "Treble Recorder", byName("alto", al), "Eb4"),
            rowText(1, "Treble Recorder", "notation", nameTeal("alto"), "F4 " + E + " B4 (4 notes)"),
            // the id and the name disagree; a size change mid-part (and a plural name)
            red(1, "Descant Recorder 2", low("alto", al, "E4") + "; the part is set up as the alto recorder, its name says soprano", "Eb4"),
            red(1, "Recorders", low("soprano", so, "C5"), "B4"), red(2, "Recorders", low("alto", al, "E4"), "Eb4"),
            dy(1, "Descant Recorder", byName("soprano", so), "B4"),
            // follow-up: the instrument in force's own name gives the size (no "name says" after the change to soprano)
            red(1, "Alto Recorder 3", low("alto", al, "E4"), "Eb4"), red(2, "Alto Recorder 3", low("soprano", so, "C5"), "B4"),
            // follow-up: unsettled, read as stored (shift 0), a size from the name: the same teal row as settled notes
            rowText(1, "Bass Recorder 3", "notation", nameTeal("bass"), "F3 " + E + " G4 (3 notes)"),
            rowText(1, "Tenor Recorder 2", "notation", nameTeal("tenor"), "C4 " + E + " B4 (3 notes)") };
      // clean: Soprano Recorder 3 and Bass Recorder 2 (shift 0 fits), Soprano Recorder 4 (8va line), "Alto" (no family
      // word), Flauto (a flute)
      want.sort();
      compare(htkRows(r, { "recorderRange", "recorderOctave", "recorderSize" }), want);
      QStringList m = marks(score, r);
      QVERIFY(m.contains("Soprano Recorder | 3840 | 71 | impossible"));          // the grace B4 of bar 3
      QVERIFY(m.contains("Soprano Recorder 2 | 0 | 60 | notation"));
      QVERIFY(m.contains("Soprano Recorder 2 | 1920 | 59 | outOfReach"));
      QVERIFY(!m.contains("Soprano Recorder 2 | 960 | 72 | notation"));          // C5 inside MuseScore's amateur range
      // MuseScore's range colours: the books' band where the octave is settled (or read as stored)
      auto inside = [&](int tick, int track) { return int(r.rangeInside.value(chordAt(score, tick, track)->notes().front(), 0)); };
      QCOMPARE(inside(960, 4 * VOICES), int(RANGE_LOW_INSIDE | RANGE_HIGH_INSIDE));    // bass recorder F#5, above MuseScore's 77
      QCOMPARE(inside(480, 2 * VOICES), int(RANGE_HIGH_INSIDE));                       // alto E4, below the books' F4
      QCOMPARE(inside(0, 7 * VOICES), 0);                                              // the octave assumed (shift +12)
      score->doLayout();
      QVERIFY(hidesStockRange(chordAt(score, 1440, 4 * VOICES)->notes().front()));      // bass recorder G5: no MuseScore red
      QVERIFY(!hidesStockRange(chordAt(score, 0, 4 * VOICES)->notes().front()));        // E3, below every source: red stays
      // the size by id and by name
      QCOMPARE(recorderSize("wind.flutes.recorder.alto", "Flute"), 2);
      QCOMPARE(recorderSize("wind.flutes.recorder", "Recorder"), REC_SIZE_GENERIC);
      QCOMPARE(recorderSize("wind.flutes.recorder", QString::fromUtf8("Altblockflöte")), 2);
      QCOMPARE(recorderSize("wind.flutes.recorder", "Treble Recorder"), 2);
      QCOMPARE(recorderSize("wind.flutes.recorder", "Alto Rec."), 2);              // the generic id: no family word needed
      QCOMPARE(recorderSize("wind.flutes.recorder", "Descant Recorder"), 1);
      QCOMPARE(recorderSize("wind.flutes.recorder", QString::fromUtf8("Großbassblockflöte")), 5);
      QCOMPARE(recorderSize("wind.flutes.recorder", QString::fromUtf8("flûte à bec ténor")), 3);
      QCOMPARE(recorderSize("", "Alto"), REC_SIZE_NONE);
      QCOMPARE(recorderSize("", "Alto Recorder"), 2);
      QCOMPARE(recorderSize("wind.flutes.flute", "Flauto"), REC_SIZE_NONE);
      QCOMPARE(recorderSize("wind.flutes.recorder.garklein", "Garklein Recorder"), REC_SIZE_NONE);
      delete score;
      }

//---------------------------------------------------------
//   W5 woodwind trills and two-note tremolos (SPEC-w5; tools/playability/gen_windtrill_tests.py)
//---------------------------------------------------------

static const WindTrillRule* trillRule(const char* id)
      {
      for (const WindTrillRule& r : Ms::windTrillRules())
            if (QString(r.id) == id)
                  return &r;
      return nullptr;
      }

void TestPlayability::windTrillRules()
      {
      // the generated table: 19 marks and 1 panel note, each mark "(solo and section)"
      int marks = 0, notes = 0;
      for (const WindTrillRule& r : Ms::windTrillRules()) {
            (r.kind == WindTrillKind::NOTE ? notes : marks)++;
            if (r.kind != WindTrillKind::NOTE)
                  QVERIFY2(QString(r.text).contains("(solo and section)"), r.id);
            }
      QCOMPARE(marks, 19);
      QCOMPARE(notes, 1);
      const WindTrillRule* r = trillRule("W5-FL-HIGH");
      QVERIFY(r && r->clauses.size() == 1 && r->clauses[0].trill && !r->clauses[0].tremolo
              && r->clauses[0].mainLo == 91 && r->clauses[0].mainHi == 127 && !r->written);
      r = trillRule("W5-OB-HIGH");                          // above D6: from Eb6
      QVERIFY(r && r->clauses[0].mainLo == 87 && r->written && r->instruments.size() == 2);
      r = trillRule("W5-SAX-HIGH");                         // above written A6: from A#6
      QVERIFY(r && r->clauses[0].mainLo == 94 && r->written && r->instruments.size() == 7);
      r = trillRule("W5-BSN-LOW");                          // Bb1-Gb2, trills and tremolos, first and exclusive
      QVERIFY(r && r->exclusive && r->clauses[0].noteLo == 34 && r->clauses[0].noteHi == 42 && r->clauses[0].trill
              && r->clauses[0].tremolo && r->kind == WindTrillKind::WARNING);
      // the owner, 2026-12-26: Db2-Eb2 is the bassoon's only red, first; then Adler's list, Kennan & Grantham's trills, Blatter's
      QStringList bassoon;
      for (const WindTrillRule& x : Ms::windTrillRules())
            for (const char* i : x.instruments)
                  if (QString(i) == "bassoon") {
                        QCOMPARE(x.kind == WindTrillKind::RED, QString(x.id) == "W5-BSN-DB2-EB2");
                        bassoon << x.id;
                        }
      QCOMPARE(QStringList(bassoon.mid(0, 5)), QStringList({ "W5-BSN-DB2-EB2", "W5-BSN-LOW-ADLER", "W5-BSN-LOW-KG", "W5-BSN-LOW", "W5-BSN-FLATS" }));
      r = trillRule("W5-BSN-DB2-EB2");
      QVERIFY(r && r->exclusive && r->clauses.size() == 1 && r->clauses[0].trill && r->clauses[0].tremolo
              && QString(r->text).contains("key made for it") && QString(r->text).contains("Adler p. 223"));
      QCOMPARE(int(trillRule("W5-BSN-LOW-ADLER")->clauses.size()), 5);
      // each names only its own books
      for (const char* id : { "W5-BSN-LOW", "W5-BSN-FLATS" }) {
            const QString x = QString(trillRule(id)->text) + trillRule(id)->source;
            QVERIFY2(x.contains("Blatter") && !x.contains("Adler") && !x.contains("Kennan"), id);
            }
      QVERIFY(!QString(trillRule("W5-BSN-LOW-KG")->text).contains("Adler"));
      r = trillRule("W5-BSN-FLATS");                        // Db Eb Gb (bits 1 3 6) or A4; Adler's three pairs excepted
      QVERIFY(r && r->clauses[0].mainPcs == 0x4a && r->clauses[1].mainLo == 69 && r->clauses[1].mainHi == 69
              && r->except.size() == 3);
      r = trillRule("W5-FL-TREM-WIDE");                     // wider than a P5, lower note C4-B4
      QVERIFY(r && r->clauses[0].wider == 7 && r->clauses[0].lowerLo == 60 && r->clauses[0].lowerHi == 71);
      QVERIFY(trillRule("W5-OB-TREM")->clauses[0].wider == 5 && trillRule("W5-BSN-TREM")->clauses[0].wider == 5);
      // no rules for piccolo, alto flute, clarinets, contrabassoon (W5-D5, D9, D12)
      for (const WindTrillRule& x : Ms::windTrillRules())
            for (const char* i : x.instruments)
                  QVERIFY2(!QString(i).contains("clarinet") && QString(i) != "piccolo" && QString(i) != "alto-flute"
                           && QString(i) != "contrabassoon", x.id);
      }

void TestPlayability::windTrills()
      {
      MasterScore* score = readScore(DIR + "windtrill-tests.mscx");
      QVERIFY(score);
      PlayabilityResult r = Playability::analyse(score);
      auto row = [](int bar, const char* staff, const char* id, const QString& notes, const char* extra = nullptr) {
            const WindTrillRule* w = trillRule(id);
            QString text = QString(w->text) + (extra ? QString("; ") + extra : QString()) + " (" + w->source + ")";
            return rowText(bar, staff, w->kind == WindTrillKind::RED ? "impossible" : "risky", text, notes);
            };
      const QString T = " " + QString(QChar(0x2194)) + " ";
      auto trem = [&](const char* a, const char* b) { return QString(a) + T + b; };
      QStringList got = htkRows(r, { "trill", "tremolo" });
      QStringList want = {
            // flute: upper notes from an accidental earlier in the bar; MIDI pairs (Db4-Eb4 = C#4-D#4)
            row(1, "Flute", "W5-FL-LOW-A", "C4 tr Db4"), row(3, "Flute", "W5-FL-LOW-A", "Db4 tr Eb4"),
            row(4, "Flute", "W5-FL-LOW-B", "B3 tr C4"), row(5, "Flute", "W5-FL-LOW-B", "B3 tr C#4"),
            row(6, "Flute", "W5-FL-HIGH", "G6 tr A6"), row(6, "Flute", "W5-FL-HIGH", "D7 tr E7"),
            row(7, "Flute", "W5-FL-LOW-A", trem("C4", "Eb4")), row(8, "Flute", "W5-FL-LOW-A", trem("Eb4", "C4")),
            row(9, "Flute", "W5-FL-TREM-B3", trem("B3", "D4")),
            row(10, "Flute", "W5-FL-TREM-WIDE", trem("C4", "A4")), row(11, "Flute", "W5-FL-TREM-WIDE", trem("B4", "G5")),
            row(15, "Flute", "W5-FL-LOW-A", "C4 tr Db4"),
            row(16, "Flute", "W5-FL-HIGH", "G6 tr A6"),
            // upper notes from the key signature (E major)
            row(1, "Flute 2", "W5-FL-LOW-A", "C#4 tr D#4"), row(2, "Flute 2", "W5-FL-LOW-B", "B3 tr C#4"),
            // oboe
            row(1, "Oboe", "W5-OB-LOW", "A#3 tr B3"), row(2, "Oboe", "W5-OB-HALF", "B#3 tr C#4"),
            row(3, "Oboe", "W5-OB-HIGH", "Eb6 tr F6"), row(4, "Oboe", "W5-OB-CS5", "C#5 tr D#5"),
            row(5, "Oboe", "W5-OB-LOW", trem("Bb3", "B3")), row(6, "Oboe", "W5-OB-TREM", trem("C4", "G4")),
            // English horn and alto saxophone by written pitch, named sounding
            row(1, "English Horn", "W5-OB-LOW", "D#3 tr E3"), row(2, "English Horn", "W5-OB-HIGH", "Ab5 tr Bb5"),
            row(1, "Alto Saxophone", "W5-SAX-HIGH", "C#6 tr D6"), row(1, "Alto Saxophone", "W5-SAX-HIGH", "D6 tr Eb6"),
            // bassoon: the LOW rules first, one row each, red only Db2-Eb2; FLATS by pitch class; Adler's pairs above C5 clean
            row(1, "Bassoon", "W5-BSN-LOW-ADLER", "Bb1 tr C2"), row(1, "Bassoon", "W5-BSN-LOW", "F2 tr G2"),
            row(1, "Bassoon", "W5-BSN-AB2", "Ab2 tr Bb2"),
            row(2, "Bassoon", "W5-BSN-LOW", "Gb2 tr A2"), row(2, "Bassoon", "W5-BSN-LOW-ADLER", "C#2 tr D2"),
            row(3, "Bassoon", "W5-BSN-DB2-EB2", "C#2 tr D#2"),
            row(4, "Bassoon", "W5-BSN-FLATS", "Db3 tr E3"), row(4, "Bassoon", "W5-BSN-FLATS", "Eb3 tr F3"),
            row(4, "Bassoon", "W5-BSN-FLATS", "Gb3 tr A3"), row(4, "Bassoon", "W5-BSN-FLATS", "A4 tr B4"),
            row(5, "Bassoon", "W5-BSN-FLATS", "C#4 tr D4"),
            row(6, "Bassoon", "W5-BSN-HIGH", "C5 tr D5"),
            row(10, "Bassoon", "W5-BSN-FLATS", "C#5 tr D#5"), row(10, "Bassoon", "W5-BSN-HIGH", "C#5 tr D#5"),
            row(11, "Bassoon", "W5-BSN-FLATS", "Eb5 tr F5"), row(11, "Bassoon", "W5-BSN-HIGH", "Eb5 tr F5"),
            row(13, "Bassoon", "W5-BSN-TREM", trem("A2", "Eb3")),
            row(14, "Bassoon", "W5-BSN-LOW", trem("F2", "D3")),
            row(15, "Bassoon", "W5-BSN-DB2-EB2", trem("D#2", "C#2")),
            row(16, "Bassoon", "W5-BSN-LOW-KG", "Eb2 tr F2"), row(16, "Bassoon", "W5-BSN-LOW-KG", "E2 tr F2") };
      want.sort();
      compare(got, want);
      QCOMPARE(got, want);

      // marks: the trill's main note; both notes of a tremolo; red wins over a later warning
      QStringList m = marks(score, r);
      const int BAR = 1920, Q = 480;
      auto mk = [](const char* staff, int tick, int pitch, const char* what) {
            return QString("%1 | %2 | %3 | %4").arg(staff).arg(tick).arg(pitch).arg(what);
            };
      for (const QString& x : { mk("Flute", Q, 60, "impossible"), mk("Flute", 5 * BAR + Q, 91, "outOfReach"),
                                mk("Flute", 6 * BAR, 60, "impossible"), mk("Flute", 6 * BAR + 2 * Q, 63, "impossible"),
                                mk("Flute", 15 * BAR, 91, "outOfReach"),
                                mk("English Horn", 0, 51, "impossible"),          // sounding D#3
                                mk("Bassoon", 9 * BAR + Q, 73, "outOfReach"),     // C#5: FLATS and HIGH, both dark yellow
                                mk("Bassoon", 2 * BAR + Q, 37, "impossible"),     // C#2-D#2, the one red
                                mk("Bassoon", 0, 34, "outOfReach"), mk("Bassoon", 14 * BAR, 39, "impossible"),
                                mk("Bassoon", 12 * BAR, 45, "outOfReach"), mk("Bassoon", 12 * BAR + 2 * Q, 51, "outOfReach") })
            QVERIFY2(m.contains(x), qPrintable(x));
      // the high bassoon notes are written in bass clef: C1-CLEF-CHANGE's notation mark (not W5's)
      const bool ledger9 = true;
      for (const QString& x : m) {
            QVERIFY2(!x.startsWith("Clarinet"), qPrintable(x));
            QVERIFY2(!x.startsWith("Flute | " + QString::number(15 * BAR + 2 * Q)), qPrintable(x));   // the tied G6
            QVERIFY2(!x.startsWith("Flute | " + QString::number(5 * BAR + 3 * Q)), qPrintable(x));    // the mordent
            QVERIFY2(!x.startsWith("Bassoon | " + QString::number(8 * BAR)) || (ledger9 && x.endsWith("notation")), qPrintable(x)); // D#5-E5: panel only (C1 marks it)
            QVERIFY2(!x.startsWith("English Horn | " + QString::number(2 * BAR + Q)), qPrintable(x)); // written E#4-F#4
            }

      // the panel: every rule of the chord's trills and its tremolo (from either chord), panel notes too,
      // after the W2/B1 notes of its notes (high bassoon here: kept apart below)
      auto notesAt = [&](int staff, int tick) {
            QStringList out;
            for (const QString& x : Playability::inspect(chordAt(score, tick, staff * VOICES)).windNotes)
                  if (x.section(':', 0, 0).contains(" tr ") || x.section(':', 0, 0).contains(T))
                        out << x;
            return out;
            };
      QStringList all = Playability::inspect(chordAt(score, 8 * BAR, 5 * VOICES)).windNotes;
      QCOMPARE(all.size(), 2);
      QVERIFY(all[0].startsWith("D#5: high bassoon"));
      auto line = [](const QString& what, const char* id, const char* extra = nullptr) {
            const WindTrillRule* w = trillRule(id);
            return what + ": " + w->text + (extra ? QString("; ") + extra : QString()) + " (" + w->source + ")";
            };
      QCOMPARE(notesAt(5, 8 * BAR), QStringList({ line("D#5 tr E5", "W5-BSN-E-KEY") }));
      QCOMPARE(notesAt(5, 9 * BAR + Q), QStringList({ line("C#5 tr D#5", "W5-BSN-FLATS"), line("C#5 tr D#5", "W5-BSN-HIGH") }));
      QCOMPARE(notesAt(5, 14 * BAR), QStringList({ line(trem("D#2", "C#2"), "W5-BSN-DB2-EB2") }));
      QCOMPARE(notesAt(5, 14 * BAR + 2 * Q), QStringList({ line(trem("D#2", "C#2"), "W5-BSN-DB2-EB2") }));
      QCOMPARE(notesAt(5, 6 * BAR), QStringList());                                  // C#5-D5
      QCOMPARE(notesAt(0, BAR + Q), QStringList());                                  // C#4-D4 in C major
      QCOMPARE(notesAt(1, 0), QStringList({ line("C#4 tr D#4", "W5-FL-LOW-A") }));  // the same note in E major
      QCOMPARE(notesAt(6, 0), QStringList());                                        // clarinet
      delete score;
      }

//---------------------------------------------------------
//   B3 brass entrances and leaps (SPEC-b3; tools/playability/gen_brassentry_tests.py)
//---------------------------------------------------------

static const BrassEntryRule* entryRule(const char* id)
      {
      for (const BrassEntryRule& r : Ms::brassEntryRules())
            if (QString(r.id) == id)
                  return &r;
      return nullptr;
      }

void TestPlayability::brassEntryRules()
      {
      // the generated table: 5 marks and 1 panel note, every text ending "(solo and section)" (B3-D8)
      int marks = 0, notes = 0;
      for (const BrassEntryRule& r : Ms::brassEntryRules()) {
            (r.kind == BrassEntryKind::NOTE ? notes : marks)++;
            QVERIFY2(QString(r.text).endsWith("(solo and section)"), r.id);
            for (const char* i : r.instruments)          // no bass / alto trombone, cornet, flugelhorn
                  QVERIFY2(QString(i) != "bass-trombone" && QString(i) != "alto-trombone" && QString(i) != "bb-cornet"
                           && QString(i) != "flugelhorn", r.id);
            }
      QCOMPARE(marks, 5);
      QCOMPARE(notes, 1);
      const BrassEntryRule* r = entryRule("B3-HN-ENTRY");    // above written G5 (79), horn read as in F
      QVERIFY(r && !r->leap && r->written && r->above == 79 && r->instruments.size() == 1 && r->kind == BrassEntryKind::WARNING);
      r = entryRule("B3-TPT-ENTRY");
      QVERIFY(r && !r->leap && r->written && r->above == 79 && r->instruments.size() == 3);
      r = entryRule("B3-TBN-ENTRY");                         // above F4 (65) sounding
      QVERIFY(r && !r->leap && !r->written && r->above == 65 && r->instruments.size() == 2);
      r = entryRule("B3-HN-LEAP");                           // 13+ either way, panel only
      QVERIFY(r && r->leap && r->up == 13 && r->down == 13 && !r->slurred && r->toLo < 0 && r->kind == BrassEntryKind::NOTE);
      r = entryRule("B3-TPT-SLUR");                          // slurred, up 13+, down 10+
      QVERIFY(r && r->leap && r->up == 13 && r->down == 10 && r->slurred && r->kind == BrassEntryKind::WARNING);
      r = entryRule("B3-TUBA-LOW");                          // to Bb0-Db1 (22-25) by 3+, red
      QVERIFY(r && r->leap && r->up == 3 && r->down == 3 && r->toLo == 22 && r->toHi == 25 && r->kind == BrassEntryKind::RED
              && r->instruments.size() == 5);
      }

void TestPlayability::brassEntries()
      {
      MasterScore* score = readScore(DIR + "brassentry-tests.mscx");
      QVERIFY(score);
      PlayabilityResult r = Playability::analyse(score);
      auto row = [](int bar, const char* staff, const char* id, const QString& notes) {
            const BrassEntryRule* b = entryRule(id);
            return rowText(bar, staff, b->kind == BrassEntryKind::RED ? "impossible" : "risky",
                           QString(b->text) + " (" + b->source + ")", notes);
            };
      const QString A = " " + QString(QChar(0x2192)) + " ";
      QStringList got = htkRows(r, { "entrance", "leap" });
      QStringList want = {
            // horn by written pitch (named sounding): A5 and G#5 enter above G5; G5 and led-up notes clean
            row(1, "Horn in F", "B3-HN-ENTRY", "D5"), row(3, "Horn in F", "B3-HN-ENTRY", "C#5"),
            // Bb trumpet by written pitch; slurred leaps only
            row(1, "Trumpet in Bb", "B3-TPT-ENTRY", "G5"),
            row(3, "Trumpet in Bb", "B3-TPT-SLUR", "Bb3" + A + "Cb5"), row(5, "Trumpet in Bb", "B3-TPT-SLUR", "C5" + A + "D4"),
            row(1, "Trumpet in C", "B3-TPT-ENTRY", "G#5"),
            row(1, "Tenor Trombone", "B3-TBN-ENTRY", "F#4"),
            // tuba: C1 by a 4th and by 3 semitones; by step, after a rest and leaving it clean
            row(2, "Tuba", "B3-TUBA-LOW", "F1" + A + "C1"), row(3, "Tuba", "B3-TUBA-LOW", "Eb1" + A + "C1") };
      want.sort();
      compare(got, want);
      QCOMPARE(got, want);

      // marks: the entering note, the note reached
      QStringList m = marks(score, r);
      const int BAR = 1920, Q = 480;
      auto mk = [](const char* staff, int tick, int pitch, const char* what) {
            return QString("%1 | %2 | %3 | %4").arg(staff).arg(tick).arg(pitch).arg(what);
            };
      for (const QString& x : { mk("Horn in F", 0, 74, "outOfReach"), mk("Trumpet in Bb", 2 * BAR + Q, 71, "outOfReach"),
                                mk("Tenor Trombone", 0, 66, "outOfReach"), mk("Tuba", BAR + Q, 24, "impossible") })
            QVERIFY2(m.contains(x), qPrintable(x));
      for (const QString& x : m) {
            QVERIFY2(!x.startsWith("Horn in F | " + QString::number(BAR)), qPrintable(x));                // G5
            QVERIFY2(!x.startsWith("Horn in F | " + QString::number(3 * BAR + Q)), qPrintable(x));        // A5 led up to
            QVERIFY2(!x.startsWith("Trumpet in Bb | " + QString::number(3 * BAR + Q)), qPrintable(x));    // not slurred
            QVERIFY2(!x.startsWith("Bass Trombone"), qPrintable(x));
            }

      // the panel: the chord's entrance and the leaps reaching it, panel notes too
      auto b3 = [&](int staff, int tick) {
            QStringList out;
            for (const QString& x : Playability::inspect(chordAt(score, tick, staff * VOICES)).windNotes)
                  for (const BrassEntryRule& b : Ms::brassEntryRules())
                        if (x.contains(b.text))
                              out << x;
            return out;
            };
      auto line = [](const QString& what, const char* id) {
            const BrassEntryRule* b = entryRule(id);
            return what + ": " + b->text + " (" + b->source + ")";
            };
      QCOMPARE(b3(0, 0), QStringList({ line("D5", "B3-HN-ENTRY") }));
      QCOMPARE(b3(0, 4 * BAR + Q), QStringList({ line("F3" + A + "G4", "B3-HN-LEAP") }));   // written C4-D5
      QCOMPARE(b3(0, 7 * BAR + Q), QStringList({ line("G4" + A + "F3", "B3-HN-LEAP") }));   // written D5-C4
      QCOMPARE(b3(0, 5 * BAR + Q), QStringList());                                       // an octave
      QCOMPARE(b3(0, 6 * BAR + 2 * Q), QStringList());                                   // after a rest
      QCOMPARE(b3(5, BAR + Q), QStringList({ line("F1" + A + "C1", "B3-TUBA-LOW") }));
      QCOMPARE(b3(5, Q), QStringList());                                                 // by step
      QCOMPARE(b3(5, 3 * BAR + 2 * Q), QStringList());                                   // after a rest
      delete score;
      }

//---------------------------------------------------------
//   B8 brass trills and two-note tremolos (SPEC-b8; tools/playability/gen_brasstrill_tests.py)
//---------------------------------------------------------

static const BrassTrillRule* b8Rule(const char* id)
      {
      for (const BrassTrillRule& r : Ms::brassTrillRules())
            if (QString(r.id) == id)
                  return &r;
      return nullptr;
      }

void TestPlayability::brassTrillRules()
      {
      // the generated table: 6 marks and 1 panel note, every text ending "(solo and section)" (B8-D10)
      int marks = 0, notes = 0;
      for (const BrassTrillRule& r : Ms::brassTrillRules()) {
            (r.kind == BrassTrillKind::NOTE ? notes : marks)++;
            QVERIFY2(QString(r.text).endsWith("(solo and section)"), r.id);
            }
      QCOMPARE(marks, 6);
      QCOMPARE(notes, 1);
      // trumpets in C and Bb, cornet, flugelhorn; not the bass, piccolo or other trumpets
      QCOMPARE(int(Ms::b8TrumpetIds().size()), 5);
      for (const char* i : Ms::b8TrumpetIds())
            QVERIFY2(!QString(i).contains("bass"), i);
      QCOMPARE(int(Ms::b8LowTypes().size()), 6);                  // euphonium, baritone, F, Eb, CC, BBb tubas
      QCOMPARE(int(Ms::b8TromboneTypes().size()), 4);             // tenor, bass, alto, contrabass
      const BrassTrillRule* r = b8Rule("B8-TPT-PAIRS");          // written Ab3-Bb3, C4-Db4; trills and tremolos
      QVERIFY(r && r->groups == B8_TRUMPETS && r->written && r->trill && r->tremolo && r->pairs.size() == 2
              && r->pairs[0] == std::make_pair(56, 58) && r->pairs[1] == std::make_pair(60, 61));
      r = b8Rule("B8-VALVES-2");                                  // exactly 2, not after TPT-PAIRS
      QVERIFY(r && r->groups == (B8_TRUMPETS | B8_HORN | B8_LOW) && r->trill && !r->tremolo
              && r->valvesLo == 2 && r->valvesHi == 2 && r->unless == std::vector<int>({ 0 }));
      r = b8Rule("B8-VALVES-3");                                  // 3 or more
      QVERIFY(r && r->valvesLo == 3 && r->valvesHi == -1 && r->unless == std::vector<int>({ 0 }));
      r = b8Rule("B8-HN-TREM");                                   // a minor 3rd or more
      QVERIFY(r && r->groups == B8_HORN && !r->trill && r->tremolo && r->atLeast == 3);
      r = b8Rule("B8-TPT-TREM");
      QVERIFY(r && r->groups == B8_TRUMPETS && r->tremolo && r->atLeast == 3 && QString(r->source).contains("Blatter p. 161"));
      r = b8Rule("B8-TBN-TRILL");                                 // panel only
      QVERIFY(r && r->groups == B8_TROMBONES && r->trill && !r->tremolo && r->kind == BrassTrillKind::NOTE);
      r = b8Rule("B8-TBN-TREM");
      QVERIFY(r && r->groups == B8_TROMBONES && r->tremolo && r->kind == BrassTrillKind::WARNING && r->atLeast < 0);
      // no euphonium / tuba tremolo rule (D5), no horn register rule (D9)
      for (const BrassTrillRule& x : Ms::brassTrillRules())
            QVERIFY2(!((x.groups & B8_LOW) && x.tremolo) && !((x.groups & B8_HORN) && x.trill && x.valvesLo < 0), x.id);
      }

void TestPlayability::chimes()
      {
      MasterScore* score = readScore(DIR + "chimes-tests.mscx");
      QVERIFY(score);
      PlayabilityResult r = Playability::analyse(score);
      const QString why = "more than two chime notes at once (two players can take two each) (solo and section) (Adler p. 442; Sevsay p. 155)";
      QStringList got = htkRows(r, { "chimes" });
      QStringList want = { rowText(2, "Tubular Bells", "risky", why, "C4 + E4 + G4"),
                           rowText(3, "Tubular Bells", "risky", why, "C4 + E4 + G4"),
                           rowText(4, "Tubular Bells", "risky", why, "C4 + E4 + G4") };
      want.sort();
      QCOMPARE(got, want);
      QCOMPARE(int(playRows(r).size()), 3);      // the vibraphone chord and the first entrances add none (C2's no tempo is notation)
      }

void TestPlayability::ledgerLines()
      {
      MasterScore* score = readScore(DIR + "ledger-divisi-tests.mscx");
      QVERIFY(score);
      PlayabilityResult r = Playability::analyse(score);
      const QString ott = "more than 4 ledger lines: consider 8va / 15ma / 8vb (solo and section) (Adler p. 767)";
      QStringList got = htkRows(r, { "ledger", "clef" });
      // SPEC-c1c3: the double-bass rule is replaced by C1-CLEF-CHANGE (the bass's single notes with 3 ledger lines are
      // one or two in a row: clean), and the piano, a multi-clef instrument, is left to C1 (its B2 5 below: clean)
      QStringList want = { rowText(2, "Violin", "notation", ott, "B6") };    // 5 above; under 8va (bar 3) clean
      QCOMPARE(got, want);
      QStringList m = markList(r);
      QVERIFY(m.contains("2 | 95 | notation"));
      // clean: bass G4, A1, D5, E6 (3 ledger lines, alone), violin A6 (4), the violin's B6 under 8va, piano B2 and C3
      for (const char* clean : { "2 | 67", "3 | 33", "6 | 74", "8 | 88", "1 | 93", "3 | 83", "2 | 47", "1 | 48" })
            for (const char* what : { " | outOfReach", " | notation" })
                  QVERIFY2(!m.contains(QString(clean) + what), clean);
      }


void TestPlayability::windDivisi()
      {
      MasterScore* score = readScore(DIR + "ledger-divisi-tests.mscx");
      QVERIFY(score);
      PlayabilityResult r = Playability::analyse(score);
      const QString why = "divisi is for strings; use a 2 / 1. / 2. (solo and section) (Adler p. 179)";
      QStringList got = htkRows(r, { "divisi" });
      QStringList want = { rowText(1, "Flute", "notation", why, "\"div.\""),
                           rowText(2, "Flute", "notation", why, "\"divisi\""),
                           rowText(5, "Flute", "notation", why, "\"non div.\"") };   // not "Dividing", "individual", nor the violin's "div."
      want.sort();
      QCOMPARE(got, want);
      }

//---------------------------------------------------------
//   N1, N2, T1-T4 (SPEC-n1n2t): n1n2t-tests.mscx from tools/playability/gen_n1n2t_tests.py
//---------------------------------------------------------

static const QString N1_TAIL = ": the player was never told to go back (solo and section) (";

static QString n1(const QString& label, const QString& cancel, int since, const QString& sources)
      {
      return QString("\"%1\" again with no \"%2\" since bar %3").arg(label, cancel).arg(since) + N1_TAIL + sources + ")";
      }

void TestPlayability::techniqueCancels()
      {
      MasterScore* score = readScore(DIR + "n1n2t-tests.mscx");
      QVERIFY(score);
      PlayabilityResult r = Playability::analyse(score);
      const QString vib = "Adler p. 171; Kennan & Grantham p. 66; Sevsay pp. 32, 122; Blatter p. 40";
      const QString legno = "Adler p. 33; Blatter pp. 37-38";
      const QString brass = "Adler pp. 322, 333-334; Kennan & Grantham p. 133; Blatter p. 143";
      QStringList got = htkRows(r, { "technique" });
      QStringList want = {
            rowText(2, "Violin II", "notation", n1("pizz.", "arco", 1, "Adler p. 34; Kennan & Grantham p. 8; Sevsay p. 41; Blatter p. 27; Jacob p. 16"), "\"pizz.\""),
            rowText(7, "Violin II", "notation", n1("special pizzicato", "arco / ord.", 6, "Kennan & Grantham p. 66"), "\"snap pizz.\""),
            rowText(3, "Viola", "notation", n1("con sordino", "senza sordino", 1, "Kennan & Grantham p. 64; Sevsay p. 47; Blatter p. 36"), "\"con sord.\""),
            rowText(7, "Viola", "notation", n1("senza / non vibrato", "con vibrato / normale / ord.", 6, vib), "\"non vibrato\""),
            rowText(5, "Cello", "notation", n1("sul tasto", "ord. / naturale / normale", 4, legno), "\"sul tasto\""),
            rowText(8, "Trumpet", "notation", n1("con sordino / gestopft", "senza sordino / open / offen", 7, brass), "\"con sord.\""),
            rowText(4, "Horn 1", "notation", n1("stopped", "open / offen / aperto", 3, "Adler p. 323"), "\"chiuso\""),
            rowText(7, "Horn 1", "notation", n1("con sordino", "senza sordino / open", 6, brass), "\"con sord.\""),
            rowText(4, "Flute", "notation", n1("senza / non vibrato", "con vibrato / normale / ord.", 3, vib), "\"non vib.\""),
            // flutter-tongue tied into a plain eighth with no "ord." (bar 1); with "ord." (bar 2), untied (bar 3): clean
            rowText(1, "Flute 2", "notation", "flutter-tongue tied into a plain note with no \"ord.\": mark where the flutter ends "
                    "(solo and section) (Gould, Behind Bars p. 247)", "C5") };
      want.sort();
      compare(got, want);
      // the text's first chord is marked: Violin II bar 2 (C5), Horn 1 bar 4 (F4)
      QStringList m = marks(score, r);
      QVERIFY(m.contains("Violin II | 1920 | 72 | notation"));
      QVERIFY(m.contains("Horn 1 | 5760 | 65 | notation"));
      QVERIFY(!m.contains("Violin I | 5760 | 72 | notation"));      // ends in pizz.: clean
      QVERIFY(m.contains("Flute 2 | 960 | 72 | notation"));         // the plain eighth
      for (const char* clean : { "Flute 2 | 0 | 72", "Flute 2 | 2880 | 72", "Flute 2 | 4800 | 76" })
            QVERIFY2(!m.contains(QString(clean) + " | notation"), clean);
      }

void TestPlayability::sharedAccidentals()
      {
      MasterScore* score = readScore(DIR + "n1n2t-tests.mscx");
      QVERIFY(score);
      PlayabilityResult r = Playability::analyse(score);
      const QString src = " in the bar has no accidental of its own: its part would lack it (solo and section) (Adler pp. 768-769; Sevsay p. 118)";
      QStringList got = htkRows(r, { "accidental" });
      QStringList want = { rowText(1, "Oboes", "notation", "the 2nd player's first F#5" + src, "F#5"),     // voice 2, bar 1
                           rowText(3, "Oboes", "notation", "the 1st player's first F#5" + src, "F#5") };   // upper note of the 2nd chord
      want.sort();
      compare(got, want);
      QStringList m = marks(score, r);
      QVERIFY(m.contains("Oboes | 960 | 78 | notation"));
      QVERIFY(m.contains("Oboes | 4800 | 78 | notation"));
      for (const char* clean : { "Oboes | 2880 | 78", "Oboes | 6720 | 78", "Oboes | 9600 | 78" })   // own sharps; the tied F#5
            QVERIFY2(!m.contains(QString(clean) + " | notation"), clean);
      }

void TestPlayability::stoppedHorn()
      {
      MasterScore* score = readScore(DIR + "n1n2t-tests.mscx");
      QVERIFY(score);
      PlayabilityResult r = Playability::analyse(score);
      const QString why = QString::fromUtf8("stopped below written G♭3: lower notes need a stopping mute (solo and section) (Kennan & Grantham p. 134)");
      QStringList got = htkRows(r, { "stopped" });
      QStringList want = { rowText(1, "Horn 2", "risky", why, "written F3"),     // + F3
                           rowText(4, "Horn 2", "risky", why, "written F3"),     // "open" ended the stopping mute
                           rowText(5, "Horn 2", "risky", why, "written F3") };   // inside a "stopped" passage
      want.sort();
      compare(got, want);       // clean: + Gb3 (bar 2), + F3 under "stopping mute" (3), after "open" (6, 7); Horn 1 (written C5)
      }

void TestPlayability::leftHandPizz()
      {
      MasterScore* score = readScore(DIR + "n1n2t-tests.mscx");
      QVERIFY(score);
      PlayabilityResult r = Playability::analyse(score);
      QStringList got = htkRows(r, { "lhPizz" });
      QStringList want = {
            rowText(2, "Violins", "risky", "left-hand pizz. on a stopped note: a section uses it on open strings only (section) (Kennan & Grantham p. 9)", "B4"),
            rowText(3, "Solo Violin", "risky", "left-hand pizz. run spans a perfect 5th, more than a perfect 4th (solo) (Sevsay p. 42; Adler p. 35)",
                    QString("E5") + QChar(0x2013) + "B5") };
      want.sort();
      compare(got, want);       // clean: the section's open A4, the soloist's A5-E5 (a 4th)
      QStringList m = marks(score, r);
      for (const char* hit : { "Solo Violin | 3840 | 83", "Solo Violin | 5280 | 77", "Solo Violin | 5760 | 76" })
            QVERIFY2(m.contains(QString(hit) + " | outOfReach"), hit);
      QVERIFY(!m.contains("Solo Violin | 0 | 81 | outOfReach"));
      }

void TestPlayability::timpaniGliss()
      {
      MasterScore* score = readScore(DIR + "n1n2t-tests.mscx");
      QVERIFY(score);
      PlayabilityResult r = Playability::analyse(score);
      QStringList got = htkRows(r, { "timpaniGliss" });
      QStringList want = { rowText(2, "Timpani", "risky", "pedal glissando: no drum's range holds both ends (solo and section) "
                                   "(Kennan & Grantham p. 232; Sevsay p. 170)", QString("D2") + QChar(0x2013) + "C3") };
      compare(got, want);       // D2-A2 (the 32" drum) clean
      QStringList m = marks(score, r);
      QVERIFY(m.contains("Timpani | 1920 | 38 | outOfReach"));
      QVERIFY(m.contains("Timpani | 2880 | 48 | outOfReach"));
      }

void TestPlayability::doubleReedFlutter()
      {
      MasterScore* score = readScore(DIR + "n1n2t-tests.mscx");
      QVERIFY(score);
      PlayabilityResult r = Playability::analyse(score);
      QStringList got = htkRows(r, { "flutter" });
      QStringList want = { rowText(1, "Oboe", "risky", "flutter-tongue on a double reed: very hard, many players cannot (solo and section) "
                                   "(Adler p. 174; Kennan & Grantham p. 109; Sevsay p. 121; Blatter p. 80)", "\"flz.\"") };
      compare(got, want);       // the flute's "flz." clean
      }

// the new checks add nothing to the older fixtures
void TestPlayability::n1n2tOnOldFixtures()
      {
      for (const char* f : { "test-strings.mscx", "harm-tests.mscx", "micro-tests.mscx", "bow-tests.mscx", "jete-tests.mscx",
                             "fast-tests.mscx", "tremolo-tests.mscx", "harp-tests.mscx", "timp-tests.mscx", "keys-tests.mscx",
                             "brass-tests.mscx", "wind-tests.mscx", "wind-dyn-tests.mscx", "windtrill-tests.mscx",
                             "brassentry-tests.mscx", "brasstrill-tests.mscx", "chimes-tests.mscx", "entrance-tests.mscx",
                             "scord-tests.mscx", "spell-tests.mscx", "ledger-divisi-tests.mscx" }) {
            MasterScore* score = readScore(DIR + f);
            QVERIFY2(score, f);
            PlayabilityResult r = Playability::analyse(score);
            QStringList got = htkRows(r, { "technique", "accidental", "stopped", "lhPizz", "timpaniGliss", "flutter" });
            for (const QString& g : got)
                  qWarning("%s: %s", f, qPrintable(g));
            QVERIFY2(got.isEmpty(), f);
            delete score;
            }
      }

//---------------------------------------------------------
//   R1-R4 (SPEC-r1r4): r1r4-tests.mscx from tools/playability/gen_r1r4_tests.py
//---------------------------------------------------------

void TestPlayability::malletChords()
      {
      MasterScore* score = readScore(DIR + "r1r4-tests.mscx");
      QVERIFY(score);
      PlayabilityResult r = Playability::analyse(score);
      const QString count = " notes struck at once: more than 4, two mallets in each hand (solo and section) "
                            "(Adler pp. 437-441; Blatter pp. 200, 204; Kennan & Grantham pp. 235-241; Sevsay pp. 147-153)";
      QStringList got = htkRows(r, { "malletChord" });
      QStringList want = {
            rowText(2, "Marimba", "risky", "5" + count, "C4 + E4 + G4 + C5 + E5"),
            rowText(3, "Marimba", "risky", "however the hands share this chord, one hand spans more than an octave (at best 14 semitones) "
                    "(solo and section) (Kennan & Grantham p. 238; Sevsay p. 147)", "C4 + D5 + E5 + F6"),
            rowText(1, "Marimba 2", "risky", "5" + count, "C3 + G3 + E5 + G5 + C6") };     // both staves together
      want.sort();
      compare(got, want);       // clean: C4 E4 G5 B5, C4 C5, Marimba 2 bar 2 (4 notes), the piano's 5
      QStringList m = marks(score, r);
      QVERIFY(m.contains("Marimba | 1920 | 60 | outOfReach"));
      QVERIFY(m.contains("Marimba 2 | 0 | 48 | outOfReach"));
      QVERIFY(!m.contains("Marimba | 0 | 60 | outOfReach"));
      }

void TestPlayability::clarinetKey()
      {
      MasterScore* score = readScore(DIR + "r1r4-tests.mscx");
      QVERIFY(score);
      PlayabilityResult r = Playability::analyse(score);
      QStringList got = htkRows(r, { "clarinetKey" });
      const QString toA = QString::fromUtf8(": the A clarinet is the better choice (solo and section) (Kennan & Grantham pp. 89-90, 118, 209)");
      QStringList want = {
            rowText(2, "Clarinet in Bb", "notation", QString::fromUtf8("B♭ clarinet written in B major (5 sharps)") + toA, "5 sharps"),
            rowText(3, "Clarinet in Bb", "notation", QString::fromUtf8("written in C♯ major (7 sharps): write it as D♭ major (5 flats) "
                    "(solo and section) (Gould p. 252; Kennan & Grantham p. 90)"), "7 sharps"),       // not also "A clarinet"
            rowText(4, "Clarinet in Bb", "notation", QString::fromUtf8("B♭ clarinet written in G♭ major (6 flats)") + toA, "6 flats"),
            rowText(2, "Clarinet in A", "notation", QString::fromUtf8("A clarinet written in F♯ major (6 sharps): the B♭ clarinet is the "
                    "better choice (solo and section) (Kennan & Grantham p. 90)"), "6 sharps"),
            rowText(1, "Horn in F", "notation", QString::fromUtf8("instrument in F written in F♯ major (6 sharps): an instrument in a flat "
                    "key reads G♭ major (6 flats) (solo and section) (Gould p. 252)"), "6 sharps") };
      want.sort();
      compare(got, want);       // clean: B♭ in 4 sharps, A in 5 sharps, the horn's 6 flats, the flute's 7 sharps
      QStringList m = marks(score, r);
      QVERIFY(m.contains("Clarinet in Bb | 1920 | 72 | notation"));
      QVERIFY(!m.contains("Clarinet in Bb | 0 | 72 | notation"));
      }

void TestPlayability::stringGliss()
      {
      MasterScore* score = readScore(DIR + "r1r4-tests.mscx");
      QVERIFY(score);
      PlayabilityResult r = Playability::analyse(score);
      QStringList got = htkRows(r, { "stringGliss", "stringName", "harmonicString", "harmonicLine" });
      const QChar d(0x2013);
      const QString harm = "harmonic glissando with no string named (\"sul G\", I-IV): the harmonics depend on the string "
                           "(solo and section) (Gould p. 423)";
      QStringList want = {
            rowText(1, "Viola", "notation", "\"sul E\": the viola has no E string (solo and section) (Gould p. 394; Adler p. 54)", "\"sul E\""),
            rowText(1, "Violin 2", "risky", "double-stop glissandos in contrary motion: only cellos and double basses play them "
                    "(solo and section) (Sevsay p. 39)", QString("A4") + d + "F4 + D5" + d + "F5"),
            rowText(1, "Violin 3", "notation", harm, QString("D5") + d + "G5"),
            rowText(3, "Violin 3", "notation", harm, QString("D5") + d + "G5"),        // "ord." ended "sul G"
            rowText(2, "Violin 4", "notation", "artificial harmonic glissando with a line on only one note: draw it on both the stopped "
                    "note and the diamond (solo and section) (Gould p. 424)", QString("C4") + d + "D4") };
      want.sort();
      compare(got, want);       // clean: the violin's "sul E", the cello's contrary glissandos, under "sul G", both lines
      QStringList m = marks(score, r);
      for (const char* hit : { "Viola | 0 | 60", "Violin 4 | 1920 | 60", "Violin 4 | 1920 | 65" })
            QVERIFY2(m.contains(QString(hit) + " | notation"), hit);
      for (const char* hit : { "Violin 2 | 0 | 69", "Violin 2 | 0 | 74" })       // R3-CONTRARY is playability
            QVERIFY2(m.contains(QString(hit) + " | outOfReach"), hit);
      QVERIFY(!m.contains("Violin | 0 | 72 | notation"));
      }

void TestPlayability::vocalNotation()
      {
      MasterScore* score = readScore(DIR + "r1r4-tests.mscx");
      QVERIFY(score);
      PlayabilityResult r = Playability::analyse(score);
      QStringList got = htkRows(r, { "vocal" });
      QStringList want = {
            rowText(2, "Soprano", "notation", "melisma with no slur: slur the notes of one syllable (solo and section) (Gould p. 435)", "\"la\""),
            rowText(4, "Soprano", "notation", "final syllable held over more than one note with no extender line (solo and section) (Gould p. 447)", "\"Ah\""),
            rowText(6, "Soprano", "notation", "extender line after a syllable the word goes on from: use a hyphen (solo and section) (Gould p. 448)", "\"a\""),
            rowText(1, "Tenor", "notation", "tenor in a plain treble clef: use treble 8vb (solo and section) (Gould p. 433)", "treble clef") };
      want.sort();
      compare(got, want);       // clean: the slurred melisma, a rest inside, the held syllable with an extender, Tenor 2 in G8vb
      QStringList m = marks(score, r);
      QVERIFY(m.contains("Soprano | 1920 | 72 | notation"));
      QVERIFY(!m.contains("Soprano | 0 | 72 | notation"));
      }

void TestPlayability::vocalTessitura()
      {
      MasterScore* score = readScore(DIR + "r1r4-tests.mscx");
      QVERIFY(score);
      PlayabilityResult r = Playability::analyse(score);
      QStringList got = htkRows(r, { "tessitura" });
      const QString why = QString::fromUtf8("only 25 % of the sung time lies within a 5th of the soprano central pitch Bb4 (Eb4–F5); "
                                            "most of it should (75-80 %), trained singers may go beyond it (solo and section) (Blatter p. 380)");
      QStringList want = { rowText(1, "Soprano 3", "risky", why, "A5"), rowText(2, "Soprano 3", "risky", why, "A5"),
                           rowText(3, "Soprano 3", "risky", why, "A5") };
      want.sort();
      compare(got, want);       // clean: Soprano 2 (94 %, its Eb4 and F5 inside), Tenor 3 (sounding C4), Soprano, Tenor, Tenor 2
      QStringList m = marks(score, r);
      QVERIFY(m.contains("Soprano 3 | 0 | 81 | outOfReach"));
      QVERIFY(!m.contains("Soprano 3 | 5760 | 72 | outOfReach"));
      QVERIFY(!m.contains("Soprano 2 | 7680 | 81 | outOfReach"));
      }

// the new checks on the older fixtures
void TestPlayability::r1r4OnOldFixtures()
      {
      for (const char* f : { "test-strings.mscx", "harm-tests.mscx", "micro-tests.mscx", "bow-tests.mscx", "jete-tests.mscx",
                             "fast-tests.mscx", "tremolo-tests.mscx", "harp-tests.mscx", "timp-tests.mscx", "keys-tests.mscx",
                             "brass-tests.mscx", "wind-tests.mscx", "wind-dyn-tests.mscx", "windtrill-tests.mscx",
                             "brassentry-tests.mscx", "brasstrill-tests.mscx", "chimes-tests.mscx", "entrance-tests.mscx",
                             "scord-tests.mscx", "spell-tests.mscx", "ledger-divisi-tests.mscx", "n1n2t-tests.mscx" }) {
            MasterScore* score = readScore(DIR + f);
            QVERIFY2(score, f);
            PlayabilityResult r = Playability::analyse(score);
            QStringList got = htkRows(r, { "malletChord", "clarinetKey", "stringGliss", "stringName", "harmonicString", "harmonicLine", "vocal", "tessitura" });
            for (const QString& g : got)
                  qWarning("%s: %s", f, qPrintable(g));
            QVERIFY2(got.isEmpty(), f);
            delete score;
            }
      }

//---------------------------------------------------------
//   C1-C3 (SPEC-c1c3): c1c3-tests.mscx, c1c3-notempo.mscx from tools/playability/gen_c1c3_tests.py
//---------------------------------------------------------

void TestPlayability::clefs()
      {
      MasterScore* score = readScore(DIR + "c1c3-tests.mscx");
      QVERIFY(score);
      PlayabilityResult r = Playability::analyse(score);
      const QString run = "3 notes in a row with 3 or more ledger lines: change clef (one or two such notes need not) "
                          "(solo and section) (Sevsay p. 6; Adler p. 84; Gould pp. 7, 393)";
      QStringList got = htkRows(r, { "clef", "ledger" });
      QStringList want = {
            rowText(1, "Flute", "notation", "Flute in a bass clef: it reads only the treble clef (solo and section) (Gould pp. 253, 260)", "bass clef"),
            rowText(1, "Cello", "notation", "cello in the alto clef: the cello does not read it; use bass, tenor or treble "
                    "(solo and section) (Kennan & Grantham p. 22)", "alto clef"),
            rowText(1, "Cello 2", "notation", run, "G4 + A4"),
            rowText(1, "Double Bass", "notation", run, "G3 + A3"),
            rowText(1, "Violin", "notation", "more than 4 ledger lines: consider 8va / 15ma / 8vb (solo and section) (Adler p. 767)", "B6"),
            rowText(1, "Horn in F", "notation", "horn in bass clef above written G3: write it in the treble clef (solo and section) "
                    "(Blatter p. 152)", "A3"),
            rowText(1, "Cello 3", "notation", "clef change inside a tie: change clef before the tied note or after it "
                    "(solo and section) (Gould p. 9)", "C3") };
      want.sort();
      compare(got, want);       // clean: Flute 2 (treble), Trombone (treble), the two-note runs (bar 2), the horn's written G3
      QStringList m = marks(score, r);
      for (const char* hit : { "Flute | 0 | 60", "Cello | 0 | 60", "Cello 2 | 0 | 67", "Cello 2 | 480 | 69", "Cello 2 | 1440 | 67",
                               "Double Bass | 0 | 55", "Violin | 0 | 95", "Horn in F | 0 | 50", "Cello 3 | 0 | 48", "Cello 3 | 960 | 48" })
            QVERIFY2(m.contains(QString(hit) + " | notation"), hit);
      for (const char* clean : { "Cello 2 | 1920 | 67", "Double Bass | 1920 | 55", "Horn in F | 1920 | 48", "Trombone | 0 | 72" })
            QVERIFY2(!m.contains(QString(clean) + " | notation"), clean);
      delete score;
      }

void TestPlayability::tempoMarks()
      {
      const QString none = "no tempo marking at the start: mark it above the top staff (solo and section) "
                           "(Kennan & Grantham pp. 223, 370; Adler p. 758; Blatter p. 22)";
      MasterScore* score = readScore(DIR + "c1c3-tests.mscx");
      QVERIFY(score);
      PlayabilityResult r = Playability::analyse(score);
      // a tempo at the start: clean; "Tempo I" with no metronome mark (bar 3)
      compare(htkRows(r, { "tempo" }), { rowText(3, "Flute", "notation", "\"Tempo I\" with no metronome mark: give the metronome mark "
                                                 "where it first returns (solo and section) (Gould p. 184)", "\"Tempo I\"") });
      QVERIFY(marks(score, r).contains("Flute | 3840 | 60 | notation"));
      delete score;
      score = readScore(DIR + "c1c3-notempo.mscx");
      QVERIFY(score);
      r = Playability::analyse(score);
      // no tempo at the start; "Tempo I" with a metronome mark: clean
      compare(htkRows(r, { "tempo" }), { rowText(1, "Flute", "notation", none, "no tempo") });
      QStringList m = marks(score, r);
      QVERIFY(m.contains("Flute | 0 | 72 | notation"));
      QVERIFY(!m.contains("Flute | 1920 | 72 | notation"));
      delete score;
      }

//---------------------------------------------------------
//   bowLengths: S11's sourced limits (playabilityrules.h above BowSource); bowlen-tests.mscx from
//   tools/playability/gen_bowlen_tests.py, whose docstring has the arithmetic of every bar
//---------------------------------------------------------

void TestPlayability::bowLengths()
      {
      using namespace Playability;
      MasterScore* score = readScore(DIR + "bowlen-tests.mscx");
      QVERIFY(score);
      PlayabilityResult r = Playability::analyse(score);
      const QString E = QString(QChar(0x2026)), D = QString(QChar(0x2013));
      auto notes = [&](const char* a, const char* b, int n) { return QString("%1 %2 %3 (%4 notes)").arg(a, E, b).arg(n); };
      auto vln = [&](int bar, const char* staff, const QString& reason, int n) {
            return rowText(bar, staff, "outOfReach", reason, notes("A4", "B4", n)); };
      const QString celloNote = "; the violin's limits as a lenient ceiling: the cello's bow is shorter, Sevsay p. 10, Adler p. 20";
      // the cello (G-VC1): the violin's rows with the cello's notes and its note before the closing parenthesis
      auto vc = [&](int bar, const char* staff, QString reason, int n) {
            reason.insert(reason.size() - 1, celloNote);
            return rowText(bar, staff, "outOfReach", reason, notes("C3", "D3", n)); };
      auto cb = [&](int bar, const QString& reason, int n, bool q3 = false) {
            return rowText(bar, "Contrabasses", "outOfReach", reason, q3 ? notes("A2", "A2", 3) : notes("A2", "B2", n)); };
      auto sb = [&](int bar, const QString& reason, int n, bool q3 = false) {
            return rowText(bar, "Solo Contrabass", "outOfReach", reason, q3 ? notes("A2", "A2", 3) : notes("A2", "B2", n)); };
      const QString sevW = " (over Sevsay p. 10: %1 s, and Wagner p. 30: %2 quarter notes)";
      const QString sevF = " (over Sevsay p. 10: %1 s, and Flesch p. 64: 15 s)";
      const QString stag = "break up the bowing or mark \"change bow at will\": Forsyth p. 445, Adler p. 87";
      const QString skill = "one player must hide the bow changes, considerable skill: Blatter p. 68";
      const QString fors = " (over Forsyth p. 445: 4 s; " + stag + ")";
      const QString forsOne = " (over Forsyth p. 445: 4 s; " + skill + ")";
      QStringList want = {
            // section violins: over Sevsay AND Wagner (8 / 4 quarters at or under 72 bpm, 16 / 8 above)
            vln(4, "Violins", "slur 22.2 s, 20 quarter notes, at p" + sevW.arg(6).arg(8), 10),
            vln(9, "Violins", "slur 17.8 s, 16 quarter notes, at p" + sevW.arg(6).arg(8), 8),
            vln(16, "Violins", "slur 6 s, 12 quarter notes, at f" + sevW.arg(1).arg(8), 6),
            vln(28, "Violins", "slur 8 s, 16 quarter notes, p" + D + "f (uses 467% of Sevsay p. 10, and 150% of Wagner p. 30)", 8),
            vln(33, "Violins", "slur 24 s, 16 quarter notes, at pp" + sevW.arg(12).arg(8), 8),
            vln(38, "Violins", "slur 8.9 s, 8 quarter notes, at f" + sevW.arg(1).arg(4), 4),
            // a crescendo hairpin p -> f over bar 50 (the generator's docstring has the shares)
            vln(50, "Violins", "slur 8 s, 8 quarter notes, p" + D + "f (uses 550% of Sevsay p. 10, and 159% of Wagner p. 30)", 4),
            vln(53, "Violins", "slur 14.1 s, 16 quarter notes, at pp" + sevW.arg(12).arg(8), 8),
            // the soloist: over Sevsay AND 15 s (bars 53-56, 14.1 s at pp: clean)
            vln(4, "Solo Violin", "slur 22.2 s at p" + sevF.arg(6), 10),
            vln(9, "Solo Violin", "slur 17.8 s at p" + sevF.arg(6), 8),
            vln(33, "Solo Violin", "slur 24 s at pp" + sevF.arg(12), 8),
            // the cello section and the solo cello: the violins' limits (G-VC1, owner 2026-12-22), never red
            vc(4, "Violoncelli", "slur 22.2 s, 20 quarter notes, at p" + sevW.arg(6).arg(8), 10),
            vc(9, "Violoncelli", "slur 17.8 s, 16 quarter notes, at p" + sevW.arg(6).arg(8), 8),
            vc(16, "Violoncelli", "slur 6 s, 12 quarter notes, at f" + sevW.arg(1).arg(8), 6),
            vc(28, "Violoncelli", "slur 8 s, 16 quarter notes, p" + D + "f (uses 467% of Sevsay p. 10, and 150% of Wagner p. 30)", 8),
            vc(33, "Violoncelli", "slur 24 s, 16 quarter notes, at pp" + sevW.arg(12).arg(8), 8),
            vc(38, "Violoncelli", "slur 8.9 s, 8 quarter notes, at f" + sevW.arg(1).arg(4), 4),
            vc(50, "Violoncelli", "slur 8 s, 8 quarter notes, p" + D + "f (uses 550% of Sevsay p. 10, and 159% of Wagner p. 30)", 4),
            vc(53, "Violoncelli", "slur 14.1 s, 16 quarter notes, at pp" + sevW.arg(12).arg(8), 8),
            vc(4, "Solo Cello", "slur 22.2 s at p" + sevF.arg(6), 10),
            vc(9, "Solo Cello", "slur 17.8 s at p" + sevF.arg(6), 8),
            vc(33, "Solo Cello", "slur 24 s at pp" + sevF.arg(12), 8),
            // basses: over 4 s at p, mf, f, dark yellow (section and single player told apart); none at pp, ff
            cb(1, "slur 8.9 s at p" + fors, 4),
            cb(4, "slur 22.2 s at p" + fors, 10),
            cb(9, "slur 17.8 s at p" + fors, 8),
            cb(14, "slur 5.5 s at f" + fors, 2),
            cb(16, "slur 6 s at f" + fors, 6),
            cb(28, "slur 8 s, p" + D + "f (uses 200% of Forsyth p. 445; " + stag + ")", 8),
            cb(38, "slur 8.9 s at f" + fors, 4),
            cb(41, "slur 4.5 s at p" + fors, 3, true),
            cb(50, "slur 8 s, p" + D + "f (uses 200% of Forsyth p. 445; " + stag + ")", 4),
            // the single bass at mf and f only (Widor p. 186: at p a change goes unnoticed): bar 28's f half is
            // 4 s, exactly the limit; the hairpin's mf 1.25 s + f 4.75 s = 150%
            sb(14, "slur 5.5 s at f" + forsOne, 2),
            sb(16, "slur 6 s at f" + forsOne, 6),
            sb(38, "slur 8.9 s at f" + forsOne, 4),
            sb(50, "slur 8 s, p" + D + "f (uses 150% of Forsyth p. 445; " + skill + ")", 4),
            };
      want.sort();
      QStringList got;
      for (const PlayabilityRow& row : r.rows)
            if (row.kind == "slur" || row.kind == "group")
                  got << rowText(row.bar, row.staff, row.verdict, row.reason, row.notes);
      got.sort();
      compare(got, want);

      // the rules themselves
      BowRules vcs = bowRules(lookup("strings.cello", "Violoncelli", 48));
      QVERIFY(vcs.valid && vcs.warn.size() == 2 && vcs.red.empty() && QString(vcs.warn[1]->cite) == "Wagner p. 30");
      BowRules vc1 = bowRules(lookup("strings.cello", "Solo Cello", 42));
      QVERIFY(vc1.valid && vc1.warn.size() == 2 && vc1.red.empty() && QString(vc1.warn[1]->cite) == "Flesch p. 64");
      QVERIFY(bowRules(lookup("strings.contrabass", "Contrabass", 43)).valid);          // a single bass: timed too
      QVERIFY(bowRules(lookup("strings.contrabass", "Contrabass", 43)).red.empty());     // never red
      BowRules vs = bowRules(lookup("strings.viola", "Violas", 48));
      QVERIFY(vs.valid && vs.warn.size() == 2 && vs.red.empty());
      QCOMPARE(vs.warn[1]->limit("p", 72), 8.0);           // ♩ = 72 is still Wagner's andante
      QCOMPARE(vs.warn[1]->limit("p", 73), 16.0);
      QCOMPARE(vs.warn[1]->limit("ff", 40), 4.0);
      BowRules cbs = bowRules(lookup("strings.contrabass", "Contrabasses", 48));
      QVERIFY(cbs.red.empty());
      QCOMPARE(cbs.warn[0]->limit("pp", 60), 0.0);         // no pp / ff limit for the basses
      QCOMPARE(cbs.warn[0]->limit("ff", 60), 0.0);
      QVERIFY(freeBowText("Change bows at will"));
      QVERIFY(freeBowText("free bowing"));
      QVERIFY(!freeBowText("bowing as marked"));
      delete score;
      }

//---------------------------------------------------------
//   soloDivisi: "div." splits a section's players only (Kennan & Grantham p. 31; Adler p. 12); a single
//   player's notes stay a multiple stop and the text is marked. solodiv-tests.mscx, gen_solodiv_tests.py
//---------------------------------------------------------

void TestPlayability::soloDivisi()
      {
      using namespace Playability;
      const QString divWhy = "div. in a part named as one player: one player cannot divide; name the part as a section, "
                             "or the notes are a multiple stop (solo) (Kennan & Grantham p. 31; Adler p. 12)";
      const QString unmarked = " (impossible for one player; a section may divide it unmarked, Sevsay p. 21; "
                               "non div. if each player is to play it)";
      // strings only (no bass, no wind): every singular name is one player, "soli" too (owner 2026-10-13)
      MasterScore* score = readScore(DIR + "solodiv-tests.mscx");
      QVERIFY(score);
      PlayabilityResult r = Playability::analyse(score);
      QStringList got;
      for (const PlayabilityRow& row : r.rows) {
            if (row.kind == "divisi") {
                  QCOMPARE(row.reason, divWhy);
                  QCOMPARE(row.verdict, QString("notation"));
                  got << QString("%1 %2 divisi").arg(row.bar).arg(row.staff);
                  }
            if (row.kind == "stop") {                                          // G3 + G#3: both on the G string only
                  if (row.bar == 1)
                        QVERIFY(row.reason.endsWith(" (under div.: impossible for one player, a section would split it)"));
                  if ((row.bar == 3 || row.bar == 6) && row.staff == "Violins")
                        QVERIFY(row.reason.endsWith(unmarked));
                  if (row.bar == 4 || row.staff != "Violins")
                        QVERIFY(!row.reason.endsWith(unmarked));
                  got << QString("%1 %2 stop %3").arg(row.bar).arg(row.staff, row.verdict);
                  }
            }
      got.sort();
      QCOMPARE(got, QStringList({
            // bar 1, div.: the section divides (clean); singular names marked, never red
            "1 Solo Violin divisi", "1 Solo Violin stop outOfReach", "1 Violin I divisi", "1 Violin I stop outOfReach",
            "1 Violin soli divisi", "1 Violin soli stop outOfReach",
            // bar 3, no text: one player red, a section dark yellow (it may divide it)
            "3 Solo Violin stop impossible", "3 Violin I stop impossible", "3 Violin soli stop impossible",
            "3 Violins stop outOfReach",
            // bar 4, non div.: every player plays the chord: red
            "4 Solo Violin stop impossible", "4 Violin I stop impossible", "4 Violin soli stop impossible",
            "4 Violins stop impossible",
            // bar 6, after a rest: the non div. passage is over, as bar 3
            "6 Solo Violin stop impossible", "6 Violin I stop impossible", "6 Violin soli stop impossible",
            "6 Violins stop outOfReach" }));
      delete score;
      // laid out as an orchestra (a double bass): a singular "Violin" is a section, its div. clean; "Solo Violin" not
      score = readScore(DIR + "solodiv-orch-tests.mscx");
      QVERIFY(score);
      r = Playability::analyse(score);
      got.clear();
      for (const PlayabilityRow& row : r.rows)
            if (row.kind == "divisi" || row.kind == "stop")
                  got << QString("%1 %2 %3 %4").arg(row.bar).arg(row.staff, row.kind, row.verdict);
      got.sort();
      QCOMPARE(got, QStringList({ "1 Solo Violin divisi notation", "1 Solo Violin stop outOfReach",
                                  "3 Solo Violin stop impossible", "3 Violin stop outOfReach",
                                  "4 Solo Violin stop impossible", "4 Violin stop impossible",
                                  "6 Solo Violin stop impossible", "6 Violin stop outOfReach" }));
      delete score;
      QCOMPARE(nonDivState("non div."), 1);
      QCOMPARE(nonDivState("unis."), 0);
      QCOMPARE(nonDivState("div."), 0);
      QCOMPARE(nonDivState("dolce"), -1);
      QCOMPARE(nonDivState("nicht geteilt"), 1);              // Sevsay p. 32's German
      QCOMPARE(nonDivState("non-div."), 1);
      QCOMPARE(divState("nicht geteilt"), 0);                 // was read as "geteilt" = div.
      QCOMPARE(divState("geteilt"), 1);
      }

//---------------------------------------------------------
//   choirRange (R6): choir parts only, outside every source's chorus range; choir-tests.mscx from
//   tools/playability/gen_choir_tests.py
//---------------------------------------------------------

// the R6 message (G-CH7, gaps-plan-v2)
static QString choirWhy(const char* voice, const char* lo, const char* hi, const char* src)
      {
      return QString::fromUtf8("outside every chorus range the sources give for a %1 section, %2–%3; Kennan & Grantham p. 394: "
                               "the outer limits suit professional choruses, church and civic choirs keep to the practical range; "
                               "Blatter p. 314: a professional choir may follow the solo voice ranges (section) (%4)")
             .arg(voice, lo, hi, src);
      }

void TestPlayability::choirRange()
      {
      auto why = choirWhy;
      using namespace Playability;
      MasterScore* score = readScore(DIR + "choir-tests.mscx");
      QVERIFY(score);
      PlayabilityResult r = Playability::analyse(score);
      const QString sop = why("soprano", "Bb3", "A5", "Kennan & Grantham p. 393; Blatter Ex. 7.17");
      const QString ten = why("tenor", "Bb2", "A4", "Kennan & Grantham p. 393; Blatter Ex. 7.22");
      const QString bas = why("bass", "D2", "D4", "Kennan & Grantham p. 393; Blatter Ex. 7.26");
      const QString alt = why("alto", "F#3", "D5", "Kennan & Grantham p. 393; Blatter Ex. 7.20b");
      QStringList want = {
            // each staff: the lowest note in range, one below, the highest in range, one above (bars 1-4)
            rowText(2, "Sopranos", "risky", sop, "A3"), rowText(4, "Sopranos", "risky", sop, "B5"),
            rowText(2, "Tenors", "risky", ten, "A2"), rowText(4, "Tenors", "risky", ten, "Bb4"),
            rowText(2, "Basses", "risky", bas, "C#2"), rowText(4, "Basses", "risky", bas, "Eb4"),
            rowText(2, "Choir Alto", "risky", alt, "F3"), rowText(4, "Choir Alto", "risky", alt, "Eb5") };
      // the solo Soprano: no choir range (MuseScore's own range colouring covers it)
      want.sort();
      QStringList got;
      for (const PlayabilityRow& row : r.rows)
            if (row.kind == "choirRange")
                  got << rowText(row.bar, row.staff, row.verdict, row.reason, row.notes);
      got.sort();
      compare(got, want);
      QVERIFY(isChoirName("Sopranos") && isChoirName("Coro: Alti") && isChoirName("Chorus Tenor") && isChoirName("Bassi"));
      QVERIFY(!isChoirName("Soprano") && !isChoirName("Bass") && !isChoirName("Mezzo-soprano"));
      QCOMPARE(voiceWords("Mezzo-sopranos"), 1);
      QCOMPARE(voiceWords("Choir Alto"), 1);
      QCOMPARE(voiceWords("Sopranos/Altos"), 2);              // a closed-score staff: skipped
      QCOMPARE(voiceWords("Tenor-Bass Choir"), 2);
      delete score;
      }

//---------------------------------------------------------
//   choirShared: shared choir staves (G-CH1), "Chorus" with several lines (G-CH1b), grace notes (G-GR1), accented
//   names (G-NAME), R5 on multi-part and pair names (G-CH2) and hidden notes (G-R5V). gaps-plan-v2;
//   choir-shared-tests.mscx from tools/playability/gen_choir_tests.py (its docstring lists every bar)
//---------------------------------------------------------

void TestPlayability::choirShared()
      {
      using namespace Playability;
      MasterScore* score = readScore(DIR + "choir-shared-tests.mscx");
      QVERIFY(score);
      PlayabilityResult r = Playability::analyse(score);
      const QString sop = choirWhy("soprano", "Bb3", "A5", "Kennan & Grantham p. 393; Blatter Ex. 7.17");
      const QString alt = choirWhy("alto", "F#3", "D5", "Kennan & Grantham p. 393; Blatter Ex. 7.20b");
      const QString sa = choirWhy("soprano or alto", "F#3", "A5", "Kennan & Grantham p. 393; Blatter Ex. 7.17; Blatter Ex. 7.20b");
      const QString ten = choirWhy("tenor", "Bb2", "A4", "Kennan & Grantham p. 393; Blatter Ex. 7.22");
      const QString bas = choirWhy("bass", "D2", "D4", "Kennan & Grantham p. 393; Blatter Ex. 7.26");
      QStringList want = {
            // Sopranos/Altos: voice 1 = sopranos, voice 2 = altos while the other line is there; else both (union)
            rowText(2, "Sopranos/Altos", "risky", sop, "B5"), rowText(3, "Sopranos/Altos", "risky", alt, "Eb5"),
            rowText(4, "Sopranos/Altos", "risky", sop, "A3"), rowText(8, "Sopranos/Altos", "risky", sa, "B5"),
            rowText(9, "Sopranos/Altos", "risky", alt, "Eb5"), rowText(10, "Sopranos/Altos", "risky", alt, "E5"),
            rowText(2, "Tenors/Basses", "risky", ten, "A2"), rowText(4, "Tenors/Basses", "risky", ten, "Bb4"),
            rowText(5, "Tenors/Basses", "risky", bas, "Eb4"), rowText(6, "Tenors/Basses", "risky", bas, "C#2"),
            rowText(1, "Altos/Contraltos", "risky", alt, "Eb5"), rowText(1, "Coro: Soprani / Alti", "risky", alt, "Eb5"),
            rowText(1, "Choir", "risky", sop, "B5"),
            // grace notes: B5 and G3 (3 semitones below Bb3); A3 and Ab3 before Bb3 are scoops
            rowText(1, "Sopranos", "risky", sop, "B5"), rowText(5, "Sopranos", "risky", sop, "G3"),
            rowText(1, "Sopranos / Altos", "risky", alt, "Eb5"),
            rowText(1, QString::fromUtf8("Ténors"), "risky", ten, "Bb4"), rowText(1, QString::fromUtf8("1.ers TÉNORS."), "risky", ten, "Bb4") };
      // no rows: Soprano/Alto (singular), "Sopranos, Altos, Tenors", Sopranos/Tenors, Altos/Basses, Altos/Sopranos, Chorus
      // (several lines), the solo Soprano's grace note, the hidden grace note
      want.sort();
      compare(htkRows(r, { "choirRange" }), want);
      // a grace note's row and mark
      for (const PlayabilityRow& row : r.rows)
            if (row.kind == "choirRange" && row.staff == "Sopranos")
                  QCOMPARE(row.grace, 0);
      QStringList m = marks(score, r);
      QVERIFY(m.contains("Sopranos | 0 | 83 | outOfReach"));          // the grace B5 of bar 1
      QVERIFY(!m.contains("Sopranos | 3840 | 57 | outOfReach"));      // the scoop A3 of bar 3
      QVERIFY(!m.contains("Sopranos | 9600 | 83 | outOfReach"));      // the hidden grace B5 of bar 6
      // MuseScore's range colours (rangeInside): a pair staff's note against its own voice's band; "Chorus" with several
      // lines (G-CH1b) has no band
      auto inside = [&](int tick, int track) { return int(r.rangeInside.value(chordAt(score, tick, track)->notes().front(), 0)); };
      QCOMPARE(inside(5760, 1), int(RANGE_LOW_INSIDE | RANGE_HIGH_INSIDE));      // bar 4, the altos' F#3
      QCOMPARE(inside(5760, 0), int(RANGE_HIGH_INSIDE));                         // bar 4, the sopranos' A3, below Bb3
      QCOMPARE(inside(0, 9 * VOICES), 0);                                        // Chorus, SATB in one staff

      // R5 on the staves made for it
      const QStringList r5 = { "TENOR LEAD", "Tenors 2", "BARI BASS", "Tenor I", "Soprano solo", "Sopranos I, II",
                               "Soprani/Alti", "Sopranos + Altos", "Soprano 4", "Tenori/Bassi", "Alti/Contralti" };
      QStringList got;
      for (const PlayabilityRow& row : r.rows)
            if (row.kind == "tessitura" && r5.contains(row.staff))
                  got << rowText(row.bar, row.staff, row.verdict, row.reason, row.notes);
      got.sort();
      auto why = [](int pct, const char* voice, const char* c, const char* lo, const char* hi) {
            return QString::fromUtf8("only %1 % of the sung time lies within a 5th of the %2 central pitch %3 (%4–%5); "
                                     "most of it should (75-80 %), trained singers may go beyond it (solo and section) (Blatter p. 380)")
                   .arg(pct).arg(voice, c, lo, hi); };
      const QString ten50 = why(50, "tenor", "B3", "E3", "F#4"), ten25 = why(25, "tenor", "B3", "E3", "F#4");
      const QString sop25 = why(25, "soprano", "Bb4", "Eb4", "F5"), alt25 = why(25, "alto", "G4", "C4", "D5");
      want = QStringList {
            rowText(1, "Tenors 2", "risky", ten50, "A4"), rowText(2, "Tenors 2", "risky", ten50, "A4"),
            rowText(1, "Tenor I", "risky", ten25, "A4"), rowText(2, "Tenor I", "risky", ten25, "A4"), rowText(3, "Tenor I", "risky", ten25, "A4"),
            rowText(1, "Soprano solo", "risky", sop25, "A5"), rowText(2, "Soprano solo", "risky", sop25, "A5"),
            rowText(3, "Soprano solo", "risky", sop25, "A5"),
            rowText(1, "Sopranos I, II", "risky", sop25, "A5"), rowText(2, "Sopranos I, II", "risky", sop25, "A5"),
            rowText(3, "Sopranos I, II", "risky", sop25, "A5"),
            rowText(1, "Sopranos + Altos", "risky", alt25, "A3"), rowText(2, "Sopranos + Altos", "risky", alt25, "B3"),
            rowText(3, "Sopranos + Altos", "risky", alt25, "A3"),
            // a pair of one voice is one part (critic 2026-12-23)
            rowText(1, "Alti/Contralti", "risky", alt25, "A3"), rowText(2, "Alti/Contralti", "risky", alt25, "B3"),
            rowText(3, "Alti/Contralti", "risky", alt25, "A3") };
      // clean: TENOR LEAD and BARI BASS (multi-part), Soprani/Alti (each voice inside its band), Soprano 4 (hidden notes),
      // Tenori/Bassi (F2 of either voice, outside both bands, counts for neither: critic 2026-12-23)
      want.sort();
      compare(got, want);

      // the name helpers
      QCOMPARE(foldName(QString::fromUtf8("TÉNORS")), QString("tenors"));
      QCOMPARE(foldName(QString::fromUtf8("Chœur")), QString::fromUtf8("chœur"));
      QVERIFY(isChoirName(QString::fromUtf8("Ténors")) && isChoirName(QString::fromUtf8("1.ers TÉNORS.")));
      VoiceWord up, low;
      QVERIFY(pairVoices("Sopranos/Altos", "voice.soprano", &up, &low) && QString(up.id) == "voice.soprano" && QString(low.id) == "voice.alto");
      QVERIFY(pairVoices("Tenors/Basses", "voice.tenor", &up, &low) && QString(low.id) == "voice.bass");
      QVERIFY(pairVoices("Altos/Contraltos", "voice.alto", &up, &low) && QString(up.id) == "voice.alto" && QString(low.id) == "voice.alto");
      QVERIFY(!pairVoices("Sopranos/Tenors", "voice.soprano", nullptr, nullptr));
      QVERIFY(!pairVoices("Altos/Sopranos", "voice.alto", nullptr, nullptr));
      QVERIFY(!pairVoices("Sopranos/Altos", "strings.violin", nullptr, nullptr));
      QVERIFY(!pairVoices("Sopranos, Altos, Tenors", "voice.soprano", nullptr, nullptr));
      QVERIFY(isMultiPartName("TENOR\nLEAD") && isMultiPartName("BARI\nBASS") && isMultiPartName("Soprano and Alto"));
      QVERIFY(!isMultiPartName("Tenor\nI") && !isMultiPartName("Sopranos I, II") && !isMultiPartName("Soprano\nsolo")
              && !isMultiPartName("Alto\n(Chorus)"));
      delete score;
      }

void TestPlayability::slurRepeats()
      {
      MasterScore* score = readScore(DIR + "c1c3-tests.mscx");
      QVERIFY(score);
      PlayabilityResult r = Playability::analyse(score);
      const QString why = "repeated note under a slur with no articulation: add tenuto lines or staccato dots under the slur so it is "
                          "rearticulated (solo and section) (Gould pp. 245, 401, 403; Kennan & Grantham p. 108)";
      QStringList got = htkRows(r, { "slurRepeat" });
      QStringList want = { rowText(1, "Oboe", "notation", why, "C5"), rowText(3, "Oboe", "notation", why, "Db5"),
                           rowText(1, "Violin 2", "notation", why, "C5") };
      want.sort();
      compare(got, want);       // clean: the tenuto (bar 2), the tie (bar 4), the trumpet
      QStringList m = marks(score, r);
      QVERIFY(m.contains("Oboe | 480 | 72 | notation"));
      QVERIFY(!m.contains("Oboe | 0 | 72 | notation"));
      QVERIFY(!m.contains("Oboe | 2400 | 72 | notation"));
      QVERIFY(!m.contains("Trumpet in Bb | 480 | 72 | notation"));
      delete score;
      }

// the new checks on the older fixtures (c1c3OnOld: rows by fixture)
void TestPlayability::c1c3OnOldFixtures()
      {
      QStringList got;
      for (const char* f : { "test-strings.mscx", "harm-tests.mscx", "micro-tests.mscx", "bow-tests.mscx", "jete-tests.mscx",
                             "fast-tests.mscx", "tremolo-tests.mscx", "harp-tests.mscx", "timp-tests.mscx", "keys-tests.mscx",
                             "brass-tests.mscx", "wind-tests.mscx", "wind-dyn-tests.mscx", "windtrill-tests.mscx",
                             "brassentry-tests.mscx", "brasstrill-tests.mscx", "chimes-tests.mscx", "entrance-tests.mscx",
                             "scord-tests.mscx", "spell-tests.mscx", "ledger-divisi-tests.mscx", "n1n2t-tests.mscx", "r1r4-tests.mscx" }) {
            MasterScore* score = readScore(DIR + f);
            QVERIFY2(score, f);
            PlayabilityResult r = Playability::analyse(score);
            for (const QString& g : htkRows(r, { "clef", "slurRepeat" }))
                  got << QString(f) + ": " + g;
            int tempo = 0;
            for (const PlayabilityRow& row : r.rows)
                  tempo += row.kind == "tempo";
            if (tempo != 1)
                  got << QString(f) + QString(": %1 tempo rows").arg(tempo);
            delete score;
            }
      for (const QString& g : got)
            qWarning("%s", qPrintable(g));
      const QString run = " notes in a row with 3 or more ledger lines: change clef (one or two such notes need not) "
                          "(solo and section) (Sevsay p. 6; Adler p. 84; Gould pp. 7, 393)";
      const QString slur = "repeated note under a slur with no articulation: add tenuto lines or staccato dots under the slur so it is "
                           "rearticulated (solo and section) (Gould pp. 245, 401, 403; Kennan & Grantham p. 108)";
      QStringList want = {
            // fixtures with a tempo marking at the start
            "bow-tests.mscx: 0 tempo rows", "fast-tests.mscx: 0 tempo rows", "timp-tests.mscx: 0 tempo rows",
            "entrance-tests.mscx: 0 tempo rows",
            // correct by the rules: high bassoon passages in bass clef (C1-CLEF-CHANGE), the
            // violin's three slurred A4s (C3-SLUR-REPEAT)
            "wind-dyn-tests.mscx: " + rowText(3, "Bassoon", "notation", "4" + run, "G4 + Ab4 + Eb5 + E5"),
            "windtrill-tests.mscx: " + rowText(5, "Bassoon", "notation", "11" + run, "Ab4 + G4 + C5 + B4 + C#5 + Eb5 + D5 + D#5"),
            "entrance-tests.mscx: " + rowText(2, "Violin", "notation", slur, "A4"),
            "entrance-tests.mscx: " + rowText(2, "Violin", "notation", slur, "A4") };
      want.sort();
      got.sort();
      compare(got, want);
      }

//---------------------------------------------------------
//   false alarms found by a sweep of real scores (2026-10-13): tools/playability/gen_falsealarm_tests.py
//---------------------------------------------------------

// "bar | staff | kind | verdict | notes" of the rows of some kinds
static QStringList kindRows(const PlayabilityResult& r, const QStringList& kinds)
      {
      QStringList out;
      for (const PlayabilityRow& row : r.rows)
            if (kinds.contains(row.kind))
                  out << QString("%1 | %2 | %3 | %4 | %5").arg(row.bar).arg(row.staff, row.kind, row.verdict, row.notes);
      out.sort();
      return out;
      }

//---------------------------------------------------------
//   redRules: the reds the audit of 2026-12-24 found unsupported (tools/playability/gen_redrules_tests.py lists the
//   bars), each next to a case nobody can play, still red
//---------------------------------------------------------

void TestPlayability::redRules()
      {
      using namespace Playability;
      MasterScore* score = readScore(DIR + "redrules-tests.mscx");
      QVERIFY(score);
      PlayabilityResult r = Playability::analyse(score);
      const QStringList kinds = { "harmonic", "harmonicNotation", "stop", "pedals", "harp hand", "harpSpelling", "timpani", "accordionRange",
                                  "guitarStrings", "slide", "valves", "glissando" };
      QStringList want = {
            QString::fromUtf8("3 | Solo Violin | harmonicNotation | notation | C7 (—)"),
            QString::fromUtf8("5 | Solo Violin | harmonic | risky | Bb4 (III) partial 8 → sounds D7"),
            QString::fromUtf8("6 | Solo Violin | harmonic | risky | stop C5 + touch C6 → sounds C6"),
            QString::fromUtf8("7 | Solo Violin | stop | outOfReach | G3 (IV) + B3 (—) + D4 (III) + G4 (—)"),
            QString::fromUtf8("8 | Solo Violin | stop | impossible | G3 (IV) + B3 (—) + D4 (III) + G4 (—)"),
            QString::fromUtf8("9 | Solo Violin | harmonic | impossible | F3 (—)"),
            QString::fromUtf8("10 | Solo Violin | harmonic | impossible | B3 (—)"),
            QString::fromUtf8("11 | Solo Violin | harmonic | impossible | Ab4 (—)"),
            QString::fromUtf8("12 | Solo Violin | harmonic | impossible | Ab3 (—)"),
            QString::fromUtf8("1 | Violins | harmonic | risky | B7 (I) partial 6 → sounds B7"),
            QString::fromUtf8("1 | Solo Contrabass | stop | outOfReach | E1 (V) + F1 (IV)"),
            // the score has winds, so "Viola" and "Cello" are read as sections
            QString::fromUtf8("1 | Viola | harmonic | risky | D7 (II) partial 8 → sounds D7"),
            QString::fromUtf8("2 | Viola | harmonic | risky | Bb5 (IV) partial 7 → sounds Bb5"),
            QString::fromUtf8("1 | Cello | harmonic | risky | C5 (IV) partial 8 → sounds C5"),
            QString::fromUtf8("2 | Euphonium | valves | risky | Eb1"),
            QString::fromUtf8("3 | Euphonium | valves | impossible | Bb0"),
            QString::fromUtf8("4 | Euphonium | valves | risky | C1"),
            QString::fromUtf8("5 | Euphonium | valves | risky | B0"),
            QString::fromUtf8("3 | Solo Contrabass | stop | impossible | C1 (—) + Eb1 (—)"),
            QString::fromUtf8("4 | Solo Contrabass | harmonic | impossible | Ab2 (—)"),
            QString::fromUtf8("5 | Solo Contrabass | harmonic | impossible | stop Db1 + touch Ab1 → sounds Ab2"),
            QString::fromUtf8("6 | Solo Contrabass | harmonic | impossible | stop F1 + touch C2 → sounds C3"),
            QString::fromUtf8("7 | Solo Contrabass | harmonic | risky | open C1, touch G1 (IV) partial 3 → sounds G2"),
            QString::fromUtf8("8 | Solo Contrabass | harmonic | risky | open C1, touch F1 (IV) partial 4 → sounds C3"),
            QString::fromUtf8("9 | Solo Contrabass | harmonic | risky | stop D4 + touch A4 → sounds A5"),
            QString::fromUtf8("5 | Solo Violin (open G) | harmonic | risky | Eb5 (—)"),
            QString::fromUtf8("6 | Solo Violin (open G) | harmonic | risky | open G3, touch E4 (IV) partial 5 → sounds B5"),
            QString::fromUtf8("1 | Tenor Trombone 2 | slide | risky | C2"),
            QString::fromUtf8("2 | Tenor Trombone 2 | slide | risky | C2"),
            QString::fromUtf8("3 | Tenor Trombone 2 | slide | risky | C2"),
            QString::fromUtf8("4 | Tenor Trombone 2 | slide | risky | C2"),
            QString::fromUtf8("5 | Tenor Trombone 2 | slide | risky | B1"),
            QString::fromUtf8("1 | Tenor Trombone 3 | slide | impossible | C2"),
            QString::fromUtf8("1 | Tenor Trombone (with or without F attachment) | slide | risky | C2"),
            QString::fromUtf8("1 | Tenor Trombone (without E attachment) | slide | risky | C2"),
            QString::fromUtf8("2 | Tenor Trombone (without E attachment) | slide | risky | B1"),
            QString::fromUtf8("1 | Tenor Trombone (no F trigger) | slide | impossible | C2"),
            QString::fromUtf8("4 | Contrabasses | stop | outOfReach | D1 (IV) + A1 (III)"),
            QString::fromUtf8("5 | Contrabasses | stop | outOfReach | B0 (V) + A1 (IV)"),
            QString::fromUtf8("6 | Contrabasses | stop | outOfReach | Bb0 (V) + F1 (IV)"),
            QString::fromUtf8("7 | Contrabasses | stop | impossible | A0 (—) + E1 (IV)"),
            QString::fromUtf8("8 | Contrabasses | harmonic | risky | C2 (IV) partial 2 → sounds C2"),
            QString::fromUtf8("9 | Contrabasses | harmonic | risky | stop D1 + touch G1 → sounds D3"),
            QString::fromUtf8("10 | Contrabasses | harmonic | risky | G1 (IV) partial 6 → sounds B3"),
            QString::fromUtf8("1 | Harp | harpSpelling | notation | F##4"),
            QString::fromUtf8("2 | Harp | harpSpelling | notation | B0"),
            QString::fromUtf8("2 | Harp | pedals | risky | B0"),
            QString::fromUtf8("3 | Harp | harpSpelling | notation | Cb4 + C5"),
            QString::fromUtf8("4 | Harp | pedals | impossible | Ab4 + A4"),
            QString::fromUtf8("6 | Harp | harp hand | impossible | C3 + E3 + G3 + B3 + C4 + E4 + G4 + B4 + D5"),
            QString::fromUtf8("7 | Harp | pedals | impossible | A0"),
            QString::fromUtf8("8 | Harp | pedals | impossible | C5"),
            QString::fromUtf8("9 | Harp | harpSpelling | notation | C5"),
            QString::fromUtf8("10 | Harp | harp hand | risky | C4 + E4 + G4 + B4 + D5"),
            QString::fromUtf8("11 | Harp | harpSpelling | notation | Ab7"),
            QString::fromUtf8("7 | Timpani | timpani | risky | C2"),
            QString::fromUtf8("8 | Timpani | timpani | risky | C4"),
            QString::fromUtf8("9 | Timpani | timpani | risky | C#4"),
            QString::fromUtf8("10 | Timpani | timpani | impossible | B1"),
            QString::fromUtf8("11 | Timpani | timpani | risky | D2"),
            QString::fromUtf8("1 | Timpani 2 | timpani | risky | D2"),
            QString::fromUtf8("1 | Accordion | accordionRange | risky | F7"),
            QString::fromUtf8("2 | Accordion | accordionRange | risky | G7"),
            QString::fromUtf8("3 | Accordion | accordionRange | impossible | G#7"),
            QString::fromUtf8("4 | Accordion | accordionRange | impossible | Eb2"),
            QString::fromUtf8("1 | Guitar | guitarStrings | risky | E2 + G2"),
            QString::fromUtf8("2 | Guitar | guitarStrings | impossible | D2 + E2"),
            QString::fromUtf8("3 | Guitar | guitarStrings | risky | D2 + E2"),
            QString::fromUtf8("1 | Bass Trombone | slide | risky | B1"),
            QString::fromUtf8("2 | Bass Trombone | slide | risky | D1"),
            QString::fromUtf8("3 | Bass Trombone | slide | risky | C1"),
            QString::fromUtf8("4 | Bass Trombone | slide | risky | Bb0"),
            QString::fromUtf8("5 | Bass Trombone | slide | impossible | A0"),
            QString::fromUtf8("7 | Bass Trombone | slide | risky | F#1"),
            QString::fromUtf8("1 | Contrabass Trombone | slide | risky | C1"),
            QString::fromUtf8("2 | Contrabass Trombone | slide | impossible | D#0"),
            QString::fromUtf8("1 | Tenor Trombone | glissando | risky | Bb2"),
            QString::fromUtf8("2 | Tenor Trombone | glissando | risky | F3"),
            QString::fromUtf8("3 | Tenor Trombone | glissando | risky | Bb2"),
            QString::fromUtf8("4 | Tenor Trombone | slide | impossible | D1"),
            QString::fromUtf8("5 | Tenor Trombone | slide | risky | B5"),
            QString::fromUtf8("6 | Tenor Trombone | slide | risky | C2"),
            QString::fromUtf8("7 | Tenor Trombone | slide | risky | Eb2"),
            QString::fromUtf8("8 | Tenor Trombone | slide | risky | B1"),
            QString::fromUtf8("1 | Tenor Trombone (without F attachment) | slide | impossible | C2"),
            QString::fromUtf8("2 | Tenor Trombone (without F attachment) | slide | impossible | B1"),
            QString::fromUtf8("1 | Tenor Trombone (with F attachment) | slide | risky | B1"),
            QString::fromUtf8("2 | Tuba in Eb | valves | impossible | C#0"),
            QString::fromUtf8("1 | Tuba in F | valves | risky | Bb0"),
            QString::fromUtf8("3 | Tuba in F | valves | risky | A0"),
            QString::fromUtf8("2 | Tuba in F | valves | impossible | F0"),
            QString::fromUtf8("1 | Baritone Horn | valves | risky | C2"),
            QString::fromUtf8("1 | Baritone Horn (3 valves) | valves | impossible | C2"),
            QString::fromUtf8("1 | Trumpet in C | valves | risky | D7"),
            QString::fromUtf8("2 | Trumpet in C | valves | impossible | E3"),
            QString::fromUtf8("1 | Piccolo Trumpet | valves | risky | E3"),
            QString::fromUtf8("1 | Horn in F | valves | risky | E1"),
            QString::fromUtf8("2 | Horn in F | valves | impossible | Bb0"),
            QString::fromUtf8("3 | Horn in F | valves | impossible | Eb1")
            };
      want.sort();
      compare(kindRows(r, kinds), want);
      // why: a piece of each changed rule's text
      const std::vector<std::pair<QString, QString>> WHY = {
            { "3 | Solo Violin | harmonicNotation", "write how to play it: stop C5, touch F5 (Adler p. 46)" },
            { "5 | Solo Violin | harmonic", "partial 8, above the 6 Adler (pp. 42-44) gives" },
            { "6 | Solo Violin | harmonic", "only far up the string (Sevsay p. 55)" },
            { "7 | Solo Violin | stop", "(rolled: playable one after another, not held together)" },
            { "11 | Solo Violin | harmonic", "only an octave touched above the stop would, 12 st, and the hand reaches 6" },
            { "12 | Solo Violin | harmonic", "no harmonic sounds this pitch" },
            { "1 | Violins | harmonic", "above the 5th are rare in orchestral parts (Kennan & Grantham p. 71)" },
            { "4 | Contrabasses | stop", "an extension down to C (Kennan & Grantham pp. 24-25)" },
            { "5 | Contrabasses | stop", "a fifth string tuned to B, now the usual tuning (Del Mar p. 106)" },
            { "6 | Contrabasses | stop", "tuned down to B-flat, as Richard Strauss writes once (Del Mar p. 106)" },
            { "8 | Contrabasses | harmonic", "needs a bass with" },
            { "10 | Contrabasses | harmonic", "only partials 2-5 speak reliably there (Sevsay p. 49)" },
            { "1 | Solo Contrabass | stop", "needs a bass with a fifth string (Kennan & Grantham pp. 24-25)" },
            { "1 | Harp | harpSpelling", "write G4 (three settings, Adler p. 90)" },
            { "2 | Harp | harpSpelling", "write Cb1 (Adler p. 90)" },
            { "3 | Harp | harpSpelling", "playable respelled, Cb4 as B3, if there is time to move the pedals" },
            { "8 | Harp | pedals", "no respelling gives every note a string" },
            { "9 | Harp | harpSpelling", "C#4, struck before, as Db4" },
            { "10 | Harp | harp hand", "5 notes struck together while the other hand rolls: 9 notes in all" },
            { "11 | Harp | harpSpelling", "write G#7" },
            { "7 | Timpani | timpani", "Adler p. 445 gives the 32" },
            { "8 | Timpani | timpani", "needs a piccolo timpano" },
            { "9 | Timpani | timpani", "needs a smaller special drum" },
            { "1 | Timpani 2 | timpani", "no way to give each note of this moment one of the 4 drums" },
            { "1 | Accordion | accordionRange", "needs a 64-note bayan, E2-G7 (the maker Pigini's Bayan 58/B; no book read lists one)" },
            { "1 | Guitar | guitarStrings", "the score states no tuning" },
            { "1 | Bass Trombone | slide", "needs a second valve" },
            { "2 | Bass Trombone | slide", "for strong players only (Sevsay p. 106)" },
            { "4 | Bass Trombone | slide", "needs a G-flat attachment" },
            { "1 | Contrabass Trombone | slide", "an F instrument with a pair of valves (Sevsay p. 106)" },
            { "1 | Tenor Trombone | glissando", "only an F attachment, which the part does not name" },
            { "2 | Tenor Trombone | glissando", "wider than a tritone; not one slide movement: needs a lip glissando or a break" },
            { "3 | Tenor Trombone | glissando", "no partial holds both notes; not one slide movement" },
            { "6 | Tenor Trombone | slide", "needs an F attachment, which the part does not name" },
            { "8 | Tenor Trombone | slide", "needs an F attachment and a second one, in E" },
            { "1 | Tenor Trombone (without F attachment) | slide", "without an F attachment" },
            { "5 | Tenor Trombone | slide", "above the 16th partial" },
            { "1 | Tuba in F | valves", "not every tuba player has it (Blatter p. 182)" },
            { "3 | Tuba in F | valves", "no book read lists for this tuba" },
            { "1 | Baritone Horn | valves", "built with three or four (Kennan & Grantham p. 352)" },
            { "1 | Trumpet in C | valves", "above the 16th partial" },
            { "1 | Piccolo Trumpet | valves", "(Kennan & Grantham p. 350)" },
            { "1 | Horn in F | valves", "of the B-flat side" },
            { "2 | Euphonium | valves", "whose pedals reach C1 (p. 105)" },
            { "4 | Euphonium | valves", "Sevsay p. 110 likens the euphonium's range to the bass trombone's" },
            { "5 | Euphonium | valves", "no book read lists it" },
            { "3 | Solo Contrabass | stop", "2 notes below E1 need the same string" },
            { "4 | Solo Contrabass | harmonic", "only a 5th (7 st) or an octave (12 st) touched above the stop would" },
            { "4 | Solo Contrabass | harmonic", "even on a bass with an extension down to C" },
            { "5 | Solo Contrabass | harmonic", "touch 5th, 7 st: the hand reaches 2.1 there" },
            { "6 | Solo Contrabass | harmonic", "touch 5th, 7 st: the hand reaches 2.1 there" },
            { "7 | Solo Contrabass | harmonic", "needs a bass with an extension down to C" },
            { "8 | Solo Contrabass | harmonic", "needs a bass with an extension down to C" },
            { "9 | Solo Contrabass | harmonic", "use natural only" },
            { "5 | Solo Violin (open G) | harmonic", "touched a 5th above the stop" } };
      for (const auto& w : WHY) {
            bool found = false;
            QStringList seen;
            for (const PlayabilityRow& row : r.rows)
                  if (QString("%1 | %2 | %3").arg(row.bar).arg(row.staff, row.kind) == w.first) {
                        found |= row.reason.contains(w.second);
                        seen << row.reason;
                        }
            QVERIFY2(found, qPrintable(w.first + ": " + seen.join(" / ")));
            }
      // the panel: bar 9's Db4 is struck with the D pedal flat and the C pedal as bar 8 left it, then C natural
      const int bar9 = 8 * 1920, harpTrack = 4 * VOICES;
      auto pedals = [&](Ms::Chord* c) {
            QStringList l;
            for (const DrawItem& i : Playability::layoutDiagram(Playability::inspect(c), 320, 260))
                  if (i.kind == DrawItem::Kind::LABEL && i.size == 11)
                        l << i.text;
            return l;
            };
      const QStringList first = pedals(chordAt(score, bar9, harpTrack)), then = pedals(chordAt(score, bar9 + 960, harpTrack + 1));
      QVERIFY2(first.contains("Db"), qPrintable(first.join(" ")));
      QVERIFY2(then.contains("Db") && then.contains("C") && then.contains("B"), qPrintable(then.join(" ")));
      // MuseScore's range colour is not drawn on the E flat tuba's A0, which the fingerings have
      int tuba = -1;
      for (int i = 0; i < score->nstaves(); ++i)
            if (score->staff(i)->part()->longName() == "Tuba in Eb")
                  tuba = i;
      QVERIFY(tuba >= 0);
      QVERIFY(r.rangeInside.value(chordAt(score, 2 * 1920, tuba * VOICES)->notes().front(), 0) & RANGE_LOW_INSIDE);
      QVERIFY(!(r.rangeInside.value(chordAt(score, 1920, tuba * VOICES)->notes().front(), 0) & RANGE_LOW_INSIDE));
      delete score;

      // a diamond on the violin's open G: no node, and no harmonic sounds it
      const Spelling sp;
      StringInstrument vn = lookup("strings.violin", "Violin", 40);
      QVERIFY(classifyHarmonic(vn, { { 55, true, false } }, sp).verdict == HarmonicVerdict::IMPOSSIBLE);
      QVERIFY(classifyHarmonic(vn, { { 57, true, false } }, sp).verdict == HarmonicVerdict::RISKY);       // A3: a 9th partial's node
      // an octave touch in reach high up (C5 on the G string), not low down (C#4 + C#5)
      QVERIFY(classifyHarmonic(vn, { { 72, false, false }, { 84, true, false } }, sp).verdict == HarmonicVerdict::RISKY);
      QVERIFY(classifyHarmonic(vn, { { 61, false, false }, { 73, true, false } }, sp).verdict == HarmonicVerdict::IMPOSSIBLE);
      // an open string with a diamond on the same string: its own natural harmonic (Sevsay pp. 51-52)
      for (const auto& x : std::vector<std::pair<int, int>> { { 79, 79 }, { 71, 83 }, { 83, 83 }, { 60, 79 }, { 62, 74 }, { 67, 67 } }) {
            HarmonicResult o = classifyHarmonic(vn, { { 55, false, false }, { x.first, true, false } }, sp);     // G3 + G5, B4, B5, C4, D4, G4
            QVERIFY2(o.verdict == HarmonicVerdict::OK && o.detail.startsWith("open G3, touch ")
                     && o.detail.endsWith("sounds " + plainName(x.second)), qPrintable(o.detail + " " + o.reason));
            }
      QVERIFY(classifyHarmonic(vn, { { 56, false, false }, { 80, true, false } }, sp).verdict != HarmonicVerdict::OK);   // Ab3 is stopped
      // a circle only a 5th above the stop gives: dark yellow on the violin (Eb5 = Ab3 + Eb4; Adler p. 58 prints A3 + E4), red on the bass's low strings
      QVERIFY(classifyHarmonic(vn, { { 75, false, true } }, sp).verdict == HarmonicVerdict::RISKY);
      StringInstrument cb = lookup("strings.contrabass", "Contrabass", 43);
      QVERIFY(classifyHarmonic(cb, { { 44, false, true } }, sp).verdict == HarmonicVerdict::IMPOSSIBLE);              // Ab2
      // partial 6 by circle: a soloist's is clean, a section's dark yellow; the bass's upper strings have no such limit
      StringInstrument vc = lookup("strings.cello", "Cello", 42), vcs = lookup("strings.cello", "Cellos", 42);
      QVERIFY(classifyHarmonic(vc, { { 74, false, true } }, sp).verdict == HarmonicVerdict::OK);          // D5: also partial 4 of D
      QVERIFY(classifyHarmonic(vcs, { { 74, false, true } }, sp).verdict == HarmonicVerdict::OK);
      QVERIFY(classifyHarmonic(vc, { { 81, false, true } }, sp).verdict == HarmonicVerdict::OK);          // A5: 6 of D, 4 of A
      QVERIFY(classifyHarmonic(vc, { { 88, false, true } }, sp).verdict == HarmonicVerdict::OK);          // E6: 6 of A
      QVERIFY(classifyHarmonic(vcs, { { 88, false, true } }, sp).verdict == HarmonicVerdict::RISKY);
      // partials 7 and 8 on a single viola and cello: clean (Adler p. 42)
      StringInstrument va = lookup("strings.viola", "Viola", 41);
      QVERIFY(classifyHarmonic(va, { { 98, true, false } }, sp).verdict == HarmonicVerdict::OK);
      QVERIFY(classifyHarmonic(va, { { 82, false, true } }, sp).verdict == HarmonicVerdict::OK);
      QVERIFY(classifyHarmonic(vc, { { 72, false, true } }, sp).verdict == HarmonicVerdict::OK);
      StringInstrument cbs = lookup("strings.contrabass", "Contrabasses", 43);
      QVERIFY(classifyHarmonic(cbs, { { 74, false, true } }, sp).verdict == HarmonicVerdict::OK);         // D5: 6 of G
      }

void TestPlayability::falseAlarms()
      {
      // strings: B1 tempo (bars 1-2), R2 phrase slur (3-6), R3 tremolo slur (7-8), C3 (R10, R11, B4), N1 (R9), B6, R12
      MasterScore* score = readScore(DIR + "falsealarm-strings.mscx");
      QVERIFY(score);
      PlayabilityResult r = Playability::analyse(score);
      QStringList want = {
            // a slur over two untremolo'd wholes (16 s at mf, a single player): the control of the tremolo slur
            "9 | Violin | slur | outOfReach | A4 \u2026 B4 (2 notes)",
            // A4 A4 B4, and E4+B4 E4+B4 (every note repeats); the staccato, nested-slur, grace-note and common-tone bars are clean
            "11 | Violin | slurRepeat | notation | A4",
            "18 | Violin | slurRepeat | notation | E4 + B4",
            // pizz. again after notes; the parenthesis and the con sord. with no note since are clean
            "3 | Violin 2 | technique | notation | \"pizz.\"",
            // the row's staff name is plain text
            "1 | Violin 3 solo | slurRepeat | notation | A4",
            // the melisma slurred from the tie continuation is clean, the unslurred one is not
            "2 | Soprano | vocal | notation | \"ra\"",
            // slurred staccato only when every note is dotted: bar 1 (last note dotted) is clean
            "2 | Violins | group | outOfReach | A4 B4 C5 D5 E5 D5 C5 B4" };
      QStringList got = kindRows(r, { "slur", "group", "slurRepeat", "technique" });
      for (const PlayabilityRow& row : r.rows)
            if (row.kind == "vocal" && row.reason.startsWith("melisma"))
                  got << QString("%1 | %2 | vocal | %3 | %4").arg(row.bar).arg(row.staff, row.verdict, row.notes);
      want.sort();
      got.sort();
      compare(got, want);
      // the summary counts every row once by its verdict
      QCOMPARE(r.impossible + r.outOfReach + r.notation, int(r.rows.size()));
      QCOMPARE(r.outOfReach, 2);
      delete score;

      // keyboard: B2 tie continuation, R6 moved notes, R6b hand texts, R7 outermost clefs, R8 grand-staff dynamic
      score = readScore(DIR + "falsealarm-keys.mscx");
      QVERIFY(score);
      r = Playability::analyse(score);
      got = kindRows(r, { "span", "clef", "firstDynamic" });
      want = QStringList {
            // a chord moved down a staff that is wide by itself, and a bass octave under it (2026-11-11: the best division
            // gives the left hand C2 C3, so the row names the right hand's C4 + G5 alone)
            "5 | Piano | span | impossible | C4 + G5",
            // voice 2 marked R.H.
            "8 | Piano | span | risky | G3 + B4",
            // below the treble clef and above the bass clef a clef change helps
            "10 | Piano | clef | notation | F3 + E3 + D3",
            "10 | Piano | clef | notation | G4 + A4 + B4" };
      want.sort();
      compare(got, want);
      QCOMPARE(r.impossible + r.outOfReach + r.notation, int(r.rows.size()));
      delete score;

      // a pickup does not count (B3), and "Tempo I" with the metronome mark in a text of its own at its tick is marked (B5)
      score = readScore(DIR + "falsealarm-bars.mscx");
      QVERIFY(score);
      r = Playability::analyse(score);
      QCOMPARE(kindRows(r, { "slurRepeat" }), QStringList({ "1 | Violin | slurRepeat | notation | A4" }));
      QCOMPARE(kindRows(r, { "tempo" }), QStringList());
      delete score;
      }

//---------------------------------------------------------
//   falseAlarms2: the second sweep's fixes (F1-F6, 2026-11-11; tools/playability/gen_falsealarm2_tests.py), each with a
//   control that a genuinely unplayable case is still marked
//---------------------------------------------------------

void TestPlayability::falseAlarms2()
      {
      // F1: the hands are any division of the struck notes by pitch
      MasterScore* score = readScore(DIR + "falsealarm2-keys.mscx");
      QVERIFY(score);
      PlayabilityResult r = Playability::analyse(score);
      QStringList want = {
            // A1 + E3 under A4: no division under an 11th (the left hand alone A1, the right hand E3 A4)
            "4 | Piano | the right hand spans 17 semitones, more than a 10th | impossible | E3 + A4",
            // the left hand busy with C2 G2: the right hand's minor 10th stays a warning
            "5 | Piano | the right hand spans a minor 10th, more than a 9th | risky | C4 + Eb5" };
      QStringList got;
      for (const PlayabilityRow& row : r.rows)
            if (row.kind == "span")
                  got << QString("%1 | %2 | %3 | %4 | %5").arg(row.bar).arg(row.staff, row.reason, row.verdict, row.notes);
      got.sort();
      compare(got, want);
      delete score;

      // F2 measured tremolos, F3 a hidden note, F4 a circle on an open string
      score = readScore(DIR + "falsealarm2-strings.mscx");
      QVERIFY(score);
      r = Playability::analyse(score);
      const QString T = " " + QString(QChar(0x2194)) + " ";
      want = QStringList {
            // F3 control: the same chord with both notes shown is one string's two notes
            "2 | Violoncello | stop | impossible | D2 (IV) + Eb2 (\u2014)",
            // F2: unmeasured, too wide for one hand: dark yellow, never red; across two strings as before
            "5 | Violoncello | tremolo | outOfReach | D2" + T + "D3",
            "6 | Violoncello | tremolo | outOfReach | F2" + T + "C3",
            // F4 control: no natural harmonic sounds B4 on the viola; artificial ones do (E3 touched at B3), so not red (S6)
            "2 | Viola | harmonic | risky | B4 (" + QString(QChar(0x2014)) + ")" };
      want.sort();
      compare(kindRows(r, { "stop", "tremolo", "harmonic" }), want);
      for (const PlayabilityRow& row : r.rows)
            if (row.kind == "tremolo" && row.bar == 5)
                  QCOMPARE(row.reason, QString("fingered tremolo too wide (octave): beyond the hand's stretch on one string or two "
                                               "adjacent strings (Forsyth p. 425)"));
      // F4: the circled A4 is the open A string
      QStringList m = marks(score, r);
      QVERIFY2(m.contains("Viola | 0 | 69 | open"), qPrintable(m.join("\n")));
      // the panel reads it the same way
      ChordInfo ci = Playability::inspect(chordAt(score, 0, 4));
      QVERIFY2(ci.text.contains("open string"), qPrintable(ci.text));
      // F3: the panel leaves the hidden E-flat out too
      ci = Playability::inspect(chordAt(score, 0, 0));
      QVERIFY2(!ci.text.contains("Eb2"), qPrintable(ci.text));
      delete score;

      // F5: the contrabassoon is no double bass
      score = readScore(DIR + "falsealarm2-winds.mscx");
      QVERIFY(score);
      r = Playability::analyse(score);
      QStringList slurs = kindRows(r, { "slur" });
      QCOMPARE(slurs, QStringList({ QString::fromUtf8("1 | Double Bass | slur | outOfReach | A2 \u2026 A2 (2 notes)") }));
      delete score;
      }

void TestPlayability::brassTrills()
      {
      MasterScore* score = readScore(DIR + "brasstrill-tests.mscx");
      QVERIFY(score);
      PlayabilityResult r = Playability::analyse(score);
      auto row = [](int bar, const char* staff, const char* id, const QString& notes) {
            const BrassTrillRule* b = b8Rule(id);
            return rowText(bar, staff, "risky", QString(b->text) + " (" + b->source + ")", notes);
            };
      const QString T = " " + QString(QChar(0x2194)) + " ";
      QStringList got = htkRows(r, { "trill", "tremolo" });
      QStringList want = {
            // trumpet in C: 1 valve clean, 2 and 3 marked; the pairs only once; tremolos from a minor 3rd
            row(2, "Trumpet in C", "B8-VALVES-2", "D4 tr E4"), row(3, "Trumpet in C", "B8-VALVES-3", "Eb4 tr F4"),
            row(4, "Trumpet in C", "B8-TPT-PAIRS", "Ab3 tr Bb3"), row(5, "Trumpet in C", "B8-TPT-PAIRS", "C4 tr Db4"),
            row(7, "Trumpet in C", "B8-TPT-TREM", "E4" + T + "G4"), row(8, "Trumpet in C", "B8-TPT-PAIRS", "Bb3" + T + "Ab3"),
            // Bb trumpet and cornet by written pitch (named sounding)
            row(1, "Trumpet in Bb", "B8-TPT-PAIRS", "Gb3 tr Ab3"), row(1, "Cornet", "B8-VALVES-2", "C4 tr D4"),
            // horn: the Bb side's thumb fingerings count (bar 1 clean)
            row(2, "Horn in F", "B8-VALVES-2", "C3 tr Db3"), row(3, "Horn in F", "B8-VALVES-3", "Db2 tr Eb2"),
            row(5, "Horn in F", "B8-HN-TREM", "A3" + T + "C4"),
            row(1, "Tuba", "B8-VALVES-2", "C1 tr D1"),
            row(2, "Tenor Trombone", "B8-TBN-TREM", "C4" + T + "D4"),
            row(2, "Contrabass Trombone", "B8-TBN-TREM", "C2" + T + "D2") };
      want.sort();
      compare(got, want);
      QCOMPARE(got, want);

      // marks: the trill's main note, both tremolo notes, dark yellow
      QStringList m = marks(score, r);
      const int BAR = 1920, Q = 480;
      auto mk = [](const char* staff, int tick, int pitch) {
            return QString("%1 | %2 | %3 | outOfReach").arg(staff).arg(tick).arg(pitch);
            };
      for (const QString& x : { mk("Trumpet in C", BAR, 62), mk("Trumpet in C", 6 * BAR, 64), mk("Trumpet in C", 6 * BAR + 2 * Q, 67),
                                mk("Trumpet in Bb", Q, 54), mk("Horn in F", 4 * BAR, 57), mk("Horn in F", 4 * BAR + 2 * Q, 60),
                                mk("Contrabass Trombone", BAR, 36) })
            QVERIFY2(m.contains(x), qPrintable(x));
      for (const QString& x : m) {
            QVERIFY2(!x.startsWith("Trumpet in C | 0 ") || x.endsWith("notation"), qPrintable(x));      // 1 valve (C2: no tempo)
            QVERIFY2(!x.startsWith("Trumpet in C | " + QString::number(5 * BAR)), qPrintable(x));       // m2 tremolo
            QVERIFY2(!x.startsWith("Trumpet in Bb | " + QString::number(BAR)), qPrintable(x));          // written Bb3-C4
            QVERIFY2(!x.startsWith("Horn in F | " + QString::number(Q)), qPrintable(x));                // Bb side: 1 valve
            QVERIFY2(!x.startsWith("Horn in F | " + QString::number(3 * BAR)), qPrintable(x));          // m2 tremolo
            QVERIFY2(!x.startsWith("Tenor Trombone | 0 "), qPrintable(x));                              // trill: panel only
            QVERIFY2(!x.startsWith("Tuba | " + QString::number(BAR)), qPrintable(x));                   // E2-F2: 1 valve
            }

      // the panel: every rule of the chord's trills and its tremolo (from either chord), panel notes too
      auto b8 = [&](int staff, int tick) {
            QStringList out;
            for (const QString& x : Playability::inspect(chordAt(score, tick, staff * VOICES)).windNotes)
                  for (const BrassTrillRule& b : Ms::brassTrillRules())
                        if (x.contains(b.text))
                              out << x;
            return out;
            };
      auto line = [](const QString& what, const char* id) {
            const BrassTrillRule* b = b8Rule(id);
            return what + ": " + b->text + " (" + b->source + ")";
            };
      QCOMPARE(b8(0, 3 * BAR + Q), QStringList({ line("Ab3 tr Bb3", "B8-TPT-PAIRS") }));    // not VALVES-3 too
      QCOMPARE(b8(0, 7 * BAR + 2 * Q), QStringList({ line("Bb3" + T + "Ab3", "B8-TPT-PAIRS") }));
      QCOMPARE(b8(0, 0), QStringList());
      QCOMPARE(b8(3, Q), QStringList());                                                       // horn Bb side
      QCOMPARE(b8(5, 0), QStringList({ line("F4 tr G4", "B8-TBN-TRILL") }));
      QCOMPARE(b8(6, 0), QStringList({ line("F2 tr G2", "B8-TBN-TRILL") }));                // no wind data
      delete score;
      }

//---------------------------------------------------------
//   noDynamic: no dynamic in force = MS4's natural level, counted as mp (owner 2026-10-11), and the
//   first entrance of a staff without a dynamic is a warning (Kennan & Grantham p. 31)
//---------------------------------------------------------

void TestPlayability::noDynamic()
      {
      MasterScore* score = readScore(DIR + "entrance-tests.mscx");
      QVERIFY(score);
      PlayabilityResult r = Playability::analyse(score);
      const QString entrance = "no dynamic marked at the first entrance (solo and section) (Kennan & Grantham p. 31)";
      const QString slur = "repeated note under a slur with no articulation: add tenuto lines or staccato dots under the slur so it is "
                           "rearticulated (solo and section) (Gould pp. 245, 401, 403; Kennan & Grantham p. 108)";
      const WindDynRule* w = windRule("W2-OB-LOW-A");
      QStringList want = {
            // the oboe: entrance warning, and the unmarked Bb3 is judged at mp (W2-OB-LOW-A is the p/mp rule)
            rowText(1, "Oboe", "notation", entrance, "Bb3"),
            rowText(1, "Oboe", "risky", QString(w->text) + " (" + w->source + ")", "Bb3"),
            // the violin: entrance warning; its 7 s slur at the p tier is under a single player's 15 s (S11)
            rowText(1, "Violin", "notation", entrance, "A4"),
            // the flute: its dynamic comes after the first note
            rowText(1, "Flute", "notation", entrance, "C5"),
            // C3: the violin's three slurred A4s
            rowText(2, "Violin", "notation", slur, "A4"), rowText(2, "Violin", "notation", slur, "A4") };
      want.sort();
      QStringList got = rows(r);
      compare(got, want);
      // Violin 2 starts with mf: clean
      for (const QString& x : got)
            QVERIFY(!x.contains("Violin 2"));
      delete score;
      }

//---------------------------------------------------------
//   accordion (A1-A7, PLAYABILITY.md "Accordion"): accordion-tests.mscx and accordion-switch.mscx from
//   tools/playability/gen_accordion_tests.py
//---------------------------------------------------------

void TestPlayability::accordion()
      {
      using namespace Playability;
      const QStringList KINDS = { "accordionRange", "accordionSpan", "accordionNotes", "accordionChord", "accordionNotation",
                                  "accordionBellows", "accordionFreeBass" };
      MasterScore* score = readScore(DIR + "accordion-tests.mscx");
      QVERIFY(score);
      PlayabilityResult r = Playability::analyse(score);
      const QString dots = QString(" ") + QChar(0x2026);
      QStringList want = {
            // A1 on the key: bar 1 (F3, A6) clean; outside the concert model dark yellow, the red limits themselves too;
            // beyond them red; bar 35's G6 under 8va clean; bar 39's grace note; bar 40's tied F7 once
            "2 | Accordion | accordionRange | risky | E3", "2 | Accordion | accordionRange | risky | Bb6",
            "3 | Accordion | accordionRange | risky | E2", "3 | Accordion | accordionRange | risky | E7",
            "4 | Accordion | accordionRange | impossible | Eb2", "4 | Accordion | accordionRange | risky | F7",
            "39 | Accordion | accordionRange | impossible | Eb2",
            "40 | Accordion | accordionRange | risky | F7",
            // bar 44 under a G8va clef: the clef's octave is taken off like an ottava line (key F6 clean, key C7 dark
            // yellow; the row names the sound)
            "44 | Accordion | accordionRange | risky | C8",
            // A2, never red: a major 10th clean (bar 5), 17 semitones dark yellow, two notes two octaves apart dark yellow;
            // the clusters of bars 37-38 clean
            "6 | Accordion | accordionSpan | risky | C4 + F5",
            "7 | Accordion | accordionSpan | risky | C4 + C6",
            // A7: five notes clean, six (no cluster) dark yellow
            "8 | Accordion | accordionNotes | risky | C4 + D4 + E4 + G4 + A4 + C5",
            // A4 without symbols, one row for the run of bars 9-10 (no left-hand rest until bar 11's symbol);
            // A3 quiet on major, minor, 7th without its fifth, dim7
            "9 | Accordion | accordionNotation | notation | E3 + G#3 + B3" + dots,
            // A3: a major 7th is no button; two notes (E3 + F3) get A4 only (inside the run)
            "10 | Accordion | accordionChord | risky | F3 + A3 + C4 + E4",
            // A4: bar 11's symbol stays in force; D2 + D3 in two octaves; G3 alone after a left-hand silence;
            // bar 36's G3 B3 D4 under 8vb (written above the D line; the row names the sound); Eb3 in the third space
            // (bar 40's D#3 on the line is a bass note); bars 31-33 and 43 clean (symbols in force, staff text "m")
            "12 | Accordion | accordionNotation | notation | D2 + D3",
            "15 | Accordion | accordionNotation | notation | G3",
            "36 | Accordion | accordionNotation | notation | G2 + B2 + D3",
            "40 | Accordion | accordionNotation | notation | Eb3",
            // bar 46's G2 B2 D3 under an F8vb clef: written G3 B3 D4, above the D line
            "46 | Accordion | accordionNotation | notation | G2 + B2 + D3",
            // bar 48: one A4 run; A3 quiet on a diminished triad (part of a dim7) and G-D-F (part of G7), dark yellow
            // on Dm7 and on B C E
            "48 | Accordion | accordionNotation | notation | E3 + G3 + Bb3" + dots,
            "48 | Accordion | accordionChord | risky | F3 + A3 + C4 + D4",
            "48 | Accordion | accordionChord | risky | B3 + C4 + E4",
            // A4 runs: bars 50-52 one row (its quarter rests do not end it, a whole-bar rest does); a section break
            // after bar 54 splits 54-55; bar 57's symbol ends a run of one chord; bar 58 a new run (the symbol before
            // it); bars 60-61 one octave row; bar 63 in a G clef clean
            "50 | Accordion | accordionNotation | notation | F3 + A3 + C4" + dots,
            "54 | Accordion | accordionNotation | notation | F3 + A3 + C4" + dots,
            "55 | Accordion | accordionNotation | notation | F3 + A3 + C4" + dots,
            "57 | Accordion | accordionNotation | notation | F3 + A3 + C4",
            "58 | Accordion | accordionNotation | notation | F3 + A3 + C4",
            "60 | Accordion | accordionNotation | notation | D2 + D3" + dots,
            // A5: 8 s held (tied); 6 s by the tempo map; exactly 4 s, breaks, mf, re-struck chords, staccato: clean
            "13 | Accordion | accordionBellows | risky | E3 + C4 + E4 + G4" + dots,
            "28 | Accordion | accordionBellows | risky | E3 + C4 + E4 + G4" + dots,
            // A6 dark yellow: free bass by name (on the sound: bar 6's F1 under 8vb is F0), from a staff text "M III" to
            // "converter off", a one-staff bass-clef part named free bass
            "2 | Free-Bass Accordion | accordionFreeBass | risky | Eb1",
            "4 | Free-Bass Accordion | accordionFreeBass | risky | D6",
            "6 | Free-Bass Accordion | accordionFreeBass | risky | F0",
            "8 | Free-Bass Accordion | accordionFreeBass | risky | F0",          // under an F8vb clef: the sound
            "4 | Accordion II | accordionFreeBass | risky | Eb1",
            "7 | Accordion II | accordionNotation | notation | F3 + A3 + C4 + E4",
            "7 | Accordion II | accordionChord | risky | F3 + A3 + C4 + E4",
            "1 | Free-Bass Accordion 2 | accordionFreeBass | risky | Eb1",
            // three staves: the second treble staff is a right hand, the bass-clef third the left
            "2 | Accordion III | accordionNotation | notation | F3 + A3 + C4 + E4",
            "2 | Accordion III | accordionChord | risky | F3 + A3 + C4 + E4",
            // one staff in bass clef: a left hand (no A1 on its D2), Stradella
            "2 | Accordion IV | accordionNotation | notation | F3 + A3 + C4 + E4",
            "2 | Accordion IV | accordionChord | risky | F3 + A3 + C4 + E4" };
      want.sort();
      compare(kindRows(r, KINDS), want);
      for (const PlayabilityRow& row : r.rows) {
            if (row.kind == "accordionRange" && row.bar == 4)
                  QCOMPARE(row.reason, row.error() ? QString("outside every accordion's right-hand range, E2-G7 (piano accordion F3-A6 and "
                                                             "E3-C7, button accordion A3-E7 and E2-C#7, Sevsay p. 136; 64-note bayans E2-G7, "
                                                             "the maker Pigini's Bayan 58/B)")
                                                   : QString("above E7, the highest key of the models in Sevsay p. 136: needs a 64-note bayan, E2-G7 (the "
                                                             "maker Pigini's Bayan 58/B; no book read lists one)"));
            if (row.kind == "accordionNotation" && row.bar == 50) {
                  QVERIFY2(row.reason.endsWith("(Blatter p. 297, Ex. 6.36-6.37) (6 times in 3 bars from bar 50)"),
                           qPrintable(row.reason));
                  QCOMPARE(row.tickEnd.ticks(), 51 * 1920 + 1440);       // its last chord, bar 52 beat 4
                  }
            if (row.kind == "accordionNotation" && row.bar == 57)
                  QVERIFY2(row.reason.endsWith("(Blatter p. 297, Ex. 6.36-6.37)"), qPrintable(row.reason));
            if (row.kind == "accordionBellows")
                  QCOMPARE(row.reason, QString("full chords in both hands at f or louder for %1 s, held without a break or a "
                                               "re-attack of every note: one bellows stroke lasts about 4 s at full loudness with "
                                               "full chords, and its direction cannot change without re-attacking the notes "
                                               "(Blatter p. 298)").arg(row.bar == 13 ? "8.0" : "6.0"));
            }
      // A5: nothing is struck after the 4 s of the tied chords, so the passage's first chord is marked, not the ties
      QStringList m = marks(score, r);
      QVERIFY2(m.contains("Accordion | 23040 | 60 | outOfReach"), qPrintable(m.join("\n")));
      QVERIFY2(!m.contains("Accordion | 24960 | 60 | outOfReach"), qPrintable(m.join("\n")));
      // A4 is a notation mark, A1's red a red one; A6 is dark yellow now
      QVERIFY(m.contains("Accordion | 21120 | 50 | notation"));             // bar 12's D3
      QVERIFY(m.contains("Accordion | 5760 | 39 | impossible"));            // bar 4's Eb2
      QVERIFY(hasAccordion(score));
      delete score;

      // the score's switch: a metaTag in the file makes every accordion free-bass
      score = readScore(DIR + "accordion-switch.mscx");
      QVERIFY(score);
      QVERIFY(score->accordionFreeBass());
      r = Playability::analyse(score);
      compare(kindRows(r, KINDS), { "1 | Accordion | accordionFreeBass | risky | Eb1" });
      // switched off (undoably), the part is a Stradella bass again
      score->startCmd();
      score->cmdToggleAccordionFreeBass();
      score->endCmd();
      QVERIFY(!score->accordionFreeBass());
      QVERIFY(score->metaTag(ACCORDION_FREE_BASS_TAG).isEmpty());
      r = Playability::analyse(score);
      want = QStringList { "2 | Accordion | accordionNotation | notation | F3 + A3 + C4 + E4",
                           "2 | Accordion | accordionChord | risky | F3 + A3 + C4 + E4" };
      want.sort();
      compare(kindRows(r, KINDS), want);
      score->undoRedo(true, nullptr);
      QVERIFY(score->accordionFreeBass());
      delete score;

      // detection by name (a name decides before the id of a keyboard), free bass by text
      QVERIFY(isAccordion("keyboard.accordion", "Piano") && isAccordion("keyboard.piano", "Accordion"));
      QVERIFY(isAccordion("", "Accordions") && isAccordion("", "Akkordeon") && isAccordion("", "Fisarmonica"));
      QVERIFY(isAccordion("", QString::fromUtf8("Accordéon")) && isAccordion("", "Bayan") && isAccordion("", "Bajan"));
      QVERIFY(isAccordion("", QString::fromUtf8("Acordeón")) && isAccordion("", "Akordeon")
              && isAccordion("", QString::fromUtf8("Баян")) && isAccordion("", QString::fromUtf8("Аккордеон")));
      QVERIFY(isAccordion("", "Button Accordion"));
      QVERIFY(!isAccordion("keyboard.bandoneon", "Bandoneon") && !isAccordion("", "Bandoneon") && !isAccordion("", "Concertina"));
      QVERIFY(!isAccordion("keyboard.piano", "Piano"));
      for (const char* t : { "free bass", "Free-Bass", "freebass", "Converter", "melodic bass", "M III", "MIII", "M.III",
                             "Manual III", "Melodiebass", "Einzeltonbass" })
            QVERIFY2(freeBassText(t) == 1, t);
      for (const char* t : { "converter off", "no free bass", "Standard bass", "Stradella", "M II (converter off)", "M II",
                             "Free bass: off", "ohne Konverter" })
            QVERIFY2(freeBassText(t) == -1, t);
      for (const char* t : { "Bayan", "Bajan", "Accordion", "bass", "Bass Accordion" })
            QVERIFY2(freeBassText(t) == 0, t);
      QVERIFY(bassAccordionName("Bass Accordion") && bassAccordionName("Bassakkordeon") && bassAccordionName("bass-accordion"));
      QVERIFY(!bassAccordionName("Accordion") && !bassAccordionName("Accordion 2"));
      for (const char* t : { "M", "m", "7", "d", "dim", "Cm", "C7", "Cdim", "CM", "F#m", "Bb7" })
            QVERIFY2(chordSymbolText(QString::fromUtf8(t)), t);
      for (const char* t : { "C", "A", "mf", "Andante", "L.H.", "m.s.", "M III", "dim." })
            QVERIFY2(!chordSymbolText(QString::fromUtf8(t)), t);
      // A3's shapes on other roots
      auto mask = [](std::initializer_list<int> pcs) { int b = 0; for (int p : pcs) b |= 1 << (p % 12); return b; };
      QCOMPARE(int(stradellaChord(mask({ 7, 11, 2 }))), int(StradellaChord::MAJOR));        // G B D
      QCOMPARE(int(stradellaChord(mask({ 1, 4, 8 }))), int(StradellaChord::MINOR));         // C# E G#
      QCOMPARE(int(stradellaChord(mask({ 2, 6, 9, 0 }))), int(StradellaChord::DOMINANT7));  // D7
      QCOMPARE(int(stradellaChord(mask({ 2, 6, 0 }))), int(StradellaChord::DOMINANT7));     // D7 without A
      QCOMPARE(int(stradellaChord(mask({ 11, 2, 5, 8 }))), int(StradellaChord::DIMINISHED7));
      // subsets of one button's notes (3+ pitch classes): a diminished triad (part of a dim7), root + fifth + 7th
      QCOMPARE(int(stradellaChord(mask({ 1, 4, 7 }))), int(StradellaChord::DIMINISHED7));   // C# E G (rootless A7)
      QCOMPARE(int(stradellaChord(mask({ 0, 7, 10 }))), int(StradellaChord::DOMINANT7));    // C G Bb
      QCOMPARE(int(stradellaChord(mask({ 0, 4, 7, 11 }))), int(StradellaChord::NONE));      // C major 7th
      QCOMPARE(int(stradellaChord(mask({ 0, 4, 11 }))), int(StradellaChord::NONE));         // C E B
      QCOMPARE(int(stradellaChord(mask({ 9, 0, 4, 7 }))), int(StradellaChord::NONE));       // A minor 7th
      QCOMPARE(int(stradellaChord(mask({ 0, 2, 4 }))), int(StradellaChord::NONE));          // C D E
      QCOMPARE(int(stradellaChord(mask({ 0, 4 }))), int(StradellaChord::NONE));             // two notes: not one
      QCOMPARE(int(stradellaChord(mask({ 0, 4, 7, 11 }))), int(StradellaChord::NONE));      // Cmaj7
      QCOMPARE(int(stradellaChord(mask({ 0, 4, 8 }))), int(StradellaChord::NONE));          // augmented
      QCOMPARE(int(stradellaChord(mask({ 0, 7 }))), int(StradellaChord::NONE));             // a bare fifth
      }

//---------------------------------------------------------
//   guitar (G1-G8, PLAYABILITY.md "Guitar"): guitar-tests.mscx, guitar-frame.mscx, guitar-system.mscx and
//   guitar-import.musicxml from tools/playability/gen_guitar_tests.py
//---------------------------------------------------------

static QStringList guitarKinds()
      {
      QStringList kinds;
      for (const char* k : Playability::GUITAR_KINDS)
            kinds << k;
      return kinds;
      }

void TestPlayability::guitar()
      {
      using namespace Playability;
      // the rules alone
      QVERIFY(isGuitar("pluck.guitar.nylon-string", "Classical Guitar"));
      QVERIFY(isGuitar("pluck.guitar.acoustic", "Acoustic Guitar"));
      QVERIFY(isGuitar("pluck.guitar.steel-string", "Steel-string Guitar"));
      QVERIFY(isGuitar("", "Chitarre"));
      QVERIFY(isGuitar("pluck.guitar", "Gitarre"));
      QVERIFY(!isGuitar("pluck.guitar", "12-string Guitar"));
      QVERIFY(!isGuitar("pluck.guitar.electric", "Electric Guitar"));
      QVERIFY(!isGuitar("", "Bass Guitar"));
      QVERIFY(!isGuitar("pluck.guitar", "Baritone Guitar"));
      QVERIFY(!isGuitar("pluck.guitar.nylon-string", "7-string Guitar"));
      QVERIFY(!isGuitar("", "Distortion Guitar"));
      QVERIFY(!isGuitar("pluck.guitar", "Lead Guitar"));
      QVERIFY(!isGuitar("", "Jazz Guitar"));
      QVERIFY(!isGuitar("strings.violin", "Violin"));
      QVERIFY(isGuitar("", QString::fromUtf8("Violão")));
      QVERIFY(!isGuitar("", "Viola"));
      QVERIFY(isGuitar("", "Steel Guitar"));
      QVERIFY(!isGuitar("", "Pedal Steel Guitar"));
      QVERIFY(!isGuitar("", "Lap Steel Guitar"));
      QVERIFY(!isGuitar("", "Dobro"));
      QVERIFY(isSteelNamedGuitar("pluck.bouzouki", "Steel Guitar"));
      QVERIFY(!isSteelNamedGuitar("pluck.guitar.pedal-steel", "Steel Guitar"));
      QVERIFY(!isSteelNamedGuitar("", "Lap Steel Guitar"));
      QVERIFY(isGuitarSection("Guitars"));
      QVERIFY(isGuitarSection("Guitar I/II"));
      QVERIFY(!isGuitarSection("Guitar 2"));
      // tuning texts
      auto read = [](const QString& t) {
            std::vector<std::pair<int, int>> sc;
            QStringList out;
            if (guitarStringText(t, &sc))
                  for (const auto& p : sc)
                        out << QString("%1=%2").arg(p.first).arg(p.second);
            return out.join(" ");
            };
      QCOMPARE(read("6=D"), QString("6=2"));
      QCOMPARE(read(QString::fromUtf8("⑥ = D  ⑤=G")), QString("6=2 5=7"));
      QCOMPARE(read("(6) = Eb"), QString("6=3"));
      QCOMPARE(read(QString::fromUtf8("⑥ = Ré")), QString("6=2"));
      QCOMPARE(read("Drop D"), QString("6=2"));
      QCOMPARE(read("Guitar (Drop D)"), QString("6=2"));
      QCOMPARE(read("Tune 6th string to D"), QString("6=2"));
      QCOMPARE(read("6th string = D"), QString("6=2"));
      QCOMPARE(read("6. Saite nach D"), QString("6=2"));
      QCOMPARE(read(QString::fromUtf8("6ª en Re")), QString("6=2"));
      QCOMPARE(read("5. Saite nach H"), QString("5=11"));
      QCOMPARE(read("Tuning: D A D G B E"), QString("6=2 5=9 4=2 3=7 2=11 1=4"));
      QCOMPARE(read("DADGAD"), QString("6=2 5=9 4=2 3=7 2=9 1=2"));
      QCOMPARE(read("Tuning DGDGBE"), QString("6=2 5=7 4=2 3=7 2=11 1=4"));
      QCOMPARE(read("Stimmung: DADF#AD"), QString("6=2 5=9 4=2 3=6 2=9 1=2"));
      QCOMPARE(read("accordage DbAbDbGbBbEb"), QString("6=1 5=8 4=1 3=6 2=10 1=3"));
      QCOMPARE(read("Tuning DGDGBEA"), QString());     // seven letters
      QCOMPARE(read("DGDGBE"), QString());             // run together only after the word
      QCOMPARE(read("Tuning DEADBEEF"), QString());
      QCOMPARE(read("1=D 4/4"), QString());           // a jianpu header: a key and a meter
      QCOMPARE(read("Capo II"), QString());
      QCOMPARE(read("6 in D"), QString());
      QCOMPARE(read("q = 60"), QString());
      QCOMPARE(read("16=D"), QString());
      QCOMPARE(read("Drop C"), QString());
      StringInstrument dropD = retuneGuitarStrings(guitarInstrument(), { { 6, 2 } });
      QCOMPARE(dropD.strings.back(), 38);
      QCOMPARE(dropD.tuning, QString("D A D G B E"));
      QCOMPARE(retuneGuitarStrings(guitarInstrument(), { { 6, 10 } }).strings.back(), 34);     // a tritone goes down: Bb1
      const StringInstrument std6 = guitarInstrument();
      QCOMPARE(retuneGuitarStrings(retuneGuitarStrings(std6, { { 6, 10 } }), { { 6, 4 } }, &std6).strings.back(), 40);
      // G5's hand frame: fret 1 to 5 in position I, the same length higher up (spanAt); both extensions fret 1 to 6
      QVERIFY(std::fabs(guitarSpanAt(1) - 4) < 1e-9);
      QVERIFY(std::fabs(guitarSpanAt(1, GUITAR_BOTH_EXT_FRETS) - 5) < 1e-9);
      QVERIFY(guitarSpanAt(5) > 5 && guitarSpanAt(4) < 5);        // a 5-fret span fits from fret 5 up
      QVERIFY(guitarSpanAt(12) > 8.5 && guitarSpanAt(12) < 8.6);
      // G6: the F major barre (1 3 3 2 1 1) takes four fingers or fewer; VI 1, V 2, IV 4, III 3, II 4 takes five
      QVERIFY(fitGuitar(guitarInstrument(), { 41, 48, 53, 57, 60, 65 }).fingers <= GUITAR_FINGERS);
      QCOMPARE(fitGuitar(guitarInstrument(), { 41, 47, 54, 58, 63 }).fingers, 5);
      QVERIFY(!fitGuitar(guitarInstrument(), { 40, 41 }).assignable);
      QVERIFY(fitGuitar(guitarInstrument(), { 40, 46 }).assignable);
      QVERIFY(guitarArtificialTouch(12) && guitarArtificialTouch(3) && !guitarArtificialTouch(7));

      const QStringList kinds = guitarKinds();
      MasterScore* score = readScore(DIR + "guitar-tests.mscx");
      QVERIFY(score);
      PlayabilityResult r = Playability::analyse(score);
      const QString seven = "E2 + A2 + D3 + G3 + B3 + E4 + G4";
      QStringList want = {
            // G1: red for one player; a rolled chord and a section's chord dark yellow; "non div." red again
            "2 | Guitar | guitarNotes | impossible | " + seven,
            "39 | Guitar | guitarNotes | risky | " + seven,
            "1 | Guitars | guitarNotes | risky | " + seven,
            "2 | Guitars | guitarNotes | risky | " + seven,
            "3 | Guitars | guitarNotes | impossible | " + seven,
            // G2, red from struck notes only: the planted same-string chord, drop D's D2 + E2; the controls clean; with
            // an unclear String Data octave dark yellow
            "4 | Guitar | guitarStrings | risky | E2 + F2",       // no tuning stated (2026-12-24; red before)
            "3 | Guitar 2 | guitarStrings | impossible | D2 + E2",
            "1 | Guitar Y | guitarStrings | risky | E2 + F2",
            // a held note that cannot keep its string: a notation row on the held notes let go, only those (bar 51:
            // E2, not D4)
            "6 | Guitar | guitarHeld | notation | E2",
            "34 | Guitar | guitarHeld | notation | G#4",
            "37 | Guitar | guitarHeld | notation | E2",
            "51 | Guitar | guitarHeld | notation | E2",
            // G3: red only in a stated tuning ("standard tuning", drop D by String Data, "⑥=D", the stated tuning after
            // the retunes with a capo text); dark yellow when no tuning is stated
            "8 | Guitar | guitarLow | risky | D2",
            "23 | Guitar | guitarLow | impossible | D2",
            "44 | Guitar | guitarLow | impossible | D2",
            "2 | Guitar 2 | guitarLow | impossible | C#2",
            "2 | Chitarra | guitarLow | impossible | C#2",
            "2 | Guitar T | guitarLow | risky | D2",
            "3 | Guitar X | guitarLow | impossible | C#2",
            "1 | Steel | guitarLow | risky | D2",
            // run-together tuning letters after the word: stated, so red
            "2 | Guitar 3 | guitarLow | impossible | C#2",
            "2 | Guitar 4 | guitarLow | impossible | C#2",
            // detection: Violão and a plain Steel Guitar are checked; pedal steel, dobro, an E9 Steel Guitar are not
            QString::fromUtf8("1 | Violão | guitarLow | risky | D2"),
            "1 | Steel Guitar | guitarLow | risky | D2",
            // G4: C6 (fret 20) clean, C#6 dark yellow; a C#6 tremolo one row
            "9 | Guitar | guitarHigh | risky | C#6",
            "49 | Guitar | guitarHigh | risky | C#6",
            // G5: 5 frets in position I dark yellow, the same 5 frets at 12-17 clean, frets 1-5 clean
            "10 | Guitar | guitarSpan | risky | F2 + D#3 + E3",
            // G6: five fingers dark yellow, four clean, the F barre clean
            "13 | Guitar | guitarFingers | risky | F2 + B2 + F#3 + A#3 + D#4",
            // G7: no node (A#2 diamond), no natural harmonic sounds F5 (circle), F4 diamond 17 frets over C3 (no touch:
            // a natural harmonic, no node; C3 an ordinary note); partials 2, 6, 8 clean
            "15 | Guitar | guitarHarmonic | risky | A#2",
            "16 | Guitar | guitarHarmonic | risky | F5",
            "17 | Guitar | guitarHarmonic | risky | F4",
            // G8: eighths at quarter = 90 clean, at 120 dark yellow
            "19 | Guitar | guitarHarmonicSpeed | risky | D3 + D4" };
      want.sort();
      compare(kindRows(r, kinds), want);
      for (const PlayabilityRow& row : r.rows) {
            if (row.kind == "guitarHeld" && row.bar == 6)
                  QVERIFY2(row.reason.startsWith("held from before, it cannot keep a string while F2 is struck (E A D G B E)"),
                           qPrintable(row.reason));
            if (row.kind == "guitarLow" && row.staff == "Guitar 2")
                  QVERIFY2(row.reason.startsWith("below the lowest string, D2, of the tuning the score gives (D A D G B E)"),
                           qPrintable(row.reason));
            if (row.kind == "guitarLow" && row.bar == 8)
                  QVERIFY2(row.reason.startsWith("below E2, the lowest string of E A D G B E (the score states no tuning)"),
                           qPrintable(row.reason));
            if (row.kind == "guitarStrings" && row.bar == 4)
                  QVERIFY2(row.reason.endsWith("(derived); the score states no tuning, and a player can retune the strings "
                                               "(Sevsay p. 225): dark yellow"), qPrintable(row.reason));
            if (row.kind == "guitarSpan")
                  QVERIFY2(row.reason.startsWith("stopped notes 5 frets apart at best (frets 1-6): from fret 1 the hand covers 4,"),
                           qPrintable(row.reason));
            if (row.kind == "guitarHigh")
                  QVERIFY2(row.reason.startsWith("above C6 (written C7), the 20th fret of the highest string (Sevsay p. 224"), qPrintable(row.reason));
            if (row.kind == "guitarHarmonicSpeed")
                  QVERIFY2(row.reason.startsWith("artificial harmonics 0.25 s apart"), qPrintable(row.reason));
            }
      // no bowed-string check reads a guitar: only the guitar's rows (and the generic ledger-line notation row) on its
      // parts; the violin, with the same bars 26-32, has its stop, technique and slur rows (the positive control)
      QSet<QString> violinKinds;
      for (const PlayabilityRow& row : r.rows) {
            if (row.staff == "Violin")
                  violinKinds.insert(row.kind);
            else
                  QVERIFY2(kinds.contains(row.kind) || row.kind == "ledger",
                           qPrintable(QString("%1 | %2 | %3 | %4").arg(row.bar).arg(row.staff, row.kind, row.reason)));
            }
      QVERIFY(violinKinds.contains("stop"));
      QVERIFY(violinKinds.contains("technique"));
      QVERIFY(violinKinds.contains("slur"));
      // red marks for the reds, dark yellow for the rest; the held note is marked, not the struck one
      QStringList m = marks(score, r);
      QVERIFY2(m.contains("Guitar | 13440 | 38 | outOfReach"), qPrintable(m.join("\n")));          // bar 8's D2
      QVERIFY2(m.contains("Guitar | 42240 | 38 | impossible"), qPrintable(m.join("\n")));          // bar 23's D2
      QVERIFY2(m.contains("Guitar | 31680 | 65 | outOfReach"), qPrintable(m.join("\n")));          // bar 17's F4 diamond
      QVERIFY2(!m.contains("Guitar | 31680 | 48 | outOfReach"), qPrintable(m.join("\n")));         // its C3: clean
      QVERIFY2(m.contains("Guitar | 9600 | 40 | notation"), qPrintable(m.join("\n")));             // bar 6's held E2
      QVERIFY2(!m.contains("Guitar | 9600 | 40 | outOfReach"), qPrintable(m.join("\n")));
      QVERIFY2(!m.contains("Guitar | 10080 | 41 | impossible"), qPrintable(m.join("\n")));         // its struck F2: not red
      delete score;

      // notation and TAB as two parts (Soundslice): the notation part takes the TAB part's drop D, stated; the TAB part
      // is not checked again; a TAB part right after with the same id also counts; MuseScore's own TAB staff (one
      // part) gives its rows once
      score = readScore(DIR + "guitar-tabpair.mscx");
      QVERIFY(score);
      r = Playability::analyse(score);
      QStringList pairWant = { "2 | Nylon Guitar | guitarLow | impossible | C#2", "3 | Nylon Guitar | guitarStrings | impossible | D2 + E2",
                               "2 | Guitar | guitarLow | impossible | C#2", "2 | Guitar L | guitarHigh | risky | C#6",
                               "3 | Guitar L | guitarLow | risky | D2" };
      pairWant.sort();
      compare(kindRows(r, kinds), pairWant);
      delete score;

      // a tuning in a title frame, a system text on the top staff: read, so stated
      score = readScore(DIR + "guitar-frame.mscx");
      QVERIFY(score);
      r = Playability::analyse(score);
      compare(kindRows(r, kinds), { "2 | Guitar | guitarLow | impossible | C#2" });
      delete score;
      score = readScore(DIR + "guitar-system.mscx");
      QVERIFY(score);
      r = Playability::analyse(score);
      compare(kindRows(r, kinds), QStringList());
      delete score;

      // MusicXML import of a treble-clef guitar: the template's String Data with the file's transposition is an octave
      // low; the octave check puts it back (else C5 + E5 would be red: both only on string I), so only E2 + F2 has a
      // row (dark yellow: the tuning is not stated)
      score = readScore(DIR + "guitar-import.musicxml");
      QVERIFY(score);
      r = Playability::analyse(score);
      QStringList imported = kindRows(r, kinds);
      QVERIFY2(imported == QStringList({ "2 | Guitar | guitarLow | risky | D2", "3 | Guitar | guitarStrings | risky | E2 + F2" }),
               qPrintable(imported.join("\n")));
      delete score;
      }

//---------------------------------------------------------
//   museScoreRangeColours: where the checker has its own range for a note and the note lies inside it,
//   MuseScore's range colour is left out (Playability::noteColor, what Note::draw paints); elsewhere, and
//   with the checker off, MuseScore's colour as stock. The fixtures carry no template ranges: each part
//   gets MuseScore's from instruments.xml here
//---------------------------------------------------------

static void setStockRange(Instrument* in, int minA, int maxA, int minP, int maxP)
      {
      in->setMinPitchA(minA);
      in->setMaxPitchA(maxA);
      in->setMinPitchP(minP);
      in->setMaxPitchP(maxP);
      }

static void setStockRange(Part* part, int minA, int maxA, int minP, int maxP)
      {
      setStockRange(part->instrument(), minA, maxA, minP, maxP);
      }

// the highest diamond-headed note with no mark of the checker's on the staves accepted, after a layout: a harmonic
// the checker approves (S7/S8, G7)
static Note* approvedHarmonic(Score* score, std::function<bool(const Part*)> accept)
      {
      Note* best = nullptr;
      for (Segment* s = score->firstSegment(SegmentType::ChordRest); s; s = s->next1(SegmentType::ChordRest))
            for (int track = 0; track < score->ntracks(); ++track) {
                  Element* e = s->element(track);
                  if (!e || !e->isChord() || !accept(toChord(e)->part()))
                        continue;
                  for (Note* n : toChord(e)->notes())
                        if (n->headGroup() == NoteHead::Group::HEAD_DIAMOND
                            && score->playability()->marks.value(n, PlayMark::NONE) == PlayMark::NONE
                            && (!best || n->ppitch() > best->ppitch()))
                              best = n;
                  }
      return best;
      }

// the first note of the first chord in bar `bar` (1-based) of staff `staffIdx`, voice 1; with `single`, the
// first chord there of one note
static Note* noteIn(Score* score, int staffIdx, int bar, bool single = false)
      {
      Measure* m = score->firstMeasure();
      for (int i = 1; m && i < bar; ++i)
            m = m->nextMeasure();
      for (; m; m = single ? m->nextMeasure() : nullptr)
            for (Segment* s = m->first(SegmentType::ChordRest); s; s = s->next(SegmentType::ChordRest)) {
                  Element* e = s->element(staffIdx * VOICES);
                  if (e && e->isChord() && (!single || toChord(e)->notes().size() == 1))
                        return toChord(e)->notes().front();
                  }
      return nullptr;
      }

static void setPitch(Note* n, int pitch)
      {
      n->setPitch(pitch);
      n->setTpcFromPitch();
      }

void TestPlayability::museScoreRangeColours()
      {
      using namespace Playability;
      const QColor red(Qt::red), yellow(Qt::darkYellow);
      // the switches back on whatever check fails
      struct Restore { ~Restore() { Playability::enabled = true; MScore::warnPitchRange = true; } } restore;

      // R6 choir: the Sopranos' range is Bb3-A5 (K&G p. 393, Blatter Ex. 7.17); MuseScore's soprano template is
      // amateur C4-G5, professional C4-C6. The solo Soprano has no range of the checker's. Bars 1, 3, 4 go to Bb4 on
      // both staves, so that R5's tessitura (75 % of the time near the centre) marks nothing; bar 2 is the note (bar
      // 1's first note carries C2's "no tempo marking")
      MasterScore* score = readScore(DIR + "choir-tests.mscx");
      QVERIFY(score);
      for (int st : { 0, 1 }) {
            setStockRange(score->staff(st)->part(), 60, 79, 60, 84);
            for (int bar : { 1, 3, 4 })
                  setPitch(noteIn(score, st, bar), 70);
            }
      Note* sop = noteIn(score, 0, 2);
      Note* solo = noteIn(score, 1, 2);
      QVERIFY(sop && solo);
      setPitch(sop, 58);                                     // Bb3
      setPitch(solo, 58);
      score->doLayout();
      QVERIFY(!markColor(sop, false).isValid() && !markColor(solo, false).isValid());
      QCOMPARE(stockRangeColor(sop, false), red);            // MuseScore: below the professional range
      QVERIFY(hidesStockRange(sop));
      QCOMPARE(noteColor(sop, false), yellow);               // inside the books' band: MuseScore's amateur yellow, not its red
      QCOMPARE(noteColor(sop, true), QColor(0x565600));      // selected: MuseScore's darker yellow
      QCOMPARE(noteColor(solo, false), red);                 // a solo singer: MuseScore's colour stays
      QCOMPARE(noteColor(solo, true), QColor(Qt::darkRed));
      QVERIFY(!hidesStockRange(solo));
      setPitch(sop, 81);                                     // A5: inside R6, above MuseScore's amateur top G5
      score->doLayout();
      QCOMPARE(stockRangeColor(sop, false), yellow);
      QVERIFY(!markColor(sop, false).isValid());
      QVERIFY(!hidesStockRange(sop));                        // the owner, "Red only": MuseScore's amateur yellow stays
      QCOMPARE(noteColor(sop, false), yellow);
      setPitch(sop, 57);                                     // A3, below the band: the checker's R6 colour, not MuseScore's red
      score->doLayout();
      QCOMPARE(stockRangeColor(sop, false), red);
      QVERIFY(!hidesStockRange(sop));
      QCOMPARE(noteColor(sop, false), yellow);

      // the checker off: MuseScore as stock
      setPitch(sop, 58);
      Playability::enabled = false;
      score->doLayout();
      QVERIFY(!score->playability());
      QVERIFY(!hidesStockRange(sop));
      QCOMPARE(noteColor(sop, false), red);
      QCOMPARE(noteColor(solo, false), red);
      setPitch(sop, 81);
      score->doLayout();
      QCOMPARE(noteColor(sop, false), yellow);
      Playability::enabled = true;
      setPitch(sop, 58);
      score->doLayout();
      QCOMPARE(noteColor(sop, false), yellow);
      // warnPitchRange off (Preferences): no range colour at all, the checker's marks stay
      MScore::warnPitchRange = false;
      QVERIFY(!noteColor(solo, false).isValid());
      setPitch(sop, 57);
      score->doLayout();
      QCOMPARE(noteColor(sop, false), yellow);
      MScore::warnPitchRange = true;
      delete score;

      // a woodwind with a T1 range: the alto saxophone Db3-Bb5 sounding (windData); MuseScore's template is
      // amateur Db3-Ab5, professional Db3-Ab6
      score = readScore(DIR + "wind-dyn-tests.mscx");
      QVERIFY(score);
      QCOMPARE(score->staff(3)->part()->instrumentId(), QString("wind.reed.saxophone.alto"));
      setStockRange(score->staff(3)->part(), 49, 80, 49, 92);
      Note* sax = noteIn(score, 3, 1);
      QVERIFY(sax);
      setPitch(sax, 82);                                     // Bb5, the T1 top: MuseScore's amateur yellow stays ("Red only")
      score->doLayout();
      QCOMPARE(stockRangeColor(sax, false), yellow);
      QVERIFY(markColor(sax, false).isValid());              // written G6: the SX2 altissimo row's dark yellow (2026-12-22)
      QVERIFY(!hidesStockRange(sax));
      QCOMPARE(noteColor(sax, false), yellow);
      setPitch(sax, 83);                                     // B5, above T1: the checker's SX2 mark over MuseScore's colour
      score->doLayout();
      QVERIFY(markColor(sax, false).isValid());
      QCOMPARE(noteColor(sax, false), yellow);
      setPitch(sax, 94);                                     // (written far above the staff: G7's ledger-line mark is drawn)
      score->doLayout();
      QCOMPARE(stockRangeColor(sax, false), red);
      QVERIFY(!hidesStockRange(sax));
      delete score;

      // the bowed strings: the lowest string is the checker's low limit, the top is MuseScore's alone (violin
      // template: amateur G3-E6, professional G3-G7)
      score = readScore(DIR + "test-strings.mscx");
      QVERIFY(score);
      Note* vn = noteIn(score, 0, 2, true);                  // not bar 1's first chord (C2's "no tempo marking", the first dynamic)
      QVERIFY(vn);
      setStockRange(score->staff(0)->part(), 55, 88, 55, 103);
      setPitch(vn, 89);                                      // F6: no top limit of the checker's
      score->doLayout();
      QVERIFY(!markColor(vn, false).isValid());
      QCOMPARE(noteColor(vn, false), yellow);
      setStockRange(score->staff(0)->part(), 57, 88, 57, 103);     // a template above the G string: G#3 is inside the checker's
      setPitch(vn, 56);
      score->doLayout();
      QCOMPARE(stockRangeColor(vn, false), red);
      QCOMPARE(noteColor(vn, false), yellow);
      setPitch(vn, 55);                                      // the open G: the checker's open-string grey wins over the yellow
      score->doLayout();
      QCOMPARE(stockRangeColor(vn, false), red);
      QVERIFY(hidesStockRange(vn));
      QCOMPARE(noteColor(vn, false), markColor(vn, false));
      QCOMPARE(noteColor(vn, false), QColor(0x7d8791));
      setPitch(vn, 54);                                      // below the G string: the checker marks no single note
      score->doLayout();
      QCOMPARE(noteColor(vn, false), red);
      delete score;

      // a bowed natural harmonic S7/S8 approves: both ends (MuseScore's range ends below it here)
      score = readScore(DIR + "harm-tests.mscx");
      QVERIFY(score);
      score->doLayout();
      Note* harm = approvedHarmonic(score, [](const Part*) { return true; });
      QVERIFY(harm);
      setStockRange(harm->part()->instrument(harm->chord()->tick()), 0, harm->ppitch() - 1, 0, harm->ppitch() - 1);
      score->doLayout();
      QCOMPARE(stockRangeColor(harm, false), red);
      QVERIFY(hidesStockRange(harm));
      delete score;

      // a guitar harmonic G7 approves: both ends
      score = readScore(DIR + "guitar-tests.mscx");
      QVERIFY(score);
      score->doLayout();
      Note* gh = approvedHarmonic(score, [](const Part* p) { return p->instrumentId().startsWith("pluck.guitar"); });
      QVERIFY(gh);
      setStockRange(gh->part()->instrument(gh->chord()->tick()), 0, gh->ppitch() - 1, 0, gh->ppitch() - 1);
      score->doLayout();
      QCOMPARE(stockRangeColor(gh, false), red);
      QVERIFY(hidesStockRange(gh));
      delete score;

      // an instrument change: a harp part changed to celesta has no harp limits after the change (MuseScore's
      // template ranges set here: harp from D3, celesta from C4)
      score = readScore(DIR + "harp-tests.mscx");
      QVERIFY(score);
      Part* harp = score->staff(0)->part();
      Note* harpNote = nullptr;               // the part's first chord and its last, in a later bar
      Note* celNote = nullptr;
      for (Segment* s = score->firstSegment(SegmentType::ChordRest); s; s = s->next1(SegmentType::ChordRest))
            for (int track = harp->startTrack(); track < harp->endTrack(); ++track) {
                  Element* e = s->element(track);
                  if (e && e->isChord()) {
                        (harpNote ? celNote : harpNote) = toChord(e)->notes().front();
                        if (celNote && celNote->chord()->measure() == harpNote->chord()->measure())
                              celNote = nullptr;
                        }
                  }
      QVERIFY(harpNote && celNote);
      const Fraction change = celNote->chord()->measure()->tick();
      Instrument celesta(*harp->instrument());
      celesta.setInstrumentId("keyboard.celesta");
      harp->setInstrument(celesta, change);
      QVERIFY(harp->instrument(change) != harp->instrument());
      setStockRange(harp->instrument(), 50, 127, 50, 127);
      setStockRange(harp->instrument(change), 60, 127, 60, 127);
      setPitch(harpNote, 47);                                // B2: a harp string, below this harp template
      setPitch(celNote, 47);
      score->doLayout();
      QCOMPARE(stockRangeColor(harpNote, false), red);
      QVERIFY(hidesStockRange(harpNote));
      QCOMPARE(stockRangeColor(celNote, false), red);
      QVERIFY(!hidesStockRange(celNote));                    // the celesta keeps MuseScore's red
      delete score;
      }

//---------------------------------------------------------
//   organ (O1-O6, K1 on organ parts; PLAYABILITY.md "Organ"): organ-tests.mscx from tools/playability/gen_organ_tests.py
//---------------------------------------------------------

void TestPlayability::organ()
      {
      using namespace Playability;
      // detection: exact ids, the organ kinds
      QVERIFY(organKind("keyboard.organ", "Organ") == OrganKind::ORGAN);
      QVERIFY(organKind("keyboard.organ.pipe", "Pipe Organ") == OrganKind::ORGAN);
      QVERIFY(organKind("", QString::fromUtf8("Órgano")) == OrganKind::ORGAN);
      QVERIFY(organKind("", "Orgue") == OrganKind::ORGAN);
      QVERIFY(organKind("keyboard.organ.drawbar", "Hammond Organ") == OrganKind::ELECTRONIC);
      QVERIFY(organKind("keyboard.organ", "Hammond") == OrganKind::ELECTRONIC);
      QVERIFY(organKind("keyboard.harmonium", "Harmonium") == OrganKind::REED);
      QVERIFY(organKind("", "Reed Organ") == OrganKind::REED);
      QVERIFY(organKind("", "Mouth Organ") == OrganKind::NONE);
      QVERIFY(organKind("", "Positive Organ") == OrganKind::NONE);
      QVERIFY(organKind("keyboard.organ.pipes", "Organ") == OrganKind::NONE);       // ids compare exactly
      QVERIFY(!isKeyboard("", "Mouth Organ"));
      QVERIFY(!isKeyboard("", "Barrel organ"));
      QVERIFY(isKeyboard("keyboard.organ", "Organ"));
      QCOMPARE(organFeetText("Ped."), 1);
      QCOMPARE(organFeetText(QString::fromUtf8("Péd.")), 1);
      QCOMPARE(organFeetText("Ped.: Subbass 16'"), 0);
      QCOMPARE(organFeetText("man."), -1);
      QCOMPARE(organFeetText("Manualiter"), -2);
      QCOMPARE(organFeetText("Pedaliter"), 1);
      QVERIFY(organPedalName("Pedal") && organPedalName("Organ Pedal") && organPedalName("Orgel Pedal | x"));
      QVERIFY(!organPedalName("Organ") && !organPedalName("Pedal Steel Guitar"));
      QVERIFY(pipeOrganName("Church Organ") && pipeOrganName(QString::fromUtf8("Orgue à tuyaux")) && !pipeOrganName("Organ"));
      QVERIFY(keyCluster({ 48, 50, 52 }) && !keyCluster({ 48, 52, 55 }) && !keyCluster({ 48, 50 }));
      // the bands (mscolour): written keys, C2-C7 and C2-G4, inclusive (61 and 32 keys)
      QCOMPARE(organRangeBand(false).lo, 36);
      QCOMPARE(organRangeBand(false).hi, 96);
      QCOMPARE(organRangeBand(true).hi, 67);
      QVERIFY(organRangeBand(true).written);
      QCOMPARE(ORGAN_MANUAL_HI - ORGAN_KEY_LO + 1, 61);
      QCOMPARE(ORGAN_PEDAL_HI - ORGAN_KEY_LO + 1, 32);

      QStringList kinds = { "span" };
      for (const char* k : ORGAN_KINDS)
            kinds << k;
      MasterScore* score = readScore(DIR + "organ-tests.mscx");
      QVERIFY(score);
      PlayabilityResult r = Playability::analyse(score);
      const QString dots = QString(" ") + QChar(0x2026);
      QStringList want = {
            // O1 below C2, dark yellow (never red), on a manual and on the pedal (key, the F8vb clef taken off); a run
            // of four eighths once; the generic template's plain F pedal
            "2 | Pipe Organ | organLow | risky | B1 (written)",
            "4 | Pipe Organ | organLow | risky | B1 (written)",
            "5 | Pipe Organ | organLow | risky | B1 (written)" + dots,
            "2 | Organ | organLow | risky | B1 (written)",
            // O2 above C7
            "7 | Pipe Organ | organHigh | risky | C#7 (written)",
            // O3, one per ottava line: a manual D6 under 8va, a pedal run under 8vb
            "9 | Pipe Organ | organOttava | notation | D6 (written)",
            "10 | Pipe Organ | organOttava | notation | C2 (written)",
            // O4 above G4, one row per run
            "12 | Pipe Organ | organPedalHigh | risky | G#4 (written)",
            "14 | Pipe Organ | organPedalHigh | risky | G#4 (written)" + dots,
            // O5 three pedal keys (no cluster); the row names the keys, written
            "17 | Pipe Organ | organPedalNotes | risky | C3 + E3 + G3 (written)",
            // K1 on the manuals, the pedal by role
            "19 | Pipe Organ | span | risky | C4 + E4 + G4 + C5 + E5",
            "20 | Pipe Organ | span | impossible | C4 + E4 + G4 + C5 + F5",
            "1 | Organ 4 | span | impossible | C3 + E3 + G3 + F4",
            // no feet: "manualiter", a harmonium
            "1 | Organ M | span | impossible | A3 + D4 + F4 + A4 + D5",
            "1 | Harmonium | span | impossible | A3 + D4 + F4 + A4 + D5",
            // O6 sustain-pedal lines
            "21 | Pipe Organ | organSustain | notation | C4",
            "22 | Pipe Organ | organSustain | notation | C4",
            // feet duty: the lowest note of the chord; pipe evidence from the text
            "1 | Organ P | organPedalHigh | risky | G#4 (written)",
            "2 | Organ P | organLow | risky | B1 (written)",
            "1 | Organ Q | organPedalHigh | risky | G#4 (written)",
            // a split pedal part: its own O4, and pipe evidence for the organ part before it
            "1 | Organ S2 | organLow | risky | B1 (written)",
            "1 | Pedal | organPedalHigh | risky | G#4 (written)",
            // the critic's review (2026-12-23). S2: the bass of the lowest manual staff may go to the feet (no K1 on bar
            // 1); a manual note the pedal doubles is left out (dark yellow); a tied B1 once; a grace note; O5 per run
            "1 | Organ X | organLow | risky | A1 (written)",
            "2 | Organ X | span | risky | D3",
            "4 | Organ X | organLow | risky | B1 (written)",
            "7 | Organ X | organLow | risky | B1 (written)",
            "9 | Organ X | organPedalNotes | risky | C3 + E3 + G3 (written)" + dots,
            // S3: a later "Ped." / "pedaliter" ends "manualiter"
            "1 | Organ MP | span | impossible | A3 + D4 + F4 + A4 + D5",
            "2 | Organ MP | organPedalHigh | risky | G#4 (written)",
            "4 | Organ MP | organPedalHigh | risky | G#4 (written)",
            // S6: "Ped." on the upper staff gives the duty to the lower staff
            "1 | Organ U | organPedalHigh | risky | G#4 (written)",
            // S1: a split pedal part with a tuba id: the organ's O1 only
            "1 | Organ Pedal | organLow | risky | A1 (written)" + dots,
            "1 | Organ W | organLow | risky | B1 (written)" + dots,
            // the second round: N3a / N3b a doubled key under the F8vb pedal clef; N2 a held double pedal
            "1 | Organ Y | span | risky | D3",
            "2 | Organ Y | span | impossible | C3 + E3 + G3 + F4",
            // R1: the doubled D3 left out, E3 still goes to the feet
            "3 | Organ Y | span | risky | D3" };
      want.sort();
      compare(kindRows(r, kinds), want);
      for (const PlayabilityRow& row : r.rows) {
            if (row.kind == "organLow" && row.bar == 5 && row.staff == "Pipe Organ")
                  QVERIFY2(row.reason.startsWith("below C2, the lowest key of every organ keyboard (Blatter p. 269): if this "
                                                 "is the sound, write it an octave up with +16' (two octaves: +32') (Adler p. 480)"
                                                 " (4 times in 1 bar from bar 5)"), qPrintable(row.reason));
            if (row.kind == "organPedalHigh" && row.bar == 14)
                  QVERIFY2(row.reason.endsWith("(8 times in 1 bar from bar 14)"), qPrintable(row.reason));
            }
      // marks: O1 dark yellow, never red; O3 teal
      QStringList m = marks(score, r);
      QVERIFY2(m.contains("Pipe Organ | 5760 | 23 | outOfReach"), qPrintable(m.join("\n")));        // bar 4's pedal B1
      QVERIFY2(m.contains("Pipe Organ | 15360 | 86 | notation"), qPrintable(m.join("\n")));         // bar 9's D6
      QVERIFY2(!m.contains("Pipe Organ | 5760 | 23 | impossible"), qPrintable(m.join("\n")));
      for (const PlayabilityRow& row : r.rows) {
            // S1: no red and no brass row on the tuba-id pedal part (the tuba's low-leap red before); the generic
            // ledger-line check stays
            if (row.staff == "Organ Pedal")
                  QVERIFY2(!row.error() && !row.reason.contains("tuba") && (row.kind == "organLow" || row.kind == "ledger"),
                           qPrintable(row.kind + " " + row.reason));
            if (row.kind == "span" && (row.staff == "Organ X" || (row.staff == "Organ Y" && row.bar == 1)))
                  QVERIFY2(row.reason.endsWith("leave out the D3 the pedal doubles"), qPrintable(row.reason));
            // N7: no bowed row on "Organ 2" (a violin id); N5: no tuba clef rule on the tuba-id "Pédale"
            if (row.staff == "Organ 2")
                  QVERIFY2(!row.error() && !row.reason.contains("string"), qPrintable(row.kind + " " + row.reason));
            if (row.staff == QString::fromUtf8("Pédale"))
                  QVERIFY2(row.kind != "clef", qPrintable(row.reason));
            // organSkip with the recorder checks: an organ-named part with a recorder id gets no recorder row
            if (row.staff == "Organ Rec")
                  QVERIFY2(!row.kind.startsWith("recorder"), qPrintable(row.kind + " " + row.reason));
            }
      // ... while a recorder is no organ: the same note on "Alto Recorder" keeps its recorder row
      bool recorderRow = false;
      for (const PlayabilityRow& row : r.rows)
            recorderRow |= row.staff == "Alto Recorder" && row.kind.startsWith("recorder");
      QVERIFY(recorderRow);
      // N5: the technique check stays on organ parts (a second "senza vibrato" without a cancel)
      bool technique = false;
      for (const PlayabilityRow& row : r.rows)
            technique |= row.staff == "Organ Z" && row.kind == "technique" && row.bar == 2;
      QVERIFY(technique);
      QVERIFY(organKind("", "Organ 2") == OrganKind::ORGAN);

      // MuseScore's range colours (rangeInside): the organ's bands, written keys, with pipe evidence only
      auto staffOf = [&](const QString& name, int i) {
            for (Part* p : score->parts())
                  if (p->longName() == name)
                        return p->staff(i)->idx();
            return -1;
            };
      auto inside = [&](Note* n) { return n ? int(r.rangeInside.value(n, 0)) : -1; };
      const int both = RANGE_LOW_INSIDE | RANGE_HIGH_INSIDE;
      QCOMPARE(inside(noteIn(score, staffOf("Pipe Organ", 1), 1)), both);                    // C2
      QCOMPARE(inside(noteIn(score, staffOf("Pipe Organ", 1), 2)), int(RANGE_HIGH_INSIDE));  // B1
      QCOMPARE(inside(noteIn(score, staffOf("Pipe Organ", 2), 3)), both);                    // pedal key C2 (F8vb)
      QCOMPARE(inside(noteIn(score, staffOf("Pipe Organ", 2), 11)), both);                   // pedal G4
      QCOMPARE(inside(noteIn(score, staffOf("Pipe Organ", 2), 12)), int(RANGE_LOW_INSIDE));  // pedal G#4
      QCOMPARE(inside(noteIn(score, staffOf("Pipe Organ", 0), 6)), both);                    // C7
      QCOMPARE(inside(noteIn(score, staffOf("Pipe Organ", 0), 7)), int(RANGE_LOW_INSIDE));   // C#7
      QCOMPARE(inside(noteIn(score, staffOf("Pipe Organ", 0), 9)), int(RANGE_LOW_INSIDE));   // D6 under 8va
      QCOMPARE(inside(noteIn(score, staffOf("Organ X", 1), 5)), int(RANGE_HIGH_INSIDE));     // the tied B1
      QCOMPARE(inside(noteIn(score, staffOf("Organ II", 1), 2)), 0);                         // no pipe evidence
      QCOMPARE(inside(noteIn(score, staffOf("Hammond", 0), 1)), 0);                          // an electronic organ
      QCOMPARE(inside(noteIn(score, staffOf("Organ Pedal", 0), 1)), int(RANGE_HIGH_INSIDE)); // A1: the pedal's band, not the tuba's

      // S5: Organ W changed to a piano at bar 2: O1 only in bar 1, no range flags after the change
      Part* ow = score->staff(staffOf("Organ W", 0))->part();
      Note* owAfter = noteIn(score, staffOf("Organ W", 1), 2);
      QVERIFY(owAfter);
      Instrument piano(*ow->instrument());
      piano.setInstrumentId("keyboard.piano");
      piano.setLongName("Piano");
      ow->setInstrument(piano, owAfter->chord()->measure()->tick());
      r = Playability::analyse(score);
      QStringList owRows;
      for (const QString& row : kindRows(r, kinds))
            if (row.contains("| Organ W |"))
                  owRows << row;
      compare(owRows, { "1 | Organ W | organLow | risky | B1 (written)" });
      QCOMPARE(int(r.rangeInside.value(owAfter, 0)), 0);
      // N1: Organ Z changed to a rotary organ at bar 2: the pedal staff stays out of the hands (no K1 red)
      Part* oz = score->staff(staffOf("Organ Z", 0))->part();
      Note* ozAfter = noteIn(score, staffOf("Organ Z", 1), 2);
      QVERIFY(ozAfter);
      Instrument rotary(*oz->instrument());
      rotary.setInstrumentId("keyboard.organ.rotary");
      rotary.setLongName("Rotary Organ");
      oz->setInstrument(rotary, ozAfter->chord()->measure()->tick());
      r = Playability::analyse(score);
      for (const PlayabilityRow& row : r.rows)
            QVERIFY2(!(row.staff == "Organ Z" && row.kind == "span"), qPrintable(row.reason));
      delete score;
      }

//---------------------------------------------------------
//   plucked (P1-P7, PLAYABILITY.md "Mandolin, banjo, ukulele"; the guitar's slash notes, F-b): plucked-tests.mscx,
//   plucked-single.mscx, plucked-import.musicxml from tools/playability/gen_plucked_tests.py
//---------------------------------------------------------

void TestPlayability::plucked()
      {
      using namespace Playability;
      QVERIFY(frettedKind("pluck.mandolin", "Mandolin") == Fretted::MANDOLIN);
      QVERIFY(frettedKind("", "Mandolino") == Fretted::MANDOLIN);
      QVERIFY(frettedKind("pluck.mandolin.octave", "Octave Mandolin") == Fretted::NONE);
      QVERIFY(frettedKind("", "Mandola") == Fretted::NONE);
      QVERIFY(frettedKind("pluck.banjo", "Banjo") == Fretted::BANJO5);
      QVERIFY(frettedKind("pluck.banjo.tenor", "Banjo") == Fretted::TENOR_BANJO);       // exact ids: not the 5-string
      QVERIFY(frettedKind("", QString::fromUtf8("Banjo ténor")) == Fretted::TENOR_BANJO);
      QVERIFY(frettedKind("", "Banjolele") == Fretted::NONE);
      QVERIFY(frettedKind("", "Plectrum Banjo") == Fretted::NONE);
      QVERIFY(frettedKind("pluck.banjo", "Cello Banjo") == Fretted::NONE);      // the sweep: tuned an octave lower
      QVERIFY(frettedKind("", "Uke") == Fretted::UKULELE);
      QVERIFY(frettedKind("", "Baritone Ukulele") == Fretted::BARITONE_UKE);
      QVERIFY(frettedKind("pluck.ukulele", "8-string Ukulele") == Fretted::NONE);
      QVERIFY(frettedKind("", "Lute") == Fretted::NONE);
      QVERIFY(frettedKind("pluck.guitar", "Mandolin") == Fretted::NONE);               // another id wins over the name
      QVERIFY(!isGuitar("", "Ukulele"));
      // P4 tops (sounding): A6, G4 + 14 = A5 (string V counts), B5, F#5, A5, A#5
      QCOMPARE(frettedTop(Fretted::MANDOLIN, { 55, 62, 69, 76 }), 93);
      QCOMPARE(frettedTop(Fretted::BANJO5, { 67, 50, 55, 59, 62 }), 81);
      QCOMPARE(frettedTop(Fretted::TENOR_BANJO, { 48, 55, 62, 69 }), 83);
      QCOMPARE(frettedTop(Fretted::TENOR_BANJO, { 43, 50, 57, 64 }), 78);
      QCOMPARE(frettedTop(Fretted::UKULELE, { 67, 60, 64, 69 }), 81);
      QCOMPARE(frettedTop(Fretted::BARITONE_UKE, { 50, 55, 59, 64 }), 82);
      // the bands (mscolour)
      QCOMPARE(pluckedRangeBand(Fretted::MANDOLIN, { 55, 62, 69, 76 }, true).lo, 55);
      QCOMPARE(pluckedRangeBand(Fretted::MANDOLIN, { 55, 62, 69, 76 }, true).hi, 93);
      QCOMPARE(pluckedRangeBand(Fretted::MANDOLIN, { 55, 62, 69, 76 }, false).hi, -1);
      QCOMPARE(pluckedRangeBand(Fretted::UKULELE, { 67, 60, 64, 69 }, true).hi, frettedTopShipped(Fretted::UKULELE) ? 81 : -1);
      QVERIFY(!pluckedRangeBand(Fretted::UKULELE, { 67, 60, 64, 69 }, true).written);
      // P5 (rev-organ/p5n.py's verdicts): neighbouring courses only
      StringInstrument mand;
      mand.strings = { 76, 69, 62, 55 };
      mand.fretted = true;
      QVERIFY(!mandolinReach(mand, { 57, 78 }).over);                 // A3 + F#5
      QVERIFY(!mandolinReach(mand, { 57, 85 }).over);                 // A3 + C#6
      QVERIFY(!mandolinReach(mand, { 59, 74 }).over);                 // B3 + D5
      QVERIFY(!mandolinReach(mand, { 62, 67, 71, 79 }).over);         // D4 G4 B4 G5, the chop chord
      QVERIFY(mandolinReach(mand, { 56, 63, 70, 84 }).over);          // G#3 D#4 A#4 C6: frets 1-1-1-8
      QVERIFY(mandolinReach(mand, { 56, 70, 71 }).over);              // G#3 A#4 B4
      QCOMPARE(pickText("plectrum"), 1);
      QCOMPARE(pickText("with a pick"), 1);
      QCOMPARE(pickText("pick-up"), 0);
      QCOMPARE(pickText("finger picking"), -1);
      QVERIFY(isPluckedSection("Mandolins") && isPluckedSection("Ukuleles") && !isPluckedSection("Mandolin"));
      QVERIFY(numberedMandolinName("Mandolin I") && numberedMandolinName("1st Mandolin") && numberedMandolinName("Mandolino 2"));
      QVERIFY(!numberedMandolinName("Mandolin"));
      std::vector<std::pair<int, int>> t;
      QVERIFY(guitarStringText("Tuning: G C E A", &t, 4));
      QVERIFY((t == std::vector<std::pair<int, int>>{ { 4, 7 }, { 3, 0 }, { 2, 4 }, { 1, 9 } }));
      QVERIFY(!guitarStringText("Tuning: G C E A", &t));              // six names for the guitar
      QVERIFY(!guitarStringText("Drop D", &t, 4));
      QVERIFY(guitarStringText("6=D", &t) && !guitarStringText("6=D", &t, 4));

      QStringList kinds;
      for (const char* k : PLUCKED_KINDS)
            kinds << k;
      for (const char* k : GUITAR_KINDS)
            kinds << k;
      const bool top = frettedTopShipped(Fretted::BANJO5);
      QCOMPARE(top, frettedTopShipped(Fretted::UKULELE));
      const bool reach = mandolinReachShipped();
      const QString five = "G3 + D4 + A4 + E5 + B5";
      const QString openG = "D3 + G3 + B3 + D4 + G4";
      MasterScore* score = readScore(DIR + "plucked-tests.mscx");
      QVERIFY(score);
      PlayabilityResult r = Playability::analyse(score);
      QStringList want = {
            "2 | Mandolin | pluckedNotes | impossible | " + five,
            "3 | Mandolin | pluckedStrings | impossible | G3 + A3",
            "5 | Mandolin | pluckedLow | risky | F#3",
            "7 | Mandolin | pluckedHigh | risky | B6",
            "9 | Mandolin | pluckedHigh | risky | C7",
            "20 | Mandolin | pluckedNotes | risky | " + five,
            "1 | Mandolins | pluckedNotes | risky | " + five,
            "1 | Mandolin I | pluckedNotes | risky | " + five,
            "1 | Mandolin S | pluckedLow | impossible | E3",
            "2 | Mandolin S | pluckedStrings | impossible | F#3 + G3",
            "2 | Mandolin 8 | pluckedNotes | risky | " + five,
            "2 | 5-string Banjo | pluckedNotes | impossible | " + openG + " + A4",
            "3 | 5-string Banjo | pluckedStrings | risky | D3 + D#3",
            "4 | 5-string Banjo | pluckedLow | risky | C3",
            "8 | 5-string Banjo | banjoPick | risky | " + openG,
            "1 | Banjo | pluckedNotes | risky | " + openG + " + A4",
            "1 | Banjo S | pluckedStrings | impossible | C3 + C#3",
            "2 | Banjo T | pluckedLow | impossible | C3",
            "1 | Tenor Banjo | pluckedNotes | impossible | C3 + G3 + D4 + A4 + E5",
            "1 | Tenor Banjo 2 | pluckedStrings | risky | G2 + G#2",
            "2 | Ukulele | pluckedStrings | risky | C4 + D4",
            "3 | Ukulele | pluckedNotes | impossible | C4 + E4 + G4 + A4 + C5",
            "4 | Ukulele | pluckedLow | risky | B3",
            "2 | Ukulele Low | pluckedLow | risky | F#3",
            "1 | Ukulele X | pluckedLow | impossible | F#3",
            "3 | Guitar | guitarNotes | impossible | E2 + A2 + D3 + G3 + B3 + E4 + G4" };
      if (top)
            want << "6 | 5-string Banjo | pluckedHigh | risky | A#5" << "7 | 5-string Banjo | pluckedHigh | risky | B5"
                 << "4 | Tenor Banjo | pluckedHigh | risky | C6" << "3 | Tenor Banjo 2 | pluckedHigh | risky | G5"
                 << "6 | Ukulele | pluckedHigh | risky | A#5" << "2 | Baritone Ukulele | pluckedHigh | risky | B5";
      if (reach)
            want << "15 | Mandolin | mandolinStretch | risky | G#3 + D#4 + A#4 + C6"
                 << "16 | Mandolin | mandolinStretch | risky | G#3 + A#4 + B4";
      want.sort();
      compare(kindRows(r, kinds), want);
      // no bowed-string check reads a plucked part: only the plucked rows and generic notation rows
      const QStringList generic = { "ledger", "clef" };
      for (const PlayabilityRow& row : r.rows)
            QVERIFY2(kinds.contains(row.kind) || generic.contains(row.kind),
                     qPrintable(QString("%1 | %2 | %3 | %4").arg(row.bar).arg(row.staff, row.kind, row.reason)));
      for (const PlayabilityRow& row : r.rows) {
            if (row.kind == "pluckedHigh" && row.bar == 7 && row.staff == "Mandolin")
                  QVERIFY2(row.reason.startsWith("above A6, the mandolin's top"), qPrintable(row.reason));
            if (row.kind == "pluckedStrings" && row.staff == "5-string Banjo")
                  QVERIFY2(row.reason.contains("the score states no tuning"), qPrintable(row.reason));
            }
      delete score;

      // a numbered mandolin part without a mandolin orchestra is one player
      score = readScore(DIR + "plucked-single.mscx");
      QVERIFY(score);
      r = Playability::analyse(score);
      compare(kindRows(r, kinds), { "1 | Mandolin I | pluckedNotes | impossible | " + five });
      delete score;

      // MusicXML with octave-change -1: the window puts the String Data back
      score = readScore(DIR + "plucked-import.musicxml");
      QVERIFY(score);
      r = Playability::analyse(score);
      compare(kindRows(r, kinds), { "2 | Banjo | pluckedLow | risky | C3", "2 | Mandolin | pluckedLow | risky | F#3" });
      delete score;

      // the critic's review (2026-12-23): S4 a ukulele's system tuning text does not state the mandolin's tuning; P4's
      // run ends at a rest longer than a bar; P2 / P3 one row per run of the same pitches
      score = readScore(DIR + "plucked-extra.mscx");
      QVERIFY(score);
      r = Playability::analyse(score);
      const QString dots = QString(" ") + QChar(0x2026);
      QStringList extraWant = {
            "2 | Mandolin | pluckedLow | risky | F#3",
            "3 | Mandolin | pluckedHigh | risky | B6",
            "6 | Mandolin | pluckedHigh | risky | B6",
            "1 | Banjo | pluckedStrings | risky | D3 + D#3" + dots,
            "3 | Banjo | pluckedLow | risky | C3" + dots,
            "1 | Mandolin C | pluckedLow | risky | D3" + dots };
      extraWant.sort();
      compare(kindRows(r, kinds), extraWant);
      for (const PlayabilityRow& row : r.rows)
            if (row.kind == "pluckedStrings" && row.staff == "Banjo") {
                  QVERIFY2(row.reason.endsWith("(3 times in 2 bars from bar 1)"), qPrintable(row.reason));
                  QVERIFY2(row.reason.contains("needs another tuning or voicing"), qPrintable(row.reason));
                  }
      // MuseScore's range colours: the mandolin G3-A6 (sounding), banjo and ukulele the low end only
      auto inside = [&](int staff, int bar) {
            Note* n = noteIn(score, staff, bar);
            return n ? int(r.rangeInside.value(n, 0)) : -1;
            };
      QCOMPARE(inside(0, 8), int(RANGE_LOW_INSIDE | RANGE_HIGH_INSIDE));   // G3
      QCOMPARE(inside(0, 2), int(RANGE_HIGH_INSIDE));                      // F#3
      QCOMPARE(inside(0, 3), int(RANGE_LOW_INSIDE));                       // B6
      QCOMPARE(inside(2, 1), int(RANGE_LOW_INSIDE));                       // banjo D3: no top of ours
      QCOMPARE(inside(1, 1), int(RANGE_LOW_INSIDE));                       // ukulele G4 (the chord's first note)
      // S5: Mandolin C changed to a baritone ukulele (D3 G3 B3 E4) at bar 2: D3 is its lowest string, no P3; no flags
      Part* mc = score->staff(3)->part();
      Note* mcAfter = noteIn(score, 3, 2);
      QVERIFY(mcAfter);
      Instrument bari(*mc->instrument());
      bari.setInstrumentId("pluck.ukulele.tenor");
      bari.setLongName("Baritone Ukulele");
      int bariStrings[] = { 50, 55, 59, 64 };
      bari.setStringData(StringData(18, 4, bariStrings));
      mc->setInstrument(bari, mcAfter->chord()->measure()->tick());
      r = Playability::analyse(score);
      QStringList mcRows;
      for (const QString& row : kindRows(r, kinds))
            if (row.contains("| Mandolin C |"))
                  mcRows << row;
      compare(mcRows, { "1 | Mandolin C | pluckedLow | risky | D3" });
      QCOMPARE(int(r.rangeInside.value(mcAfter, 0)), 0);
      delete score;

      // N4: a system string-number text ("③=F#") retunes the mandolin only when it is the score's one fretted part
      score = readScore(DIR + "plucked-extra2.mscx");
      QVERIFY(score);
      r = Playability::analyse(score);
      compare(kindRows(r, kinds), { "1 | Mandolin | pluckedLow | risky | E3" });
      delete score;
      score = readScore(DIR + "plucked-extra3.mscx");
      QVERIFY(score);
      r = Playability::analyse(score);
      compare(kindRows(r, kinds), { "1 | Mandolin | pluckedLow | impossible | E3" });
      }

//---------------------------------------------------------
//   sweep*: the false-alarm causes of the 500-score sweep of 2026-12-24 (tools/playability/gen_sweep_tests.py lists the
//   bars), one score per cause, each with a case that stays marked
//---------------------------------------------------------

// 1: the texts that give notes to a hand
void TestPlayability::sweepHands()
      {
      using namespace Playability;
      for (const char* t : { "r.h.", "RH", "R. H.", "m.d.", "M.D.", "m. d.", "(m.d.)", "r.H.", "Right hand", "rechte Hand", "mano destra",
                             "la main droite", "m.d. sempre" })
            QVERIFY2(handText(t) == 0, t);
      for (const char* t : { "l.h.", "LH", "m.s.", "m.g.", "m. g.", "[m.g.]", "M.G.", "l.H.", "LEFT HAND", "linke Hand", "la mano sinistra",
                             "main gauche", "m.g. très en dehors" })
            QVERIFY2(handText(QString::fromUtf8(t)) == 1, t);
      for (const char* t : { "", "m.", "D.C.", "m.d.c.", "R. H. Smith", "mg.p", "hand", "dolce", "m.v.", "right" })
            QVERIFY2(handText(t) == -1, t);
      MasterScore* score = readScore(DIR + "sweep-hands.mscx");
      QVERIFY(score);
      // bars 1-17: a text at the other staff's chord; 18-22: at its own, at an earlier chord, a name
      std::set<int> red, want;
      for (const PlayabilityRow& row : Playability::analyse(score).rows)
            if (row.kind == "span") {
                  QCOMPARE(row.verdict, QString("impossible"));
                  red.insert(row.bar);
                  }
      for (int bar = 1; bar <= 17; ++bar)
            want.insert(bar);
      QCOMPARE(red, want);
      delete score;
      }

// 2: cue notes are not played; small notes, silent notes and an ossia are
void TestPlayability::sweepCue()
      {
      using namespace Playability;
      MasterScore* score = readScore(DIR + "sweep-cue.mscx");
      QVERIFY(score);
      PlayabilityResult r = Playability::analyse(score);
      QStringList want;
      for (int bar : { 2, 3, 4 }) {
            want << QString("%1 | Timpani | timpani | impossible | B1").arg(bar);
            want << QString("%1 | Trombone | slide | impossible | B0").arg(bar);
            want << QString("%1 | Trombone | slide | impossible | D1").arg(bar);
            }
      want.sort();
      compare(kindRows(r, { "timpani", "slide" }), want);
      std::set<int> violin;
      for (const PlayabilityRow& row : r.rows)
            if (row.staff == "Violin" && row.kind == "stop")
                  violin.insert(row.bar);
      QCOMPARE(violin, (std::set<int> { 2, 3, 4 }));
      QVERIFY(Playability::inspect(chordAt(score, 0, 1)).text.contains("cue notes: not checked"));
      QVERIFY(!Playability::inspect(chordAt(score, 1920, 1)).text.contains("cue"));
      delete score;
      score = readScore(DIR + "sweep-cue-solo.mscx");
      QVERIFY(score);
      QVERIFY(kindRows(Playability::analyse(score), { "timpani" }).contains("1 | Timpani | timpani | impossible | B1"));
      delete score;
      }

// 3: a trumpet part in F, D, E flat: a note is red only when no B flat trumpet has it either
void TestPlayability::sweepTrumpets()
      {
      using namespace Playability;
      QCOMPARE(brassReadAs(Brass::TRUMPET, false, 3, 57, 5), TRUMPET_BFLAT);      // A3 on the trumpet in F: written E3
      QCOMPARE(brassReadAs(Brass::TRUMPET, false, 3, 72, 5), 5);
      QCOMPARE(brassReadAs(Brass::TRUMPET, false, 3, 38, 5), 5);                  // D2: on neither
      QCOMPARE(brassReadAs(Brass::TRUMPET, false, 3, 53, 0), 0);                  // the C trumpet's own chart
      QCOMPARE(brassReadAs(Brass::TRUMPET, true, 4, 52, 10), 10);                 // the piccolo's
      QCOMPARE(brassReadAs(Brass::TENOR_TROMBONE, false, 0, 40, 0), 0);
      MasterScore* score = readScore(DIR + "sweep-trumpets.mscx");
      QVERIFY(score);
      compare(kindRows(Playability::analyse(score), { "valves" }), QStringList {
            "3 | 2 Trompetten (in D) | valves | impossible | Eb3",
            "3 | Trompete 1 in F | valves | impossible | D2",
            "3 | Trumpet in A | valves | impossible | D3",
            "3 | Trumpet in Bb | valves | impossible | Eb3",
            "3 | Trumpet in C | valves | impossible | F3",
            "3 | Trumpet in Eb | valves | impossible | D2" });
      const QString text = Playability::inspect(chordAt(score, 0)).text;
      QVERIFY2(text.contains("A3 (B3 on a B-flat trumpet)"), qPrintable(text));
      delete score;
      }

// 4: an English horn on the oboe's instrument
void TestPlayability::sweepEnglishHorn()
      {
      using namespace Playability;
      for (const char* n : { "Cors anglais", "Cor Anglais 1", "English Horn", "Engl. Horn", "Corno inglese", "Cor Inglese", "Corno Inglés", "Englischhorn",
                             "Englisch Horn", "Corne Inglês" })
            QVERIFY2(englishHornName(QString::fromUtf8(n)), n);
      for (const char* n : { "Oboe", "Horn in F", "Cor en Fa", "Corno", "Oboe II (anche Corno Inglese)", "Hautbois et Cor anglais", "" })
            QVERIFY2(!englishHornName(n), n);
      MasterScore* score = readScore(DIR + "sweep-englishhorn.mscx");
      QVERIFY(score);
      compare(kindRows(Playability::analyse(score), { "dynamic" }), QStringList {
            "1 | Oboe II (anche Corno Inglese) | dynamic | impossible | D4", "1 | Oboe | dynamic | impossible | D4" });
      QCOMPARE(windAt(score->parts()[0], 0), QString("english-horn"));
      QCOMPARE(windAt(score->parts()[4], 0), QString("oboe"));
      delete score;
      }

// 5: a chord rolled by a sign on another voice or on a hidden copy, or written out in grace notes
void TestPlayability::sweepRolls()
      {
      using namespace Playability;
      MasterScore* score = readScore(DIR + "sweep-rolls.mscx");
      QVERIFY(score);
      std::map<int, QString> red;
      for (const PlayabilityRow& row : Playability::analyse(score).rows)
            if (row.kind == "span")
                  red[row.bar] = row.verdict;
      QStringList got;
      for (const auto& r : red)
            got << QString("%1 %2").arg(r.first).arg(r.second);
      compare(got, QStringList { "1 impossible", "4 impossible", "5 impossible", "7 impossible" });
      delete score;
      }

// 6: the printed dynamic is the level, not the velocity it plays at
void TestPlayability::sweepDynamics()
      {
      using namespace Playability;
      QCOMPARE(dynamicVelocity("p", 38, 0), 49);
      QCOMPARE(dynamicVelocity("pp", 60, 0), 33);
      QCOMPARE(dynamicVelocity("p dolce", 38, 0), 49);
      QCOMPARE(dynamicVelocity("sempre pp", 60, 0), 33);
      QCOMPARE(dynamicVelocity("p dolce", -1, 0), -1);             // a staff text, no Dynamic: as before
      QCOMPARE(dynamicVelocity("quasi niente", 20, 0), 20);
      QCOMPARE(dynamicVelocity(QString::fromUtf8("più p"), 38, 0), 38);     // softer than p: the velocity
      QCOMPARE(dynamicVelocity("poco f", 80, 0), 80);
      QCOMPARE(dynamicVelocity("fp", 96, -47), 49);
      QCOMPARE(dynamicVelocity("sfz", 112, -18), -1);
      MasterScore* score = readScore(DIR + "sweep-dynamics.mscx");
      QVERIFY(score);
      compare(kindRows(Playability::analyse(score), { "dynamic" }), QStringList {
            "1 | Oboe | dynamic | risky | D4", "2 | Oboe | dynamic | impossible | D4", "3 | Oboe | dynamic | risky | D4",
            "4 | Oboe | dynamic | impossible | D4" });
      delete score;
      }

// 7: an organ on the piano's instrument: the feet take the bass
void TestPlayability::sweepOrgan()
      {
      using namespace Playability;
      MasterScore* score = readScore(DIR + "sweep-organ.mscx");
      QVERIFY(score);
      QStringList red;
      for (const QString& r : kindRows(Playability::analyse(score), { "span" }))
            if (r.contains("impossible"))
                  red << r.section(" | ", 0, 1);
      compare(red, QStringList { "1 | Piano", "2 | Organ", "2 | Piano" });
      delete score;
      }

// 8: an instrument the part's name contradicts, or a percussion staff: its rules are not applied
void TestPlayability::sweepNames()
      {
      using namespace Playability;
      auto s = [](const char* x) { return QString::fromUtf8(x); };
      const std::vector<std::pair<const char*, const char*>> CLASH = {
            { "brass.cornet.soprano", "Snare Drum" }, { "brass.cornet.soprano", "Ophicleide" }, { "brass.cornet.soprano", "Cantus" },
            { "brass.trumpet", "Tenor II" }, { "brass.trumpet", "Soprano / Alto" }, { "brass.french-horn", "Baritono, Bass" },
            { "brass.trombone", "Tuba" }, { "brass.tuba", "Baritone" }, { "drum.timpani", "Capelle" }, { "drum.timpani", "テューバフォン" },
            { "drum.timpani", "Bass Drum" }, { "wind.reed.oboe", "Tenore" }, { "wind.reed.oboe", "Vln 1" }, { "wind.reed.bassoon", "Tenor" },
            { "wind.reed.bassoon", "Celli" }, { "wind.flutes.flute", "Violin" }, { "pluck.harp", "Guitarra" }, { "pluck.harp", "Harpsichord" },
            { "keyboard.harpsichord", "Guitar" }, { "keyboard.piano", "Choir" }, { "strings.violin", "Percussion" }, { "voice.vocals", "Flute" } };
      for (const auto& c : CLASH)
            QVERIFY2(nameContradicts(c.first, s(c.second)), c.second);
      const std::vector<std::pair<const char*, const char*>> KEEP = {
            { "brass.cornet.soprano", "" }, { "brass.cornet.soprano", "Soprano" }, { "brass.cornet.soprano", "B Kornett" }, { "brass.trumpet", "MusicXML Part" },
            { "brass.trumpet", "Solo" }, { "brass.trumpet", "Voice 1" }, { "brass.trumpet", "Flicorno tenore" }, { "brass.french-horn", "Trompa em F" },
            { "brass.french-horn", "Hr.1 in D." }, { "brass.trombone", "Trombone II o Voce" }, { "brass.trombone", "Tenor" },
            { "brass.trombone.bass", "Bassposaune" }, { "brass.tuba", "Basses" }, { "brass.euphonium", "Baritone Horn" }, { "drum.timpani", "Timbales en fa - si♭" },
            { "drum.timpani", "Kettledrums" }, { "drum.timpani", "Percussion" }, { "drum.timpani", "팀파니, [h]Timp/Strgs" }, { "wind.reed.oboe", "Cors anglais" },
            { "wind.reed.oboe", "Tolomeo" }, { "wind.reed.bassoon", "Basso Continuo" }, { "wind.reed.bassoon", "Contrebasson" }, { "wind.reed.saxophone.alto", "Alto" },
            { "wind.reed.clarinet", "Bass Clarinet" }, { "wind.flutes.flute", "Alto" }, { "pluck.harp", "Arpa" }, { "keyboard.accordion", "Bass" },
            { "keyboard.piano", "Organ" }, { "keyboard.harpsichord", "Harp" }, { "keyboard.piano", "Flügel" }, { "strings.viola", "Altos" }, { "strings.contrabass", "String Bass" },
            { "strings.cello", "Basso Continuo" }, { "pluck.guitar", "Mandolina" }, { "voice.soprano", "Cantus" }, { "voice.bass", "Bass I" }, { "wind.group", "Violin" } };
      for (const auto& c : KEEP)
            QVERIFY2(!nameContradicts(c.first, s(c.second)), c.second);

      MasterScore* score = readScore(DIR + "sweep-names.mscx");
      QVERIFY(score);
      QStringList red, others;
      for (const PlayabilityRow& row : Playability::analyse(score).rows) {
            if (row.verdict == "impossible")
                  red << row.staff;
            else if (!row.notation())
                  others << row.staff + ": " + row.reason;
            }
      red.sort();
      QStringList want { "MusicXML Part", "Midi_57", "Solo", "Pauke, Percussion", "Percussion", "Cornetta", "Trombe e Timpani", "Trombone II o Voce",
                         "Bass", "Basso", "Solo Arpa" };
      want.sort();
      compare(red, want);
      QVERIFY2(others.isEmpty(), qPrintable(others.join(" / ")));
      delete score;

      // the name is the first instrument's: the oboe it changes to keeps its checks
      score = readScore(DIR + "sweep-change.mscx");
      QVERIFY(score);
      compare(kindRows(Playability::analyse(score), { "dynamic" }), QStringList { "2 | Timpani | dynamic | impossible | D4" });
      delete score;
      }

//---------------------------------------------------------
//   dump: not a test. PLAYABILITY_DUMP=<absolute path of a score> prints every row of that score
//   (bar | staff | verdict | reason | notes) and the totals; skipped when the variable is not set
//---------------------------------------------------------

void TestPlayability::dump()
      {
      const QString path = qEnvironmentVariable("PLAYABILITY_DUMP");
      if (path.isEmpty())
            QSKIP("PLAYABILITY_DUMP not set");
      MasterScore* score = readCreatedScore(path);
      QVERIFY(score);
      PlayabilityResult r = Playability::analyse(score);
      for (const PlayabilityRow& row : r.rows)
            printf("ROW %s\n", qPrintable(rowText(row.bar, row.staff, row.verdict, row.reason, row.notes)));
      printf("TOTAL impossible %d, outOfReach %d, notation %d\n", r.impossible, r.outOfReach, r.notation);
      delete score;
      }

QTEST_MAIN(TestPlayability)
#include "tst_playability.moc"
