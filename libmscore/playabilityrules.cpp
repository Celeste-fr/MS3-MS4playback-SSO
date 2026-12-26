//=============================================================================
//  MuseScore
//  Music Composition & Notation
//
//  This program is free software; you can redistribute it and/or modify
//  it under the terms of the GNU General Public License version 2
//  as published by the Free Software Foundation and appearing in
//  the file LICENCE.GPL
//=============================================================================

#include "playabilityrules.h"
#include "playabilitybrass.h"

#include <algorithm>
#include <cmath>
#include <array>
#include <functional>
#include <set>
#include <tuple>
#include <QHash>
#include <QRegularExpression>
#include <QStringList>

namespace Ms {
namespace Playability {

const char* const ROMAN[7] = { "I", "II", "III", "IV", "V", "VI", "VII" };

QString roman(int index)
      {
      return index >= 0 && index < 7 ? QString(ROMAN[index]) : QString::number(index + 1);
      }

static const char* const NAMES[12]       = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
static const char* const SHARP_NAMES[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
static const char* const FLAT_NAMES[12]  = { "C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B" };

static const QString DASH = QString(QChar(0x2014));
static const QString ARROW = QString(QChar(0x2192));

// JavaScript's Math.round: halves go up
static double jsRound(double x) { return std::floor(x + 0.5); }
static int floorDiv(int a, int b) { return int(std::floor(double(a) / b)); }
static int pc(int pitch) { return ((pitch % 12) + 12) % 12; }

//---------------------------------------------------------
//   instruments
//---------------------------------------------------------

static StringInstrument make(const char* name, std::vector<int> strings, double span0, double crossMax, bool requireOpen = false)
      {
      StringInstrument in;
      in.name = name;
      in.strings = strings;
      in.span0 = span0;
      in.crossMax = crossMax;
      in.requireOpenString = requireOpen;
      return in;
      }

static StringInstrument baseInstrument(const QString& id, const QString& longName)
      {
      static const std::vector<std::pair<QString, StringInstrument>> INSTRUMENTS = {
            { "strings.violin",     make("Violin",      { 76, 69, 62, 55 }, 6, 6) },
            { "strings.viola",      make("Viola",       { 69, 62, 55, 48 }, 5, 5) },
            { "strings.cello",      make("Cello",       { 57, 50, 43, 36 }, 4, 3) },
            { "strings.contrabass", make("Double bass", { 43, 38, 33, 28 }, 2, 2, true) },
            };
      // fallback when the id is missing or a strings id not listed above ("strings.group"): the long name. Never for
      // another family's id, and "contrabass" / "kontrabass" not as part of a wind's name (contrabassoon, contrabass
      // clarinet / trombone / tuba / flute / saxophone, Kontrabassklarinette …): those are not double basses
      static const std::vector<std::pair<QRegularExpression, QString>> NAME_HINTS = {
            { QRegularExpression("violoncell|cello|\\bvc\\b"),                     "strings.cello" },
            { QRegularExpression(QString::fromUtf8("(contrabass(?!oon|\\s*-?\\s*(clarinet|trombone|tuba|flute|sax))"
                                                   "|kontrabass(?!klarinette|posaune|tuba|flöte|saxophon)|double\\s*bass|\\bcb\\b)")),
              "strings.contrabass" },
            { QRegularExpression("viola|bratsche|\\bvla\\b"),                      "strings.viola" },
            { QRegularExpression("violin|violine|geige|\\bvln\\b"),                "strings.violin" },
            };
      for (const auto& p : INSTRUMENTS)
            if (id == p.first)
                  return p.second;
      if (!id.isEmpty())
            for (const auto& p : INSTRUMENTS)               // e.g. "strings.violin-section"
                  if (id.startsWith(p.first))
                        return p.second;
      if (!id.isEmpty() && !id.startsWith("strings."))
            return StringInstrument();
      QString n = longName.toLower();
      for (const auto& h : NAME_HINTS)
            if (h.first.match(n).hasMatch())
                  for (const auto& p : INSTRUMENTS)
                        if (p.first == h.second)
                              return p.second;
      return StringInstrument();
      }

//---------------------------------------------------------
//   isSection
//    Section or single player (the owner's rule, 2026-09-14): a plural name (Violins, Violini,
//    Celli, Basses …), MuseScore's section id "strings.group", or a section sound on the arco
//    channel (GM 48–51: String Ensemble 1/2, Synth Strings 1/2; the single instruments use 40–43).
//---------------------------------------------------------

bool isSection(const QString& instrumentId, const QString& longName, int program)
      {
      static const QRegularExpression SECTION_NAME(QString::fromUtf8(
            "(^|[^a-z])(violins|violini|violas|viole|violoncellos|violoncelli|cellos|celli|contrabasses|contrabassi|"
            "double[\\s-]*basses|basses|kontrabässe|bratschen|violinen)([^a-z]|$)"));
      if (instrumentId == "strings.group")
            return true;
      if (SECTION_NAME.match(longName.toLower()).hasMatch())
            return true;
      return program >= 48 && program <= 51;
      }

StringInstrument lookup(const QString& instrumentId, const QString& longName, int program)
      {
      StringInstrument in = baseInstrument(instrumentId, longName);
      if (in.valid())
            in.section = isSection(instrumentId, longName, program);
      return in;
      }

//---------------------------------------------------------
//   names
//---------------------------------------------------------

QString fmtReach(double x)
      {
      return QString::number(jsRound(x * 10) / 10, 'g', 12);
      }

double microMinCents(int pitch)
      {
      const double hz = qBound(MICRO_DL_MIN_HZ, 440.0 * std::pow(2.0, (pitch - 69) / 12.0), MICRO_DL_MAX_HZ);
      const double dF = std::pow(10.0, MICRO_DL_A * std::sqrt(hz) + MICRO_DL_B);
      return 1200.0 * std::log2(1.0 + dF / hz);
      }

double soundingPitch(int pitch, double cents)
      {
      return std::fabs(cents) >= microMinCents(pitch) ? pitch + cents / 100 : pitch;
      }

QString centsSuffix(double cents, int pitch)
      {
      int c = int(jsRound(cents));
      if (std::abs(c) < microMinCents(pitch))
            return QString();
      return (c > 0 ? QString("+%1").arg(c) : QString(QChar(0x2212)) + QString::number(-c)) + QChar(0x00a2);
      }

QString tpcName(int tpc, int pitch)
      {
      QChar letter = QString("FCGDAEB").at((((tpc + 1) % 7) + 7) % 7);
      int alter = floorDiv(tpc + 1, 7) - 2;                     // -2 .. +2
      QString acc;
      for (int i = 0; i < std::abs(alter); ++i)
            acc += alter > 0 ? "#" : "b";
      return letter + acc + QString::number(floorDiv(pitch - alter, 12) - 1);   // B#3 is pitch 60
      }

QString plainName(int pitch)
      {
      return QString(NAMES[pc(pitch)]) + QString::number(floorDiv(pitch, 12) - 1);
      }

QString stringName(int openPitch)
      {
      return NAMES[pc(openPitch)];
      }

QString stringName(const StringInstrument& in, int index)
      {
      if (index >= 0 && index < in.stringNames.size() && !in.stringNames[index].isEmpty())
            return in.stringNames[index];
      return index >= 0 && index < int(in.strings.size()) ? stringName(in.strings[index]) : QString("?");
      }

//---------------------------------------------------------
//   scordatura
//---------------------------------------------------------

bool scordaturaText(const QString& text, ScordaturaText* out)
      {
      static const QRegularExpression RESET(QString::fromUtf8("(normal|standard|usual|ordinary|regular)\\s+tuning|\\baccord(\\.|atura)?(?![a-z])|\\bord(\\.|inario)?\\s+tuning|\\bscord(\\.|atura)?\\s+(off|ends?)\\b"),
                                        QRegularExpression::CaseInsensitiveOption);
      static const QRegularExpression SCORD("\\bscord(\\.|atura)?", QRegularExpression::CaseInsensitiveOption);
      static const QRegularExpression NOTE(QString::fromUtf8("(?<![A-Za-z])([A-G])(bb|𝄫|♭♭|b|♭|##|x|𝄪|♯♯|#|♯)?(-?\\d)?(?![A-Za-z])"));
      ScordaturaText t;
      if (RESET.match(text).hasMatch()) {
            t.reset = true;
            *out = t;
            return true;
            }
      QRegularExpressionMatch sm = SCORD.match(text);
      if (!sm.hasMatch())
            return false;
      static const int LETTER_PC[7] = { 9, 11, 0, 2, 4, 5, 7 };     // A B C D E F G
      auto it = NOTE.globalMatch(text, sm.capturedEnd());
      while (it.hasNext()) {
            QRegularExpressionMatch m = it.next();
            QString acc = m.captured(2);
            int alter = 0;
            if (acc == "b" || acc == QString::fromUtf8("♭"))
                  alter = -1;
            else if (acc == "bb" || acc == QString::fromUtf8("𝄫") || acc == QString::fromUtf8("♭♭"))
                  alter = -2;
            else if (acc == "#" || acc == QString::fromUtf8("♯"))
                  alter = 1;
            else if (!acc.isEmpty())
                  alter = 2;
            int letter = m.captured(1).at(0).unicode() - 'A';
            int octave = m.captured(3).isEmpty() ? -100 : m.captured(3).toInt();
            QString name = m.captured(1) + (alter < 0 ? QString(-alter, 'b') : QString(alter, '#'));
            t.strings.push_back({ ((LETTER_PC[letter] + alter) % 12 + 12) % 12, octave, name });
            }
      if (t.strings.empty())
            return false;
      *out = t;
      return true;
      }

StringInstrument withStrings(const StringInstrument& in, const std::vector<int>& lowToHigh)
      {
      StringInstrument out = in;
      if (lowToHigh.empty())
            return out;
      for (int p : lowToHigh)
            if (p < 12 || p > 115)
                  return out;           // not a string's pitch
      out.strings.assign(lowToHigh.rbegin(), lowToHigh.rend());
      out.stringNames.clear();
      if (out.strings != in.strings) {              // a tuning of its own: named low to high
            QStringList names;
            for (int p : lowToHigh)
                  names << stringName(p);
            out.tuning = names.join(" ");
            }
      return out;
      }

StringInstrument retune(const StringInstrument& in, const ScordaturaText& t)
      {
      if (t.reset || t.strings.size() != in.strings.size())
            return in;
      StringInstrument out = in;
      size_t n = in.strings.size();
      out.stringNames.clear();
      QStringList written;
      for (size_t k = 0; k < n; ++k) {
            const ScordaturaText::Str& s = t.strings[k];
            int old = in.strings[n - 1 - k];            // the text runs low to high, strings high to low
            int p;
            if (s.octave != -100) {
                  // the octave goes with the letter: B#3 is pitch 60, Cb4 is 59
                  p = (s.octave + 1) * 12 + s.pc;
                  if (s.name.startsWith('B') && s.name.contains('#'))
                        p -= 12;
                  if (s.name.startsWith('C') && s.name.contains('b'))
                        p += 12;
                  }
            else {
                  p = old - pc(old) + s.pc;               // the same pitch class nearest the old string (a guitar's tritone: down)
                  if (p - old > 6 || (in.fretted && p - old == 6))
                        p -= 12;
                  else if (old - p > 6)
                        p += 12;
                  }
            out.strings[n - 1 - k] = p;
            written << s.name;
            }
      for (size_t i = 0; i < n; ++i)
            out.stringNames << t.strings[n - 1 - i].name;
      out.tuning = written.join(" ");
      return out;
      }

Spelling::Spelling(const std::vector<SpelledNote>& notes, int fifths)
      : _fifths(fifths), _set(true)
      {
      for (const SpelledNote& n : notes) {
            if (n.tpc < -1 || n.tpc > 33)
                  continue;
            _bySound[soundingPitch(n.pitch, n.cents)] = { n.tpc, n.pitch, n.cents };
            if (n.cents != 0.0)
                  continue;                 // a plain note of that pitch names derived pitches
            _byPitch[n.pitch] = n.tpc;
            _byPc[pc(n.pitch)] = n.tpc;
            }
      }

QString Spelling::name(double pitch) const
      {
      auto s = _bySound.find(pitch);
      if (s != _bySound.end())
            return tpcName(s->second.tpc, s->second.pitch) + centsSuffix(s->second.cents, s->second.pitch);
      if (pitch != std::floor(pitch)) {           // between the semitones with no note behind it
            double base = jsRound(pitch);
            return name(base) + centsSuffix((pitch - base) * 100, int(base));
            }
      int p = int(pitch);
      if (!_set)
            return plainName(p);
      auto bp = _byPitch.find(p);
      if (bp != _byPitch.end())
            return tpcName(bp->second, p);
      auto bc = _byPc.find(pc(p));
      if (bc != _byPc.end())
            return tpcName(bc->second, p);
      const char* const* table = _fifths > 0 ? SHARP_NAMES : _fifths < 0 ? FLAT_NAMES : NAMES;
      return QString(table[pc(p)]) + QString::number(floorDiv(p, 12) - 1);
      }

//---------------------------------------------------------
//   S1, S2
//---------------------------------------------------------

int openStringIndex(const StringInstrument& in, double pitch)
      {
      for (size_t i = 0; i < in.strings.size(); ++i)
            if (in.strings[i] == pitch)
                  return int(i);
      return -1;
      }

//---------------------------------------------------------
//   spanAt
//    Stopping points follow x(n) = L(1 − 2^(−n/12)), so one physical hand span covers more
//    semitones the higher the hand sits: Forsyth's limits "apply only to the lower positions"
//    (p. 357), Galamian's frame "gets smaller the higher up the fingerboard you play" (Simon
//    Fischer, The Strad, July 2011). The string length cancels. At pos 0 this is `limit`.
//---------------------------------------------------------

double spanAt(double limit, double pos)
      {
      if (!(pos > 0))
            return limit;
      double r = std::pow(2.0, -pos / 12) - 1 + std::pow(2.0, -limit / 12);
      if (r <= 0.03)
            return 24;                  // the hand is far up: unrestricted
      return -12 * std::log2(r) - pos;
      }

double reachAt(const StringInstrument& in, double pos)
      {
      return spanAt(in.crossMax, pos);
      }

struct Stretch {
      int stopped { 0 };
      double worst { 0 };
      double position { 0 };
      };

static Stretch stretchOf(const StringInstrument& in, const std::vector<double>& pitches, const std::vector<int>& assign)
      {
      Stretch s;
      double lowest = -1;
      for (size_t i = 0; i < pitches.size(); ++i) {
            double off = pitches[i] - in.strings[assign[i]];
            if (off > 0) {
                  s.stopped++;
                  if (lowest < 0 || off < lowest)
                        lowest = off;           // where the hand sits
                  }
            }
      for (size_t j = 0; j + 1 < pitches.size(); ++j) {
            double a = pitches[j] - in.strings[assign[j]];
            double b = pitches[j + 1] - in.strings[assign[j + 1]];
            if (a == 0 || b == 0)
                  continue;                     // open strings cost nothing
            s.worst = std::max(s.worst, std::fabs(a - b));
            }
      s.position = lowest < 0 ? 0 : lowest;
      return s;
      }

// Which string do this note and a neighbour both need?
static QString sharedString(const StringInstrument& in, const std::vector<double>& pitches, size_t i)
      {
      for (int s = int(in.strings.size()) - 1; s >= 0; --s)
            if (pitches[i] >= in.strings[s])
                  return stringName(in, s);
      return "?";
      }

// No window fits: strings go out greedily from the lowest note up, so the notes that have a
// home keep it, and the clash is named.
static StopResult orphanAssign(const StringInstrument& in, const std::vector<double>& pitches)
      {
      StopResult r;
      r.verdict = Verdict::IMPOSSIBLE;
      int nStrings = int(in.strings.size());
      std::vector<bool> used(nStrings, false);
      r.assign.assign(pitches.size(), -1);
      for (int i = int(pitches.size()) - 1; i >= 0; --i) {          // lowest first
            int got = -1;
            for (int s = nStrings - 1; s >= 0; --s)
                  if (!used[s] && pitches[i] >= in.strings[s]) {
                        got = s;
                        used[s] = true;
                        break;
                        }
            r.assign[i] = got;
            if (got < 0 && r.reason.isEmpty())
                  r.reason = pitches[i] < in.strings[nStrings - 1]
                             ? QString("below the lowest string")
                             : QString("same string (%1)").arg(sharedString(in, pitches, i));
            }
      if (r.reason.isEmpty())
            r.reason = "strings not adjacent";
      return r;
      }

//---------------------------------------------------------
//   analyseStop
//    One note per string, on adjacent strings, the highest note on the highest of them
//    (Adler p. 11): an assignment is a window of consecutive strings. The best window stops the
//    fewest notes; a window over the reach at its hand position is "out of reach" (a stretch).
//---------------------------------------------------------

StopResult analyseStop(const StringInstrument& in, const std::vector<double>& pitches)
      {
      size_t n = pitches.size(), nStrings = in.strings.size();
      if (n > nStrings) {
            StopResult r = orphanAssign(in, pitches);
            r.reason = "more notes than strings";
            return r;
            }

      std::vector<int> best, reach;
      Stretch bestCost, reachCost;
      double reachAllow = 0;
      for (size_t top = 0; top + n <= nStrings; ++top) {
            std::vector<int> assign;
            bool ok = true;
            for (size_t k = 0; k < n; ++k) {
                  if (pitches[k] < in.strings[top + k]) {
                        ok = false;
                        break;
                        }
                  assign.push_back(int(top + k));
                  }
            if (!ok)
                  continue;
            Stretch cost = stretchOf(in, pitches, assign);
            double allow = reachAt(in, cost.position);
            if (cost.worst <= allow) {
                  if (best.empty() || cost.stopped < bestCost.stopped) {
                        best = assign;
                        bestCost = cost;
                        }
                  }
            else if (reach.empty() || cost.worst - allow < reachCost.worst - reachAllow) {
                  reach = assign;                 // least over the limit
                  reachCost = cost;
                  reachAllow = allow;
                  }
            }

      StopResult r;
      if (!best.empty()) {
            r.assign = best;
            r.worst = bestCost.worst;
            if (in.requireOpenString && bestCost.stopped == int(n)) {
                  r.verdict = Verdict::OUT_OF_REACH;
                  r.reason = "no open string";
                  }
            return r;
            }
      if (!reach.empty()) {
            r.verdict = Verdict::OUT_OF_REACH;
            r.assign = reach;
            r.worst = reachCost.worst;
            r.reason = QString("stretch %1 st, max %2 here").arg(fmtReach(reachCost.worst), fmtReach(reachAllow));
            return r;
            }
      return orphanAssign(in, pitches);
      }

struct BassSetup { StringInstrument in; QString needs; };

static std::vector<BassSetup> bassSetups(const StringInstrument& in)
      {
      std::vector<BassSetup> out;
      if (in.name != "Double bass" || in.strings.empty())
            return out;
      const bool four = in.strings.size() == 4;
      auto lowered = [&](int pitch, const QString& needs) {
            StringInstrument b = in;
            b.strings.back() = pitch;
            if (!b.stringNames.isEmpty())
                  b.stringNames.last() = plainName(pitch).remove(QRegularExpression("-?\\d"));
            out.push_back({ b, needs });
            };
      auto fifth = [&](int pitch, const QString& needs) {
            StringInstrument b = in;
            b.strings.push_back(pitch);
            if (!b.stringNames.isEmpty())
                  b.stringNames << plainName(pitch).remove(QRegularExpression("-?\\d"));
            out.push_back({ b, needs });
            };
      const int low = in.strings.back();
      if (low > BASS_EXTENSION_C) {
            lowered(BASS_EXTENSION_C, "a bass with an extension down to C (Kennan & Grantham pp. 24-25)");
            if (four)
                  fifth(BASS_EXTENSION_C, "a bass with a fifth string (Kennan & Grantham pp. 24-25)");
            }
      if (low > BASS_FIFTH_STRING_B) {
            if (four)
                  fifth(BASS_FIFTH_STRING_B, "a bass with a fifth string tuned to B, now the usual tuning (Del Mar p. 106)");
            lowered(BASS_FIFTH_STRING_B, "the lowest string tuned down to B (Kennan & Grantham p. 66; Del Mar p. 106)");
            }
      if (low > BASS_LOWEST) {
            const QString flat = "a five-string bass's lowest string tuned down to B-flat, as Richard Strauss writes once (Del Mar p. 106)";
            if (four)
                  fifth(BASS_LOWEST, flat);
            else
                  lowered(BASS_LOWEST, flat);
            }
      return out;
      }

QString bassLowNotesClash(const StringInstrument& in, const std::vector<double>& pitches)
      {
      if (in.name != "Double bass" || in.strings.empty())
            return QString();
      int below = 0;
      for (double p : pitches) {
            if (p < BASS_LOWEST)
                  return QString();             // no bass has it at all
            below += p < in.strings.back();
            }
      return below < 2 ? QString()
                       : QString("%1 notes below %2 need the same string: a bass with an extension or a fifth string has only one that goes lower")
                         .arg(below).arg(plainName(in.strings.back()));
      }

StringInstrument withBassExtension(const StringInstrument& in, const std::vector<double>& pitches, bool otherwise, QString* needs)
      {
      needs->clear();
      StringInstrument best = in;
      if (pitches.empty())
            return best;
      StopResult had = analyseStop(in, pitches);
      const bool low = !in.strings.empty() && *std::min_element(pitches.begin(), pitches.end()) < in.strings.back();
      if (had.verdict != Verdict::IMPOSSIBLE || !(low || otherwise))
            return best;
      for (const BassSetup& b : bassSetups(in)) {
            const StopResult r = analyseStop(b.in, pitches);
            if (int(r.verdict) < int(had.verdict)) {
                  had = r;
                  best = b.in;
                  *needs = b.needs;
                  }
            }
      return best;
      }

QString describe(const StringInstrument& in, const std::vector<double>& pitches, const StopResult& res, const Spelling& sp)
      {
      Q_UNUSED(in);
      QStringList parts;
      for (int i = int(pitches.size()) - 1; i >= 0; --i) {
            int s = i < int(res.assign.size()) ? res.assign[i] : -1;
            parts << sp.name(pitches[i]) + (s >= 0 ? QString(" (%1)").arg(roman(s)) : " (" + DASH + ")");
            }
      return parts.join(" + ");
      }

//---------------------------------------------------------
//   harmonics (Adler: partials and nodes p. 42–44; artificial p. 46, highest p. 47; the bass
//   natural only p. 46, 50, 86; touch 5th / M3 / m3 seldom used p. 57; cello touch-4th p. 80)
//---------------------------------------------------------

// touch interval above the open string (semitones) -> partial
static const std::map<int, int> NODES = { { 3, 6 }, { 4, 5 }, { 5, 4 }, { 7, 3 }, { 9, 5 }, { 12, 2 },
                                          { 16, 5 }, { 19, 3 }, { 24, 4 }, { 28, 5 } };
// what each partial sounds, semitones above the open string
static const std::map<int, int> SOUNDS = { { 2, 12 }, { 3, 19 }, { 4, 24 }, { 5, 28 }, { 6, 31 } };
// the 2/5 node (touch M6) is solo / chamber only; Adler lists 1/5, 3/5, 4/5 as orchestral
static const int SOLO_ONLY = 9;
static const std::map<int, const char*> TOUCH_NAME = { { 3, "m3" }, { 4, "M3" }, { 5, "P4" }, { 7, "5th" } };
static bool riskyTouch(int iv) { return iv == 3 || iv == 4 || iv == 7; }
// The guitar's tables (G7). Natural harmonics touched at fret 12 (partial 2), 7 or 19 (3), 5 or 24 (4), 4, 9 or 16
// (5) (Blatter p. 283; Sevsay p. 225: partials 2-5); partials 6 and 8 from Blatter p. 445 (its text: the chart shows
// partials 2-6 and 8) and the chart (p. 446, their nodes at frets 3 and 2), their other nodes derived: node k/n lies -12 log2(1 - k/n) frets from the nut, rounded
// (the same rule gives Blatter's table for partials 2-5 exactly); nodes beyond fret 24 are left out (Blatter names
// none). Artificial: the touch 12, 5, 4 or 3 frets above the stop (Blatter p. 283)
static const std::map<int, int> GUITAR_NODES = { { 2, 8 }, { 3, 6 }, { 4, 5 }, { 5, 4 }, { 7, 3 }, { 8, 8 }, { 9, 5 },
                                                 { 12, 2 }, { 16, 5 }, { 17, 8 }, { 19, 3 }, { 24, 4 } };
static const std::map<int, int> GUITAR_SOUNDS = { { 2, 12 }, { 3, 19 }, { 4, 24 }, { 5, 28 }, { 6, 31 }, { 8, 36 } };
static const std::map<int, int> GUITAR_TOUCH = { { 3, 6 }, { 4, 5 }, { 5, 4 }, { 12, 2 } };
// The bowed strings beyond the table above, from the harmonic series. The string touched at k/n of its length (k and n
// without a common divisor) sounds partial n; that point lies -12 log2(1 - k/n) semitones above the open string and is
// written as the nearest semitone; partial n sounds 12 log2 n semitones above the open string. E.g. partial 6 at 5/6:
// -12 log2(1/6) = 31.02 -> 31; partial 7 at 1 - 1/7: 33.69 -> 34, sounding 34; partial 9 at 4/9: 10.18 -> 10, sounding 38.
// Where two nodes round to one written note the table above comes first, then the node nearer the written semitone, then
// the lower partial.
static const int HARMONIC_TOP = 10;                 // as far as this table goes: Adler p. 44 (the bass), Kennan & Grantham p. 69 (viola,
                                                    // cello). Not the highest partial named: that is the cello's 12th (their p. 71)
static int gcdOf(int a, int b) { return b ? gcdOf(b, a % b) : a; }
struct HarmonicTables {
      std::map<int, int> nodes;     // written node above the open string -> partial
      std::map<int, int> sounds;    // partial -> semitones above the open string
      };
static HarmonicTables harmonicTables(int top)
      {
      HarmonicTables t { NODES, {} };
      std::map<int, double> off;
      for (int n = 2; n <= top; ++n) {
            t.sounds[n] = int(std::lround(12.0 * std::log2(double(n))));
            for (int k = 1; k < n; ++k) {
                  if (gcdOf(n, k) != 1)
                        continue;
                  const double x = -12.0 * std::log2(1.0 - double(k) / n);
                  const int w = int(std::lround(x));
                  if (w < 1 || NODES.count(w))
                        continue;
                  const double d = std::fabs(x - w);
                  if (!off.count(w) || d < off[w] - 1e-9) {
                        off[w] = d;
                        t.nodes[w] = n;
                        }
                  }
            }
      return t;
      }
// the partials a book calls practical on the instrument: the first six on the violin, up to the eighth on the viola and
// cello (Adler p. 42), six to ten too on the bass (Adler p. 44)
static int practicalPartial(const StringInstrument& in)
      {
      return in.name == "Double bass" ? 10 : in.name == "Viola" || in.name == "Cello" ? 8 : 6;
      }
// above those: playable, but fragile past the 6th partial and only at a really slow pace (Kennan & Grantham p. 69: Britten's third
// quartet, viola and cello to the 10th partial, violin to the 8th)
// A SECTION's own limit, by string: Kennan & Grantham p. 71 finds a natural harmonic above the 5th partial rare in
// orchestral parts, the bass's apart; the bass's E string (and any below it) is reliable for
// partials 2-5 (Sevsay p. 49)
static const int SECTION_PARTIAL = 5;
static const int BASS_E_STRING = 28;
static int practicalPartial(const StringInstrument& in, int string)
      {
      if (in.fretted)
            return HARMONIC_TOP;                      // the guitar's own tables say it all
      const int solo = practicalPartial(in);
      if (!in.section || (in.name == "Double bass" && in.strings[string] > BASS_E_STRING))
            return solo;
      return std::min(solo, SECTION_PARTIAL);
      }
static QString abovePractical(const StringInstrument& in, int partial)
      {
      if (partial <= practicalPartial(in)) {
            if (in.name == "Double bass")
                  return QString("partial %1 on the E string: only partials 2-5 speak reliably there (Sevsay p. 49)").arg(partial);
            return QString("partial %1: natural harmonics above the 5th are rare in orchestral parts (Kennan & Grantham p. 71)").arg(partial);
            }
      const QString above = QString("partial %1, above the %2 Adler (pp. 42-44) gives for this instrument: ").arg(partial).arg(practicalPartial(in));
      if (in.name == "Violin" && partial > 8)
            return above + "the books read name none above the 8th on the violin (Kennan & Grantham p. 69)";
      return above + "fragile, needs a really slow tempo (Kennan & Grantham p. 69)";
      }
static const HarmonicTables& bowedTables(int top)
      {
      static const HarmonicTables T6 = harmonicTables(6), T8 = harmonicTables(8), T10 = harmonicTables(HARMONIC_TOP);
      return top <= 6 ? T6 : top <= 8 ? T8 : T10;
      }
static const std::map<int, int>& nodesOf(const StringInstrument& in) { return in.fretted ? GUITAR_NODES : bowedTables(practicalPartial(in)).nodes; }
static const std::map<int, int>& soundsOf(const StringInstrument& in) { return in.fretted ? GUITAR_SOUNDS : bowedTables(practicalPartial(in)).sounds; }
static int soloOnlyOf(const StringInstrument& in) { return in.fretted ? -1 : SOLO_ONLY; }
// highest practical STOPPED note for an artificial harmonic (p. 47, Ex 2-76)
static int highestStop(const QString& name)
      {
      if (name == "Violin") return 84;
      if (name == "Viola") return 74;
      if (name == "Cello") return 65;
      return -1;
      }

struct HarmInfo {
      bool valid { false };
      int string { -1 };
      int partial { 0 };
      int sounds { 0 };
      };

struct HarmOne {
      HarmonicVerdict verdict { HarmonicVerdict::OK };
      HarmInfo info;
      QString reason;
      };

static int lookupMap(const std::map<int, int>& m, int key)
      {
      auto i = m.find(key);
      return i == m.end() ? 0 : i->second;
      }

bool guitarArtificialTouch(int interval) { return lookupMap(GUITAR_TOUCH, interval) != 0; }

// a diamond written at the node
static HarmOne circleOtherwise(const StringInstrument& in, int sounding, const Spelling& sp);
static HarmOne naturalAtSounding(const StringInstrument& in, int sounding);

static HarmOne naturalAtNode(const StringInstrument& in, int touched, const Spelling& sp)
      {
      HarmInfo found, solo, above;
      for (size_t i = 0; i < in.strings.size(); ++i) {
            int off = touched - in.strings[i];
            int partial = lookupMap(nodesOf(in), off);
            if (!partial)
                  continue;
            HarmInfo cand { true, int(i), partial, in.strings[i] + lookupMap(soundsOf(in), partial) };
            if (off == soloOnlyOf(in)) {
                  if (!solo.valid)
                        solo = cand;
                  }
            else if (partial > practicalPartial(in, int(i))) {
                  if (!above.valid)
                        above = cand;
                  }
            else if (!found.valid)
                  found = cand;
            }
      if (found.valid)
            return { HarmonicVerdict::OK, found, QString() };
      if (solo.valid)
            return { HarmonicVerdict::RISKY, solo, QString("2/5 node ") + DASH + " solo and chamber only" };
      if (above.valid)
            return { HarmonicVerdict::RISKY, above, "a node of " + abovePractical(in, above.partial) };
      if (in.fretted)
            return { HarmonicVerdict::IMPOSSIBLE, HarmInfo(), "no node on any string" };
      if (in.strings.empty() || touched < in.strings.back())
            return { HarmonicVerdict::IMPOSSIBLE, HarmInfo(), "below the lowest string" };
      // a node of a partial above those a book calls practical here: real, but no book vouches for it
      const HarmonicTables& all = bowedTables(HARMONIC_TOP);
      for (size_t i = 0; i < in.strings.size(); ++i) {
            int partial = lookupMap(all.nodes, touched - in.strings[i]);
            if (partial)
                  return { HarmonicVerdict::RISKY, HarmInfo { true, int(i), partial, in.strings[i] + lookupMap(all.sounds, partial) },
                           "a node of " + abovePractical(in, partial) };
            }
      // no node: only a slip for the sounding pitch explains it, and some pitches no harmonic sounds
      if (naturalAtSounding(in, touched).verdict == HarmonicVerdict::IMPOSSIBLE
          && circleOtherwise(in, touched, sp).verdict == HarmonicVerdict::IMPOSSIBLE)
            return { HarmonicVerdict::IMPOSSIBLE, HarmInfo(),
                     QString("no node of partials 2-%1 here, and no harmonic sounds this pitch").arg(HARMONIC_TOP) };
      return { HarmonicVerdict::RISKY, HarmInfo(),
               QString("no node of partials 2-%1 here: write the node or the sounding pitch").arg(HARMONIC_TOP) };
      }

// a circle written over the sounding note
static HarmOne naturalAtSounding(const StringInstrument& in, int sounding)
      {
      HarmInfo above;
      for (size_t i = 0; i < in.strings.size(); ++i)
            for (const auto& p : soundsOf(in))
                  if (in.strings[i] + p.second == sounding) {
                        const HarmInfo cand { true, int(i), p.first, sounding };
                        if (p.first <= practicalPartial(in, int(i)))
                              return { HarmonicVerdict::OK, cand, QString() };
                        if (!above.valid)
                              above = cand;
                        }
      if (above.valid)
            return { HarmonicVerdict::RISKY, above, abovePractical(in, above.partial) };
      return { HarmonicVerdict::IMPOSSIBLE, HarmInfo(), "no natural harmonic sounds this pitch" };
      }

// a circle no practical natural harmonic explains (bowed strings). A circle over the sounding note also stands for an
// ARTIFICIAL harmonic, a notation that leaves the method to the player (Adler p. 46): the usual one touches a 4th above the
// stop and sounds two octaves above it, so the stop is the pitch less 24. Red below the lowest string's octave (partial 2 is
// the lowest harmonic any string, open or stopped, gives), and where only an octave touch is left and the hand cannot reach
// the octave from the stop (reachAt: only far up the string, as Sevsay p. 55 says).
// A touch a 5th above the stop is tested the same way on the bass only (Sevsay pp. 55-56: high positions, where the hand
// reaches). On the others a light touch reaches a 5th even low on the string (Sevsay p. 56; Adler p. 58 Ex. 3-15 prints
// A3 + E4 on the violin), which reachAt, a measure for two stopped notes, would deny
static const int FIFTH_TOUCH = 7;

static double touchReach(const StringInstrument& in, int stop)
      {
      double allow = 0;
      for (int s : in.strings)
            if (stop >= s)
                  allow = std::max(allow, reachAt(in, stop - s));
      return allow;
      }

static bool octaveTouchReach(const StringInstrument& in, int stop, double* allow)
      {
      *allow = touchReach(in, stop);
      return *allow >= SOUNDS.at(2);
      }

static HarmOne circleOtherwise(const StringInstrument& in, int sounding, const Spelling& sp)
      {
      const int low = in.strings.empty() ? 0 : in.strings.back();
      if (in.strings.empty() || sounding < low + SOUNDS.at(2))
            return { HarmonicVerdict::IMPOSSIBLE, HarmInfo(), "no harmonic sounds this pitch: the lowest is the lowest string's octave" };
      const int stop = sounding - SOUNDS.at(4), top = highestStop(in.name);
      const bool bass = in.name == "Double bass";
      const QString how = "stop " + sp.name(stop) + ", touch " + sp.name(stop + 5);
      if (stop >= low && !bass && (top < 0 || stop <= top))
            return { HarmonicVerdict::NOTATION, HarmInfo { true, -1, 4, sounding },
                     "no practical natural harmonic sounds this; as an artificial harmonic write how to play it: " + how + " (Adler p. 46)" };
      const HarmonicTables& all = bowedTables(HARMONIC_TOP);
      for (size_t i = 0; i < in.strings.size(); ++i)
            for (const auto& p : all.sounds)
                  if (in.strings[i] + p.second == sounding)
                        return { HarmonicVerdict::RISKY, HarmInfo { true, int(i), p.first, sounding },
                                 abovePractical(in, p.first) };
      if (stop >= low && bass)
            return { HarmonicVerdict::RISKY, HarmInfo(), "only as an artificial harmonic (" + how + "); on the bass use natural only (Adler p. 46)" };
      if (stop >= low)
            return { HarmonicVerdict::RISKY, HarmInfo(), "only as an artificial harmonic (" + how + "), stopped above " + sp.name(top)
                                                         + ": insecure, may not speak (Adler p. 46)" };
      const int fifth = sounding - SOUNDS.at(3);
      if (fifth >= low && (!bass || touchReach(in, fifth) >= FIFTH_TOUCH))
            return { HarmonicVerdict::RISKY, HarmInfo(), "only as an artificial harmonic touched a 5th above the stop, a real rarity (Sevsay p. 55)" };
      double allow = 0;
      if (octaveTouchReach(in, sounding - SOUNDS.at(2), &allow))
            return { HarmonicVerdict::RISKY, HarmInfo(), "only as an artificial harmonic touched an octave above the stop, far up the string (Sevsay p. 55)" };
      if (fifth >= low)
            return { HarmonicVerdict::IMPOSSIBLE, HarmInfo(),
                     QString("no harmonic sounds this pitch: only a 5th (7 st) or an octave (12 st) touched above the stop would, and the hand reaches "
                             "%1 and %2 there").arg(fmtReach(touchReach(in, fifth))).arg(fmtReach(allow)) };
      return { HarmonicVerdict::IMPOSSIBLE, HarmInfo(),
               QString("no harmonic sounds this pitch: only an octave touched above the stop would, 12 st, and the hand reaches %1 there").arg(fmtReach(allow)) };
      }

// stop a note, touch an interval above it on the same string
static HarmOne artificial(const StringInstrument& in, int stopped, int touched, const Spelling& sp)
      {
      int iv = touched - stopped;
      if (in.fretted) {
            int gp = lookupMap(GUITAR_TOUCH, iv);
            if (!gp)
                  return { HarmonicVerdict::IMPOSSIBLE, HarmInfo(),
                           QString("touch %1 frets above the stop is not one of the guitar's artificial harmonics "
                                   "(12, 5, 4 or 3 frets, Blatter p. 283)").arg(iv) };
            return { HarmonicVerdict::OK, HarmInfo { true, -1, gp, stopped + lookupMap(GUITAR_SOUNDS, gp) }, QString() };
            }
      int partial = lookupMap(NODES, iv);
      auto tn = TOUCH_NAME.find(iv);
      if (tn == TOUCH_NAME.end() || !partial)
            return { HarmonicVerdict::IMPOSSIBLE, HarmInfo(), QString("touch %1 st is not a harmonic").arg(iv) };
      HarmInfo info { true, -1, partial, stopped + lookupMap(SOUNDS, partial) };
      if (in.name == "Double bass" && iv == FIFTH_TOUCH && touchReach(in, stopped) < FIFTH_TOUCH)      // as the circle's (circleOtherwise)
            return { HarmonicVerdict::IMPOSSIBLE, info, stopped < in.strings.back() ? QString("below the lowest string")
                     : QString("touch 5th, 7 st: the hand reaches %1 there (on the bass only in high positions, Sevsay p. 55)")
                       .arg(fmtReach(touchReach(in, stopped))) };
      if (in.name == "Double bass")
            return { HarmonicVerdict::RISKY, info, "artificial harmonic on the bass " + DASH + " use natural only" };
      if (riskyTouch(iv))
            return { HarmonicVerdict::RISKY, info, QString("touch %1 ").arg(tn->second) + DASH + " seldom used, risky" };
      int top = highestStop(in.name);
      if (top >= 0 && stopped > top)
            return { HarmonicVerdict::RISKY, info, "stopped above " + sp.name(top) + " " + DASH + " insecure, may not speak" };
      return { HarmonicVerdict::OK, info, QString() };
      }

// an open string and a diamond on that same string: a natural harmonic with its string written out (Sevsay pp. 51-52;
// Adler p. 58 prints open G3 + C4 and + D4). False when the note is no open string or the diamond none of its nodes
static bool openAndNode(const StringInstrument& in, int plain, int touched, HarmOne* out)
      {
      const HarmonicTables& all = bowedTables(HARMONIC_TOP);
      for (size_t s = 0; s < in.strings.size(); ++s) {
            const int node = touched - plain;
            int partial = in.strings[s] == plain ? lookupMap(nodesOf(in), node) : 0;
            const bool listed = partial > 0;
            if (in.strings[s] == plain && !listed)
                  partial = lookupMap(all.nodes, node);
            if (!partial)
                  continue;
            HarmOne one;
            one.info = HarmInfo { true, int(s), partial, plain + lookupMap(all.sounds, partial) };
            if (!listed || partial > practicalPartial(in, int(s))) {
                  one.verdict = HarmonicVerdict::RISKY;
                  one.reason = "a node of " + abovePractical(in, partial);
                  }
            else if (node == soloOnlyOf(in)) {
                  one.verdict = HarmonicVerdict::RISKY;
                  one.reason = QString("2/5 node ") + DASH + " solo and chamber only";
                  }
            *out = one;
            return true;
            }
      return false;
      }

// S7: an ordinary note on one string and a natural harmonic's diamond on the next, a double stop of the two. Each on a
// string of its own, the strings neighbours (Adler p. 11); a stopped note and the node must lie within the hand's reach
// (reachAt), an open string costs nothing. False when no pair of strings gives it
static bool stopAndNode(const StringInstrument& in, int plain, int touched, HarmOne* out)
      {
      bool found = false;
      const int n = int(in.strings.size());
      const HarmonicTables& all = bowedTables(HARMONIC_TOP);
      auto worse = [](HarmonicVerdict v) { return int(v); };
      for (int p = 0; p < n; ++p) {
            const int stop = plain - in.strings[p];
            if (stop < 0)
                  continue;
            for (int s : { p - 1, p + 1 }) {
                  if (s < 0 || s >= n)
                        continue;
                  const int node = touched - in.strings[s];
                  int partial = lookupMap(nodesOf(in), node);
                  HarmOne one;
                  if (!partial) {
                        partial = lookupMap(all.nodes, node);
                        one.verdict = HarmonicVerdict::RISKY;
                        one.reason = "a node of " + abovePractical(in, partial);
                        }
                  else if (partial > practicalPartial(in, s)) {
                        one.verdict = HarmonicVerdict::RISKY;
                        one.reason = "a node of " + abovePractical(in, partial);
                        }
                  else if (node == soloOnlyOf(in)) {
                        one.verdict = HarmonicVerdict::RISKY;
                        one.reason = QString("2/5 node ") + DASH + " solo and chamber only";
                        }
                  if (!partial)
                        continue;
                  if (stop > 0) {
                        const double allow = reachAt(in, std::min(stop, node));
                        if (std::abs(stop - node) > allow) {
                              one.verdict = HarmonicVerdict::RISKY;
                              one.reason = QString("stretch %1 st, max %2 here").arg(std::abs(stop - node)).arg(fmtReach(allow));
                              }
                        else if (in.requireOpenString && one.verdict == HarmonicVerdict::OK) {
                              one.verdict = HarmonicVerdict::RISKY;
                              one.reason = "no open string";
                              }
                        }
                  one.info = HarmInfo { true, s, partial, in.strings[s] + lookupMap(all.sounds, partial) };
                  if (!found || worse(one.verdict) < worse(out->verdict)) {
                        *out = one;
                        found = true;
                        }
                  }
            }
      return found;
      }

static QString describeNatural(const HarmOne& r, int pitch, const Spelling& sp)
      {
      if (!r.info.valid || r.info.string < 0)
            return sp.name(pitch) + " (" + DASH + ")";
      return sp.name(pitch) + QString(" (%1) partial %2 ").arg(roman(r.info.string)).arg(r.info.partial)
             + ARROW + " sounds " + sp.name(r.info.sounds);
      }

static QString describeArtificial(const HarmOne& r, int stopped, int touched, const Spelling& sp)
      {
      QString s = "stop " + sp.name(stopped) + " + touch " + sp.name(touched);
      if (r.info.valid)
            s += " " + ARROW + " sounds " + sp.name(r.info.sounds);
      return s;
      }

static HarmonicResult classifyOn(const StringInstrument& in, const std::vector<HarmonicNote>& written, const Spelling& sp)
      {
      // a circle over a note at an open string's pitch (the tuning in force) that no natural harmonic sounds is the
      // open-string sign, which looks the same: an open string, not a harmonic (with diamonds the circle is read as before)
      bool anyDiamond = false;
      for (const HarmonicNote& n : written)
            anyDiamond |= n.diamond;
      std::vector<HarmonicNote> list;
      for (const HarmonicNote& n : written) {
            bool open = std::find(in.strings.begin(), in.strings.end(), n.pitch) != in.strings.end();
            if (!anyDiamond && n.circle && open && naturalAtSounding(in, n.pitch).verdict == HarmonicVerdict::IMPOSSIBLE)
                  continue;
            list.push_back(n);
            }
      std::vector<HarmonicNote> diamonds, plain;
      int circles = 0;
      for (const HarmonicNote& n : list) {
            if (n.diamond)
                  diamonds.push_back(n);
            else
                  plain.push_back(n);
            if (n.circle)
                  circles++;
            }
      HarmonicResult res;
      if (diamonds.empty() && !circles)
            return res;                                     // an ordinary chord
      res.harmonic = true;

      // a stopped note and a diamond a touch interval above: an artificial harmonic
      if (diamonds.size() == 1 && plain.size() == 1) {
            int st = plain[0].pitch, to = diamonds[0].pitch;
            HarmOne own;
            const bool hasOwn = !in.fretted && openAndNode(in, st, to, &own);
            auto takeOwn = [&]() {
                  res.verdict = own.verdict;
                  res.reason = own.reason;
                  res.detail = "open " + sp.name(st) + ", touch " + describeNatural(own, to, sp);
                  };
            if (hasOwn && own.verdict == HarmonicVerdict::OK) {
                  takeOwn();
                  return res;
                  }
            if (!in.fretted && !TOUCH_NAME.count(to - st)) {
                  // no artificial touch: a note and a natural harmonic on neighbouring strings, an octave touch, or unread.
                  // Red only when a note lies below the lowest string, or nothing but an octave touch out of reach is left
                  res.detail = describeArtificial(HarmOne(), st, to, sp);
                  HarmOne two;
                  double allow = 0;
                  if (std::min(st, to) < in.strings.back()) {
                        res.verdict = HarmonicVerdict::IMPOSSIBLE;
                        res.reason = "below the lowest string";
                        }
                  else if (hasOwn && !(stopAndNode(in, st, to, &two) && two.verdict == HarmonicVerdict::OK))
                        takeOwn();
                  else if (stopAndNode(in, st, to, &two) && (two.verdict == HarmonicVerdict::OK || to - st != 12 || !octaveTouchReach(in, st, &allow))) {
                        res.verdict = two.verdict;
                        res.reason = two.reason;
                        res.detail = sp.name(st) + " + " + describeNatural(two, to, sp);
                        }
                  else {
                        res.verdict = HarmonicVerdict::RISKY;
                        if (to - st == 12) {
                              HarmOne octave { HarmonicVerdict::RISKY, HarmInfo { true, -1, 2, st + SOUNDS.at(2) }, QString() };
                              if (octaveTouchReach(in, st, &allow))
                                    res.reason = "an octave touch: only far up the string (Sevsay p. 55)";
                              else {
                                    res.verdict = HarmonicVerdict::IMPOSSIBLE;
                                    res.reason = QString("an octave touch, 12 st: the hand reaches %1 there; only far up the string (Sevsay p. 55)")
                                                 .arg(fmtReach(allow));
                                    }
                              res.detail = describeArtificial(octave, st, to, sp);
                              }
                        else
                              res.reason = QString("touch %1 st above the stop is not one of the usual touches (m3, M3, P4, 5th), and no natural "
                                                   "node lies on a neighbouring string").arg(to - st);
                        }
                  return res;
                  }
            if (to > st && (!in.fretted || lookupMap(GUITAR_TOUCH, to - st))) {
                  HarmOne a = artificial(in, st, to, sp);
                  if (hasOwn && a.verdict != HarmonicVerdict::OK) {
                        takeOwn();
                        return res;
                        }
                  res.verdict = a.verdict;
                  res.reason = a.reason;
                  res.detail = describeArtificial(a, st, to, sp);
                  return res;
                  }
            }

      // diamonds only: one natural harmonic per note at its node, the worst reported (the strings
      // they need are not checked against each other: naturalAtNode takes the first that fits)
      // circles only: each note at its sounding pitch
      if (plain.empty() || diamonds.empty()) {
            bool atNode = !diamonds.empty();
            const std::vector<HarmonicNote>& notes = atNode ? diamonds : list;
            QStringList parts;
            for (const HarmonicNote& n : notes) {
                  HarmOne r = atNode ? naturalAtNode(in, n.pitch, sp) : naturalAtSounding(in, n.pitch);
                  if (!atNode && !in.fretted && r.verdict == HarmonicVerdict::IMPOSSIBLE)
                        r = circleOtherwise(in, n.pitch, sp);
                  parts << describeNatural(r, n.pitch, sp);
                  if (int(r.verdict) > int(res.verdict)) {
                        res.verdict = r.verdict;
                        res.reason = r.reason;
                        }
                  }
            res.detail = parts.join(" + ");
            return res;
            }

      // anything else (several diamonds with stopped notes, diamonds mixed with circles): not
      // read, and not called impossible either
      res.verdict = HarmonicVerdict::RISKY;
      res.reason = "unrecognised harmonic notation";
      res.detail = QString("%1 notes").arg(list.size());
      return res;
      }

// what no harmonic on this bass gives, one with an extension or a fifth string may (S3b): never better than dark yellow
HarmonicResult classifyHarmonic(const StringInstrument& in, const std::vector<HarmonicNote>& written, const Spelling& sp)
      {
      HarmonicResult res = classifyOn(in, written, sp);
      // a note under the lowest string may be another bass's open string (C1 + diamond F1): then only its own harmonic is wanted
      bool below = false;
      for (const HarmonicNote& n : written)
            below |= !n.diamond && !n.circle && !in.strings.empty() && n.pitch < in.strings.back();
      if (res.verdict != HarmonicVerdict::IMPOSSIBLE && !(below && res.verdict == HarmonicVerdict::RISKY))
            return res;
      const bool impossible = res.verdict == HarmonicVerdict::IMPOSSIBLE;
      bool named = false;
      for (const BassSetup& b : bassSetups(in)) {
            HarmonicResult r = classifyOn(b.in, written, sp);
            if (!r.harmonic || (!impossible && r.verdict != HarmonicVerdict::OK))
                  continue;
            if (r.verdict == HarmonicVerdict::IMPOSSIBLE) {
                  // its lower string makes a 5th touch possible by pitch: name the reach there, not only this bass's reason
                  if (!named && r.reason.contains("7 st") && !res.reason.contains("7 st")) {
                        res.reason = r.reason + ", even on " + b.needs;
                        named = true;
                        }
                  continue;
                  }
            r.verdict = HarmonicVerdict::RISKY;
            r.reason = (r.reason.isEmpty() ? QString() : r.reason + "; ") + "needs " + b.needs;
            return r;
            }
      return res;
      }

std::vector<HarmonicOption> naturalOptions(const StringInstrument& in, int pitch, bool atNode)
      {
      std::vector<HarmonicOption> out;
      auto place = [](int partial, int off) { return int(jsRound(partial * (1 - std::pow(2.0, -off / 12.0)))); };
      for (size_t i = 0; i < in.strings.size(); ++i) {
            int open = in.strings[i];
            if (atNode) {
                  int p = lookupMap(nodesOf(in), pitch - open);
                  if (p) {
                        bool solo = pitch - open == soloOnlyOf(in);
                        out.push_back({ int(i), p, open + lookupMap(soundsOf(in), p), solo, { { pitch, place(p, pitch - open), p, solo } } });
                        }
                  continue;
                  }
            for (const auto& q : soundsOf(in)) {
                  if (open + q.second != pitch)
                        continue;
                  HarmonicOption o { int(i), q.first, pitch, true, {} };
                  for (const auto& n : nodesOf(in))
                        if (n.second == q.first) {
                              o.nodes.push_back({ open + n.first, place(q.first, n.first), q.first, n.first == soloOnlyOf(in) });
                              if (n.first != soloOnlyOf(in))
                                    o.solo = false;
                              }
                  std::sort(o.nodes.begin(), o.nodes.end(), [](const HarmonicNode& a, const HarmonicNode& b) { return a.pitch < b.pitch; });
                  out.push_back(o);
                  }
            }
      return out;
      }

// one line per string: "A string (II): node A5, sounds A6"
static QString describeOptions(const StringInstrument& in, const std::vector<HarmonicOption>& opts, const Spelling& sp)
      {
      QStringList parts;
      for (const HarmonicOption& o : opts) {
            QStringList names;
            for (const HarmonicNode& n : o.nodes)
                  names << sp.name(n.pitch) + (n.pitch - in.strings[o.string] == soloOnlyOf(in) && o.nodes.size() > 1 ? " (solo only)" : "");
            parts << stringName(in, o.string) + QString(" string (%1): node ").arg(roman(o.string)) + names.join(" or ")
                     + ", sounds " + sp.name(o.sounds) + (o.solo ? " (solo only)" : "");
            }
      return parts.join("\n");
      }

QString inspectNatural(const StringInstrument& in, const std::vector<HarmonicNote>& list, const Spelling& sp, bool* atNodeOut)
      {
      size_t diamonds = 0, circles = 0;
      for (const HarmonicNote& n : list) {
            diamonds += n.diamond;
            circles += n.circle;
            }
      bool atNode;
      if (diamonds && diamonds == list.size())
            atNode = true;                  // node notation
      else if (!diamonds && circles)
            atNode = false;                 // sounding notation
      else
            return QString();
      QStringList parts;
      for (const HarmonicNote& n : list) {
            std::vector<HarmonicOption> opts = naturalOptions(in, n.pitch, atNode);
            if (opts.empty())
                  return QString();
            parts << (list.size() > 1 ? sp.name(n.pitch) + ":\n" : QString()) + describeOptions(in, opts, sp);
            }
      if (atNodeOut)
            *atNodeOut = atNode;
      return parts.join("\n");
      }

//---------------------------------------------------------
//   bowing
//---------------------------------------------------------

double BowSource::limit(const QString& tier, double bpm) const
      {
      const std::map<QString, double>& m = fastAbove > 0 && bpm > fastAbove + 1e-9 ? fastTier : perTier;
      auto t = m.find(tier);
      return t == m.end() ? 0.0 : t->second;
      }

BowRules bowRules(const StringInstrument& in)
      {
      // the sources and their wording: playabilityrules.h above BowSource
      static const BowSource SEVSAY = { "Sevsay p. 10", false, { { "pp", 12 }, { "p", 6 }, { "mf", 3 }, { "f", 1 }, { "ff", 0.5 } } };
      static const BowSource WAGNER = { "Wagner p. 30", true, { { "pp", 8 }, { "p", 8 }, { "mf", 8 }, { "f", 4 }, { "ff", 4 } },
                                        72, { { "pp", 16 }, { "p", 16 }, { "mf", 16 }, { "f", 8 }, { "ff", 8 } } };
      static const BowSource FLESCH = { "Flesch p. 64", false, { { "pp", 15 }, { "p", 15 }, { "mf", 15 }, { "f", 15 }, { "ff", 15 } } };
      static const BowSource FORSYTH = { "Forsyth p. 445", false, { { "p", 4 }, { "mf", 4 }, { "f", 4 } } };
      static const BowSource FORSYTH_ONE = { "Forsyth p. 445", false, { { "mf", 4 }, { "f", 4 } } };
      BowRules r;
      if (!in.valid())
            return r;
      if (in.name == "Violin" || in.name == "Viola") {
            r.valid = true;
            r.warn = { &SEVSAY, in.section ? &WAGNER : &FLESCH };
            }
      else if (in.name == "Cello") {
            // G-VC1 (owner 2026-12-22): the violin's own limits as a lenient ceiling, section and single player apart,
            // never red. Every source puts the cello's bow at or below the violin's (Sevsay p. 10 "respectively shorter",
            // Adler p. 20, Wagner p. 30, Del Mar p. 72), so this misses slurs between the true cello limit and the
            // violin's, never warns on one a source calls fine.
            r.valid = true;
            r.warn = { &SEVSAY, in.section ? &WAGNER : &FLESCH };
            r.note = "the violin's limits as a lenient ceiling: the cello's bow is shorter, Sevsay p. 10, Adler p. 20";
            }
      else if (in.name == "Double bass") {
            r.valid = true;
            r.warn = { in.section ? &FORSYTH : &FORSYTH_ONE };
            r.note = in.section ? "break up the bowing or mark \"change bow at will\": Forsyth p. 445, Adler p. 87"
                                : "one player must hide the bow changes, considerable skill: Blatter p. 68";
            }
      return r;
      }

int dynamicVelocity(const QString& text, int elVelocity, int elChange)
      {
      static const QRegularExpression WS("\\s+");
      static const QRegularExpression LETTERS("^[pmfrszn]+$");
      static const QRegularExpression ACCENT("^(s|r)|^fz$|^[mrsz]$");
      static const std::map<QString, int> DYN_VELOCITY = {
            { "pppppp", 1 }, { "ppppp", 5 }, { "pppp", 10 }, { "ppp", 16 }, { "pp", 33 }, { "p", 49 }, { "mp", 64 },
            { "mf", 80 }, { "f", 96 }, { "ff", 112 }, { "fff", 126 }, { "ffff", 127 }, { "fffff", 127 }, { "ffffff", 127 },
            { "fp", 49 }, { "pf", 96 }, { "sfp", 65 }, { "sfpp", 33 } };
      QString t = QString(text).remove(WS).toLower();
      bool letters = LETTERS.match(t).hasMatch();
      if (letters && !t.endsWith('p') && ACCENT.match(t).hasMatch())
            return -1;
      if (letters) {
            auto i = DYN_VELOCITY.find(t);
            if (i != DYN_VELOCITY.end())
                  return i->second;
            }
      if (elVelocity > 0) {
            // a Dynamic with words after its sign, or after "sempre" / "subito"
            static const QRegularExpression SIGN("^\\s*(?:(?:sempre|sub(?:ito|\\.)?)\\s+)?([pmfs]+)(?=[\\s,.;(]|$)");
            auto i = DYN_VELOCITY.find(SIGN.match(text.toLower()).captured(1));
            return i != DYN_VELOCITY.end() ? i->second : elVelocity + elChange;
            }
      return -1;
      }

bool isLoud(double velocity)
      {
      return velocity >= 89;
      }

QString dynamicTier(double v)
      {
      if (v <= 40) return "pp";
      if (v <= 72) return "p";
      if (v <= 88) return "mf";
      if (v <= 104) return "f";
      return "ff";
      }

bool windLevelMatches(WindLevel level, double v)
      {
      switch (level) {
            case WindLevel::ANY:  return true;
            case WindLevel::SOFT: return dynamicTier(v) == "pp";
            case WindLevel::P_MP: return dynamicTier(v) == "p";
            case WindLevel::FFF:  return v >= 126;                         // MuseScore's fff velocity
            }
      return false;
      }

int tierOrder(const QString& tier)
      {
      static const QStringList ORDER = { "pp", "p", "mf", "f", "ff" };
      return ORDER.indexOf(tier);
      }

TremoloResult fingeredTremolo(const StringInstrument& in, int a, int b)
      {
      int low = std::min(a, b), high = std::max(a, b), n = int(in.strings.size());
      TremoloResult res;
      res.interval = high - low;
      if (high == low) {
            res.fine = true;
            return res;
            }
      int acrossLow = -1, acrossHigh = -1;
      for (int s = 0; s < n; ++s) {
            int offLow = low - in.strings[s];
            if (offLow < 0)
                  continue;                   // the lower note is not on string s
            int offHigh = high - in.strings[s];
            if (offLow == 0 || offHigh - offLow <= spanAt(in.span0, offLow) + 1e-9) {
                  res.fine = true;            // both on string s
                  res.lower = res.upper = s;
                  return res;
                  }
            if (s > 0 && high >= in.strings[s - 1]) {     // the upper note on the next higher string
                  int offUp = high - in.strings[s - 1];
                  if (offUp == 0) {
                        res.fine = true;
                        res.lower = s;
                        res.upper = s - 1;
                        return res;
                        }
                  if (acrossLow < 0 && std::abs(offUp - offLow) <= spanAt(in.crossMax, std::min(offLow, offUp)) + 1e-9) {
                        acrossLow = s;
                        acrossHigh = s - 1;
                        }
                  }
            }
      res.verdict = Verdict::OUT_OF_REACH;      // never red: no source gives a maximum (Adler p. 30)
      if (acrossLow >= 0) {
            res.lower = acrossLow;
            res.upper = acrossHigh;
            }
      else
            res.wide = true;
      return res;
      }

QString intervalName(int semitones)
      {
      static const char* const NAMES[13] = { "unison", "minor 2nd", "major 2nd", "minor 3rd", "major 3rd", "perfect 4th",
                                             "tritone", "perfect 5th", "minor 6th", "major 6th", "minor 7th", "major 7th", "octave" };
      return semitones <= 12 ? QString(NAMES[semitones]) : QString("%1 semitones").arg(semitones);
      }

QString fmtSeconds(double x)
      {
      return QString::number(std::floor(x * 10 + 1e-6 + 0.5) / 10, 'g', 12) + " s";
      }

//---------------------------------------------------------
//   texts
//---------------------------------------------------------

int jeteState(const QString& text)
      {
      static const QRegularExpression ON(QString::fromUtf8("(^|[^a-z])(jet[ée]|gettato|ricochet)(?![a-z])"),
                                         QRegularExpression::CaseInsensitiveOption);
      static const QRegularExpression OFF(QString::fromUtf8("(^|[^a-z])(ord(\\.|in)|nat(\\.|ural)|norm(\\.|al)|modo\\s+ordinario|"
                                          "d[ée]tach|legato|spicc|sautill|martel|pizz|col\\s+legno|arco)"),
                                          QRegularExpression::CaseInsensitiveOption);
      if (ON.match(text).hasMatch())
            return 1;
      if (OFF.match(text).hasMatch())
            return 0;
      return -1;
      }

bool freeBowText(const QString& text)
      {
      static const QRegularExpression FREE(QString::fromUtf8(
            "(change|changing)\\s+(the\\s+)?bows?\\s+(at\\s+will|freely|at\\s+discretion|ad\\s*lib)|bows?\\s+changes?\\s+(at\\s+will|freely|ad\\s*lib)|"
            "free\\s+bow(ing)?|bowing\\s+ad\\s*lib|(staggered|stagger)\\s+bow(ing|s)?|bow\\s+at\\s+will"),
            QRegularExpression::CaseInsensitiveOption);
      return FREE.match(text).hasMatch();
      }

int pizzState(const QString& text)
      {
      static const QRegularExpression ON("(^|[^a-z])pizz", QRegularExpression::CaseInsensitiveOption);
      static const QRegularExpression OFF("(^|[^a-z])arco(?![a-z])", QRegularExpression::CaseInsensitiveOption);
      if (ON.match(text).hasMatch())
            return 1;
      if (OFF.match(text).hasMatch())
            return 0;
      return -1;
      }

//---------------------------------------------------------
//   texts
//---------------------------------------------------------

int divState(const QString& text)
      {
      static const QRegularExpression DIV_ON(QString::fromUtf8("\\bdiv(\\.|isi|is[ée]s)?\\b|geteilt|\\bdiv\\s*a\\s*\\d"),
                                             QRegularExpression::CaseInsensitiveOption);
      static const QRegularExpression DIV_OFF(QString::fromUtf8("\\bunis(\\.|on[oi]?)?\\b|\\bnon[\\s-]*div|nicht\\s*geteilt|non\\s+divis[ée]"),
                                              QRegularExpression::CaseInsensitiveOption);
      if (DIV_OFF.match(text).hasMatch())
            return 0;
      if (DIV_ON.match(text).hasMatch())
            return 1;
      return -1;
      }

QString foldName(const QString& name)
      {
      // G-NAME: "Ténors", "TÉNORS" as "tenors" (NFD, the combining marks dropped); "œ" has no decomposition and stays
      const QString d = name.normalized(QString::NormalizationForm_D);
      QString out;
      out.reserve(d.size());
      for (const QChar c : d)
            if (c.category() != QChar::Mark_NonSpacing)
                  out += c;
      return out.toLower();
      }

// the English horn's names, on a folded name (foldName: small letters, no accents)
static const QRegularExpression& englishHornWord()
      {
      static const QRegularExpression NAME("\\b(?:english|engl\\.?|englisch(?:es)?|engelse?|engelskt?)[\\s-]*(?:horns?|hoorn|hr\\.?)(?![a-z])|\\bcors?\\s+anglais\\b|"
                                           "\\bcor(?:n[eio])?\\s+ingles[ei]?\\b");
      return NAME;
      }

bool englishHornName(const QString& name)
      {
      const QString n = foldName(name);
      return englishHornWord().match(n).hasMatch() && !n.contains("oboe") && !n.contains("hautbois") && !n.contains("hoboe");
      }

bool isChoirName(const QString& name)
      {
      static const QRegularExpression CHOIR(QString::fromUtf8(
            "(^|[^a-z])(sopranos|soprani|mezzos|mezzo-sopranos|altos|alti|contraltos|tenors|tenori|baritones|baritoni|"
            "basses|bassi|choir|chorus|coro|chor|chœur|choeur)([^a-z]|$)"));
      return CHOIR.match(foldName(name)).hasMatch();
      }

// the voice words of a name in the order they first appear, one per voice stem (as voiceWords counts them)
std::vector<VoiceWord> voiceWordList(const QString& name)
      {
      struct Stem { const char* stem; const char* id; int rank; const char* voice; };
      static const Stem STEMS[] = {
            { "sopran", "voice.soprano", 1, "soprano" }, { "mezzo", "voice.mezzo-soprano", 2, "mezzo" },
            { "alt", "voice.alto", 3, "alto" }, { "contralt", "voice.alto", 3, "alto" },
            { "tenor", "voice.tenor", 4, "tenor" }, { "barit", "voice.baritone", 5, "baritone" },
            { "bass", "voice.bass", 6, "bass" } };
      QString low = foldName(name);
      low.replace(QRegularExpression("mezzo[\\s-]*sopran"), "mezzo");     // one voice
      std::vector<VoiceWord> out;
      for (const Stem& w : STEMS) {
            QRegularExpressionMatch m = QRegularExpression(QString("(^|[^a-z])") + w.stem + "[a-z]*").match(low);
            if (m.hasMatch())
                  out.push_back({ m.capturedStart(0) + m.capturedLength(1), w.id, w.rank, w.voice });
            }
      std::stable_sort(out.begin(), out.end(), [](const VoiceWord& a, const VoiceWord& b) { return a.pos < b.pos; });
      return out;
      }

int voiceWords(const QString& name)
      {
      return int(voiceWordList(name).size());
      }

bool pairVoices(const QString& rawName, const QString& id, VoiceWord* upper, VoiceWord* lower)
      {
      if (!id.startsWith("voice."))
            return false;
      std::vector<VoiceWord> w = voiceWordList(rawName);
      if (w.size() != 2)
            return false;
      const bool female0 = w[0].rank <= 3, female1 = w[1].rank <= 3;
      if (female0 != female1 || w[0].rank > w[1].rank)
            return false;           // "Sopranos/Tenors" (one line for both, Blatter p. 383), "Altos/Sopranos"
      if (upper)
            *upper = w[0];
      if (lower)
            *lower = w[1];
      return true;
      }

int recorderSize(const QString& instrumentId, const QString& name)
      {
      for (int i = 0; i < int(sizeof(REC_RANGES) / sizeof(REC_RANGES[0])); ++i)
            if (instrumentId == REC_RANGES[i].id)
                  return i;
      if (!instrumentId.isEmpty() && instrumentId != REC_GENERIC_ID)
            return REC_SIZE_NONE;
      const QString low = foldName(name);
      static const QRegularExpression FAMILY(QString::fromUtf8(
            "recorder|blockflote|blockfloete|flute\\s+a\\s+bec|flute\\s+douce|flauto\\s+dolce|flauto\\s+a\\s+becco|flauta\\s+dulce"));
      // the generic recorder id needs no family word ("Alto Rec."; sweep 2026-12-23); no id does (a bare "Alto" is a singer)
      if (instrumentId != REC_GENERIC_ID && !FAMILY.match(low).hasMatch())
            return REC_SIZE_NONE;
      // the size words, the most specific first (a word start, German compounds included: "Altblockflöte")
      static const std::vector<std::pair<const char*, int>> WORDS = {
            { "garklein", REC_SIZE_NONE }, { "sopranino", 0 },
            { "contrabass|kontrabass|contrebasse|contrabbasso|contrabajo", 6 },
            { "great\\s*bass|grossbass|gro\xc3\x9f" "bass|grand\\s+basse|grand\\s+basso|gran\\s+baja", 5 },
            { "bass|ba\xc3\x9f|basse|basso|baja", 4 }, { "tenor", 3 }, { "alt|contralto|treble", 2 },
            { "sopran|descant", 1 } };
      for (const auto& w : WORDS)
            if (QRegularExpression(QString("(^|[^a-z])(") + QString::fromUtf8(w.first) + ")").match(low).hasMatch())
                  return w.second;
      return REC_SIZE_GENERIC;
      }

bool isMultiPartName(const QString& rawName)
      {
      static const QRegularExpression SPLIT("[/&+,\\n\\r\\x{2028}]| and | und | et ");
      static const QRegularExpression PART_WORD("(^|[^a-z])(sopran|mezzo|alt|contralt|tenor|barit|bass|lead|bari)");
      int parts = 0;
      for (const QString& piece : foldName(rawName).split(SPLIT))
            if (PART_WORD.match(piece).hasMatch())
                  ++parts;
      return parts >= 2;
      }

int nonDivState(const QString& text)
      {
      static const QRegularExpression NON(QString::fromUtf8("\\bnon[\\s-]*div|nicht\\s*geteilt|non\\s+divis[ée]"),
                                          QRegularExpression::CaseInsensitiveOption);
      if (NON.match(text).hasMatch())
            return 1;
      return divState(text) >= 0 ? 0 : -1;       // div. or unis.: the non div. passage is over
      }

QString plainText(const QString& xmlText)
      {
      static const QRegularExpression SYM("<sym>dynamic(\\w+)</sym>");
      static const QRegularExpression TAG("<[^>]*>");
      static const std::map<QString, QString> LETTER = { { "Piano", "p" }, { "Mezzo", "m" }, { "Forte", "f" },
            { "Rinforzando", "r" }, { "Sforzando", "s" }, { "Z", "z" }, { "Niente", "n" } };
      QString out;
      int at = 0;
      auto it = SYM.globalMatch(xmlText);
      while (it.hasNext()) {
            QRegularExpressionMatch m = it.next();
            out += xmlText.mid(at, m.capturedStart() - at);
            auto l = LETTER.find(m.captured(1));
            if (l != LETTER.end())
                  out += l->second;
            at = m.capturedEnd();
            }
      out += xmlText.mid(at);
      out.remove(TAG);
      // the XML entities MuseScore keeps in its text ("Sopranos &amp; Altos"); &amp; last, so "&amp;lt;" stays "&lt;"
      return out.replace("&lt;", "<").replace("&gt;", ">").replace("&quot;", "\"").replace("&apos;", "'").replace("&amp;", "&");
      }

//---------------------------------------------------------
//   H1 / H2 harp
//---------------------------------------------------------

// natural pitch classes of C D E F G A B
static const int LETTER_PC[7] = { 0, 2, 4, 5, 7, 9, 11 };

HarpNote harpNote(int tpc, int pitch)
      {
      HarpNote n;
      // tpc: F C G D A E B, then the same with sharps…; tpc 14 is C (tpcName's layout)
      static const int FIFTHS_LETTER[7] = { 3, 0, 4, 1, 5, 2, 6 };      // F C G D A E B
      n.letter = FIFTHS_LETTER[(((tpc + 1) % 7) + 7) % 7];
      n.alter = floorDiv(tpc + 1, 7) - 2;
      n.octave = floorDiv(pitch - n.alter, 12) - 1;
      return n;
      }

int harpStringIndex(const HarpNote& n)
      {
      return (n.octave - 1) * 7 + n.letter;
      }

bool harpHasString(const HarpNote& n)
      {
      // C1 (index 0) to G7 (6 × 7 + 4 = 46): 47 strings
      int i = harpStringIndex(n);
      return i >= 0 && i <= 46;
      }

bool harpHandTuned(const HarpNote& n)
      {
      return n.octave == 1 && (n.letter == 0 || n.letter == 1);
      }

bool harpLowestOctave(const HarpNote& n)
      {
      return n.octave == 1;
      }

const int HARP_PEDAL_ORDER[7] = { 1, 0, 6, 2, 3, 4, 5 };    // D C B | E F G A

bool harpLeftFoot(int letter)
      {
      return letter == 1 || letter == 0 || letter == 6;
      }

int keyAlter(int fifths, int letter)
      {
      static const int SHARPS[7] = { 3, 0, 4, 1, 5, 2, 6 };     // F C G D A E B
      static const int FLATS[7] = { 6, 2, 5, 1, 4, 0, 3 };      // B E A D G C F
      for (int i = 0; i < std::min(7, std::abs(fifths)); ++i)
            if ((fifths > 0 ? SHARPS[i] : FLATS[i]) == letter)
                  return fifths > 0 ? 1 : -1;
      return 0;
      }

QString letterName(int letter, int alter)
      {
      QString s = QString("CDEFGAB").at(letter);
      for (int i = 0; i < std::abs(alter); ++i)
            s += alter > 0 ? "#" : "b";
      return s;
      }

// the neighbouring letter that reaches the same pitch class with a single accidental at most
QString harpEnharmonic(int letter, int alter)
      {
      if (std::abs(alter) > 1)
            return QString();
      int target = pc(LETTER_PC[letter] + alter);
      for (int d : { -1, 1 }) {
            int l = (letter + d + 7) % 7;
            for (int a = -1; a <= 1; ++a)
                  if (pc(LETTER_PC[l] + a) == target)
                        return letterName(l, a);
            }
      return QString();
      }

QString harpNoteName(const HarpNote& n)
      {
      return letterName(n.letter, n.alter) + QString::number(n.octave);
      }

// every way a harp plays a pitch: a letter, one of its three settings, a string
static std::vector<HarpNote> harpSpellings(int pitch)
      {
      std::vector<HarpNote> out;
      for (int alter : { 0, -1, 1 })
            for (int l = 0; l < 7; ++l) {
                  if (pc(LETTER_PC[l] + alter) != pc(pitch))
                        continue;
                  HarpNote n;
                  n.letter = l;
                  n.alter = alter;
                  n.octave = floorDiv(pitch - alter, 12) - 1;
                  if (harpHasString(n))
                        out.push_back(n);
                  }
      return out;
      }

static int harpPitch(const HarpNote& n)
      {
      return (n.octave + 1) * 12 + LETTER_PC[n.letter] + n.alter;
      }

HarpNote harpResolve(const HarpNote& n)
      {
      if (std::abs(n.alter) <= 1 && harpHasString(n))
            return n;
      const std::vector<HarpNote> s = harpSpellings(harpPitch(n));
      for (const HarpNote& x : s)               // a natural, else a sharp for a sharp, a flat for a flat
            if (x.alter * n.alter >= 0)
                  return x;
      return s.empty() ? n : s.front();
      }

bool harpRespell(const std::vector<HarpNote>& notes, std::vector<HarpNote>* out)
      {
      std::vector<HarpSounding> all;
      for (const HarpNote& n : notes)
            all.push_back({ n, 0, 0, false });
      return harpRespellOver(all, out) == HarpRespelling::FOUND;
      }

HarpRespelling harpRespellOver(const std::vector<HarpSounding>& notes, std::vector<HarpNote>* out)
      {
      static const int UNSET = 99;
      static const int STEPS = 200000;          // a guard on the time only: a search cut short says so
      std::vector<std::vector<HarpNote>> ways;
      int last = 0;
      for (const HarpSounding& s : notes) {
            // the note as it is first, so that the first solution with the fewest changes keeps what it can
            std::vector<HarpNote> w { s.note };
            if (!s.keep)
                  for (const HarpNote& o : harpSpellings(harpPitch(s.note)))
                        if (o.letter != s.note.letter)
                              w.push_back(o);
            ways.push_back(w);
            last = std::max(last, s.to);
            }
      std::vector<std::array<int, 9>> setting(last + 1);          // per moment: each pedal, the C1 and D1 strings
      for (auto& s : setting)
            s.fill(UNSET);
      std::vector<HarpNote> now(notes.size());
      int best = -1, steps = 0;
      std::function<void(size_t, int)> place = [&](size_t i, int changed) {      // changed: the cost so far
            if ((best >= 0 && changed >= best) || ++steps > STEPS)
                  return;
            if (i == notes.size()) {
                  best = changed;
                  *out = now;
                  return;
                  }
            for (const HarpNote& w : ways[i]) {
                  const int g = harpHandTuned(w) ? 7 + w.letter : w.letter;
                  bool fits = true;
                  for (int k = notes[i].from; k <= notes[i].to && fits; ++k)
                        fits = setting[k][g] == UNSET || setting[k][g] == w.alter;
                  if (!fits)
                        continue;
                  std::vector<int> had;
                  for (int k = notes[i].from; k <= notes[i].to; ++k) {
                        had.push_back(setting[k][g]);
                        setting[k][g] = w.alter;
                        }
                  now[i] = w;
                  // a respelled note counts most, then the accidentals of the respelled ones (Cb4 as B3, not C5 as B#4)
                  place(i + 1, changed + (w.letter != notes[i].note.letter ? 100 + std::abs(w.alter) : 0));
                  for (int k = notes[i].from; k <= notes[i].to; ++k)
                        setting[k][g] = had[k - notes[i].from];
                  }
            };
      place(0, 0);
      return best >= 0 ? HarpRespelling::FOUND : steps > STEPS ? HarpRespelling::UNDECIDED : HarpRespelling::NONE;
      }

//---------------------------------------------------------
//   P1 timpani
//---------------------------------------------------------

std::vector<TimpaniDrum> timpaniDrums(bool fifth)
      {
      // 32″ D2–A2, 29″ F2–C3, 26″ Bb2–F3, 23″ D3–A3, the 20″ piccolo F3–C4
      std::vector<TimpaniDrum> d = {
            { "32″", 38, 45 }, { "29″", 41, 48 }, { "26″", 46, 53 }, { "23″", 50, 57 } };
      if (fifth)
            d.push_back({ "20″", 53, 60 });
      return d;
      }

bool timpaniFifthDrum(const QString& text)
      {
      static const QRegularExpression FIFTH("\\b(5|five)\\s*(drums|timp)|piccol[oa]\\s+timp|timpan[oi]\\s+piccol",
                                            QRegularExpression::CaseInsensitiveOption);
      return FIFTH.match(text).hasMatch();
      }

TimpaniPlan planTimpani(const std::vector<TimpaniMoment>& moments, bool fifth)
      {
      const std::vector<TimpaniDrum> drums = timpaniDrums(fifth);
      const int nd = int(drums.size());
      std::vector<int> tuned(nd, -1);
      std::vector<double> lastEnd(nd, -1e9);
      TimpaniPlan plan;
      typedef TimpaniNotePlan::Problem P;
      for (size_t m = 0; m < moments.size(); ++m) {
            const TimpaniMoment& mo = moments[m];
            std::vector<TimpaniNotePlan> out;
            for (int p : mo.pitches) {
                  TimpaniNotePlan np;
                  np.pitch = p;
                  out.push_back(np);
                  }
            const double eps = 1e-9;
            if (int(mo.pitches.size()) > nd) {
                  for (auto& np : out)
                        np.problem = P::TOO_MANY;
                  }
            else {
                  std::vector<bool> used(nd, false);
                  auto holds = [&](int d, int p) { return drums[d].lo <= p && p <= drums[d].hi; };
                  auto rangeCount = [&](int p) { int c = 0; for (int d = 0; d < nd; ++d) c += holds(d, p); return c; };
                  // a drum already at the pitch
                  for (auto& np : out) {
                        if (!rangeCount(np.pitch)) {
                              np.problem = np.pitch < TIMPANI_LOWEST ? P::RANGE : np.pitch > TIMPANI_HIGHEST ? P::ABOVE
                                           : np.pitch < drums.front().lo ? P::LOW : P::PICCOLO;
                              continue;
                              }
                        for (int d = 0; d < nd; ++d)
                              if (!used[d] && tuned[d] == np.pitch) {
                                    np.drum = d;
                                    used[d] = true;
                                    break;
                                    }
                        }
                  // the rest, the pitches with fewer drums first
                  std::vector<int> order;
                  for (int i = 0; i < int(out.size()); ++i)
                        if (out[i].drum < 0 && out[i].problem == P::NONE)
                              order.push_back(i);
                  std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return rangeCount(out[a].pitch) < rangeCount(out[b].pitch); });
                  // the pitches still to come within TIMPANI_RETUNE_SECONDS (this moment's unplaced ones and the later
                  // moments'): a drum choice that leaves them a drum each with no retune is preferred
                  std::vector<int> ahead;
                  for (size_t k = m + 1; k < moments.size() && moments[k].start < mo.start + TIMPANI_RETUNE_SECONDS - eps; ++k)
                        for (int p : moments[k].pitches)
                              if (rangeCount(p) && std::find(ahead.begin(), ahead.end(), p) == ahead.end())
                                    ahead.push_back(p);
                  // after np goes to drum d: can every pitch to come (not np, not already on a drum) get a drum of its
                  // own that is unused at this moment and either untuned, or tuned to a pitch not to come and free
                  // to retune (its last note TIMPANI_RETUNE_SECONDS ago)? A small bipartite matching.
                  auto fitsAhead = [&](int i, int d) {
                        std::vector<int> pitchOn(tuned);
                        for (size_t k = 0; k < out.size(); ++k)
                              if (out[k].drum >= 0)
                                    pitchOn[out[k].drum] = out[k].pitch;
                        pitchOn[d] = out[i].pitch;
                        std::vector<int> want = ahead;
                        for (size_t k = 0; k < out.size(); ++k)
                              if (int(k) != i && out[k].drum < 0 && out[k].problem == P::NONE
                                 && std::find(want.begin(), want.end(), out[k].pitch) == want.end())
                                    want.push_back(out[k].pitch);
                        auto needed = [&](int p) { return std::find(want.begin(), want.end(), p) != want.end(); };
                        std::vector<int> open;              // drums the pitches to come may take
                        for (int e = 0; e < nd; ++e) {
                              bool now = e == d || used[e];
                              bool free = pitchOn[e] < 0 || (!needed(pitchOn[e]) && mo.start - lastEnd[e] + eps >= TIMPANI_RETUNE_SECONDS);
                              if (!now && free)
                                    open.push_back(e);
                              }
                        std::vector<int> rest;
                        for (int p : want)
                              if (std::find(pitchOn.begin(), pitchOn.end(), p) == pitchOn.end())
                                    rest.push_back(p);
                        if (rest.size() > open.size())
                              return false;
                        std::vector<int> owner(nd, -1);     // drum -> index in rest
                        std::function<bool(int, std::vector<bool>&)> augment = [&](int r, std::vector<bool>& seen) {
                              for (int e : open)
                                    if (!seen[e] && holds(e, rest[r])) {
                                          seen[e] = true;
                                          if (owner[e] < 0 || augment(owner[e], seen)) {
                                                owner[e] = r;
                                                return true;
                                                }
                                          }
                              return false;
                              };
                        for (int r = 0; r < int(rest.size()); ++r) {
                              std::vector<bool> seen(nd, false);
                              if (!augment(r, seen))
                                    return false;
                              }
                        return true;
                        };
                  for (int i : order) {
                        TimpaniNotePlan& np = out[i];
                        int best = -1;
                        auto key = [&](int d) {
                              double secs = tuned[d] < 0 ? 1e9 : mo.start - lastEnd[d];
                              return std::make_tuple(secs + eps >= TIMPANI_RETUNE_SECONDS ? 0 : 1, fitsAhead(i, d) ? 0 : 1,
                                                     tuned[d] < 0 ? 0 : 1, std::fabs(np.pitch - drums[d].middle()), d);
                              };
                        for (int d = 0; d < nd; ++d) {
                              if (used[d] || !holds(d, np.pitch) || (tuned[d] >= 0 && lastEnd[d] > mo.start + eps))
                                    continue;
                              if (best < 0 || key(d) < key(best))
                                    best = d;
                              }
                        if (best < 0) {
                              np.problem = P::NO_DRUM;
                              continue;
                              }
                        np.drum = best;
                        used[best] = true;
                        if (tuned[best] >= 0) {
                              np.from = tuned[best];
                              np.seconds = mo.start - lastEnd[best];
                              if (np.seconds + eps < TIMPANI_RETUNE_SECONDS)
                                    np.problem = P::RETUNE;
                              }
                        }
                  // a pitch without a drum: every assignment of this moment's pitches to different drums
                  if (std::any_of(out.begin(), out.end(), [](const TimpaniNotePlan& n) { return n.problem == P::NO_DRUM; })) {
                        std::vector<int> pick(out.size(), -1), bestPick;
                        std::vector<bool> taken(nd, false);
                        typedef std::tuple<int, int, int, double> Cost;   // unplaced, retunes under 15 s, retunes, distance
                        Cost bestCost;
                        std::function<void(size_t, Cost)> place = [&](size_t i, Cost c) {
                              if (i == out.size()) {
                                    if (bestPick.empty() || c < bestCost) {
                                          bestPick = pick;
                                          bestCost = c;
                                          }
                                    return;
                                    }
                              if (!rangeCount(out[i].pitch)) {
                                    place(i + 1, c);
                                    return;
                                    }
                              for (int d = 0; d < nd; ++d) {
                                    if (taken[d] || !holds(d, out[i].pitch))
                                          continue;
                                    const bool retune = tuned[d] >= 0 && tuned[d] != out[i].pitch;
                                    const bool fast = retune && mo.start - lastEnd[d] + eps < TIMPANI_RETUNE_SECONDS;
                                    taken[d] = true;
                                    pick[i] = d;
                                    place(i + 1, Cost(std::get<0>(c), std::get<1>(c) + fast, std::get<2>(c) + retune,
                                                      std::get<3>(c) + std::fabs(out[i].pitch - drums[d].middle())));
                                    pick[i] = -1;
                                    taken[d] = false;
                                    }
                              place(i + 1, Cost(std::get<0>(c) + 1, std::get<1>(c), std::get<2>(c), std::get<3>(c)));
                              };
                        place(0, Cost(0, 0, 0, 0.0));
                        for (size_t i = 0; i < out.size(); ++i) {
                              TimpaniNotePlan& np = out[i];
                              if (!rangeCount(np.pitch))
                                    continue;
                              const int d = bestPick[i];
                              np = TimpaniNotePlan();
                              np.pitch = mo.pitches[i];
                              np.drum = d;
                              if (d < 0)
                                    np.problem = P::NO_DRUM;
                              else if (tuned[d] >= 0 && tuned[d] != np.pitch) {
                                    np.from = tuned[d];
                                    np.seconds = std::max(0.0, mo.start - lastEnd[d]);
                                    if (np.seconds + eps < TIMPANI_RETUNE_SECONDS)
                                          np.problem = P::RETUNE;
                                    }
                              }
                        }
                  for (size_t k = 0; k < out.size(); ++k)
                        if (out[k].drum >= 0) {
                              int d = out[k].drum;
                              if (tuned[d] != out[k].pitch)
                                    lastEnd[d] = -1e9;
                              tuned[d] = out[k].pitch;
                              lastEnd[d] = std::max(lastEnd[d], mo.ends[k]);
                              }
                  }
            plan.moments.push_back(out);
            plan.tuning.push_back(tuned);
            }
      return plan;
      }

//---------------------------------------------------------
//   instrument families
//---------------------------------------------------------

int handText(const QString& text)
      {
      // English R.H. / L.H., right / left hand; German r.H. / l.H., rechte / linke Hand; Italian m.d. / m.s., (la) mano
      // destra / sinistra; French m.d. / m.g., (la) main droite / gauche. Alone, in brackets, or with a remark in small
      // letters after it ("m.g. très en dehors"; a capital may be a name: "R. H. Smith")
      static const QString L = QString::fromUtf8("^[(\\[]?\\s*(?:");
      static const QString R = QString::fromUtf8(")\\s*[)\\]]?(?:[,:;]?\\s+\\p{Ll}.*|[.:])?$");
      static const QRegularExpression RIGHT(L + "[rR]\\.?\\s?[hH]\\.?|[mM]\\.?\\s?[dD]\\.?|[rR]ight\\s+[hH]and|RIGHT\\s+HAND|[rR]echte\\s+Hand|"
                                            "(?:[lL]a\\s+)?[mM]ano\\s+destra|(?:[lL]a\\s+)?[mM]ain\\s+droite" + R);
      static const QRegularExpression LEFT(L + "[lL]\\.?\\s?[hH]\\.?|[mM]\\.?\\s?[sSgG]\\.?|[lL]eft\\s+[hH]and|LEFT\\s+HAND|[lL]inke\\s+Hand|"
                                           "(?:[lL]a\\s+)?[mM]ano\\s+sinistra|(?:[lL]a\\s+)?[mM]ain\\s+gauche" + R);
      const QString t = text.simplified();
      return RIGHT.match(t).hasMatch() ? 0 : LEFT.match(t).hasMatch() ? 1 : -1;
      }

bool isKeyboard(const QString& id, const QString& name)
      {
      static const QRegularExpression ID("^keyboard\\.(piano|harpsichord|celesta|clavichord|organ|harmonium|virginal)");
      static const QRegularExpression NAME("piano|harpsichord|cembalo|clavecin|celest|clavichord|organ|orgel|harmonium|virginal",
                                           QRegularExpression::CaseInsensitiveOption);
      if (notKeyboardOrganName(name))
            return false;           // a mouth organ, barrel organ, ...: no keyboard
      if (!id.isEmpty())
            return ID.match(id).hasMatch();
      return NAME.match(name).hasMatch();
      }

bool isHarp(const QString& id, const QString& name)
      {
      // the pedal harp: not the Celtic (lever) harp, which has no pedals
      static const QRegularExpression NAME("^\\s*(harp|harpe|arpa|harfe)", QRegularExpression::CaseInsensitiveOption);
      if (!id.isEmpty())
            return id == "pluck.harp";
      return NAME.match(name).hasMatch() && !name.contains("celtic", Qt::CaseInsensitive);
      }

bool isAccordion(const QString& id, const QString& name)
      {
      static const QRegularExpression NAME(QString::fromUtf8("accordion|accord[eé]on|acorde[oó]n|akk?ordeon|fisarmonic|\\bba[yj]an"
                                                             "|аккордеон|баян"),
                                           QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption);
      static const QRegularExpression OTHER("bandone|concertina", QRegularExpression::CaseInsensitiveOption);
      if (id == "keyboard.accordion" || id == "accordion")
            return true;
      if (id == "keyboard.bandoneon" || id == "keyboard.concertina")
            return false;
      return NAME.match(name).hasMatch() && !OTHER.match(name).hasMatch();
      }

bool bassAccordionName(const QString& name)
      {
      static const QRegularExpression BASS(QString::fromUtf8("\\bbass[\\s-]?(accordion|accord[eé]on|akk?ordeon)|bassakkordeon"),
                                           QRegularExpression::CaseInsensitiveOption);
      return BASS.match(name).hasMatch();
      }

int freeBassText(const QString& text)
      {
      static const QRegularExpression STANDARD("stradella|standard[\\s-]?bass|\\b(no|without|ohne)\\s+(free|frei|converter|konverter)"
                                               "|\\bm\\.?\\s?ii\\b|\\bmanual\\s+ii\\b"
                                               "|(free[\\s-]?bass|converter|konverter|m\\.?\\s?iii|melodiebass|einzeltonbass)\\W*(off|aus)\\b",
                                               QRegularExpression::CaseInsensitiveOption);
      static const QRegularExpression FREE("free[\\s-]?bass|[ck]onverter|melodic\\s+bass|\\bm\\.?\\s?iii\\b|\\bmanual\\s+iii\\b"
                                           "|melodiebass|einzelton",
                                           QRegularExpression::CaseInsensitiveOption);
      if (STANDARD.match(text).hasMatch())
            return -1;
      return FREE.match(text).hasMatch() ? 1 : 0;
      }

bool chordSymbolText(const QString& text)
      {
      static const QRegularExpression SYMBOL(QString::fromUtf8("^(?:[A-G](?:#|b|♯|♭)?)?(?:M|m|7|d|dim|maj|min)$"));
      return SYMBOL.match(text.simplified()).hasMatch();
      }

StradellaChord stradellaChord(int mask)
      {
      struct Shape { int bits; StradellaChord kind; };
      static const Shape SHAPES[] = {
            { (1 << 0) | (1 << 4) | (1 << 7), StradellaChord::MAJOR },
            { (1 << 0) | (1 << 3) | (1 << 7), StradellaChord::MINOR },
            { (1 << 0) | (1 << 4) | (1 << 7) | (1 << 10), StradellaChord::DOMINANT7 },
            { (1 << 0) | (1 << 4) | (1 << 10), StradellaChord::DOMINANT7 },           // without the fifth (Blatter p. 297)
            { (1 << 0) | (1 << 3) | (1 << 6) | (1 << 9), StradellaChord::DIMINISHED7 } };
      mask &= 0xfff;
      auto rotate = [](int bits, int root) { return ((bits << root) | (bits >> (12 - root))) & 0xfff; };
      for (int root = 0; root < 12; ++root)
            for (const Shape& sh : SHAPES)
                  if (rotate(sh.bits, root) == mask)
                        return sh.kind;
      // 3 or more pitch classes that one button sounds among others: a subset of its notes (the button sounds them
      // all). Checked dim7 first, so a diminished triad (also a rootless dominant 7th) is read as part of the dim7
      int pcs = 0;
      for (int b = mask; b; b &= b - 1)
            ++pcs;
      if (pcs < ACCORDION_CHORD_MIN_PCS)
            return StradellaChord::NONE;
      static const Shape BUTTONS[] = {
            { (1 << 0) | (1 << 3) | (1 << 6) | (1 << 9), StradellaChord::DIMINISHED7 },
            { (1 << 0) | (1 << 4) | (1 << 7) | (1 << 10), StradellaChord::DOMINANT7 } };
      for (int root = 0; root < 12; ++root)
            for (const Shape& sh : BUTTONS)
                  if ((mask & ~rotate(sh.bits, root)) == 0)
                        return sh.kind;
      return StradellaChord::NONE;
      }

bool isTimpani(const QString& id, const QString& name)
      {
      static const QRegularExpression NAME("timpan|\\btimp\\b|pauken", QRegularExpression::CaseInsensitiveOption);
      if (!id.isEmpty())
            return id == "drum.timpani";
      return NAME.match(name).hasMatch();
      }

//---------------------------------------------------------
//   B4-B6 brass (diagrams-spec-brass.md)
//---------------------------------------------------------

//---------------------------------------------------------
//   the instrument a part's name names, against the one it has
//---------------------------------------------------------

// Families of names, as bits. A name can name several ("Oboe / English Horn")
enum : unsigned {
      N_FLUTE = 1u << 0, N_OBOE = 1u << 1, N_ENGLISH_HORN = 1u << 2, N_CLARINET = 1u << 3, N_BASSOON = 1u << 4, N_SAX = 1u << 5,
      N_RECORDER = 1u << 6, N_HORN = 1u << 7, N_TRUMPET = 1u << 8, N_TROMBONE = 1u << 9, N_TUBA = 1u << 10, N_EUPHONIUM = 1u << 11,
      N_OTHER_WIND = 1u << 12, N_TIMPANI = 1u << 13, N_DRUMS = 1u << 14, N_PERCUSSION = 1u << 15, N_MALLETS = 1u << 16,
      N_HARP = 1u << 17, N_KEYBOARD = 1u << 18, N_ORGAN = 1u << 19, N_ACCORDION = 1u << 20, N_PLUCKED = 1u << 21,
      N_STRINGS = 1u << 22, N_VOICE = 1u << 23,
      // a voice's size, which instruments have too ("Tenor", "Bass"): these alone name a singer or a size
      N_SOPRANO = 1u << 24, N_ALTO = 1u << 25, N_TENOR = 1u << 26, N_BARITONE = 1u << 27, N_BASS = 1u << 28 };
constexpr unsigned N_SIZES = N_SOPRANO | N_ALTO | N_TENOR | N_BARITONE | N_BASS;

// The families a name names, 0 when it says nothing sure. Names in English, French, German, Italian and Spanish mainly, as MuseScore's
// instrument lists have them; on the folded name (small letters, no accents)
static unsigned namedFamilies(const QString& name)
      {
      struct Word { unsigned bits; const char* words; };
      // taken out of the name once found: compound names that hold another instrument's name
      static const Word FIRST[] = {
            { N_RECORDER,    "recorders?\\b|block-?floten?|blokkfl\\w*|block-?flojt\\w*|blokfluit\\w*|flutes?\\s+a\\s+bec|flaut[oi]\\s+dolc[ei]|flauta\\s+dulce" },
            { N_CLARINET,    "\\bbasset\\w*[\\s-]*horns?\\b|\\bcor(?:s|n[oi])?\\s+d[ei]\\s+basset\\w*" },
            { N_TIMPANI,     "\\bkettle\\s*-?drums?" },
            { N_MALLETS,     "\\bsteel\\s*-?(?:drums?|pans?)\\b|\\bglass\\s+harmonica" },
            { N_TROMBONE,    "\\btenor\\w*\\s*-?(?:posaune|trombone)" },
            { N_TUBA | N_EUPHONIUM, "\\btenor\\s*-?tuba" },
            { N_EUPHONIUM | N_HORN | N_TUBA, "\\b(?:bar[iy]ton\\w*|tenor|alto?|bass)\\s*-?horns?\\b|\\bsaxhorns?\\b" },
            { N_TRUMPET | N_EUPHONIUM | N_HORN | N_TUBA, "\\bfl(?:icorn|iscorn)\\w*" },
            { N_ACCORDION,   "trekklavier|accordi?on|accordeon|acordeon|akk?ordeon|akkordion|fisarmonic|bandone|concertina|\\bbajan\\b|\\bbayan\\b" },
            { N_OTHER_WIND,  "\\bmouth\\s*-?organ" } };
      static const Word WORDS[] = {
            { N_FLUTE,       "flut|flaut|\\bflot|floten|floyte|huilu|^piccolos?[\\s\\d.ivx]*$|\\bfife\\b|\\btraverso" },
            { N_OBOE,        "obo[ei]|hautbois|hobo|obue" },
            { N_CLARINET,    "clarinet|klarinet|klarnet|\\bbasset" },
            { N_BASSOON,     "bassoon|\\bbassons?\\b|contrebassons?\\b|\\bbsns?\\b|fagot|\\bdulcian" },
            { N_SAX,         "sax(?!horn)|saks[oa]f|szaxof|sassofon" },
            { N_HORN,        "\\bhorns?\\b|\\bhorner\\b|\\bhrn?s?\\b|\\bcor\\b|\\bcors\\b|\\bcorn[oi]s?\\b|waldhorn|\\btrompas?\\b" },
            { N_TRUMPET,     "trumpet|trompet|\\btromb[ae]\\b|\\btromb(?:etta|ette)\\b|\\bclarin[io]?\\b|\\btr?pts?\\b|\\bcornet|\\bkornett?\\b|"
                             "flugel\\s*-?horn|\\bbugles?\\b" },
            { N_TROMBONE,    "trombo[no]|posaune|\\btbn\\b|sackbut" },
            { N_TUBA,        "tuba(?!ph|f)|tuuba|sousaphon|helicon|bombardon|cimbasso" },
            { N_EUPHONIUM,   "euphoni|eufoni|bombardino" },
            { N_OTHER_WIND,  "ophicle|oficle|\\bserpent\\b|bagpipe|harmonica|didgeridoo|ocarina|\\bkazoos?\\b" },
            { N_TIMPANI,     "timpan|timbal|\\bpauken?\\b|\\btimp\\b" },
            { N_PERCUSSION,  "\\bsnares?\\b|\\b(?:side|bass|tenor|field)\\s*-?drums?\\b|\\btom[\\s-]?toms?\\b|cymbal|\\bpiatt[io]\\b|\\bbecken\\b|"
                             "platillos|\\btriang|\\btam[\\s-]?tams?\\b|\\bgongs?\\b|\\btambour|\\btamb(?:or|ores|orim)\\b|\\btamburin|\\btamburo|castan|"
                             "\\bclaves\\b|\\bmaracas?\\b|\\bguiro\\b|\\bcow-?bells?\\b|\\b(?:wood|temple)\\s*-?blocks?\\b|\\bbongos?\\b|\\bcongas?\\b|\\bcajon\\b|"
                             "\\bgran\\s+cassa|\\bgrancassa|\\bgrosses?[\\s-]caisses?|\\bcaisses?[\\s-]claires?|\\bcaja\\b|\\bbombo\\b|\\bcaixa|\\bbumbo\\b|"
                             "trommel|\\bsleigh\\s*-?bells|\\bwhip\\b|\\bratchet\\b|\\bhi[\\s-]?hats?\\b" },
            { N_MALLETS,     "xylo|xilo|marimb|vibraph|vibraf|glockensp|metalloph|crotales|\\btubular\\s*-?bells|\\bchimes?\\b|\\bcampan|carillon|"
                             "tubaph|tubaf" },
            { N_HARP,        "\\bharps?\\b|\\bharpes?\\b|\\barp[ae]\\b|\\bharfen?\\b|\\bharpa\\b" },
            { N_KEYBOARD,    "\\bpiano|fortepiano|klavier|\\bflugel\\b|harpsi|cembal|clavecin|clavichord|klavichord|celest|\\bkeyboards?\\b|virginal|spinet" },
            { N_ORGAN,       "\\borgans?\\b|\\borgues?\\b|orgeln?\\b|\\borgan[oi]s?\\b|harmonium" },
            { N_PLUCKED,     "guitar|gitar|gitaar|\\bkitara|chitarr|\\bviolao|\\blutes?\\b|\\bluths?\\b|\\blaute|\\bliuto|theorb|tiorba|mandol|banjo|"
                             "ukulel|bouzouk|balala|\\bsitar|\\bkoto\\b|zither|vihuela|dulcimer|\\belectric\\s+bass|\\bbasso\\s+elettrico" },
            { N_STRINGS,     "viol(?!ao|in(?:kulcs|sk))|\\bvlns?\\b|\\bvln|\\bvl\\b|\\bvlas?\\b|\\bvlc\\b|\\bvcl?\\b|\\bgeigen?\\b|bratsch|\\bcell[io]s?\\b|contra-?bass(?:es|i|o)?\\b|"
                             "kontra-?bass(?:e|en)?\\b|contrebasses?\\b|contre\\s+basses?\\b|\\bcontrabaj|\\b(?:double|string)\\s*-?bass|\\bcontrabbass|\\bstrings?\\b|streich|\\barchi\\b" },
            // the names of parts in vocal music, and choirs ("Capelle": Schuetz's and Praetorius's second choir)
            { N_VOICE,       "\\bvoices?\\b(?!\\s*\\d)|\\bvocals?\\b|\\bsingers?\\b|\\bchoirs?\\b|\\bchorus\\b|\\bcoro\\b|\\bchor\\b|\\bch(?:oe|\\x{0153})ur\\b|"
                             "\\bsingstimmen?\\b|\\bgesang\\b|\\bvoce\\b|\\bvoix\\b|\\bcapell[ae]\\b|\\bmezzo-?\\s*sopran|\\bcantus\\b(?!\\s+firmus)|\\bdiscantus\\b|"
                             "\\bsuperius\\b|\\baltus\\b|\\bbassus\\b|\\b(?:quinta|sexta)\\s+vox\\b" } };
      static const std::vector<std::pair<unsigned, QRegularExpression>> FIRST_RE = [] {
            std::vector<std::pair<unsigned, QRegularExpression>> v { { N_ENGLISH_HORN, englishHornWord() } };
            for (const Word& w : FIRST)
                  v.push_back({ w.bits, QRegularExpression(w.words) });
            return v;
            }();
      static const std::vector<std::pair<unsigned, QRegularExpression>> WORDS_RE = [] {
            std::vector<std::pair<unsigned, QRegularExpression>> v;
            for (const Word& w : WORDS)
                  v.push_back({ w.bits, QRegularExpression(w.words) });
            return v;
            }();
      // Japanese, Korean, Chinese: MuseScore's own names for the two instruments the sweep met (foldName would strip kana marks)
      unsigned out = 0;
      static const QRegularExpression TIMPANI_CJK(QString::fromUtf8("ティンパニ|팀파니|定音鼓")), TUBAPHONE_CJK(QString::fromUtf8("テューバフォン|튜바폰|管琴"));
      if (TIMPANI_CJK.match(name).hasMatch())
            out |= N_TIMPANI;
      if (TUBAPHONE_CJK.match(name).hasMatch())
            out |= N_MALLETS;

      // a word in another script this function cannot read: what follows it in Latin letters is not surely the name ("바순, [al]Bsn/Timp")
      static const QRegularExpression OTHER_SCRIPT("(?=\\p{L})[^\\p{Latin}]");
      if (out || OTHER_SCRIPT.match(name).hasMatch())
            return out;

      QString n = foldName(name).simplified();
      for (const auto& w : FIRST_RE)
            if (w.second.match(n).hasMatch()) {
                  out |= w.first;
                  n.replace(w.second, " ");
                  }
      for (const auto& w : WORDS_RE)
            if (w.second.match(n).hasMatch())
                  out |= w.first;
      // percussion in general ("Percussion", "Drums"), when no single drum is named
      static const QRegularExpression DRUMS("percussion|percusion|\\bperc\\b|schlag(?:zeug|werk)|\\bbatter(?:ia|ie)\\b|\\bbateria\\b|\\bdrums?\\b|\\bdrum\\s*-?(?:set|kit)\\b");
      if (!(out & (N_PERCUSSION | N_TIMPANI | N_MALLETS)) && DRUMS.match(n).hasMatch())
            out |= N_DRUMS;
      if (out)
            return out;
      // voice words alone, with numbers and "solo" ("Tenor II", "Soprano solo", "Alto, Tenor"); any other word ("Basso continuo") says nothing sure
      static const std::vector<std::pair<unsigned, QRegularExpression>> SIZE_RE = {
            { N_SOPRANO,  QRegularExpression("\\b(?:sopran(?:o|os|i|e|s)?|sop)\\b") }, { N_ALTO, QRegularExpression("\\b(?:alt(?:o|os|i|s)?|contralt(?:o|os|i))\\b") },
            { N_TENOR,    QRegularExpression("\\btenor(?:e|i|s|es)?\\b") }, { N_BARITONE, QRegularExpression("\\bbar[iy]ton(?:e|o|i|s|es|os)?\\b") },
            { N_BASS,     QRegularExpression("\\b(?:bass(?:o|i|e|es)?|ba\\x{00df})\\b") } };
      for (const auto& w : SIZE_RE)
            if (w.second.match(n).hasMatch()) {
                  out |= w.first;
                  n.replace(w.second, " ");
                  }
      static const QRegularExpression REST("^(?:[\\s\\d.,;:/&+()-]|\\b(?:solo|soli|[ivx]+|and|und|et|e|y)\\b)*$");
      return out && REST.match(n).hasMatch() ? out : 0;
      }

static bool contradicts(const QString& id, const QString& name)
      {
      // the families an instrument id's name may name, and the sizes ("Tenor") its members have. Ids not here have no rules of
      // their own to leave out, or stand for several instruments (strings.group, wind.group)
      struct Known { const char* id; unsigned families; unsigned sizes; };
      static const Known KNOWN[] = {            // the first whose id starts the instrument's
            { "wind.flutes.recorder",       N_RECORDER | N_FLUTE, N_SIZES },
            { "wind.flutes.flute",          N_FLUTE, N_ALTO | N_TENOR | N_BASS },
            { "wind.reed.oboe",             N_OBOE | N_ENGLISH_HORN, 0 },
            { "wind.reed.english-horn",     N_OBOE | N_ENGLISH_HORN, 0 },
            { "wind.reed.clarinet",         N_CLARINET, N_SIZES },
            { "wind.reed.basset-horn",      N_CLARINET, N_SIZES },
            { "wind.reed.bassoon",          N_BASSOON, N_BASS },
            { "wind.reed.contrabassoon",    N_BASSOON, N_BASS },
            { "wind.reed.saxophone",        N_SAX, N_SIZES },
            { "brass.french-horn",          N_HORN, 0 },
            { "brass.trumpet",              N_TRUMPET, N_SOPRANO | N_BASS },
            { "brass.cornet",               N_TRUMPET, N_SOPRANO },
            { "brass.flugelhorn",           N_TRUMPET, N_SOPRANO },
            { "brass.trombone",             N_TROMBONE, N_SIZES },
            { "brass.tuba",                 N_TUBA, N_BASS },
            { "brass.sousaphone",           N_TUBA, N_BASS },
            { "brass.helicon",              N_TUBA, N_BASS },
            { "brass.euphonium",            N_EUPHONIUM | N_TUBA | N_HORN, N_TENOR | N_BARITONE | N_BASS },
            { "brass.baritone-horn",        N_EUPHONIUM | N_TUBA | N_HORN, N_TENOR | N_BARITONE | N_BASS },
            { "drum.timpani",               N_TIMPANI | N_DRUMS, 0 },
            { "pitched-percussion.tubular-bells", N_MALLETS | N_DRUMS, 0 },
            { "pitched-percussion.marimba",      N_MALLETS | N_DRUMS, N_SIZES },
            { "pitched-percussion.vibraphone",   N_MALLETS | N_DRUMS, N_SIZES },
            { "pitched-percussion.xylophone",    N_MALLETS | N_DRUMS, N_SIZES },
            { "pitched-percussion.glockenspiel", N_MALLETS | N_DRUMS, N_SIZES },
            { "pluck.harp",                 N_HARP, 0 },
            { "pluck.",                     N_PLUCKED, N_SIZES },
            { "keyboard.accordion",         N_ACCORDION, N_SIZES },
            { "keyboard.organ",             N_ORGAN | N_KEYBOARD, N_BASS },
            { "keyboard.harmonium",         N_ORGAN | N_KEYBOARD, 0 },
            { "keyboard.piano",             N_KEYBOARD | N_ORGAN, 0 },
            { "keyboard.harpsichord",       N_KEYBOARD | N_ORGAN | N_HARP, 0 },        // "Harp" is written for it too
            { "keyboard.celesta",           N_KEYBOARD | N_ORGAN, 0 },
            { "keyboard.clavichord",        N_KEYBOARD | N_ORGAN, 0 },
            { "keyboard.virginal",          N_KEYBOARD | N_ORGAN, 0 },
            { "strings.violin",             N_STRINGS, N_ALTO | N_TENOR | N_BASS },
            { "strings.viola",              N_STRINGS, N_ALTO | N_TENOR | N_BASS },
            { "strings.cello",              N_STRINGS, N_ALTO | N_TENOR | N_BASS },
            { "strings.contrabass",         N_STRINGS, N_BASS },
            { "voice.",                     N_VOICE | N_OTHER_WIND, N_SIZES } };
      const unsigned named = namedFamilies(name);
      if (!named)
            return false;
      for (const Known& k : KNOWN)
            if (id.startsWith(QLatin1String(k.id)))
                  return (named & N_SIZES) ? (named & N_SIZES & ~k.sizes) != 0 : !(named & k.families);
      return false;
      }

bool nameContradicts(const QString& id, const QString& name)
      {
      // asked for every chord: the answers so far, by id and name
      static thread_local QHash<QString, bool> known;
      const QString key = id + QChar('\n') + name;
      auto i = known.constFind(key);
      if (i != known.constEnd())
            return i.value();
      if (known.size() > 1000)
            known.clear();
      return known[key] = contradicts(id, name);
      }

static const QString SHARP = QString(QChar(0x266F));

bool isTrombone(Brass b)
      {
      return b == Brass::TENOR_TROMBONE || b == Brass::BASS_TROMBONE || b == Brass::ALTO_TROMBONE
             || b == Brass::CONTRABASS_TROMBONE;
      }

QString brassName(Brass b)
      {
      switch (b) {
            case Brass::TENOR_TROMBONE:      return "tenor trombone";
            case Brass::BASS_TROMBONE:       return "bass trombone";
            case Brass::ALTO_TROMBONE:       return "alto trombone";
            case Brass::CONTRABASS_TROMBONE: return "contrabass trombone";
            case Brass::HORN:                return "double horn";
            case Brass::TRUMPET:             return "trumpet";
            case Brass::EUPHONIUM:           return "euphonium";
            case Brass::BARITONE:            return "baritone";
            case Brass::F_TUBA:              return "F tuba";
            case Brass::EB_TUBA:             return QString("E") + QChar(0x266D) + " tuba";
            case Brass::CC_TUBA:             return "CC tuba";
            case Brass::BBB_TUBA:            return QString("BB") + QChar(0x266D) + " tuba";
            default:                         return QString();
            }
      }

// a tuba's key from its name: a word E♭ / Eb / E-flat, F, C / CC, B♭ / BB♭ / Bb; none: BB♭
static Brass tubaKey(const QString& name)
      {
      static const QString L = "(?:^|[\\s(])(?:in\\s+)?";
      static const QString R = "(?=$|[\\s),])";
      static const QRegularExpression EB(L + "e(?:♭|b|-flat|\\s+flat)" + R, QRegularExpression::CaseInsensitiveOption);
      static const QRegularExpression F(L + "f" + R, QRegularExpression::CaseInsensitiveOption);
      static const QRegularExpression C(L + "cc?" + R, QRegularExpression::CaseInsensitiveOption);
      if (EB.match(name).hasMatch())
            return Brass::EB_TUBA;
      if (F.match(name).hasMatch())
            return Brass::F_TUBA;
      if (C.match(name).hasMatch())
            return Brass::CC_TUBA;
      return Brass::BBB_TUBA;
      }

static Brass tromboneByName(const QString& name, Brass dflt)
      {
      QString n = name.toLower();
      if (n.contains("soprano") || n.contains("sackbut"))
            return Brass::NONE;
      if (n.contains("contrabass") || n.contains("kontrabass"))
            return Brass::CONTRABASS_TROMBONE;
      if (n.contains("bass"))
            return Brass::BASS_TROMBONE;
      if (n.contains("alt"))
            return Brass::ALTO_TROMBONE;
      return dflt;
      }

Brass brassType(const QString& id, const QString& name)
      {
      QString n = name.toLower();
      if (!id.isEmpty()) {
            if (id == "brass.trombone" || id == "brass.trombone.tenor")
                  return tromboneByName(name, Brass::TENOR_TROMBONE);
            if (id == "brass.trombone.bass")
                  return Brass::BASS_TROMBONE;
            if (id == "brass.trombone.alto")
                  return Brass::ALTO_TROMBONE;
            if (id == "brass.trombone.contrabass")
                  return Brass::CONTRABASS_TROMBONE;
            if (id == "brass.french-horn")
                  return n.contains("alto") ? Brass::NONE : Brass::HORN;
            if ((id.startsWith("brass.trumpet") && !id.startsWith("brass.trumpet.baroque") && id != "brass.trumpet.slide")
                || id.startsWith("brass.cornet.") || id == "brass.cornet" || id == "brass.flugelhorn")
                  return Brass::TRUMPET;
            if (id == "brass.euphonium" || id == "brass.bugle.euphonium-bugle")
                  return Brass::EUPHONIUM;
            if (id == "brass.baritone-horn")
                  return Brass::BARITONE;
            if (id == "brass.bugle.contrabass")
                  return Brass::BBB_TUBA;
            if (id == "brass.tuba" || id == "brass.tuba.bass" || id == "brass.sousaphone" || id == "brass.helicon")
                  return tubaKey(name);
            return Brass::NONE;
            }
      static const QRegularExpression TROMBONE("trombon|posaune", QRegularExpression::CaseInsensitiveOption);
      static const QRegularExpression HORN("^\\s*(french\\s+|double\\s+)?horns?\\b|^\\s*corn[oi]\\b|^\\s*cors?\\b|^\\s*waldhorn",
                                           QRegularExpression::CaseInsensitiveOption);
      static const QRegularExpression TRUMPET("trumpet|tromba|trompet|cornet\\b|fl[uü]gelhorn", QRegularExpression::CaseInsensitiveOption);
      static const QRegularExpression TUBA("\\btuba\\b|sousaphone|helicon", QRegularExpression::CaseInsensitiveOption);
      if (TROMBONE.match(name).hasMatch())
            return tromboneByName(name, Brass::TENOR_TROMBONE);
      if (n.contains("euphonium"))
            return Brass::EUPHONIUM;
      if (n.contains("baritone horn"))
            return Brass::BARITONE;
      if (TUBA.match(name).hasMatch() && !n.contains("wagner"))
            return tubaKey(name);
      if (TRUMPET.match(name).hasMatch() && !n.contains("baroque") && !n.contains("natural") && !n.contains("slide"))
            return Brass::TRUMPET;
      if (HORN.match(name).hasMatch() && !n.contains("alto") && !n.contains("natural") && !n.contains("anglais")
          && !n.contains("ingl"))
            return Brass::HORN;
      return Brass::NONE;
      }

bool isPiccoloTrumpet(const QString& id, const QString& name)
      {
      return brassType(id, name) == Brass::TRUMPET && (id == "brass.trumpet.piccolo" || name.contains("piccolo", Qt::CaseInsensitive));
      }

bool outOfTunePartial(int n)
      {
      return n == 7 || n == 11 || n == 13 || n == 14;
      }

int partialOf(int d)
      {
      for (int n = 1; n <= 32; ++n)
            if (std::fabs(12.0 * std::log2(double(n)) - d) <= 0.5)
                  return n;
      return 0;
      }

int raisedPartialOf(int d)
      {
      for (int n = 1; n <= 32; ++n) {
            double x = d - 12.0 * std::log2(double(n));
            if (x >= 0 && x < 1)
                  return n;
            }
      return 0;
      }

// "without F attachment", "no E trigger", "without F or E attachment": captures 1 and 2 are the keys denied, none = any
static const QString NO_ATTACHMENT = "\\b(?:without|no|sans|ohne)\\s+(?:an?\\s+)?(?:([FE])(?:\\s*(?:or|and|/)\\s*([FE]))?[\\s-]*)?";

bool brassNoAttachment(const QString& text, bool partName)
      {
      // a name says what the instrument is, unless it leaves it open ("with or without F attachment"). A text on the staff
      // counts only when it says nothing else, and not of a trigger or valve: "without trigger" tells the player how to play
      static const QRegularExpression NAME("(?<!\\bor )(?<!\\band )(?<!\\bif )(?<!/)(?<!/ )" + NO_ATTACHMENT + "(?:attachments?|trigger|valve)\\b",
                                           QRegularExpression::CaseInsensitiveOption);
      static const QRegularExpression WHOLE("^[(\\[]?" + NO_ATTACHMENT + "attachments?[)\\].]*$", QRegularExpression::CaseInsensitiveOption);
      const auto m = (partName ? NAME : WHOLE).match(text.simplified());
      if (!m.hasMatch())
            return false;
      const QString keys = (m.captured(1) + m.captured(2)).toUpper();
      return keys.isEmpty() || keys.contains('F');
      }

int brassAttachments(const QString& named)
      {
      static const QRegularExpression DENIED(NO_ATTACHMENT + "(?:attachments?|trigger|valve)\\b", QRegularExpression::CaseInsensitiveOption);
      const QString text = QString(named).remove(DENIED);         // "without F attachment", "without E attachment" name none
      static const QRegularExpression RE("\\b([FE])[\\s-]*(attachment|trigger|valve)\\b|\\bwith\\s+(?:an?\\s+)?([FE])\\b",
                                         QRegularExpression::CaseInsensitiveOption);
      int out = 0;
      auto it = RE.globalMatch(text);
      while (it.hasNext()) {
            auto m = it.next();
            QString l = (m.captured(1).isEmpty() ? m.captured(3) : m.captured(1)).toUpper();
            out |= l == "F" ? ATTACH_F : ATTACH_E;
            }
      return out;
      }

int brassValveText(const QString& text)
      {
      static const QRegularExpression RE("\\b([345]|three|four|five)[\\s-]*valves?\\b", QRegularExpression::CaseInsensitiveOption);
      auto m = RE.match(text);
      if (!m.hasMatch())
            return 0;
      QString w = m.captured(1).toLower();
      return w == "three" ? 3 : w == "four" ? 4 : w == "five" ? 5 : w.toInt();
      }

int brassValves(Brass b)
      {
      switch (b) {
            case Brass::EUPHONIUM:
            case Brass::F_TUBA:
            case Brass::EB_TUBA:
            case Brass::CC_TUBA:
            case Brass::BBB_TUBA:
                  return 4;
            case Brass::NONE:
                  return 0;
            default:
                  return isTrombone(b) ? 0 : 3;
            }
      }

bool brassSpecialists(Brass b)
      {
      switch (b) {
            case Brass::HORN:
            case Brass::F_TUBA:
            case Brass::EB_TUBA:
            case Brass::CC_TUBA:
            case Brass::BBB_TUBA:
                  return false;
            default:
                  return b != Brass::NONE;
            }
      }

int brassChartPitch(Brass b, int sounding, int transposeChromatic)
      {
      if (b == Brass::TRUMPET)
            return sounding - transposeChromatic;
      if (b == Brass::HORN)
            return sounding + 7;                  // written for horn in F, a perfect 5th above
      return sounding;
      }

int brassReadAs(Brass b, bool piccolo, int valves, int sounding, int transposeChromatic)
      {
      if (b != Brass::TRUMPET || piccolo || transposeChromatic == 0 || transposeChromatic == TRUMPET_BFLAT)
            return transposeChromatic;
      auto plays = [&](int tc) {
            for (const BrassEntry& e : valveEntries(b, valves, brassChartPitch(b, sounding, tc)))
                  if (!e.extra && e.playable)
                        return true;
            return false;
            };
      return !plays(transposeChromatic) && plays(TRUMPET_BFLAT) ? TRUMPET_BFLAT : transposeChromatic;
      }

static int valveSteps(int mask)
      {
      int s = 0;
      for (int v = 0; v < 4; ++v)
            if (mask & (1 << v))
                  s += VALVE_STEP[v];
      return s;
      }

static int popcount(int m)
      {
      int c = 0;
      for (; m; m >>= 1)
            c += m & 1;
      return c;
      }

QString fingeringName(int mask)
      {
      QStringList v;
      for (int i = 0; i < 5; ++i)
            if (mask & (1 << i))
                  v << QString::number(i + 1);
      QString s = v.isEmpty() ? QString("0") : v.join("+");
      return (mask & HORN_THUMB) ? "T" + s : s;
      }

// D3: the F attachment's six positions as I II III IV VI VII (Adler p. 344, TB12)
static const int F_SLOT[6] = { 0, 1, 2, 3, 5, 6 };

QString slidePositionName(int side, int position, bool raised)
      {
      QString sh = raised ? SHARP : QString();
      if (side == 1)
            return "F " + sh + roman(F_SLOT[std::max(0, std::min(position, 6) - 1)]);
      if (side == 2)
            return "E " + sh + QString::number(position);
      return sh + roman(position - 1);
      }

double BrassEntry::slot() const
      {
      double x = side == 1 ? F_SLOT[std::max(0, std::min(position, 6) - 1)] : position - 1;
      return raised ? x - 0.4 : x;           // drawn a little toward I (cosmetic)
      }

static void labelEntry(BrassEntry& e, int valves, bool specialists)
      {
      if (e.partial > 0)
            e.labels << QString("partial %1").arg(e.partial);
      if (e.pedal || e.partial == 1)
            e.labels << "pedal, difficult";
      if (outOfTunePartial(e.partial) && !e.raised)
            e.labels << "out of tune";
      if (specialists && e.partial >= BRASS_SPECIALIST)
            e.labels << "specialists";
      if ((e.mask & 8) && popcount(e.mask & 7) >= 2)
            e.labels << "may be sharp";                   // Blatter p. 459 (BR7)
      if (e.mask & 0x10)
            e.labels << "needs 5th valve";
      else if ((e.mask & 8) && valves < 4 && valves > 0)
            e.labels << "needs 4th valve";
      if (e.side == 1)
            e.labels << "F attachment";
      else if (e.side == 2)
            e.labels << "E attachment";
      if (e.derived)
            e.labels << "derived";
      }

static SlideChart slideChart(Brass b)
      {
      return b == Brass::ALTO_TROMBONE ? SlideChart::ALTO : b == Brass::CONTRABASS_TROMBONE ? SlideChart::CONTRABASS : SlideChart::TENOR;
      }

static int slidePartial(SlideChart c, int side, int position, bool raised, int pitch)
      {
      int d = pitch - (slideFundamental(c, side) - (position - 1));
      return raised ? raisedPartialOf(d) : partialOf(d);
      }

std::vector<BrassEntry> slideEntries(Brass b, int attachments, int pitch)
      {
      std::vector<BrassEntry> out;
      if (!isTrombone(b))
            return out;
      SlideChart c = slideChart(b);
      // the sides: no attachment always; F on the bass trombone (TB9) or when named; E when named.
      // The tenor shows F as an extra when not named (D4)
      bool side[3] = { true, b == Brass::BASS_TROMBONE || (attachments & ATTACH_F), bool(attachments & ATTACH_E) };
      bool extra[3] = { false, false, false };
      if (b == Brass::TENOR_TROMBONE && !side[1]) {
            side[1] = true;
            extra[1] = true;
            }
      const std::vector<SlideRow>& rows = slideRows(c);
      const SlideRow* row = nullptr;
      for (const SlideRow& r : rows)
            if (r.pitch == pitch)
                  row = &r;
      bool inRange = pitch >= rows.front().pitch && pitch <= rows.back().pitch;
      for (int s = 0; s < 3; ++s) {
            if (!side[s])
                  continue;
            std::vector<BrassEntry> plain, raised;
            if (row) {
                  for (int code : row->side[s]) {
                        BrassEntry e;
                        e.side = s;
                        e.position = code % 10;
                        e.raised = code > 10;
                        e.partial = slidePartial(c, s, e.position, e.raised, pitch);
                        e.pedal = row->pedal;
                        plain.push_back(e);
                        }
                  }
            else if (!inRange) {
                  // the bass trombone's attachments give pedal tones too, six with the F attachment, F1 to C1 (Sevsay p. 105);
                  // the F side of a tenor does not (Sevsay p. 106)
                  const int lowest = b == Brass::BASS_TROMBONE && s > 0 ? 1 : BRASS_PARTIAL_LO;
                  for (int n = 1; n <= SLIDE_SIDE_POSITIONS[s]; ++n) {
                        int d = pitch - (slideFundamental(c, s) - (n - 1));
                        int p = partialOf(d);
                        if (p >= lowest && p <= BRASS_PARTIAL_HI && !outOfTunePartial(p)) {
                              BrassEntry e;
                              e.side = s;
                              e.position = n;
                              e.partial = p;
                              e.derived = true;
                              plain.push_back(e);
                              }
                        // the out-of-tune partials in a raised position, II to VII (Blatter p. 460, TB20)
                        int rp = raisedPartialOf(d);
                        if (n > 1 && rp >= BRASS_PARTIAL_LO && rp <= BRASS_PARTIAL_HI && outOfTunePartial(rp)) {
                              BrassEntry e;
                              e.side = s;
                              e.position = n;
                              e.raised = true;
                              e.partial = rp;
                              e.derived = true;
                              raised.push_back(e);
                              }
                        }
                  }
            plain.insert(plain.end(), raised.begin(), raised.end());
            for (BrassEntry& e : plain) {
                  e.extra = extra[s];
                  e.name = slidePositionName(s, e.position, e.raised);
                  labelEntry(e, 0, true);
                  out.push_back(e);
                  }
            }
      return out;
      }

static ValveColumn valveColumn(Brass b, int* fund)
      {
      ValveColumn c = ValveColumn::TREBLE;
      switch (b) {
            case Brass::EUPHONIUM:
            case Brass::BARITONE: c = ValveColumn::EUPHONIUM; break;
            case Brass::F_TUBA:   c = ValveColumn::F_TUBA; break;
            case Brass::CC_TUBA:  c = ValveColumn::CC_TUBA; break;
            case Brass::EB_TUBA:
            case Brass::BBB_TUBA: c = ValveColumn::BBB_TUBA; break;
            default: break;
            }
      // E♭ tuba: no chart column; its open fundamental is the E♭ named by the instrument, E♭1, between the
      // CC and F tubas: the BB♭ fundamental (B♭0) plus 5 semitones
      *fund = b == Brass::EB_TUBA ? valveFundamental(ValveColumn::BBB_TUBA) + 5 : valveFundamental(c);
      return c;
      }

// derived fingerings at an interval d above the open fundamental: the instrument's valves (up to 4),
// partials 2-16, not the 7th (Blatter p. 459, BR8); ordered as the chart's row an octave away when
// there is one (the neighbouring notes' pattern), then fewest valves, the 3-valve set first, the
// smallest step
// partialLo 1 adds the fundamentals (the tubas: Kennan & Grantham p. 154, Blatter p. 182; the euphonium's
// fourth valve below its chart; the horn's B♭ side below its chart: Sevsay p. 97, Kennan & Grantham p. 128)
static std::vector<BrassEntry> deriveValves(int rel, int valves, int thumb, int fundShift, const std::vector<int>& pattern,
                                            int partialLo = BRASS_PARTIAL_LO)
      {
      std::vector<BrassEntry> out;
      int n = std::min(valves, 4);
      for (int m = 0; m < (1 << n); ++m) {
            int p = partialOf(rel + fundShift + valveSteps(m));
            if (p < partialLo || p > BRASS_PARTIAL_HI || p == 7)
                  continue;
            BrassEntry e;
            e.mask = m | thumb;
            e.partial = p;
            e.derived = true;
            out.push_back(e);
            }
      auto rank = [&](const BrassEntry& e) {
            auto it = std::find(pattern.begin(), pattern.end(), e.mask);
            int pi = it == pattern.end() ? 1000 : int(it - pattern.begin());
            int m = e.mask & 0x1f;
            return std::make_tuple(pi, popcount(m), (m & 8) ? 1 : 0, valveSteps(m));
            };
      std::stable_sort(out.begin(), out.end(), [&](const BrassEntry& a, const BrassEntry& b) { return rank(a) < rank(b); });
      return out;
      }

std::vector<BrassEntry> valveEntries(Brass b, int valves, int pitch)
      {
      std::vector<BrassEntry> out;
      if (b == Brass::NONE || isTrombone(b))
            return out;
      if (valves <= 0)
            valves = brassValves(b);
      auto finish = [&](BrassEntry& e) {
            int hi = 0;
            for (int v = 0; v < 5; ++v)
                  if (e.mask & (1 << v))
                        hi = v + 1;
            e.playable = hi <= valves;
            e.name = fingeringName(e.mask);
            labelEntry(e, valves, brassSpecialists(b));
            out.push_back(e);
            };
      if (b == Brass::HORN) {
            const std::vector<HornRow>& rows = hornRows();
            int lo = rows.front().written, hi = rows.back().written;
            for (int side = 0; side < 2; ++side) {
                  int fund = side ? HORN_FUNDAMENTAL_BB : HORN_FUNDAMENTAL_F;
                  int thumb = side ? HORN_THUMB : 0;
                  if (pitch >= lo && pitch <= hi) {
                        for (int m : side ? rows[pitch - lo].bb : rows[pitch - lo].f) {
                              BrassEntry e;
                              e.mask = m;
                              e.partial = partialOf(pitch - (fund - valveSteps(m & 0xf)));
                              finish(e);
                              }
                        }
                  else {
                        int ref = pitch < lo ? pitch + 12 : pitch - 12;
                        std::vector<int> pattern;
                        if (ref >= lo && ref <= hi)
                              pattern = side ? rows[ref - lo].bb : rows[ref - lo].f;
                        for (BrassEntry e : deriveValves(pitch - fund, 3, thumb, 0, pattern,
                                                      side && pitch < lo ? 1 : BRASS_PARTIAL_LO))      // no pedal tones on the F side (Sevsay p. 97)
                              finish(e);
                        }
                  }
            return out;
            }
      int fund = 0;
      valveColumn(b, &fund);
      const std::vector<ValveRow>& rows = valveRows();
      int rel = pitch - fund;
      int lo = rows.front().rel, hi = rows.back().rel;
      if (b != Brass::EB_TUBA && rel >= lo && rel <= hi) {
            const ValveRow& r = rows[rel - lo];
            for (const ValveCell& c : r.fingerings) {
                  BrassEntry e;
                  e.mask = c.mask;
                  e.chartRow = c.row;
                  e.partial = (c.mask & 0x10) ? 0 : partialOf(rel + valveSteps(c.mask));
                  e.pedal = r.pedal;
                  finish(e);
                  }
            return out;
            }
      int ref = rel >= lo && rel <= hi ? rel : rel < lo ? rel + 12 : rel - 12;
      std::vector<int> pattern;
      if (ref >= lo && ref <= hi)
            for (const ValveCell& c : rows[ref - lo].fingerings)
                  pattern.push_back(c.mask);
      const bool tuba = b == Brass::F_TUBA || b == Brass::EB_TUBA || b == Brass::CC_TUBA || b == Brass::BBB_TUBA;
      const bool belowChart = (b == Brass::EUPHONIUM || b == Brass::BARITONE) && rel < lo;
      for (BrassEntry e : deriveValves(rel, valves, 0, 0, pattern, tuba || belowChart ? 1 : BRASS_PARTIAL_LO))
            finish(e);
      return out;
      }

std::vector<BrassEntry> brassEntries(Brass b, int attachments, int valves, int pitch)
      {
      return isTrombone(b) ? slideEntries(b, attachments, pitch) : valveEntries(b, valves, pitch);
      }

// the highest open fundamental the instrument has, and the pitch its 16th partial gives
static int brassFundamental(Brass b)
      {
      if (b == Brass::HORN)
            return HORN_FUNDAMENTAL_BB;
      if (isTrombone(b))
            return slideFundamental(slideChart(b), 0);
      int fund = 0;
      valveColumn(b, &fund);
      return fund;
      }

static const int EUPHONIUM_LISTED_LOWEST = 24;        // C1, by Sevsay pp. 105 and 110 (his own staff, p. 109, starts at Bb1)
static const int BLATTER_TUBA_LOWEST = 22;            // Bb0, the lowest note Blatter p. 182 prints for the tubas

QString brassCaution(Brass b, bool piccolo, bool valvesStated, int pitch, const std::vector<BrassEntry>& entries, bool noAttachment)
      {
      if (b == Brass::NONE)
            return QString();
      const BrassEntry* std0 = nullptr;
      for (const BrassEntry& e : entries)
            if (!e.extra && e.playable && !std0)
                  std0 = &e;
      if (std0) {
            if (piccolo && (std0->mask & 8))
                  return "needs the 4th valve most piccolo trumpets have; the tone suffers and tuning is hard (Kennan & Grantham p. 350)";
            // the pedals Bb1-G1 are everyone's, chart or no chart
            if (b == Brass::BASS_TROMBONE && std0->partial == 1 && pitch < slideFundamental(SlideChart::TENOR, 0) - 3)
                  return "a low pedal tone: for strong players only (Sevsay p. 106)";
            if (!std0->derived || std0->partial != 1)
                  return QString();
            if (b == Brass::HORN)
                  return "a pedal tone of the B-flat side below Blatter's chart (p. 461, down to written C2); such low ones are rare in music (Kennan & "
                         "Grantham p. 128)";
            if (b == Brass::EUPHONIUM && pitch >= EUPHONIUM_LISTED_LOWEST)
                  return "a pedal tone with the 4th valve, below Blatter's chart (down to E1); Sevsay p. 110 likens the euphonium's range to the "
                         "bass trombone's, whose pedals reach C1 (p. 105)";
            if (b == Brass::EUPHONIUM || b == Brass::BARITONE)
                  return "a pedal tone with the 4th valve, below Blatter's chart (down to E1); no book read lists it for this instrument (the 4th valve: "
                         "Sevsay p. 110)";
            if (pitch < BLATTER_TUBA_LOWEST && pitch - brassFundamental(b) < valveRows().front().rel)
                  return "a pedal tone no book read lists for this tuba; the fundamental can be played on every tuba, but only for short held "
                         "notes (Kennan & Grantham p. 154)";
            if (pitch - brassFundamental(b) < valveRows().front().rel)
                  return "a deep pedal tone: not every tuba player has it (Blatter p. 182), and only for short held notes (Kennan & "
                         "Grantham p. 154)";
            return QString();             // as the pedal tones of Blatter's chart: a label, no mark
            }
      if (pitch > brassFundamental(b) + int(jsRound(12 * std::log2(double(BRASS_PARTIAL_HI)))))
            return "above the 16th partial; Blatter p. 458 allows this for horn and tuba players and high-note trumpeters, and names no top";
      if (b == Brass::BASS_TROMBONE && pitch == slideFundamental(SlideChart::TENOR, 0) + 1)
            return "needs a second valve (G-flat or E) beside the F attachment; newer instruments mostly have one (Adler p. 344; Kennan & Grantham "
                   "p. 151)";
      // F and G♭ attachments together: down to B♭0, the fifth position's pedal (Sevsay p. 106)
      if (b == Brass::BASS_TROMBONE && pitch >= BASS_TROMBONE_LOWEST && pitch < slideFundamental(SlideChart::TENOR, 1) - 5)
            return "a pedal tone that needs a G-flat attachment beside the F attachment (Sevsay p. 106)";
      // the chart's B♭ contrabass has no valve, so a gap between its first pedal (its fundamental) and position VII's 2nd partial
      if (b == Brass::CONTRABASS_TROMBONE && pitch > slideFundamental(SlideChart::CONTRABASS, 0)
          && pitch < slideFundamental(SlideChart::CONTRABASS, 0) + 12 - 6)
            return "not on a B-flat contrabass trombone without valves; the usual modern one is an F instrument with a pair of valves (Sevsay p. 106)";
      // the owner, 2026-12-24: dark yellow unless the part says it has no attachment
      if (!noAttachment && b == Brass::TENOR_TROMBONE && pitch > slideFundamental(SlideChart::TENOR, 0)
          && pitch < slideFundamental(SlideChart::TENOR, 0) + 12 - 6)
            return pitch == slideFundamental(SlideChart::TENOR, 0) + 1 ? "needs an F attachment and a second one, in E (Sevsay p. 105)"
                                                                       : "needs an F attachment, which the part does not name (Sevsay p. 105)";
      if (b == Brass::BARITONE && !valvesStated)
            for (const BrassEntry& e : entries)
                  if ((e.mask & 8) && !(e.mask & 0x10))
                        return "needs a 4th valve; baritones are built with three or four (Kennan & Grantham p. 352)";
      return QString();
      }

int slideGlissando(Brass b, int attachments, int from, int to, QString* reason)
      {
      static const QString NOT_ONE = "not one slide movement: needs a lip glissando or a break";
      int w = std::abs(to - from);
      if (w > GLISSANDO_MAX) {
            *reason = QString("a glissando of %1 semitones, wider than a tritone; ").arg(w) + NOT_ONE + " (Adler p. 347)";
            return 1;
            }
      std::vector<BrassEntry> a = slideEntries(b, attachments, from), z = slideEntries(b, attachments, to);
      bool pedalOnly = false, withF = false;
      for (const BrassEntry& x : a)
            for (const BrassEntry& y : z)
                  if (!x.extra && !y.extra && x.side == y.side && x.partial > 0 && x.partial == y.partial) {
                        if (x.partial > 1) {
                              reason->clear();
                              return 0;
                              }
                        pedalOnly = true;
                        }
                  else if (x.side == 1 && y.side == 1 && x.partial > 1 && x.partial == y.partial)
                        withF = true;           // the F attachment the part does not name
      if (pedalOnly) {
            *reason = "a slide glissando on the pedal partial";
            return 1;
            }
      if (withF) {
            *reason = "only an F attachment, which the part does not name, has a partial that holds both notes; without it " + NOT_ONE
                      + " (Blatter p. 471)";
            return 1;
            }
      *reason = "no partial holds both notes; " + NOT_ONE + " (Blatter p. 471; Adler p. 347)";
      return 1;
      }


//---------------------------------------------------------
//   Guitar, G1-G8 (PLAYABILITY.md "Guitar")
//---------------------------------------------------------

bool isGuitar(const QString& id, const QString& name)
      {
      static const QRegularExpression NAME(QString::fromUtf8("guitar|guitare|gitarr|chitarr|\\bviol[aã]o\\b"), QRegularExpression::CaseInsensitiveOption);
      static const QRegularExpression EXCLUDED(QString::fromUtf8(
            "bass|bajo|basse|\\b12\\b|12[\\s-]*(string|saiter|corde)|twelve|zwölf|dodici|high[\\s-]*g\\b|nashville|high[\\s-]*strung"
            "|electric|elektr|électr|e-gitarre|pedal|lap[\\s-]*steel|dobro|hawaii|\\b7[\\s-]*(string|saiter)|\\b11[\\s-]*(string|saiter)"
            "|soprano|\\balto\\b|bariton|contra|kontra|\\bterz|requinto|cavaquinho|ukulele"),
            QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption);
      // an electric guitar's word in the name: General MIDI's Distortion / Overdriven Guitar, lead, rhythm, jazz, clean
      // guitars (Sevsay p. 224: the electric guitar's range is higher). Whatever the id: MuseScore fills a missing id
      // from the name or the program, so a part named "Distortion Guitar" may carry the nylon-string guitar's id
      static const QRegularExpression ELECTRIC_WORDS("distortion|overdriv|\\blead\\b|\\brhythm|\\bjazz|\\bclean\\b|\\bdist\\.",
                                                     QRegularExpression::CaseInsensitiveOption);
      if (EXCLUDED.match(name).hasMatch() || ELECTRIC_WORDS.match(name).hasMatch())
            return false;
      if (id == "pluck.guitar.nylon-string" || id == "pluck.guitar.acoustic" || id == "pluck.guitar.steel-string")
            return true;
      if (id.isEmpty() || id == "pluck.guitar")
            return NAME.match(name).hasMatch();
      return false;
      }

// a part named "Steel Guitar" (Soundslice's name for the six-string acoustic guitar) that is not a pedal or lap steel,
// dobro or Hawaiian guitar: checked as a guitar when its String Data is six strings near the standard tuning (the
// caller looks). Any id but the pedal steel's: MuseScore guesses a missing id from the program (25 gives the bouzouki)
bool isSteelNamedGuitar(const QString& id, const QString& name)
      {
      static const QRegularExpression STEEL("\\bsteel[\\s-]*(string\\s+)?guitar", QRegularExpression::CaseInsensitiveOption);
      if (id == "pluck.guitar.pedal-steel" || !STEEL.match(name).hasMatch())
            return false;
      return isGuitar(QString(), name);         // the exclusions (pedal, lap steel, dobro, electric words...)
      }

bool isGuitarSection(const QString& name)
      {
      static const QRegularExpression PLURAL(QString::fromUtf8("guitars|gitarren|chitarre|guitarras|guitares|\\b(I|1)\\s*[/&+]\\s*(II|2)\\b"),
                                             QRegularExpression::CaseInsensitiveOption);
      return PLURAL.match(name).hasMatch();
      }

StringInstrument guitarInstrument()
      {
      StringInstrument in;
      in.name = "Guitar";
      in.strings = { 64, 59, 55, 50, 45, 40 };
      in.fretted = true;
      return in;
      }

// a note name: a letter (German H = B) or a solfège name, with an accidental; -1 when it is none
static int guitarNotePc(const QString& name, const QString& acc)
      {
      static const std::map<QString, int> PCS = {
            { "c", 0 }, { "d", 2 }, { "e", 4 }, { "f", 5 }, { "g", 7 }, { "a", 9 }, { "b", 11 }, { "h", 11 },
            { "do", 0 }, { "ut", 0 }, { "re", 2 }, { QString::fromUtf8("ré"), 2 }, { "mi", 4 }, { "fa", 5 }, { "sol", 7 },
            { "la", 9 }, { "si", 11 } };
      auto i = PCS.find(name.toLower());
      if (i == PCS.end())
            return -1;
      int alter = 0;
      if (acc == "b" || acc == QString::fromUtf8("♭"))
            alter = -1;
      else if (acc == "bb" || acc == QString::fromUtf8("♭♭"))
            alter = -2;
      else if (acc == "#" || acc == QString::fromUtf8("♯"))
            alter = 1;
      else if (acc == "##" || acc == "x")
            alter = 2;
      return ((i->second + alter) % 12 + 12) % 12;
      }

bool guitarStringText(const QString& rawText, std::vector<std::pair<int, int>>* out, int strings)
      {
      const QString text = rawText.simplified();
      // a jianpu header ("1=D 4/4": a key and a meter) is not a tuning
      static const QRegularExpression METER("(?<![\\d/])\\d{1,2}\\s*/\\s*\\d{1,2}(?![\\d/])");
      if (METER.match(text).hasMatch())
            return false;
      static const QString NOTE = QString::fromUtf8("(H|[A-G]|[Dd]o|DO|[Uu]t|[Rr][eé]|R[EÉ]|[Mm]i|MI|[Ff]a|FA|[Ss]ol|SOL|[Ll]a|LA|[Ss]i|SI)"
                                                    "(##|bb|♭♭|#|♯|b|♭)?(?![A-Za-zé])");
      std::vector<std::pair<int, int>> got;
      // "6=D", "⑥ = Ré", "(6) = D", "6th string to D", "6. Saite nach D", "6ª en Re", "string 6 = D" (the circled digits
      // ① to ⑥, U+2460-2465). With a word for "to", the number needs an ordinal or the word string / Saite / cuerda
      static const QRegularExpression PAIR(QString::fromUtf8(
            "(?:\\(([1-6])\\)|([①-⑥])|(?<![\\d./])([1-6])(st|nd|rd|th|ª|º|°|\\.)?)(\\s*(?:string|saite|cuerda|corda|corde))?"
            "\\s*(=|:|\\bto\\b|\\bnach\\b|\\ben\\b|\\bin\\b|\\bauf\\b)\\s*") + NOTE,
            QRegularExpression::CaseInsensitiveOption);
      auto it = PAIR.globalMatch(text);
      while (it.hasNext()) {
            QRegularExpressionMatch m = it.next();
            const QString conn = m.captured(6);
            const bool symbol = conn == "=" || conn == ":";
            const bool marked = !m.captured(1).isEmpty() || !m.captured(2).isEmpty() || !m.captured(4).isEmpty() || !m.captured(5).isEmpty();
            if (!symbol && !marked)
                  continue;                 // "6 in D": not a string
            if (!m.captured(3).isEmpty() && conn == ":" && !marked)
                  continue;                 // "6: D": not enough
            const int string = !m.captured(1).isEmpty() ? m.captured(1).toInt()
                               : !m.captured(2).isEmpty() ? m.captured(2).at(0).unicode() - 0x2460 + 1
                               : m.captured(3).toInt();
            const int p = guitarNotePc(m.captured(7), m.captured(8));
            if (p >= 0 && string <= strings)
                  got.push_back({ string, p });
            }
      // "Drop D" (only D: other "drop" names mean different tunings)
      static const QRegularExpression DROP_D("\\bdrop[\\s-]*D\\b(?![#♯b♭])", QRegularExpression::CaseInsensitiveOption);
      if (got.empty() && strings == GUITAR_STRINGS && DROP_D.match(text).hasMatch())
            got.push_back({ 6, 2 });
      // "Tuning: D A D G B E" (six names low to high after the word), the six letters run together after the word
      // ("Tuning DGDGBE", "Stimmung DADF#AD"), or the word DADGAD
      static const QString WORD = QString::fromUtf8("(?:\\btuning|\\bstimmung|\\bafinaci[oó]n|\\baccordatura|\\baccordage)");
      // the names after the word: exactly `strings` of them (six for the guitar)
      static std::map<int, std::pair<QRegularExpression, QRegularExpression>> byCount;
      auto rx = byCount.find(strings);
      if (rx == byCount.end()) {
            const QString n = QString::number(strings);
            rx = byCount.insert({ strings, {
                  QRegularExpression(WORD + QString::fromUtf8("\\s*[:=]?\\s*((?:") + NOTE + QString::fromUtf8("[\\s,\\-–—/]*){")
                                     + n + "})$", QRegularExpression::CaseInsensitiveOption),
                  QRegularExpression("(?i:" + WORD + QString::fromUtf8(")\\s*[:=]?\\s*((?:[A-G](?:##|#|♯|bb|b|♭)?){") + n
                                     + QString::fromUtf8("})(?![A-Za-z#♯♭])")) } }).first;
            }
      const QRegularExpression& SIX = rx->second.first;
      const QRegularExpression& RUN = rx->second.second;
      static const QRegularExpression DADGAD("(?:^|\\s)DADGAD(?:$|\\s)");
      QString six;
      QRegularExpressionMatch sm = SIX.match(text);
      QRegularExpressionMatch rm = RUN.match(text);
      if (got.empty() && sm.hasMatch())
            six = sm.captured(1);
      else if (got.empty() && rm.hasMatch()) {
            static const QRegularExpression LETTER(QString::fromUtf8("([A-G])(##|#|♯|bb|b|♭)?"));
            QStringList names;
            auto li = LETTER.globalMatch(rm.captured(1));
            while (li.hasNext()) {
                  QRegularExpressionMatch l = li.next();
                  names << l.captured(1) + l.captured(2);
                  }
            six = names.join(" ");
            }
      else if (got.empty() && strings == GUITAR_STRINGS && DADGAD.match(text).hasMatch())
            six = "D A D G A D";
      if (!six.isEmpty()) {
            static const QRegularExpression ONE(NOTE);
            std::vector<int> pcs;
            auto ni = ONE.globalMatch(six);
            while (ni.hasNext()) {
                  QRegularExpressionMatch n = ni.next();
                  const int p = guitarNotePc(n.captured(1), n.captured(2));
                  if (p >= 0)
                        pcs.push_back(p);
                  }
            if (int(pcs.size()) == strings)
                  for (int k = 0; k < strings; ++k)
                        got.push_back({ strings - k, pcs[k] });       // low to high (physical order): the last string first
            }
      if (got.empty())
            return false;
      if (out)
            *out = got;
      return true;
      }

StringInstrument retuneGuitarStrings(const StringInstrument& in, const std::vector<std::pair<int, int>>& changes,
                                     const StringInstrument* reference)
      {
      StringInstrument out = in;
      const StringInstrument& ref = reference && reference->strings.size() == in.strings.size() ? *reference : in;
      for (const auto& c : changes) {
            int idx = c.first - 1;                // string 1 = string I, index 0
            if (idx < 0 || idx >= int(out.strings.size()))
                  continue;
            int old = ref.strings[idx];
            int p = old - pc(old) + c.second;     // the same pitch class nearest the old string; a tritone goes down
            if (p - old >= 6)
                  p -= 12;
            else if (old - p > 6)
                  p += 12;
            out.strings[idx] = p;
            }
      out.stringNames.clear();
      QStringList names;
      for (int i = int(out.strings.size()) - 1; i >= 0; --i)
            names << stringName(out.strings[i]);
      out.tuning = out.strings == guitarInstrument().strings ? QString() : names.join(" ");
      return out;
      }

double guitarSpanAt(double pos, double refFrets)
      {
      // the length from fret P to fret P + refFrets is the length from the nut to L0 semitones: x(n) = L(1 - 2^(-n/12))
      const double P = GUITAR_SPAN_POS;
      const double l0 = -12 * std::log2(1 - std::pow(2.0, -P / 12) + std::pow(2.0, -(P + refFrets) / 12));
      return spanAt(l0, pos);
      }

int guitarFingers(const StringInstrument& in, const std::vector<int>& pitches, const std::vector<int>& assign)
      {
      const int n = int(in.strings.size());
      std::vector<int> fret(n, -1);         // per string (string order: neighbours are neighbours): -1 not played, 0 open
      for (size_t i = 0; i < pitches.size(); ++i)
            fret[assign[i]] = pitches[i] - in.strings[assign[i]];
      std::set<int> frets;
      for (int f : fret)
            if (f > 0)
                  frets.insert(f);
      if (frets.empty())
            return 0;
      // the runs of strings stopped at fret f that one finger lying along the fret can take: a string played open or
      // stopped lower in between breaks a run (the finger would stop it at f)
      auto runs = [&](int f) {
            std::vector<std::vector<int>> out(1);
            for (int s = 0; s < n; ++s) {
                  if (fret[s] == f)
                        out.back().push_back(s);
                  else if (fret[s] >= 0 && fret[s] < f && !out.back().empty())
                        out.emplace_back();
                  }
            if (out.back().empty())
                  out.pop_back();
            return out;
            };
      // fingers other than the index take three strings or fewer each (Blatter p. 285's half barre)
      auto chunks = [](const std::vector<int>& run) {
            int count = 0, start = -100;
            for (int s : run)
                  if (s - start >= 3) {
                        ++count;
                        start = s;
                        }
            return count;
            };
      const int low = *frets.begin();
      int total = 0;
      for (int f : frets)
            if (f != low)
                  for (const auto& r : runs(f))
                        total += chunks(r);
      // the index barres one run at the lowest fret, as many strings as it likes (Blatter p. 285's grande barre)
      const std::vector<std::vector<int>> lowRuns = runs(low);
      int all = 0;
      for (const auto& r : lowRuns)
            all += chunks(r);
      int best = all;
      for (const auto& r : lowRuns)
            best = std::min(best, all - chunks(r) + 1);
      return total + best;
      }

GuitarFit fitGuitar(const StringInstrument& in, const std::vector<int>& pitches, int maxFret, int skipString)
      {
      GuitarFit fit;
      const int n = int(in.strings.size());
      const int k = int(pitches.size());
      if (k == 0 || k > n)
            return fit;
      int top = 0;
      for (int s : in.strings)
            top = std::max(top, s);
      std::vector<int> assign(k, -1);
      std::vector<bool> used(n, false);
      bool first = true;
      std::function<void(int)> rec = [&](int i) {
            if (i == k) {
                  int low = 1000, high = -1, stopped = 0;
                  for (int j = 0; j < k; ++j) {
                        int f = pitches[j] - in.strings[assign[j]];
                        if (f > 0) {
                              ++stopped;
                              low = std::min(low, f);
                              high = std::max(high, f);
                              }
                        }
                  double allowed = stopped >= 2 ? guitarSpanAt(low) : 0;
                  double excess = stopped >= 2 ? (high - low) - allowed : -1;
                  int fingers = guitarFingers(in, pitches, assign);
                  if (first || excess < fit.excess) {
                        fit.excess = excess;
                        fit.spanAssign = assign;
                        fit.lowFret = stopped >= 2 ? low : 0;
                        fit.highFret = stopped >= 2 ? high : 0;
                        fit.allowed = allowed;
                        }
                  if (first || fingers < fit.fingers) {
                        fit.fingers = fingers;
                        fit.fingerAssign = assign;
                        }
                  first = false;
                  fit.assignable = true;
                  return;
                  }
            for (int s = 0; s < n; ++s) {
                  if (used[s] || s == skipString)
                        continue;
                  int f = pitches[i] - in.strings[s];
                  // above every string's last fret the note is G4's business, not G2's: any string under it will do
                  if (f < 0 || (maxFret >= 0 && f > maxFret && pitches[i] <= top + maxFret))
                        continue;
                  used[s] = true;
                  assign[i] = s;
                  rec(i + 1);
                  used[s] = false;
                  }
            };
      rec(0);
      return fit;
      }

//---------------------------------------------------------
//   Organ, O1-O6 (PLAYABILITY.md "Organ")
//---------------------------------------------------------

static const QRegularExpression::PatternOptions CI_U = QRegularExpression::CaseInsensitiveOption
                                                      | QRegularExpression::UseUnicodePropertiesOption;

bool organWord(const QString& names)
      {
      static const QRegularExpression WORD(QString::fromUtf8("\\b(organs?|orgues?|orgeln?|organo|organi|[oó]rganos?)\\b"), CI_U);
      return WORD.match(names).hasMatch();
      }

bool notKeyboardOrganName(const QString& names)
      {
      static const QRegularExpression NOT_KEYS(QString::fromUtf8(
            "mouth[\\s-]*organ|barrel[\\s-]*organ|street[\\s-]*organ|drehorgel|orgue\\s+de\\s+barbarie|organetto"), CI_U);
      return NOT_KEYS.match(names).hasMatch();
      }

bool pipeOrganName(const QString& names)
      {
      static const QRegularExpression PIPE(QString::fromUtf8(
            "pipe[\\s-]*organ|church[\\s-]*organ|kirchenorgel|pfeifenorgel|grand[\\s-]orgue|orgue\\s+[àa]\\s+tuyaux"), CI_U);
      return PIPE.match(names).hasMatch();
      }

OrganKind organKind(const QString& id, const QString& names)
      {
      // no source gives the compass of these: not organs for O1-O6 (positive etc. stay keyboards for K1)
      static const QRegularExpression SMALL(QString::fromUtf8(
            "\\bpositi(f|v|ve)\\b|\\bportati(f|v|ve)\\b|chamber[\\s-]*organ|truhenorgel|kistorgel"), CI_U);
      static const QRegularExpression ELECTRONIC(QString::fromUtf8(
            "hammond|electric|electronic|elektr|[ée]lectroni|e-orgel|heimorgel|rotary|drawbar|percussive|"
            "theat(re|er)[\\s-]*organ|cinema[\\s-]*organ"), CI_U);
      static const QRegularExpression REED(QString::fromUtf8(
            "harmonium|reed[\\s-]*organ|pump[\\s-]*organ|parlou?r[\\s-]*organ|cabinet[\\s-]*organ|american[\\s-]*organ|"
            "melodeon|physharmoni"), CI_U);
      if (notKeyboardOrganName(names))
            return OrganKind::NONE;
      const bool organId = id == "keyboard.organ" || id == "keyboard.organ.pipe";
      const bool electronicId = id == "keyboard.organ.percussive" || id == "keyboard.organ.drawbar" || id == "keyboard.organ.rotary";
      const bool reedId = id == "keyboard.harmonium" || id == "keyboard.organ.reed";
      if (!id.isEmpty() && !organId && !electronicId && !reedId)
            return OrganKind::NONE;
      if (id.isEmpty() && !organWord(names) && !REED.match(names).hasMatch())
            return OrganKind::NONE;
      if (SMALL.match(names).hasMatch())
            return OrganKind::NONE;
      if (electronicId || ELECTRONIC.match(names).hasMatch())
            return OrganKind::ELECTRONIC;
      if (reedId || REED.match(names).hasMatch())
            return OrganKind::REED;
      return OrganKind::ORGAN;
      }

bool organPedalName(const QString& names)
      {
      static const QRegularExpression PEDAL(QString::fromUtf8(
            "^(?:(?:organ|orgel|orgue|organo)\\s*[-:]?\\s*)?(?:pedals?|ped\\.?|pedale|p[ée]dale|p[ée]dalier)(?:\\s*\\(.*\\))?$"), CI_U);
      for (const QString& n : names.split('|'))
            if (PEDAL.match(n.simplified()).hasMatch())
                  return true;
      return false;
      }

int organFeetText(const QString& text)
      {
      static const QRegularExpression PED(QString::fromUtf8("^(ped\\.?|pedal|pedale|pedaliter|p[ée]d\\.?|p[ée]dale)$"), CI_U);
      static const QRegularExpression MAN("^(man\\.?|manual|manuale)$", CI_U);
      static const QRegularExpression MANUALITER("^manualiter$", CI_U);
      const QString t = text.simplified();
      if (PED.match(t).hasMatch())
            return 1;
      if (MAN.match(t).hasMatch())
            return -1;
      if (MANUALITER.match(t).hasMatch())
            return -2;
      return 0;
      }

bool keyCluster(const std::vector<int>& sorted)
      {
      if (int(sorted.size()) < ACCORDION_CLUSTER_NOTES)
            return false;
      for (size_t i = 0; i + 1 < sorted.size(); ++i)
            if (sorted[i + 1] - sorted[i] > ACCORDION_CLUSTER_GAP)
                  return false;
      return true;
      }

//---------------------------------------------------------
//   Mandolin, banjo, ukulele, P1-P7 (PLAYABILITY.md "Mandolin, banjo, ukulele")
//---------------------------------------------------------

const std::vector<FrettedTemplate>& frettedTemplates(const QString& id)
      {
      // instruments.xml (MuseScore 3.6.2): <StringData> of each template with the id, in file order
      static const std::map<QString, std::vector<FrettedTemplate>> TEMPLATES = {
            { "pluck.mandolin",      { { "mandolin", { 55, 62, 69, 76 } } } },
            { "pluck.banjo",         { { "banjo", { 67, 50, 55, 59, 62 } } } },
            { "pluck.banjo.tenor",   { { "tenor-banjo", { 48, 55, 62, 69 } }, { "irish-tenor-banjo", { 43, 50, 57, 64 } } } },
            { "pluck.ukulele",       { { "ukulele", { 67, 60, 64, 69 } }, { "ukulele-low-g", { 55, 60, 64, 69 } } } },
            { "pluck.ukulele.tenor", { { "tenor-ukulele", { 67, 60, 64, 69 } }, { "baritone-ukulele", { 50, 55, 59, 64 } } } },
            };
      static const std::vector<FrettedTemplate> NONE;
      auto i = TEMPLATES.find(id);
      return i == TEMPLATES.end() ? NONE : i->second;
      }

QString frettedDefaultId(Fretted k)
      {
      switch (k) {
            case Fretted::MANDOLIN:     return "pluck.mandolin";
            case Fretted::BANJO5:       return "pluck.banjo";
            case Fretted::TENOR_BANJO:  return "pluck.banjo.tenor";
            case Fretted::UKULELE:      return "pluck.ukulele";
            case Fretted::BARITONE_UKE: return "pluck.ukulele.tenor";
            default:                    return QString();
            }
      }

static const QRegularExpression& baritoneWord()
      {
      static const QRegularExpression BARITONE("bariton", QRegularExpression::CaseInsensitiveOption);
      return BARITONE;
      }

Fretted frettedKind(const QString& id, const QString& names)
      {
      static const QRegularExpression EXCLUDED(QString::fromUtf8(
            "mandola|mandocell|mandoloncell|mandolone|octave[\\s-]*mandolin|oktavmandolin|banjolin|banjo[\\s-]*mandolin|"
            "banjolele|banjo[\\s-]*uk|banjitar|cello[\\s-]*banjo|banjo[\\s-]*cello|bass[\\s-]*banjo|banjo[\\s-]*bass|bariton\\w*[\\s-]*banjo|guitar[\\s-]*banjo|\\b6[\\s-]*string[\\s-]*banjo|six[\\s-]*string[\\s-]*banjo|"
            "plectrum[\\s-]*banjo|\\b[68][\\s-]*string[\\s-]*uk|(six|eight)[\\s-]*string[\\s-]*uk|taropatch|guitall?ele|"
            "guitarlele|guitalele|timple|\\btiple|\\blutes?\\b|\\blaute|\\bliuto|bouzouk|balalai|\\boud\\b"), CI_U);
      static const QRegularExpression TENOR_BANJO(QString::fromUtf8("tenor[\\s-]*banjo|banjo[\\s-]*t[ée]nor|tenorbanjo"), CI_U);
      static const QRegularExpression BANJO(QString::fromUtf8("\\bbanjos?\\b|\\bbangio\\b"), CI_U);
      static const QRegularExpression MANDOLIN(QString::fromUtf8("\\bmandolin[aeo]?s?\\b|\\bmandolini\\b|\\bmandolinen\\b"), CI_U);
      static const QRegularExpression UKULELE(QString::fromUtf8("\\bukul[eé]l[eé]s?\\b|\\bukes?\\b"), CI_U);
      if (EXCLUDED.match(names).hasMatch())
            return Fretted::NONE;
      if (id == "pluck.mandolin")
            return Fretted::MANDOLIN;
      if (id == "pluck.banjo")
            return Fretted::BANJO5;
      if (id == "pluck.banjo.tenor")
            return Fretted::TENOR_BANJO;
      if (id == "pluck.ukulele" || id == "pluck.ukulele.tenor")
            return baritoneWord().match(names).hasMatch() ? Fretted::BARITONE_UKE : Fretted::UKULELE;
      if (!id.isEmpty())
            return Fretted::NONE;
      if (TENOR_BANJO.match(names).hasMatch())
            return Fretted::TENOR_BANJO;
      if (BANJO.match(names).hasMatch())
            return Fretted::BANJO5;
      if (MANDOLIN.match(names).hasMatch())
            return Fretted::MANDOLIN;
      if (UKULELE.match(names).hasMatch())
            return baritoneWord().match(names).hasMatch() ? Fretted::BARITONE_UKE : Fretted::UKULELE;
      return Fretted::NONE;
      }

int frettedTemplateByName(const QString& id, const QString& names)
      {
      static const QRegularExpression LOW_G("low[\\s-]*g\\b", QRegularExpression::CaseInsensitiveOption);
      static const QRegularExpression IRISH("irish", QRegularExpression::CaseInsensitiveOption);
      const char* want = baritoneWord().match(names).hasMatch() ? "baritone-ukulele"
                         : LOW_G.match(names).hasMatch() ? "ukulele-low-g"
                         : IRISH.match(names).hasMatch() ? "irish-tenor-banjo" : nullptr;
      if (!want)
            return -1;
      const std::vector<FrettedTemplate>& ts = frettedTemplates(id);
      for (size_t i = 0; i < ts.size(); ++i)
            if (QString(ts[i].name) == want)
                  return int(i);
      return -1;
      }

int frettedTop(Fretted k, const std::vector<int>& strings)
      {
      if (strings.empty())
            return -1;
      const int high = *std::max_element(strings.begin(), strings.end());
      switch (k) {
            case Fretted::MANDOLIN:     return high + (MANDOLIN_TOP - 76);       // E5 + 17 = A6 in the standard tuning
            case Fretted::BANJO5:
            case Fretted::TENOR_BANJO:  return high + BANJO_STRING_RANGE;
            case Fretted::UKULELE:      return high + UKULELE_STRING_RANGE;
            case Fretted::BARITONE_UKE: return high + BARITONE_UKE_FRETS;
            default:                    return -1;
            }
      }

// The plan's gates (plan-organ-plucked-v2.md, P4 / P5 "after the sweep, if clean"); the sweep's result:
// ~/MuseScore/orchestration-checker/research/false-alarm-sweep-organ-plucked.md
static constexpr bool BANJO_UKULELE_TOP_SHIPPED = false;    // sweep 2026-12-23: not clean
static constexpr bool MANDOLIN_REACH_SHIPPED = true;        // sweep 2026-12-23: clean

bool frettedTopShipped(Fretted k)
      {
      return k == Fretted::MANDOLIN || (k != Fretted::NONE && BANJO_UKULELE_TOP_SHIPPED);
      }

bool mandolinReachShipped()
      {
      return MANDOLIN_REACH_SHIPPED;
      }

bool isPluckedSection(const QString& names)
      {
      static const QRegularExpression PLURAL(QString::fromUtf8(
            "\\bmandolins\\b|\\bmandolini\\b|\\bmandolinen\\b|\\bbanjos\\b|\\bukuleles\\b|\\b(I|1)\\s*[/&+]\\s*(II|2)\\b"), CI_U);
      return PLURAL.match(names).hasMatch();
      }

bool numberedMandolinName(const QString& names)
      {
      static const QRegularExpression MANDOLIN(QString::fromUtf8("\\bmandolin[aeo]?\\b"), CI_U);
      static const QRegularExpression NUMBER(QString::fromUtf8(
            "\\b(I|II|III|IV|1|2|3|4)\\b|\\b(1st|2nd|3rd|4th|first|second|third|primo|secondo|terzo)\\b"), CI_U);
      return MANDOLIN.match(names).hasMatch() && NUMBER.match(names).hasMatch();
      }

bool mandolinFamilyName(const QString& names)
      {
      static const QRegularExpression FAMILY(QString::fromUtf8("mandola|mandocell|mandoloncell|mandolone|octave[\\s-]*mandolin"), CI_U);
      return FAMILY.match(names).hasMatch();
      }

int pickText(const QString& text)
      {
      static const QRegularExpression OFF(QString::fromUtf8(
            "\\bfingers?\\b|fingerstyle|finger[\\s-]*pick|senza\\s+plettro|\\bno\\s+pick|without\\s+(a\\s+)?pick|ohne\\s+plektrum"), CI_U);
      static const QRegularExpression ON(QString::fromUtf8("(?<![\\w-])(plectrum|pick|plettro|plektrum|m[ée]diator)(?![\\w-])"), CI_U);
      if (OFF.match(text).hasMatch())
            return -1;
      if (ON.match(text).hasMatch())
            return 1;
      return 0;
      }

MandolinReach mandolinReach(const StringInstrument& in, const std::vector<int>& pitches)
      {
      MandolinReach out;
      const StringInstrument violin = lookup("strings.violin", QString(), -1);
      const int n = int(in.strings.size());
      const int k = int(pitches.size());
      if (k == 0 || k > n)
            return out;
      std::vector<int> assign(k, -1);
      std::vector<bool> used(n, false);
      bool anyFits = false;
      double bestExcess = 0;
      std::function<void(int)> rec = [&](int i) {
            if (i == k) {
                  std::vector<int> fret(n, -1);
                  int pos = 0, stopped = 0;
                  for (int j = 0; j < k; ++j) {
                        const int f = pitches[j] - in.strings[assign[j]];
                        fret[assign[j]] = f;
                        if (f > 0) {
                              pos = stopped ? std::min(pos, f) : f;
                              ++stopped;
                              }
                        }
                  double worst = 0;
                  for (int s = 0; s + 1 < n; ++s)
                        if (fret[s] > 0 && fret[s + 1] > 0)
                              worst = std::max(worst, double(std::abs(fret[s] - fret[s + 1])));
                  const double allowed = reachAt(violin, pos);
                  const double excess = worst - allowed;
                  if (excess <= 1e-9 || stopped < 2)
                        anyFits = true;
                  if (!out.any || excess < bestExcess) {
                        bestExcess = excess;
                        out.assign = assign;
                        out.worst = worst;
                        out.allowed = allowed;
                        out.position = pos;
                        }
                  out.any = true;
                  return;
                  }
            for (int s = 0; s < n; ++s) {
                  if (used[s] || pitches[i] < in.strings[s])
                        continue;
                  used[s] = true;
                  assign[i] = s;
                  rec(i + 1);
                  used[s] = false;
                  }
            };
      rec(0);
      out.over = out.any && !anyFits;
      return out;
      }

//---------------------------------------------------------
//   Range bands for MuseScore's range colours (mscolour)
//---------------------------------------------------------

RangeBand organRangeBand(bool pedal)
      {
      RangeBand b;
      b.lo = ORGAN_KEY_LO;
      b.hi = pedal ? ORGAN_PEDAL_HI : ORGAN_MANUAL_HI;
      b.written = true;
      return b;
      }

RangeBand pluckedRangeBand(Fretted k, const std::vector<int>& strings, bool settled)
      {
      RangeBand b;
      if (k == Fretted::NONE || strings.empty())
            return b;
      b.lo = *std::min_element(strings.begin(), strings.end());
      if (settled && frettedTopShipped(k))
            b.hi = frettedTop(k, strings);
      return b;
      }

}     // namespace Playability
}     // namespace Ms
