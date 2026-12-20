/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <format>
#include <limits>
#include <string_view>
#include <system_error>
#include <utility>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QTemporaryFile>
#include <QUrl>

#include "hesiod/app/online/update_apply.hpp"
#include "hesiod/app/online/update_service.hpp"
#include "hesiod/logger.hpp"

namespace fs = std::filesystem;

namespace hesiod
{

namespace
{

constexpr int kCheckTimeoutMs = 15000;
constexpr int kDownloadStallMs = 60000; // without a single byte

fs::path to_path(const QString &text)
{
#ifdef Q_OS_WIN
  return fs::path(text.toStdWString());
#else
  return fs::path(text.toStdString());
#endif
}

QString to_qstring(const fs::path &path)
{
#ifdef Q_OS_WIN
  return QString::fromStdWString(path.wstring());
#else
  return QString::fromStdString(path.string());
#endif
}

fs::path staging_directory()
{
  const QString dir = QStandardPaths::writableLocation(
      QStandardPaths::AppLocalDataLocation);
  return dir.isEmpty() ? fs::path() : to_path(dir) / "update";
}

// "dev-2026-12-14-c4b8a7828a51" -> "c4b8a7828a51"
std::string commit_in(const std::string &version)
{
  const size_t at = version.rfind('-');
  if (at == std::string::npos)
    return "";
  const std::string tail = version.substr(at + 1);
  const bool        is_sha = tail.size() >= 7 &&
                      std::all_of(tail.begin(),
                                  tail.end(),
                                  [](unsigned char c) { return std::isxdigit(c); });
  return is_sha ? tail : "";
}

struct Version
{
  std::array<int, 3> numbers{};
  std::string        suffix; // "rc1"
  bool               valid = false;
};

Version parse_version(std::string_view text)
{
  Version out;
  if (!text.empty() && (text.front() == 'v' || text.front() == 'V'))
    text.remove_prefix(1);

  const char *at = text.data();
  const char *end = at + text.size();
  for (size_t i = 0; i < out.numbers.size(); ++i)
  {
    const auto [next, ec] = std::from_chars(at, end, out.numbers[i]);
    if (ec != std::errc())
      break;
    out.valid = true;
    at = next;
    if (at == end || *at != '.')
      break;
    ++at;
  }
  if (at < end && *at == '-')
    out.suffix.assign(at + 1, end);
  return out;
}

QNetworkRequest make_request(const std::string &url)
{
  QNetworkRequest request(QUrl(QString::fromStdString(url)));
  request.setHeader(QNetworkRequest::UserAgentHeader,
                    QString::fromStdString(service_user_agent()));
  return request;
}

} // namespace

bool is_newer_version(const std::string &candidate, const std::string &current)
{
  const Version a = parse_version(candidate);
  const Version b = parse_version(current);
  if (!a.valid || !b.valid)
    return false;
  if (a.numbers != b.numbers)
    return a.numbers > b.numbers;
  if (a.suffix.empty() != b.suffix.empty())
    return a.suffix.empty();
  return a.suffix > b.suffix;
}

std::optional<UpdateInfo> find_update(const nlohmann::json &releases,
                                      const std::string    &channel,
                                      const std::string    &platform,
                                      const BuildInfo      &current,
                                      const std::string    &base_url)
{
  if (!releases.is_object() || !releases.contains(channel) ||
      !releases[channel].is_object() || !releases[channel].contains(platform) ||
      !releases[channel][platform].is_object())
    return std::nullopt;

  const nlohmann::json &r = releases[channel][platform];

  UpdateInfo        info;
  const std::string date = r.value("date", "");
  info.channel = channel;
  info.version = r.value("version", "");
  info.sha256 = r.value("sha256", "");
  info.size = r.value("size", qint64(0));

  if (channel == "dev")
  {
    const std::string commit = commit_in(info.version);
    if (!commit.empty() && !current.commit.empty() &&
        (current.commit.starts_with(commit) || commit.starts_with(current.commit)))
      return std::nullopt; // this very build
    // ISO days compare as text. Without a day of its own this copy cannot tell,
    // and a wrong "update available" every start is worse than none.
    if (current.date.empty() || date <= current.date)
      return std::nullopt;
    info.label = std::format("Dev build of {}", r.value("dateText", date));
  }
  else
  {
    if (!is_newer_version(info.version, current.version))
      return std::nullopt;
    info.label = r.value("label", "");
    if (info.label.empty())
      info.label = "v" + info.version;
  }

  // Addresses are paths on the website. Anything else in their place would send
  // the download to a server this application was not told to trust.
  const std::string url = r.value("url", "");
  const std::string changelog = r.value("changelog", "/changelog");
  if (!url.starts_with('/') || url.starts_with("//"))
    return std::nullopt;
  info.url = base_url + url;
  info.changelog = base_url + (changelog.starts_with('/') && !changelog.starts_with("//")
                                   ? changelog
                                   : "/changelog");
  return info;
}

UpdateService::UpdateService(QNetworkAccessManager *network, QObject *parent)
    : QObject(parent), network(network), channel(BuildInfo::current().channel)
{
}

UpdateService::~UpdateService() { this->cancel(); }

bool UpdateService::set_channel(const std::string &setting)
{
  const std::string wanted = setting == "Stable" ? "stable"
                             : setting == "Dev"  ? "dev"
                                                 : BuildInfo::current().channel;
  if (wanted == this->channel)
    return false;
  this->channel = wanted;

  // what was found belongs to the other channel
  this->cancel();
  this->update.reset();
  this->set_state(State::Idle);
  return true;
}

void UpdateService::set_state(State state)
{
  if (this->current_state == state)
    return;
  this->current_state = state;
  emit this->changed();
}

void UpdateService::fail(const QString &message, State next)
{
  Logger::log()->warn("UpdateService: {}", message.toStdString());
  this->last_error = message;
  this->current_state = next;
  emit this->changed();
}

void UpdateService::check()
{
  if (this->current_state != State::Idle && this->current_state != State::Available)
    return;

  const State before = this->current_state;
  this->last_error.clear();
  this->set_state(State::Checking);

  QNetworkRequest request = make_request(service_url() + "/api/releases");
  request.setTransferTimeout(kCheckTimeoutMs);

  QNetworkReply *r = this->network->get(request);
  this->reply = r;
  this->connect(
      r,
      &QNetworkReply::finished,
      this,
      [this, r, before]()
      {
        r->deleteLater();
        if (this->reply != r)
          return; // cancelled, e.g. by a change of channel
        this->reply.clear();

        if (r->error() != QNetworkReply::NoError)
        {
          this->download_after_check = false;
          this->fail(r->errorString(), before);
          emit this->check_finished();
          return;
        }

        try
        {
          const QByteArray body = r->readAll();
          this->update = find_update(nlohmann::json::parse(body.begin(), body.end()),
                                     this->channel,
                                     service_platform(),
                                     BuildInfo::current(),
                                     service_url());
          if (this->update)
            Logger::log()->info("UpdateService: {} is available", this->update->version);
          this->set_state(this->update ? State::Available : State::Idle);
        }
        catch (const std::exception &e)
        {
          this->download_after_check = false;
          this->fail(QString("The update list could not be read: %1")
                         .arg(QString::fromUtf8(e.what())),
                     before);
        }

        const bool resume_download = std::exchange(this->download_after_check, false);
        emit this->check_finished();
        if (resume_download && this->last_error.isEmpty() &&
            this->current_state == State::Available)
          this->download();
      });
}

bool UpdateService::can_install(QString *reason) const
{
  auto no = [reason](const char *text)
  {
    if (reason)
      *reason = QString::fromUtf8(text);
    return false;
  };

#ifndef Q_OS_WIN
  return no("On this system the new version is installed from the download page.");
#else
  if (this->update && this->update->sha256.empty())
    return no("This build has no checksum to verify it with, so it is installed from "
              "the download page.");

  // a build tree: replacing its output would only confuse the next compilation
  const QDir app(QCoreApplication::applicationDirPath());
  if (QFileInfo::exists(app.filePath("../CMakeCache.txt")))
    return no("This copy was built from source, so Hesiod leaves it alone.");

  QTemporaryFile probe(app.filePath("update-XXXXXX.tmp"));
  if (!probe.open())
    return no("Hesiod may not change the folder it is installed in, so the new "
              "version is installed from the download page.");
  return true;
#endif
}

void UpdateService::download()
{
  if (this->current_state != State::Available || !this->update)
    return;
  this->last_error.clear();

  QString reason;
  if (!this->can_install(&reason))
  {
    this->fail(reason, State::Available);
    return;
  }

  // the checksum on hand belongs to a build that is no longer there
  if (std::exchange(this->list_outdated, false))
  {
    this->download_after_check = true;
    this->check();
    return;
  }

  const fs::path  dir = staging_directory();
  std::error_code ec;
  fs::remove_all(dir, ec);
  ec.clear();
  if (!dir.empty())
    fs::create_directories(dir, ec);
  if (dir.empty() || ec)
  {
    this->fail("The download folder could not be created.", State::Available);
    return;
  }

  // the archive, and about three times that once unpacked
  const QStorageInfo disk(to_qstring(dir));
  constexpr qint64   kMaxCheckedSize = std::numeric_limits<qint64>::max() / 4;
  if (disk.isValid() && this->update->size > 0 && this->update->size <= kMaxCheckedSize &&
      disk.bytesAvailable() < this->update->size * 4)
  {
    this->fail(QString("Not enough free space on %1: about %2 GB are needed.")
                   .arg(QDir::toNativeSeparators(disk.rootPath()))
                   .arg(double(this->update->size) * 4.0 / 1e9, 0, 'f', 1),
               State::Available);
    return;
  }

  this->archive = std::make_unique<QFile>(to_qstring(dir / "update.zip"));
  if (!this->archive->open(QIODevice::WriteOnly))
  {
    this->fail(this->archive->errorString(), State::Available);
    return;
  }
  this->hash.reset();

  QNetworkRequest request = make_request(this->update->url);
  request.setTransferTimeout(kDownloadStallMs);

  QNetworkReply *r = this->network->get(request);
  this->reply = r;
  this->set_state(State::Downloading);

  // written as it arrives: the archive is far too large to keep in memory
  this->connect(r,
                &QNetworkReply::readyRead,
                this,
                [this, r]()
                {
                  if (this->reply != r)
                    return;
                  const QByteArray data = r->readAll();
                  this->hash.addData(data);
                  if (this->archive->write(data) != data.size())
                    r->abort(); // reported below, with the file's own reason
                });
  this->connect(r,
                &QNetworkReply::downloadProgress,
                this,
                [this, r](qint64 received, qint64 total)
                {
                  if (this->reply != r || !this->update)
                    return;
                  emit this->progress(received, total > 0 ? total : this->update->size);
                });
  this->connect(r,
                &QNetworkReply::finished,
                this,
                [this, r]()
                {
                  r->deleteLater();
                  if (this->reply != r)
                    return;
                  this->reply.clear();

                  if (r->error() != QNetworkReply::NoError)
                  {
                    const QString reason = this->archive->error() != QFileDevice::NoError
                                               ? this->archive->errorString()
                                               : r->errorString();
                    this->archive->close();
                    this->fail(reason, State::Available);
                    return;
                  }
                  const QByteArray rest = r->readAll();
                  this->hash.addData(rest);
                  if (this->archive->write(rest) != rest.size())
                  {
                    const QString reason = this->archive->errorString();
                    this->archive->close();
                    this->fail(reason, State::Available);
                    return;
                  }
                  this->on_downloaded();
                });
}

void UpdateService::on_downloaded()
{
  const bool written = this->archive->flush();
  const auto file = to_path(this->archive->fileName());
  this->archive->close();
  if (!written)
  {
    this->fail(this->archive->errorString(), State::Available);
    return;
  }

  const std::string digest = this->hash.result().toHex().toStdString();
  std::string       expected = this->update->sha256;
  std::transform(expected.begin(),
                 expected.end(),
                 expected.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  if (digest != expected)
  {
    Logger::log()->error("UpdateService: expected sha256 {}, got {}",
                         this->update->sha256,
                         digest);
    std::error_code ec;
    fs::remove(file, ec);
    this->list_outdated = true;
    this->fail("The downloaded file is damaged, or a newer build took its place in the "
               "meantime. It was discarded; please try again.",
               State::Available);
    return;
  }

  const fs::path  target = file.parent_path() / "files";
  std::error_code ec;
  fs::create_directories(target, ec);

  // Windows ships bsdtar since 10 1803. The full path, so that nothing found on
  // PATH (Git brings a tar that cannot read archives in this format) is run instead.
  auto *process = new QProcess(this);
  this->unpacker = process;
  this->connect(process,
                &QProcess::finished,
                this,
                [this, process](int code, QProcess::ExitStatus status)
                {
                  process->deleteLater();
                  if (this->unpacker != process)
                    return;
                  this->unpacker.clear();
                  this->on_unpacked(status == QProcess::NormalExit ? code : -1);
                });
  this->connect(process,
                &QProcess::errorOccurred,
                this,
                [this, process](QProcess::ProcessError error)
                {
                  if (error != QProcess::FailedToStart || this->unpacker != process)
                    return;
                  process->deleteLater();
                  this->unpacker.clear();
                  this->on_unpacked(-1);
                });
  this->set_state(State::Unpacking);
  process->start(QDir(qEnvironmentVariable("SystemRoot")).filePath("System32/tar.exe"),
                 {"-xf", to_qstring(file), "-C", to_qstring(target)});
}

void UpdateService::on_unpacked(int exit_code)
{
  const fs::path  dir = staging_directory();
  std::error_code ec;
  fs::remove(dir / "update.zip", ec);

  // the archive holds the files themselves, or one folder with them in it
  fs::path root = dir / "files";
  if (!fs::exists(root / "hesiod.exe", ec))
    for (const auto &entry : fs::directory_iterator(root, ec))
      if (fs::exists(entry.path() / "hesiod.exe", ec))
      {
        root = entry.path();
        break;
      }

  if (exit_code != 0 || !fs::exists(root / "hesiod.exe", ec) ||
      !fs::is_directory(root / "data", ec))
  {
    this->fail("The update could not be unpacked.", State::Available);
    return;
  }

  this->staged = root;
  this->set_state(State::Ready);
}

void UpdateService::cancel()
{
  this->download_after_check = false;

  if (QPointer<QNetworkReply> r = this->reply)
  {
    this->reply.clear(); // first: abort() emits finished
    r->abort();
  }
  if (QPointer<QProcess> process = this->unpacker)
  {
    this->unpacker.clear();
    process->kill();
    process->waitForFinished(2000);
  }
  if (this->archive)
    this->archive->close();
  if (this->current_state == State::Checking)
    this->set_state(this->update ? State::Available : State::Idle);
  else if (this->current_state == State::Downloading ||
           this->current_state == State::Unpacking)
    this->set_state(State::Available);
}

bool UpdateService::start_install()
{
  if (this->current_state != State::Ready)
    return false;
  return update::start_apply_process(this->staged,
                                     to_path(QCoreApplication::applicationDirPath()));
}

void UpdateService::clean_staging(std::chrono::hours min_age)
{
  const fs::path dir = staging_directory();
  if (dir.empty())
    return;
  std::error_code ec;
  const auto      changed = fs::last_write_time(dir, ec);
  if (ec || fs::file_time_type::clock::now() - changed < min_age)
    return;
  fs::remove_all(dir, ec);
}

} // namespace hesiod
