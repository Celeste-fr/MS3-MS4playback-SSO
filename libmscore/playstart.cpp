//=============================================================================
//  MuseScore
//  Music Composition & Notation
//
//  This program is free software; you can redistribute it and/or modify
//  it under the terms of the GNU General Public License version 2
//  as published by the Free Software Foundation and appearing in
//  the file LICENCE.GPL
//=============================================================================

#include "playstart.h"

#include "audio/midi/event.h"
#include "chord.h"
#include "note.h"
#include "repeatlist.h"
#include "score.h"

#include <algorithm>
#include <map>
#include <tuple>
#include <cstdlib>

namespace Ms {

//---------------------------------------------------------
//   writtenUtick
//    the unrolled tick a note is written at, among the passes of a repeat the one nearest the event
//    (which sits some tens of ms from it, 2 s at most)
//---------------------------------------------------------

int PlayStart::writtenUtick(const NPlayEvent& ev, int key) const
      {
      const Note* note = ev.note();
      if (!note || !note->chord())
            return -1;
      const int tick = note->chord()->tick().ticks();
      int best = -1;
      for (const RepeatSegment* s : _score->repeatList()) {
            if (tick < s->tick || tick >= s->tick + s->len())
                  continue;
            const int u = s->utick + (tick - s->tick);
            if (best < 0 || std::abs(u - key) < std::abs(best - key))
                  best = u;
            }
      return best < 0 ? _score->repeatList().tick2utick(tick) : best;
      }

//---------------------------------------------------------
//   PlayStart
//---------------------------------------------------------

PlayStart::PlayStart(const Score* score, const EventMap& events, int utick, double lookBackSeconds)
   : _utick(utick), _start(utick), _score(score)
      {
      if (!score || events.empty() || utick <= 0)
            return;
      const int from = std::max(0, score->utime2utick(score->utick2utime(utick) - lookBackSeconds));
      for (auto i = events.lower_bound(from); i != events.end() && i->first < utick; ++i) {
            const NPlayEvent& ev = i->second;
            if (ev.type() == ME_NOTEON && ev.velo() > 0 && !ev.librarySwitch() && writtenUtick(ev, i->first) >= utick) {
                  _start = i->first;        // (the events are in time order: the earliest)
                  return;
                  }
            }
      }

//---------------------------------------------------------
//   skips
//---------------------------------------------------------

bool PlayStart::skips(int key, const NPlayEvent& ev)
      {
      if (ev.restated())
            return key != _start;                 // (a chunk's restated state: only where playback starts)
      if (key >= _utick)
            return false;
      const int type = ev.type();
      if (type == ME_TICK1 || type == ME_TICK2)
            return true;
      if (type != ME_NOTEON && type != ME_NOTEOFF)
            return false;                         // state: controllers, bends, programs …
      if (ev.librarySwitch())
            return false;                         // a keyswitch is state too (its note off with it)
      const auto k = std::make_tuple(int(ev.channel()), ev.extPort(), ev.extChannel(), ev.pitch(), ev.libraryPatch());
      if (type == ME_NOTEON && ev.velo() > 0) {
            if (!_score || writtenUtick(ev, key) < _utick)
                  return true;                    // the previous notes: not started now
            _started.push_back(k);
            return false;
            }
      auto s = std::find(_started.begin(), _started.end(), k);
      if (s == _started.end())
            return true;                          // the note off of a note not started
      _started.erase(s);
      return false;
      }

//---------------------------------------------------------
//   inForce
//---------------------------------------------------------

std::vector<NPlayEvent> PlayStart::inForce(const EventMap& events, int before, bool bends, bool switches)
      {
      std::map<std::tuple<int, int, int, int>, std::pair<int, NPlayEvent>> last;    // channel, port, route channel, kind
      int index = 0;
      for (auto i = events.cbegin(); i != events.cend() && i->first < before; ++i, ++index) {
            const NPlayEvent& e = i->second;
            const bool bend = bends && e.type() == ME_PITCHBEND;
            const bool keyswitch = switches && e.librarySwitch() && e.type() == ME_NOTEON && e.velo() > 0;
            if (bend || keyswitch)
                  last[std::make_tuple(int(e.channel()), e.extPort(), e.extChannel(), int(e.type()))] = { index, e };
            }
      std::vector<std::pair<int, NPlayEvent>> ordered;
      for (const auto& l : last)
            ordered.push_back(l.second);
      std::sort(ordered.begin(), ordered.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
      std::vector<NPlayEvent> out;
      for (const auto& o : ordered) {
            NPlayEvent e(o.second);
            e.setRestated(false);
            out.push_back(e);
            if (e.type() == ME_NOTEON) {
                  e.setVelo(0);
                  out.push_back(e);
                  }
            }
      return out;
      }

}     // namespace Ms
