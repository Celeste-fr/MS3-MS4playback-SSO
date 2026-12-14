//=============================================================================
//  MuseScore
//  Music Composition & Notation
//
//  This program is free software; you can redistribute it and/or modify
//  it under the terms of the GNU General Public License version 2
//  as published by the Free Software Foundation and appearing in
//  the file LICENCE.GPL
//=============================================================================

#ifndef __PLAYERSSPINBOX_H__
#define __PLAYERSSPINBOX_H__

#include <QSpinBox>

namespace Ms {

//---------------------------------------------------------
//   PlayersSpinBox
//    Staff/Part Properties › Players (libmscore/partplayers.h): 0 is the sound library's own section, shown as its
//    count ("16 (sound library)", the special value text); a step from it starts at that count (up: 17, down: 15),
//    not at 1
//---------------------------------------------------------

class PlayersSpinBox : public QSpinBox {
      int _library { 0 };

   protected:
      StepEnabled stepEnabled() const override
            {
            if (value() == minimum() && _library > 0)
                  return StepUpEnabled | StepDownEnabled;
            return QSpinBox::stepEnabled();
            }

   public:
      PlayersSpinBox(QWidget* parent = nullptr) : QSpinBox(parent) {}
      void setLibraryPlayers(int n) { _library = n; }
      void stepBy(int steps) override
            {
            if (value() == minimum() && _library > 0) {
                  setValue(qBound(minimum() + 1, _library + steps, maximum()));
                  selectAll();
                  return;
                  }
            QSpinBox::stepBy(steps);
            }
      };

} // namespace Ms
#endif
