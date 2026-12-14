//=============================================================================
//  MuseScore
//  Music Composition & Notation
//
//  This program is free software; you can redistribute it and/or modify
//  it under the terms of the GNU General Public License version 2
//  as published by the Free Software Foundation and appearing in
//  the file LICENCE.GPL
//=============================================================================

#ifndef __PLAYBACKSETTINGS_H__
#define __PLAYBACKSETTINGS_H__

//---------------------------------------------------------
//   Playback adjustments, configurable (the owner, 2026-10-01: "make all the playback adjustments we made
//   fully configurable … and editable in an ini file"). docs/PLAYBACK_SETTINGS.md lists every adjustment.
//
//   Three layers, each over the one before:
//     1. built-in defaults (definitions(); for a few, the sound library map's value:
//        <Onset early>, <Tuning tolerance tail maxLanes>)
//     2. the global ini file, playback.ini in MuseScore's data folder (Windows:
//        %LOCALAPPDATA%\MuseScore\MuseScore3Evo\playback.ini), written with every key, its default and a
//        comment when missing; never overwritten. Read at start and by reload() (Edit › Reload Playback
//        Settings, Mixer › Advanced Options…): a reload renders again
//     3. the score's own values, for tools and tests only: setScoreOverrides (in memory, never saved), and the two
//        older per-score metaTags (soundLibraryOnsetEarly, soundLibraryLanes; soundLibraryLegatoEarly ignored since
//        2026-10-07), still read from a score that has them, no longer written by any panel. The score metaTag
//        "playbackSettings" is ignored since 2026-12-14 (the owner: "playback adjustments in advanced options should have
//        NO score specific settings"); a score keeps it untouched (MuseScore 3.6 round trip), and no panel writes it.
//        Per-score playback choices are edited where the score is: a part's players in Staff/Part Properties
//        (partplayers.h), phrase marks, lanes
//   MS_PLAYBACK_SETTINGS ("id=value;..." or "@<file>"): values over the ini for the whole process (tools' variants)
//   Per-patch tables (map data: legato delays, onsets, shorts' from=) can be overridden in the ini only,
//   by patch name: [legato.delay], [heldNotes.onset], [shorts.from] (see the generated file).
//---------------------------------------------------------

#include <QString>
#include <QStringList>
#include <map>
#include <utility>
#include <vector>

namespace Ms {

class Score;
class MasterScore;

namespace Playback {

struct Definition {
      const char* id;               // "section/key"
      double value;                 // built-in default (NaN: the sound library map's)
      double min;
      double max;
      const char* unit;             // "ms", "%", "ticks", "on/off" …
      const char* comment;          // for the ini and the UI
      bool perScore;                // false: global only (hosting: one plug-in instance for every score)
      bool mapDefault() const;
      };

const std::vector<Definition>& definitions();
const Definition* definition(const QString& id);

// how the playback adjustments panel (Mixer › Advanced Options…) shows a setting; every text is the source text of a
// translation in context "playbackSettings" (QCoreApplication::translate). Display only: ids, ini and values unchanged
struct Display {
      const char* id;                     // the Definition's
      const char* group;                  // group title, one of displayGroups()
      const char* label;
      const char* tooltip;                // one plain line (the panel adds the ini name)
      std::vector<const char*> values;    // names of the values min, min + 1 … (empty: a number; on/off settings: Off / On)
      const char* special = nullptr;      // shown in place of the minimum ("Automatic", "Off" …); nullptr: the number
      };
const std::vector<const char*>& displayGroups();      // the panel's groups, in order
const Display* display(const char* id);               // nullptr: none (the panel shows the id)

enum class Source : signed char { DEFAULT, MAP, INI, SCORE };
QString sourceName(Source s);

// the effective value: the score's overrides (tools, tests), else the ini's, else mapValue when the default is the map's (and the map
// gives one: >= 0), else the built-in default
double value(const char* id, const Score* score = nullptr, double mapValue = -1);
bool on(const char* id, const Score* score = nullptr);
Source source(const char* id, const Score* score = nullptr, double mapValue = -1);

// the ini
void setIniPath(const QString& path);           // reads it (writes it with the defaults if missing)
QString iniPath();
void reload();                                  // reads it again
int generation();                               // changes at each read (the renderer renders again)
QStringList warnings();                         // unknown keys, bad values (also logged)
QString iniTemplate();                          // the file as written when missing
bool iniHas(const char* id);
double iniValue(const char* id);

// presets: a few settings set together in playback.ini (the owner, 2026-10-07: "library default, and recommended")
struct Preset {
      const char* id;                                   // "recommended", "library"
      const char* name;                                 // for menus
      std::vector<std::pair<const char*, double>> values;   // setting id -> value; the others are left as they are
      };
const std::vector<Preset>& presets();
// the preset's keys written into the ini file's text (comments and other lines kept; a missing key or section is added)
QString applyPresetToText(const QString& text, const Preset& preset);
// the file rewritten from iniTemplate() (every key at its default) with the preset's values; the old file kept as
// <path>.bak. false when it can't be written. Does not reload.
bool applyPreset(const QString& id, const QString& path = QString());
// the preset the ini's values match ("" : custom); a key not in the ini counts as the map's (Recommended: SSO's 100)
QString detectPreset(const std::map<QString, double>& iniValues);
QString currentPreset();                                // for the ini now read
// the preset's keys the score overrides (own value or the older metaTag)
QStringList presetKeysOverriddenBy(const Score* score);

// per-patch tables (ini only): text by patch ("Violins 2 - Performance") or "patch|articulation"; an
// offset ("+25", "-30": ms added) or a whole table ("-12:240 -7:280 …" / one number)
QString patchEntry(const char* table, const QString& patch, const QString& articulation = QString());
double adjust(const char* table, const QString& patch, const QString& articulation, int key, double mapValue);

// the score layer: values of a score's own for tools and tests (MS_DUMP_SETTINGS, the even levels' job's renders), in
// memory only, never saved ("id=value;...", as the old metaTag; "": none). forgetScore: the score is deleted
extern const char* metaTag;                     // "playbackSettings": the old score metaTag, ignored since 2026-12-14
void setScoreOverrides(const Score* score, const QString& text);
QString scoreOverrides(const Score* score);
void forgetScore(const MasterScore* score);
std::map<QString, double> scoreValues(const Score* score);
QString writeScoreValues(const std::map<QString, double>& values);   // "" when none
// a setting written into playback.ini (path: the ini read now), its other lines kept; reset: the key at its default (a
// map default: no value). Does not reload. false when it can't be written
bool setIniValue(const char* id, double value, bool reset = false, const QString& path = QString());
// the older per-score metaTags that are this layer for their settings (legato/early, heldNotes/early,
// tuning/tolerance, tuning/tail, tuning/maxLanes)
bool hasOwnMetaTag(const char* id);

// test hook: the ini's values set directly (no file)
void setIniValuesForTest(const std::map<QString, QString>& values);

} // namespace Playback
} // namespace Ms
#endif
