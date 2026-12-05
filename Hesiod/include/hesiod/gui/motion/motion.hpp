/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
// Motion: the durations and curves every transition uses, and a small value
// animator driven by one shared clock.
//
// Personality: calm with a little life, but never in the way. Hover and press
// answer at once (under a tenth of a second), popups and sections open in
// about 150 ms and close faster; nothing waits before it starts. Things arrive
// and decelerate, leave a little faster. Hover and press fades back out on a
// decelerating curve too, so the change shows on the first frame. Toggles,
// segment indicators and toasts move on a damped spring; nothing else
// overshoots: a menu or a slider that bounces makes the user wait to see where
// it ends up.
//
// Every Anim honours interface.enable_ui_animations through
// motion::set_enabled(): with motion off, to() lands on its end state at once
// and reports completion, so callers need no second code path.
#pragma once
#include <functional>
#include <memory>
#include <vector>

#include <QEasingCurve>

class QWidget;

namespace hesiod
{

namespace motion
{

// milliseconds, before the global time scale
constexpr int hover_in = 60;
constexpr int hover_out = 110;
constexpr int press_in = 50;
constexpr int press_out = 100;
constexpr int focus_in = 90;
constexpr int focus_out = 80;
constexpr int focus_glide = 100; // the focus ring, from a control to the next
constexpr int popup_in = 140;
constexpr int popup_out = 100;
constexpr int tip_dwell = 500;
constexpr int tip_dwell_next = 90; // moving from one tool to its neighbour
constexpr int tip_in = 100;
constexpr int tip_out = 80;
constexpr int modal_in = 150;
constexpr int modal_out = 110;
constexpr int toast_in = 260;
constexpr int toast_out = 120;
constexpr int toast_dwell = 4200;
constexpr int window_in = 150;
constexpr int window_out = 110;
constexpr int segment = 220;
constexpr int toggle = 200;
constexpr int section_in = 150;
constexpr int section_out = 110;
constexpr int value = 150; // a control gliding to a value set from outside
constexpr int theme = 200; // colourway crossfade

// the shell's menus and status bar
constexpr int menu_glide = 70;   // a menu's highlight, from a row to its neighbor
constexpr int status_in = 140;   // a status bar message arriving
constexpr int status_aside = 70; // a status bar message stepping aside for the next
constexpr int status_out = 260;  // a status bar message whose time is up

// the floating toolbars, the graph tabs and the build progress
constexpr int rail_hover_glide = 90;   // a toolbar's hover plate, from a tool to the next
constexpr int rail_active_glide = 100; // its active plate, to the tool chosen
constexpr int rail_active_in = 90;
constexpr int rail_active_out = 100;
constexpr int rail_morph = 140;  // a toolbar changing length (its tools changed)
constexpr int rail_fold = 70;    // a dropped toolbar folding before its flight
constexpr int rail_lift = 110;   // a toolbar folding to a square as a drag starts
constexpr int rail_flight = 140; // the folded square flying to where it was dropped
constexpr int rail_unfold = 150; // and opening there
constexpr int snap_glide = 100;  // the snap guide, from a spot to the next
constexpr int snap_in = 90;
constexpr int snap_out = 80;
constexpr int tab_rise = 120;       // a graph tab becoming current
constexpr int tab_settle = 100;     // the one that was current, sitting back
constexpr int build_fill = 120;     // the build progress bar, to the next step
constexpr int build_fill_last = 80; // the bar running to its end as the build finishes
constexpr int stop_warm_in = 100;   // the stop tool taking the building color
constexpr int stop_warm_out = 160;  // and giving it back

// the start screen and the splash before it
constexpr int start_brand_in = 150; // the name of the application arriving
constexpr int start_part_in = 150;  // an action, a recent project or a picture arriving
constexpr int start_tile_zoom_in = 140; // a picture drawing closer under the pointer
constexpr int start_tile_zoom_out = 120;
constexpr int start_scroll_glide = 130; // the pictures gliding to a wheel notch
constexpr int splash_out = 150; // the splash fading as the start screen or window comes

// the node library in the graph editor
constexpr int library_fold = 130;      // folding to its icons, as one picture
constexpr int library_unfold = 150;    // and back
constexpr int library_fold_lead = 16;  // the picture stands still while the click settles
constexpr int library_fold_live = 130; // folding the widgets themselves (no picture)
constexpr int library_unfold_live = 150;
constexpr int library_show = 150;          // View > Node Library: sliding in
constexpr int library_hide = 110;          // and out
constexpr int library_scroll_glide = 110;  // the rows gliding to a wheel notch
constexpr int library_page_glide = 130;    // a click beside the scrollbar's thumb
constexpr int library_scroll_linger = 700; // the thumb stays forward after scrolling
constexpr int library_flyout_in = 110;     // a category's card arriving beside the rail
constexpr int library_flyout_out = 80;     // and going
constexpr int library_flyout_glide = 100;  // the open card moving to another category
constexpr int library_flyout_swap = 90;    // its rows changing on the way
constexpr int library_flyout_settle = 90;  // a card that was leaving, coming back
constexpr int library_flyout_plate = 60;   // its highlight, from a row to the next
constexpr int library_flyout_scroll = 100; // its rows gliding to a wheel notch
constexpr int library_sub_open = 45;  // a sub-list, after the pointer rests on its row
constexpr int library_sub_close = 80; // and closing, once the pointer has left
constexpr int library_flyout_thumb_in = 90;   // the card's scrollbar under the pointer
constexpr int library_flyout_thumb_wake = 80; // and while scrolling
constexpr int library_flyout_thumb_out = 160;
constexpr int library_flyout_linger = 650; // the thumb stays forward after scrolling

const QEasingCurve &enter();  // (.22, 1, .36, 1)   decelerate into place
const QEasingCurve &leave();  // (.4, 0, .9, .6)     gather speed and go
const QEasingCurve &change(); // (.45, 0, .15, 1)   between two resting states
const QEasingCurve &spring(); // damped spring: from rest, ~5 % past, settle

// 1 = normal; larger values slow every transition down (for inspecting them)
double time_scale();
void   set_time_scale(double scale);

// false: every transition lands on its end state at once
bool enabled();
void set_enabled(bool enabled);

// honours the operating system's "show animations" preference
bool system_prefers_motion();

// How evenly the animation steps have been spaced since start: the number
// that decides whether motion looks smooth. For diagnostics.
struct FramePacing
{
  int    frames = 0;
  double mean_ms = 0.0;
  double deviation_ms = 0.0;
  double worst_ms = 0.0;
  bool   display_locked = false;
};
FramePacing frame_pacing();

// Qt's own animations -- QVariantAnimation, QPropertyAnimation and everything
// built on them, in this application and in the libraries it uses -- are by
// default stepped by a plain 16 ms timer, which drifts against the display
// and stutters exactly as described above. After this call they are stepped
// by the same display-locked clock as every Anim, so a section opening or a
// switch thrown in a library widget is as even as the motion drawn here.
// Call once, after the application object exists.
void drive_qt_animations();

} // namespace motion

// One animated number. Retargeting starts from the value currently shown, so
// an interrupted transition never jumps.
class Anim
{
public:
  explicit Anim(double initial = 0.0);
  // convenience: repaint this widget on every step
  explicit Anim(QWidget *repaint, double initial = 0.0);
  ~Anim();

