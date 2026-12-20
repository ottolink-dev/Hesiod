/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

#include "meta_qt/ui/theme.hpp"

#include "hesiod/app/hesiod_application.hpp"
#include "hesiod/gui/widgets/controls/toggle_switch.hpp"
#include "hesiod/gui/widgets/dialogs/crash_report_dialog.hpp"
#include "hesiod/gui/widgets/utils/gui_utils.hpp"

namespace hesiod
{

CrashReportDialog::CrashReportDialog(const std::vector<CrashReport> &reports,
                                     QWidget                        *parent)
    : MessageDialog(parent,
                    Kind::Warning,
                    "Hesiod closed unexpectedly",
                    "Sending the report helps to find the cause. It contains no "
                    "project data, file paths or account name.")
{
  this->set_card_width(540);

  const CrashReport &latest = reports.front();
  this->add_detail("What happened", QString::fromStdString(latest.reason));
  if (!latest.node.empty())
    this->add_detail("Node", QString::fromStdString(latest.node));
  if (reports.size() > 1)
    this->add_detail("Reports", QString::number(reports.size()));

  const auto &colors = HSD_CTX.app_settings.colors;
  const QString
      css = QString("QPlainTextEdit { background: %1; color: %2; border: 1px solid %3; "
                    "border-radius: 8px; padding: 6px; }")
                .arg(colors.bg_deep.name(),
                     colors.text_primary.name(),
                     panel_border_color().name());

  this->comment_edit = new QPlainTextEdit(this);
  this->comment_edit->setPlaceholderText("What were you doing? (optional)");
  this->comment_edit->setAccessibleName("What were you doing?");
  this->comment_edit->setTabChangesFocus(true);
  this->comment_edit->setFixedHeight(64);
  this->comment_edit->setStyleSheet(css);
  this->body()->addWidget(this->comment_edit);

  // every report, word for word: what is shown is what is sent
  QString text;
  for (const CrashReport &report : reports)
    text += (text.isEmpty() ? "" : "\n\n----------\n\n") + report.to_text();
  auto *contents = new QPlainTextEdit(text, this);
  contents->setReadOnly(true);
  contents->setLineWrapMode(QPlainTextEdit::NoWrap);
  contents->setFont(meta::qt::mono_font(11));
  contents->setAccessibleName("Contents of the report");
  contents->setFixedHeight(220);
  contents->setStyleSheet(css);
  contents->hide();
  this->body()->addWidget(contents);

  auto *row = new QHBoxLayout();
  row->setSpacing(10);
  this->always = new ToggleSwitch(this);
  this->always->setAccessibleName("Always send crash reports");
  row->addWidget(this->always);
  row->addWidget(new QLabel("Always send, without asking", this));
  row->addStretch(1);
  this->body()->addLayout(row);

  this->set_footnote("You can change this in Application Settings, Updates and privacy.");

  QPushButton *view = this->add_button("View report",
                                       Role::Secondary,
                                       false,
                                       false,
                                       false);
  QObject::connect(view,
                   &QPushButton::clicked,
                   this,
                   [this, view, contents]()
                   {
                     const bool show = contents->isHidden();
                     contents->setVisible(show);
                     view->setText(show ? "Hide report" : "View report");
                     this->adjustSize();
                   });

  this->dont_button = this->add_button("Don't send", Role::Secondary);
  this->send_button = this->add_button("Send report", Role::Primary, true);
}

CrashReportDialog::Choice CrashReportDialog::choice() const
{
  if (this->clicked_button() == this->send_button)
    return Choice::Send;
  if (this->clicked_button() == this->dont_button)
    return Choice::DontSend;
  return Choice::Later;
}

std::string CrashReportDialog::comment() const
{
  return this->comment_edit->toPlainText().trimmed().toStdString();
}

bool CrashReportDialog::always_send() const { return this->always->isChecked(); }

} // namespace hesiod
