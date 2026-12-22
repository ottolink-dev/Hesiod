/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <algorithm>
#include <fstream>
#include <regex>
#include <sstream>
#include <string_view>
#include <system_error>
#include <utility>

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>

#include "hesiod/app/online/build_info.hpp"
#include "hesiod/app/online/crash_report.hpp"
#include "hesiod/logger.hpp"

namespace fs = std::filesystem;

namespace hesiod
{

namespace
{

constexpr size_t kMaxComment = 2000;
constexpr int    kSendTimeoutMs = 20000;

std::string account_name()
{
  for (const char *variable : {"USERNAME", "USER"})
    if (const QString name = qEnvironmentVariable(variable); !name.isEmpty())
      return name.toStdString();
  return "";
}

// The log is written in whatever encoding a library chose; JSON must be UTF-8.
std::string valid_utf8(const std::string &text)
{
  return QString::fromUtf8(text.data(), qsizetype(text.size())).toStdString();
}

std::vector<fs::path> files_with(const fs::path &directory, const char *extension)
{
  std::vector<fs::path> files;
  std::error_code       ec;
  for (const auto &entry : fs::directory_iterator(directory, ec))
    if (entry.path().extension() == extension)
      files.push_back(entry.path());
  std::sort(files.rbegin(), files.rend()); // named by time
  return files;
}

} // namespace

std::string redact(const std::string &text, const std::string &user_name)
{
  // From the start of an absolute path to the end of its line: file names may
  // contain spaces, so there is no telling where a path stops.
  static const std::regex path(
      R"([A-Za-z]:[\\/]|\\\\[^\\/\s]+\\|/(?:home|Users|root|media|mnt|Volumes|tmp|var|run/media)/)");

  std::istringstream in(text);
  std::string        out;
  std::string        line;
  while (std::getline(in, line))
  {
    if (std::smatch match; std::regex_search(line, match, path))
      line = match.prefix().str() + "<path>";

    // very short names would match inside ordinary words
    if (user_name.size() >= 3)
      for (size_t at = 0; (at = line.find(user_name, at)) != std::string::npos;)
      {
        line.replace(at, user_name.size(), "<user>");
        at += 6;
      }
    out += line + "\n";
  }
  if (!out.empty() && !text.ends_with('\n'))
    out.pop_back();
  return out;
}

std::optional<CrashReport> CrashReport::read(const fs::path &file)
{
  std::ifstream f(file, std::ios::binary);
  if (!f)
    return std::nullopt;

  const std::string user = account_name();
  CrashReport       report;
  report.file = file;

  std::string line;
  while (std::getline(f, line))
  {
    if (line == "log:")
    {
      std::stringstream rest;
      rest << f.rdbuf();
      report.log = redact(valid_utf8(rest.str()), user);
      break;
    }
    const size_t at = line.find('=');
    if (at == std::string::npos)
      continue;
    const std::string key = line.substr(0, at);
    const std::string value = redact(valid_utf8(line.substr(at + 1)), user);

    if (key == "reason")
      report.reason = value;
    else if (key == "node")
      report.node = value;
    else if (key == "frame")
      report.frames.push_back(value);
    else if (!value.empty())
      report.info.emplace_back(key, value);
  }

  if (report.reason.empty())
    return std::nullopt; // cut short before anything useful was written
  return report;
}

nlohmann::json CrashReport::to_json(const std::string &comment) const
{
  nlohmann::json json;
  json["reason"] = this->reason;
  json["node"] = this->node;
  json["frames"] = this->frames;
  json["log"] = this->log;
  json["comment"] = valid_utf8(comment.substr(0, kMaxComment));
  for (const auto &[key, value] : this->info)
    json["info"][key] = value;
  return json;
}

QString CrashReport::to_text() const
{
  std::ostringstream out;
  out << "reason: " << this->reason << "\n";
  if (!this->node.empty())
    out << "node: " << this->node << "\n";
  for (const auto &[key, value] : this->info)
    out << key << ": " << value << "\n";
  out << "\nwhere:\n";
  for (const std::string &frame : this->frames)
    out << "  " << frame << "\n";
  out << "\nlast messages:\n" << this->log;
  return QString::fromStdString(out.str());
}

CrashReports::CrashReports(fs::path               directory,
                           QNetworkAccessManager *network,
                           QObject               *parent)
    : QObject(parent), directory(std::move(directory)), network(network)
{
}

CrashReports::~CrashReports()
{
  if (QPointer<QNetworkReply> r = this->reply)
  {
    this->reply.clear();
    r->abort();
  }
}

std::vector<CrashReport> CrashReports::pending()
{
  std::vector<CrashReport> reports;
  for (const fs::path &file : files_with(this->directory, ".txt"))
  {
    if (auto report = CrashReport::read(file))
      reports.push_back(std::move(*report));
    else
    {
      std::error_code ec;
      fs::remove(file, ec);
    }
  }
  return reports;
}

void CrashReports::approve(const CrashReport &report, const std::string &comment)
{
  fs::path target = report.file;
  target.replace_extension(".json");
  {
    std::ofstream f(target, std::ios::binary | std::ios::trunc);
    f << report.to_json(comment).dump();
    if (!f)
    {
      Logger::log()->error("CrashReports::approve: could not write {}", target.string());
      return;
    }
  }
  this->discard(report);
}

void CrashReports::discard(const CrashReport &report)
{
  std::error_code ec;
  fs::remove(report.file, ec);
  if (ec)
    Logger::log()->warn("CrashReports::discard: {}", ec.message());
}

void CrashReports::send_approved()
{
  if (this->reply)
  {
    this->rescan_needed = true;
    return;
  }
  this->rescan_needed = false;
  this->queue = files_with(this->directory, ".json");
  this->sent_count = 0;
  this->send_next();
}

void CrashReports::send_next()
{
  while (!this->queue.empty())
  {
    const fs::path file = this->queue.back(); // oldest first
    this->queue.pop_back();

    std::ifstream f(file, std::ios::binary);
    if (!f)
      continue;

    std::stringstream body;
    body << f.rdbuf();
    f.close();

    QNetworkRequest request(QUrl(QString::fromStdString(service_url() + "/api/crash")));
    request.setHeader(QNetworkRequest::UserAgentHeader,
                      QString::fromStdString(service_user_agent()));
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setTransferTimeout(kSendTimeoutMs);

    QNetworkReply *r = this->network->post(request,
                                           QByteArray::fromStdString(body.str()));
    this->reply = r;
    this->connect(r,
                  &QNetworkReply::finished,
                  this,
                  [this, r, file]()
                  {
                    r->deleteLater();
                    if (this->reply != r)
                      return;
                    this->reply.clear();

                    const int status = r->attribute(
                                            QNetworkRequest::HttpStatusCodeAttribute)
                                           .toInt();
                    const bool accepted = status >= 200 && status < 300;

                    // 400 and 413 say the report itself is unusable: no later try can
                    // work
                    if (accepted || status == 400 || status == 413)
                    {
                      std::error_code ec;
                      fs::remove(file, ec);
                    }
                    if (accepted)
                      ++this->sent_count;
                    else
                    {
                      Logger::log()->warn("CrashReports: not sent ({}): {}",
                                          status,
                                          r->errorString().toStdString());
                      if (status != 400 && status != 413)
                      {
                        this->queue.clear(); // kept on disk for the next start
                        this->rescan_needed = false;
                        emit this->send_failed(r->errorString());
                        return;
                      }
                    }
                    this->send_next();
                  });
    return;
  }

  if (std::exchange(this->rescan_needed, false))
  {
    this->queue = files_with(this->directory, ".json");
    if (!this->queue.empty())
    {
      this->send_next();
      return;
    }
  }

  if (this->sent_count > 0)
    emit this->sent(this->sent_count);
}

} // namespace hesiod
