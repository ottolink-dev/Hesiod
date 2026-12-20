/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#pragma once
#include <chrono>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>

#include <QCryptographicHash>
#include <QObject>
#include <QPointer>
#include <QString>

#include "nlohmann/json.hpp"

#include "hesiod/app/online/build_info.hpp"

class QFile;
class QNetworkAccessManager;
class QNetworkReply;
class QProcess;

namespace hesiod
{

struct UpdateInfo
{
  std::string version;   // as the website names it, "0.7.0" or "dev-2026-12-21-..."
  std::string label;     // for people: "v0.7.0" or "Dev build of 21 Dec 2026"
  std::string channel;   // "stable" or "dev"
  std::string url;       // absolute address of the archive
  std::string changelog; // absolute address of its notes
  std::string sha256;    // lower-case hex, empty when the website has none
  qint64      size = 0;
};

// The newer build listed in the website's /api/releases, if there is one.
// Stable builds compare by version number. Dev builds share a version number for
// months, so they compare by commit and by day.
std::optional<UpdateInfo> find_update(const nlohmann::json &releases,
                                      const std::string    &channel,
                                      const std::string    &platform,
                                      const BuildInfo      &current,
                                      const std::string    &base_url);

// Numeric comparison of "0.10.0" and "0.9.1"; a pre-release ("0.7.0-rc1") comes
// before its release.
bool is_newer_version(const std::string &candidate, const std::string &current);

/**
 * @brief Finds, downloads and prepares updates.
 *
 * check() asks the website once. When there is something newer, changed() is
 * emitted and state() is Available. Nothing is downloaded until download() is
 * called, and nothing is replaced until install_on_exit() is followed by the
 * application quitting.
 */
class UpdateService : public QObject
{
  Q_OBJECT

public:
  enum class State
  {
    Idle,
    Checking,
    Available,
    Downloading,
    Unpacking,
    Ready, // unpacked and verified, waiting for a restart
  };

  explicit UpdateService(QNetworkAccessManager *network, QObject *parent = nullptr);
  ~UpdateService() override;

  State                            state() const { return this->current_state; }
  const std::optional<UpdateInfo> &info() const { return this->update; }

  // the reason the last check or download failed; empty after a success
  const QString &error() const { return this->last_error; }

  // "Automatic" follows the channel this build came from; returns true if changed
  bool set_channel(const std::string &setting);

  void check();
  void download();
  void cancel();

  // Whether this copy can replace itself. When it cannot, the reason is for the
  // person reading the dialog, which then offers the download page.
  bool can_install(QString *reason = nullptr) const;

  // starts the replacement; call once the application is certain to quit
  bool start_install();

  // Removes what earlier updates left in the staging folder, if it is at least
  // this old: a newer one may belong to another running Hesiod.
  static void clean_staging(std::chrono::hours min_age = std::chrono::hours(0));

signals:
  void changed();
  void check_finished();
  void progress(qint64 received, qint64 total);

private:
  void fail(const QString &message, State next);
  void on_downloaded();
  void on_unpacked(int exit_code);
  void set_state(State state);

  QNetworkAccessManager    *network;
  std::string               channel;
  State                     current_state = State::Idle;
  std::optional<UpdateInfo> update;
  QString                   last_error;
  bool                      list_outdated = false;        // a build changed since the check
  bool                      download_after_check = false; // resume download once re-checked
  QPointer<QNetworkReply>   reply;
  QPointer<QProcess>        unpacker;
  std::unique_ptr<QFile>    archive;
  QCryptographicHash        hash{QCryptographicHash::Sha256};
  std::filesystem::path     staged; // folder holding the new hesiod.exe
};

} // namespace hesiod
