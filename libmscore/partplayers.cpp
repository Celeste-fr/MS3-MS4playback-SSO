//=============================================================================
//  MuseScore
//  Music Composition & Notation
//
//  This program is free software; you can redistribute it and/or modify
//  it under the terms of the GNU General Public License version 2
//  as published by the Free Software Foundation and appearing in
//  the file LICENCE.GPL
//=============================================================================

#include "partplayers.h"
#include "partplayback.h"
#include "part.h"
#include "score.h"
#include "soundlibrary.h"
#include "undo.h"

#include <cmath>
#include <set>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace Ms {
namespace PartPlayers {

const char* const metaTag = "partPlayers";

std::map<const Part*, int> read(const MasterScore* score)
      {
      std::map<const Part*, int> out;
      if (!score)
            return out;
      const QString tag = score->metaTag(metaTag);
      if (tag.isEmpty())
            return out;
      const QJsonArray list = QJsonDocument::fromJson(tag.toUtf8()).array();
      for (const QJsonValue& v : list) {
            const QJsonObject o = v.toObject();
            const int n = o.value("players").toInt(0);
            if (n < 1)
                  continue;
            const Part* part = PartPlaybackModes::findPart(score, o.value("part").toInt(-1), o.value("name").toString(),
                                                           [&out](const Part* p) { return out.count(p) > 0; });
            if (part)
                  out[part] = std::min(n, MAX_PLAYERS);
            }
      return out;
      }

QString write(const MasterScore* score, const std::map<const Part*, int>& players)
      {
      QJsonArray list;
      const QList<Part*>& parts = score->parts();
      for (int i = 0; i < parts.size(); ++i) {
            auto it = players.find(parts[i]);
            if (it == players.end() || it->second < 1)
                  continue;
            QJsonObject o;
            o["part"] = i;
            o["name"] = parts[i]->partName();
            o["players"] = std::min(it->second, MAX_PLAYERS);
            list.append(o);
            }
      return list.isEmpty() ? QString() : QString::fromUtf8(QJsonDocument(list).toJson(QJsonDocument::Compact));
      }

int of(const Part* part)
      {
      const Part* master = PartPlaybackModes::masterPart(part);
      if (!master || !master->score())
            return 0;
      const std::map<const Part*, int> all = read(master->score()->masterScore());
      auto it = all.find(master);
      return it == all.end() ? 0 : it->second;
      }

int libraryPlayers(const Part* part)
      {
      const Part* master = PartPlaybackModes::masterPart(part);
      if (!master)
            return 0;
      const std::shared_ptr<const SoundLib::Library> library = SoundLib::libraryOf(master);
      if (!library)
            return 0;
      const SoundLib::LibInstrument* patch = library->match(master->instrument(), master);
      return patch && patch->stringSection > 0 && patch->players > 0 ? patch->players : 0;
      }

double db(int players, const SoundLib::LibInstrument& patch)
      {
      if (players < 1 || patch.stringSection <= 0 || patch.players <= 0)
            return 0.0;
      return 10.0 * std::log10(double(players) / patch.players);
      }

void undoSet(MasterScore* score, const std::vector<const Part*>& parts, int players)
      {
      if (!score)
            return;
      std::map<const Part*, int> all = read(score);
      for (const Part* p : parts) {
            const Part* master = PartPlaybackModes::masterPart(p);
            if (players > 0)
                  all[master] = std::min(players, MAX_PLAYERS);
            else
                  all.erase(master);
            }
      const QString value = write(score, all);
      QMap<QString, QString> tags = score->metaTags();
      if (value.isEmpty())
            tags.remove(metaTag);
      else
            tags.insert(metaTag, value);
      if (tags != score->metaTags())
            score->undo(new ChangeMetaTags(score, tags));
      }

}     // namespace PartPlayers
}     // namespace Ms
