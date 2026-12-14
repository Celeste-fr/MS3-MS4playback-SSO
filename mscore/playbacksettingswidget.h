//=============================================================================
//  MuseScore
//  Music Composition & Notation
//
//  This program is free software; you can redistribute it and/or modify
//  it under the terms of the GNU General Public License version 2
//  as published by the Free Software Foundation and appearing in
//  the file LICENCE.GPL
//=============================================================================

#ifndef __PLAYBACKSETTINGSWIDGET_H__
#define __PLAYBACKSETTINGSWIDGET_H__

#include <functional>
#include <memory>
#include <QPointer>
#include <QWidget>

class QComboBox;
class QLabel;
class QTreeWidget;

namespace Ms {

namespace SoundLib { class Library; }

//---------------------------------------------------------
//   PlaybackSettingsWidget
//    Mixer › Advanced Options… › Playback adjustments: every setting of libmscore/playbacksettings.h by its
//    Playback::display() (group, label, named values in a combo box, else a spin box; the ini name at the end of the
//    tooltip), its value and where it comes from (Default, Sound library, Your settings = playback.ini). Global only
//    (the owner, 2026-12-14: "playback adjustments in advanced options should have NO score specific settings"): editing
//    a value writes it into playback.ini and reloads (every open score plays it), Reset sets the selected settings to
//    their defaults there; Open / Reload Settings File (playback.ini); the Preset box (Recommended / Library default)
//    rewrites playback.ini and reloads. No score's metaTag is read or written here; a score's own playback choices are
//    edited on the score (a part's players: Staff/Part Properties, partplayers.h)
//---------------------------------------------------------

class PlaybackSettingsWidget : public QWidget {
      Q_OBJECT

      std::shared_ptr<const SoundLib::Library> _library;
      QTreeWidget* _tree { nullptr };
      QLabel* _info { nullptr };
      QComboBox* _preset { nullptr };
      QLabel* _presetInfo { nullptr };
      bool _filling { false };

      double mapValue(const char* id) const;
      void setValue(const char* id, double value, bool reset);
      void fillPreset();

   protected:
      bool eventFilter(QObject* watched, QEvent* event) override;

   signals:
      void changed();

   public:
      PlaybackSettingsWidget(std::shared_ptr<const SoundLib::Library> library, QWidget* parent = nullptr);
      void refresh();
      };

} // namespace Ms
#endif
