//=============================================================================
//  MuseScore
//  Music Composition & Notation
//
//  This program is free software; you can redistribute it and/or modify
//  it under the terms of the GNU General Public License version 2
//  as published by the Free Software Foundation and appearing in
//  the file LICENCE.GPL
//=============================================================================

#ifndef __PLAYABILITYDIAGRAM_H__
#define __PLAYABILITYDIAGRAM_H__

//---------------------------------------------------------
//   The playability panel's diagrams as DISPLAY LISTS: plain lines, boxes, circles and text with
//   coordinates, painted by the panel (mscore/playabilitypanel.cpp). Ported from the plugin's
//   strings/fingerboard.js (the fingerboard of a playable stop, the board of a natural harmonic)
//   and winds/registergraph.js (W1: the register graph of the selected wind bars); keeping the
//   drawing decisions here makes them testable against the plugin's own layouts.
//---------------------------------------------------------

#include "playability.h"
#include "playabilitywinds.h"

#include <vector>
#include <QColor>
#include <QString>
#include <QStringList>

namespace Ms {

class Score;
class Part;

struct DrawItem {
      enum class Kind : char { LINE, RECT, CIRCLE, LABEL, META };
      Kind kind { Kind::LINE };
      double x1 { 0 }, y1 { 0 }, x2 { 0 }, y2 { 0 };   // LINE
      double x { 0 }, y { 0 }, w { 0 }, h { 0 };       // RECT (x, y, w, h), CIRCLE (x, y centre), TEXT (x, baseline y)
      double r { 0 };
      double width { 1 };           // line or ring width
      double opacity { 1 };
      QColor color;                 // LINE, TEXT
      QColor fill;                  // RECT, CIRCLE (invalid: none)
      QColor stroke;                // CIRCLE ring (invalid: none)
      QColor halo;                  // TEXT outline (invalid: none)
      QString text;
      double size { 10 };           // TEXT pixel size
      bool bold { false };
      int align { -1 };             // TEXT: -1 left, 0 centre, 1 right
      bool smooth { false };        // RECT drawn antialiased (the dynamic strip's edge)
      bool namesShown { false };    // META: the diagram names its notes itself
      };

typedef std::vector<DrawItem> DisplayList;

namespace Playability {

// a playable stop or a natural harmonic (ChordInfo::kind); empty below the minimum size
DisplayList layoutFingerboard(const ChordInfo& geom, double w, double h);
bool namesShown(const DisplayList& items);
// the diagram for the chord's kind: the fingerboard, the harp's pedals, the timpani, a keyboard hand,
// a trombone's slide, valve brass fingerings
DisplayList layoutDiagram(const ChordInfo& info, double w, double h);
// H1: harpists' pedal diagram (K&G p. 278): a line for the middle notch, a mark per pedal in the
// order D C B | E F G A, above the line up (flat), through it middle (natural), below down (sharp);
// the pedals changed for the chord highlighted
DisplayList layoutHarpPedals(const ChordInfo& info, double w, double h);
// P1: the drums side by side, largest left: range, tuning at the chord, the next retune and its time
DisplayList layoutTimpani(const ChordInfo& info, double w, double h);
// K1: a keyboard strip with the hand's notes, its span, and the octave, 9th and 10th from its lowest note
DisplayList layoutKeyboard(const ChordInfo& info, double w, double h);
// B4-B6 (diagrams-spec-brass.md): a horizontal slide strip, positions I-VII (♯ positions a little
// toward I), the note's positions per side: the standard filled, alternatives outlined, attachment
// extras faint; the travel from the previous note's position as an arrow
DisplayList layoutSlide(const ChordInfo& info, double w, double h);
// valve buttons (3, 4 or 5; the horn's thumb T first), pressed ones filled: the standard fingering
// large (the horn: its F and B♭ sides), the alternatives small in rows below, each with its labels
DisplayList layoutValves(const ChordInfo& info, double w, double h);

//---------------------------------------------------------
//   W1: the register graph of the selected wind notes' whole bars, every voice, one instrument
//   at a time (staves of one instrument share a graph)
//---------------------------------------------------------

struct WindNote {
      int p;                        // sounding pitch
      int s;                        // tick
      int l;                        // length in ticks
      int v;                        // track
      int slur;                     // index of the slur holding it in its track, or -1
      bool sel;
      };

struct WindGraphBand {
      int lo, hi;
      QString words;
      };

struct WindGraph {
      QString id;
      const WindData* data { nullptr };
      std::vector<int> staves;
      QStringList names, shorts;
      std::vector<WindNote> notes;
      bool hasSel { false };
      int lo { 999 }, hi { -1 };
      bool hasMsRange { false };
      int msLo { 0 }, msHi { 0 };
      QString chip, title;
      int axisLo { 0 }, axisHi { 0 };
      QString axisSrc;
      std::vector<WindGraphBand> bands;
      };

struct WindModel {
      int from { 0 }, to { 0 };
      std::vector<std::pair<int, int>> bars;      // number, tick
      bool clipped { false };
      int selFrom { -1 }, selTo { -1 };
      std::vector<WindGraph> graphs;
      int first { 0 };
      QString key;
      bool valid() const { return !graphs.empty(); }
      };

constexpr int WIND_MAX_BARS = 16;
// the model for the score's selection; invalid when it holds no wind notes. museScoreRange: an
// instrument with no range in the sourcebook takes MuseScore's (the plugin's panel), else the notes'
WindModel windModel(Score* score, bool museScoreRange = true);
DisplayList layoutWindGraph(const WindModel& model, int graph, double w, double h);
// the plugin's id for a MusicXML instrument id and the part's name ("Clarinet in A"), or empty
QString windResolve(const QString& instrumentId, const QString& name);
// the id of the part's instrument at a tick (the first by default), or NOT_ITS_INSTRUMENT: the staff is a percussion staff there, or the
// name contradicts it (nameContradicts; the long name decides, the part's name when that says nothing)
QString trustedId(const Part* part, const Fraction& tick = Fraction(-1, 1));
// the wind id of the instrument in force at a tick: its own id and long name, else the part's
QString windAt(const Part* part, int tick);

}     // namespace Playability
}     // namespace Ms
#endif
