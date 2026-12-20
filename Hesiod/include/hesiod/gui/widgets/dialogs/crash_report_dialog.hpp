/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#pragma once
#include <string>
#include <vector>

#include "hesiod/app/online/crash_report.hpp"
#include "hesiod/gui/widgets/dialogs/message_dialog.hpp"

class QPlainTextEdit;

namespace hesiod
{

class ToggleSwitch;

// Shown at the start after a crash: what happened, the exact text that would be
// sent, room for a sentence, and the choice. Nothing leaves the computer unless
// Send is pressed here, or "Always send" was chosen earlier.
class CrashReportDialog final : public MessageDialog
{
public:
  CrashReportDialog(const std::vector<CrashReport> &reports, QWidget *parent);

  enum class Choice
  {
    Later, // asked again at the next start
    Send,
    DontSend
  };

  Choice      choice() const;
  std::string comment() const;
  bool        always_send() const;

private:
  QPlainTextEdit *comment_edit = nullptr;
  ToggleSwitch   *always = nullptr;
  QPushButton    *send_button = nullptr;
  QPushButton    *dont_button = nullptr;
};

} // namespace hesiod
