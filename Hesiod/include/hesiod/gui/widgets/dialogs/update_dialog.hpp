/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#pragma once
#include "hesiod/gui/widgets/dialogs/message_dialog.hpp"

class QProgressBar;

namespace hesiod
{

class ToggleSwitch;
class UpdateService;

// What the update button opens: which version there is, and one button that moves
// along with the service: download, then restart. Closing it does not stop a
// download; opening it again shows where things are.
class UpdateDialog final : public MessageDialog
{
public:
  UpdateDialog(UpdateService *service, bool skipped, QWidget *parent);

  // the user asked for the restart that puts the new version in place
  bool restart_requested() const { return this->restart; }

  // "Don't show this message again for this version"
  bool skip_requested() const;

private:
  void refresh();
  void show_progress(qint64 received, qint64 total);

  UpdateService *service;
  QLabel        *version_detail = nullptr;
  QLabel        *size_detail = nullptr;
  QLabel        *status = nullptr;
  QProgressBar  *bar = nullptr;
  ToggleSwitch  *skip = nullptr;
  QPushButton   *action = nullptr;
  QPushButton   *cancel = nullptr;
  bool           installable = false;
  bool           restart = false;
};

} // namespace hesiod