  Anim(const Anim &) = delete;
  Anim &operator=(const Anim &) = delete;

  double value() const { return this->current; }
  double target() const { return this->end; }
  bool   running() const { return this->active; }

  void set(double value); // no transition
  void to(double target, int duration_ms, const QEasingCurve &curve);

  // Either may retarget the Anim or destroy its owner: both are called through
  // a copy, and nothing is read from the Anim afterwards without checking.
  std::function<void()> on_tick;
  std::function<void()> on_done;

private:
  friend class AnimClock;
  void step(qint64 now_ns);

  double       current = 0.0;
  double       start = 0.0;
  double       end = 0.0;
  qint64       start_ns = 0;
  qint64       duration_ns = 0;
  QEasingCurve curve;
  bool         active = false;
  unsigned     run = 0; // bumped by every set()/to(): a stale completion is dropped
  std::shared_ptr<bool> alive = std::make_shared<bool>(true);
};

// Which item of a widget is under the pointer, when the widget paints many
// items itself (a toolbar's tools, a list's rows). The item the pointer just
// left fades out while the one it entered fades in, so moving along a row of
// tools leaves a short trail instead of a highlight that jumps.
class HotTrack
{
public:
  explicit HotTrack(QWidget *repaint);
  ~HotTrack();

  HotTrack(const HotTrack &) = delete;
  HotTrack &operator=(const HotTrack &) = delete;

  void   set(int index); // -1: nothing
  int    index() const { return this->current; }
  double heat(int index) const; // 0 cold .. 1 under the pointer

private:
  struct Entry
  {
    int                   index = -1;
    std::unique_ptr<Anim> anim;
  };

  QWidget           *widget = nullptr;
  std::vector<Entry> entries;
  int                current = -1;
};

} // namespace hesiod
