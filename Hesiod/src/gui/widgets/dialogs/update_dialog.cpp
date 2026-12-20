/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <QDesktopServices>
#include <QHBoxLayout>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QUrl>
#include <QVBoxLayout>

#include "hesiod/app/hesiod_application.hpp"
#include "hesiod/app/online/update_service.hpp"
#include "hesiod/gui/widgets/controls/toggle_switch.hpp"
#include "hesiod/gui/widgets/dialogs/update_dialog.hpp"

namespace hesiod
{

namespace
{

QString megabytes(qint64 bytes) { return QString("%1 MB").arg(qRound(bytes / 1e6)); }

QString installed_version()
{
  const BuildInfo &build = BuildInfo::current();
  QString          text = QString("v%1").arg(QString::fromStdString(build.version));
  if (build.channel == "dev" && !build.date.empty())
    text += QString(", dev build of %1").arg(QString::fromStdString(build.date));
  return text;
}

} // namespace

UpdateDialog::UpdateDialog(UpdateService *service, bool skipped, QWidget *parent)
    : MessageDialog(parent,
                    Kind::Info,
                    "A new version of Hesiod is available",
                    "Your projects and settings stay as they are."),
      service(service)
{
  const UpdateInfo info = *service->info();
  QString          reason;
  this->installable = service->can_install(&reason);

  this->version_detail = this->add_detail("New", QString::fromStdString(info.label));
  this->add_detail("Installed", installed_version());
  if (info.size > 0)
    this->size_detail = this->add_detail("Download", megabytes(info.size));
  if (!this->installable)
    this->set_footnote(reason);

  this->status = new QLabel(this);
  this->status->setObjectName("messageText");
  this->status->setWordWrap(true);
  this->body()->addWidget(this->status);

  this->bar = new QProgressBar(this);
  this->bar->setTextVisible(false);
  this->bar->setFixedHeight(6);
  const auto &colors = HSD_CTX.app_settings.colors;
  this->bar->setStyleSheet(
      QString("QProgressBar { background: %1; border: none; border-radius: 3px; }"
              "QProgressBar::chunk { background: %2; border-radius: 3px; }")
          .arg(colors.bg_deep.name(), colors.accent.name()));
  this->body()->addWidget(this->bar);

  const QString skip_label = "Don't show this message again for this version";
  auto         *row = new QHBoxLayout();
  row->setSpacing(10);
  this->skip = new ToggleSwitch(this);
  this->skip->setChecked(skipped);
  this->skip->setAccessibleName(skip_label);
  row->addWidget(this->skip);
  row->addWidget(new QLabel(skip_label, this));
  row->addStretch(1);
  this->body()->addLayout(row);

  // stays open: reading the notes is part of deciding
  QPushButton *notes = this->add_button("What's new",
                                        Role::Secondary,
                                        false,
                                        false,
                                        false);
  QObject::connect(notes,
                   &QPushButton::clicked,
                   this,
                   [this]()
                   {
                     if (const auto &current = this->service->info())
                       QDesktopServices::openUrl(
                           QUrl(QString::fromStdString(current->changelog)));
                   });

  this->cancel = this->add_button("Later", Role::Secondary, false, true);
  this->action = this->add_button("Download", Role::Primary, true, false, false);

  QObject::connect(this->action,
                   &QPushButton::clicked,
                   this,
                   [this]()
                   {
                     const auto &current = this->service->info();
                     if (!current)
                       return;
                     if (!this->installable)
                     {
                       QDesktopServices::openUrl(
                           QUrl(QString::fromStdString(current->url)));
                       this->accept();
                     }
                     else if (this->service->state() == UpdateService::State::Ready)
                     {
                       this->restart = true;
                       this->accept();
                     }
                     else
                       this->service->download();
                   });

  QObject::connect(service, &UpdateService::changed, this, [this]() { this->refresh(); });
  QObject::connect(service,
                   &UpdateService::progress,
                   this,
                   [this](qint64 received, qint64 total)
                   { this->show_progress(received, total); });
  this->refresh();
}

bool UpdateDialog::skip_requested() const { return this->skip->isChecked(); }

void UpdateDialog::show_progress(qint64 received, qint64 total)
{
  if (total <= 0)
    return;
  this->bar->setRange(0, 1000);
  this->bar->setValue(int(1000.0 * double(received) / double(total)));
  this->status->setText(
      QString("Downloading, %1 of %2").arg(megabytes(received), megabytes(total)));
}

void UpdateDialog::refresh()
{
  using State = UpdateService::State;
  const State state = this->service->state();

  // gone while the dialog was open, e.g. another channel was chosen
  const auto &current = this->service->info();
  if (!current)
  {
    this->reject();
    return;
  }

  // keep details and installability in sync if a re-check replaced the release
  if (this->version_detail)
    this->version_detail->setText(QString::fromStdString(current->label));
  if (this->size_detail && current->size > 0)
    this->size_detail->setText(megabytes(current->size));

  QString reason;
  this->installable = this->service->can_install(&reason);
  this->set_footnote(this->installable ? QString() : reason);

  const bool busy = state == State::Downloading || state == State::Unpacking;
  this->bar->setVisible(busy);
  this->action->setEnabled(!busy);
  this->cancel->setText(busy ? "Hide" : "Later");

  switch (state)
  {
  case State::Downloading:
    this->action->setText("Downloading…");
    this->status->setText("Starting the download");
    this->bar->setRange(0, 0);
    break;
  case State::Unpacking:
    this->action->setText("Preparing…");
    this->status->setText("Verified. Unpacking the new version");
    this->bar->setRange(0, 0);
    break;
  case State::Ready:
    this->action->setText("Restart and update");
    this->status->setText("The new version is ready. Hesiod closes, updates and opens "
                          "again. You are asked about unsaved work first.");
    break;
  default:
    this->action->setText(!this->installable                 ? "Open download page"
                          : this->service->error().isEmpty() ? "Download"
                                                             : "Try again");
    this->status->setText(this->service->error());
    break;
  }
  this->status->setVisible(!this->status->text().isEmpty());
  this->adjustSize();
}

} // namespace hesiod
