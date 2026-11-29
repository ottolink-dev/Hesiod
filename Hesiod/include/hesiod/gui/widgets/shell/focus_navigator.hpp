/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#pragma once
#include <QObject>
#include <QPointer>

class QApplication;
class QKeyEvent;
class QWidget;

namespace hesiod
{

class FocusRing;

// Application-wide filter that makes the arrow keys work everywhere.
//
// A control uses the arrows it has a use for: a switch goes off and on, the
// graph tabs step to the next tab, a category of the node library opens its
// card. An arrow the focused control did not use is not thrown away: it moves
// the focus to the nearest control in that direction, by position on screen
// rather than by tab order, scrolling it into view if it has to. So Up and
// Down walk a panel of rows, and Left and Right move along a row of pictures.
//
// A plain button would otherwise treat the arrows as Tab and Shift+Tab; a
// button that has its own use for them says so with the dynamic property
// "hsdArrowKeys" and passes on the ones it does not use (event->ignore()).
//
// The ring: keyboard focus is shown by one gray outline (FocusRing) that
// glides from control to control, so no control has to paint its own. It
// appears when the keyboard moves the focus and is put away by the first
// mouse press. "hsdFocusRadius" gives a control's corner radius to the ring.
//
// Left alone: text being typed, lists and trees, the node graph and the 3D
// view, and anything while a popup is open: they have their own use for the
// arrows.
class FocusNavigator : public QObject
{
  Q_OBJECT

public:
  using QObject::QObject;

  static void install(QApplication &app);

protected:
  bool eventFilter(QObject *watched, QEvent *event) override;

private:
  bool key_press(QObject *watched, QKeyEvent *event);
  void show_ring(QWidget *target, bool glide);
  void hide_ring();
  void reseat_ring();

  bool                keyboard = false; // the last thing the user touched
  bool                reseat_queued = false;
  QPointer<FocusRing> ring;
  QPointer<QWidget>   ring_target;
};

} // namespace hesiod
