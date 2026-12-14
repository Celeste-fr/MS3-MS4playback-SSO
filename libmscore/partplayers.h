//=============================================================================
//  MuseScore
//  Music Composition & Notation
//
//  This program is free software; you can redistribute it and/or modify
//  it under the terms of the GNU General Public License version 2
//  as published by the Free Software Foundation and appearing in
//  the file LICENCE.GPL
//=============================================================================

#ifndef __PARTPLAYERS_H__
#define __PARTPLAYERS_H__

//---------------------------------------------------------
//   Players per part (the owner, 2026-12-14: a string section's size is set on the staff, "way too hidden, why not just
//   adjust the individual staff / system"; it replaces the per-score [levels] stringSections Full / Chamber of
//   2026-11-16)
//
//   How many players a part on a sound library's string section has (the map's <Instrument strings players>: SSO's
//   five sections 16 / 14 / 12 / 10 / 8, Vial's SSO imitations the same). The composer's choice, fixed for the whole
//   piece; set in Staff/Part Properties › Players (mscore/editstaff.cpp), several selected parts at once. A part without
//   its own number plays the library's section as recorded. A number n plays every patch of the part
//       10 log10(n / n_library) dB
//   (players adding as incoherent powers, the same scaling as the section balance's section sizes and the divisi level:
//   an assumption, no measured data of sections of different sizes) by its gain stage, as the section level
//   (contextlevel.h › Players per part): hosted playback, the export, Live's plain set and route set (MuseScore's Utility),
//   MIDI out (CC7); the master trim counts it. Only levels change (no other samples, no other timbre). Solo strings,
//   the Strings Ensemble, other instruments and parts on MS3 / MS4 play as before.
//
//   Kept in the score as the metaTag "partPlayers" (MuseScore 3.6 keeps metaTags through a round trip), JSON:
//   [{"part": index, "name": part name, "players": n}], found again as partplayback.h's records are (findPart); left out
//   while no part has a number. Per part (its staves share one section); an excerpt's part is its master score's.
//---------------------------------------------------------

#include <map>
#include <vector>
#include <QString>

namespace Ms {

class Part;
class MasterScore;
namespace SoundLib { struct LibInstrument; }

namespace PartPlayers {

extern const char* const metaTag;
constexpr int MAX_PLAYERS = 99;

// the master score's parts with a number of their own
std::map<const Part*, int> read(const MasterScore* score);
// the metaTag's value for these numbers (empty: none)
QString write(const MasterScore* score, const std::map<const Part*, int>& players);
// a part's own number (its master part's); 0: the library's
int of(const Part* part);
// the players of the string section the part plays now (its library's patch for its instrument, the map's players);
// 0: it plays no library string section (Staff/Part Properties shows no Players then)
int libraryPlayers(const Part* part);
// the dB a patch of a part with that many players plays (10 log10(players / the map's players)); 0 when players is 0 or
// the patch is no string section with players
double db(int players, const SoundLib::LibInstrument& patch);
// the parts' own number set (0: the library's), as one undoable change of the metaTag (inside the caller's command)
void undoSet(MasterScore* score, const std::vector<const Part*>& parts, int players);

}     // namespace PartPlayers
}     // namespace Ms
#endif
