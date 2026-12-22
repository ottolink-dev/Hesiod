/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#pragma once
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <QObject>
#include <QPointer>
#include <QString>

#include "nlohmann/json.hpp"

class QNetworkAccessManager;
class QNetworkReply;

namespace hesiod
{

// A report written by crash::install()'s handler, read back on the next start.
// Reading it also removes what could identify somebody: file paths and the name
// of the user's account. What is left is exactly what can be sent.
struct CrashReport
{
  std::filesystem::path                            file;
  std::string                                      reason;
  std::string                                      node; // being computed, if any
  std::vector<std::pair<std::string, std::string>> info; // version, gpu...
  std::vector<std::string>                         frames;
  std::string                                      log;

  static std::optional<CrashReport> read(const std::filesystem::path &file);

  nlohmann::json to_json(const std::string &comment) const;

  // the same, for reading: shown before anything is sent
  QString to_text() const;
};

// Paths cut from a line of the log, the account name replaced everywhere.
// Exposed for the tests.
std::string redact(const std::string &text, const std::string &user_name);

/**
 * @brief The reports waiting on disk, and sending those that were approved.
 *
 * A report is a .txt file until somebody agrees to send it; approve() turns it
 * into a .json file holding exactly what was shown. Only .json files are ever
 * sent, so one that could not go out (no connection) leaves with a later start
 * without asking again.
 */
class CrashReports : public QObject
{
  Q_OBJECT

public:
  CrashReports(std::filesystem::path  directory,
               QNetworkAccessManager *network,
               QObject               *parent = nullptr);
  ~CrashReports() override;

  // not decided yet, newest first; removes unreadable partial files
  std::vector<CrashReport> pending();

  void approve(const CrashReport &report, const std::string &comment);
  void discard(const CrashReport &report);

  // sends the approved reports one after the other
  void send_approved();

signals:
  void sent(int count);
  void send_failed(const QString &reason);

private:
  void send_next();

  std::filesystem::path              directory;
  QNetworkAccessManager             *network;
  QPointer<QNetworkReply>            reply;
  std::vector<std::filesystem::path> queue;
  int                                sent_count = 0;
  bool                               rescan_needed = false;
};

} // namespace hesiod
