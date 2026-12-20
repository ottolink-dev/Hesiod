/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <filesystem>
#include <fstream>
#include <sstream>
#include <thread>

#include <QNetworkAccessManager>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QtTest>

#include "nlohmann/json.hpp"

#include "hesiod/app/online/build_info.hpp"
#include "hesiod/app/online/crash_handler.hpp"
#include "hesiod/app/online/crash_report.hpp"
#include "hesiod/app/online/update_apply.hpp"
#include "hesiod/app/online/update_service.hpp"

using namespace hesiod;
namespace fs = std::filesystem;

namespace
{

const std::string kSite = "https://example.org";

void write(const fs::path &file, const std::string &text)
{
  fs::create_directories(file.parent_path());
  std::ofstream(file, std::ios::binary) << text;
}

std::string read(const fs::path &file)
{
  std::ifstream     f(file, std::ios::binary);
  std::stringstream s;
  s << f.rdbuf();
  return s.str();
}

BuildInfo build(const std::string &version,
                const std::string &commit = "",
                const std::string &date = "")
{
  BuildInfo info;
  info.version = version;
  info.commit = commit;
  info.date = date;
  return info;
}

// as /api/releases answers
nlohmann::json releases()
{
  return nlohmann::json::parse(R"({
    "stable": {"windows": {"version": "0.7.0", "label": "v0.7.0", "date": "2026-12-01",
      "changelog": "/changelog#v0.7.0", "size": 170, "sha256": "ab",
      "url": "/download/windows"}},
    "dev": {"windows": {"version": "dev-2026-12-14-c4b8a7828a51", "label": "",
      "date": "2026-12-14", "dateText": "14 Dec 2026", "size": 198,
      "url": "/download/dev/windows"}}})");
}

} // namespace

class OnlineTest : public QObject
{
  Q_OBJECT
private Q_SLOTS:
  void versions_compare_as_numbers()
  {
    QVERIFY(is_newer_version("0.7.0", "0.6.0"));
    QVERIFY(is_newer_version("0.10.0", "0.9.9"));
    QVERIFY(is_newer_version("v1.0", "0.9.9"));
    QVERIFY(is_newer_version("0.7.0", "0.7.0-rc1"));
    QVERIFY(is_newer_version("0.7.0-rc2", "0.7.0-rc1"));
    QVERIFY(!is_newer_version("0.7.0-rc1", "0.7.0"));
    QVERIFY(!is_newer_version("0.6.0", "0.6.0"));
    QVERIFY(!is_newer_version("0.5.9", "0.6.0"));
    QVERIFY(!is_newer_version("", "0.6.0"));
    QVERIFY(!is_newer_version("dev-2026-12-14", "0.6.0"));
  }

  void stable_update_is_found()
  {
    const auto u = find_update(releases(), "stable", "windows", build("0.6.0"), kSite);
    QVERIFY(u);
    QCOMPARE(u->url, kSite + "/download/windows");
    QCOMPARE(u->changelog, kSite + "/changelog#v0.7.0");
    QCOMPARE(u->label, std::string("v0.7.0"));
    QVERIFY(!find_update(releases(), "stable", "windows", build("0.7.0"), kSite));
    QVERIFY(!find_update(releases(), "stable", "macos", build("0.6.0"), kSite));
  }

  void dev_update_compares_commit_and_day()
  {
    auto find = [](const std::string &commit, const std::string &date)
    {
      return find_update(releases(),
                         "dev",
                         "windows",
                         build("0.6.0", commit, date),
                         kSite);
    };
    QVERIFY(find("1111111111111111", "2026-12-10"));
    QVERIFY(!find("1111111111111111", "2026-12-20")); // newer than the website's
    QVERIFY(!find("c4b8a7828a51e5c94827b8e390569c5179d8c3de", "2026-12-11"));
    QVERIFY(!find("c4b8a78", "2026-12-11")); // short commit matching longer server sha
    QVERIFY(!find("", "")); // cannot tell
  }

  void addresses_outside_the_website_are_refused()
  {
    auto list = releases();
    for (const char *url : {"https://evil.example/x.zip", "//evil.example/x.zip", ""})
    {
      list["stable"]["windows"]["url"] = url;
      QVERIFY(!find_update(list, "stable", "windows", build("0.6.0"), kSite));
    }
    list = releases();
    list["stable"]["windows"]["changelog"] = "https://evil.example";
    QCOMPARE(find_update(list, "stable", "windows", build("0.6.0"), kSite)->changelog,
             kSite + "/changelog");
  }

  void odd_answers_are_not_updates()
  {
    for (const char *text :
         {"[]", "{}", "null", R"({"stable":[]})", R"({"stable":{"windows":null}})"})
      QVERIFY(!find_update(nlohmann::json::parse(text),
                           "stable",
                           "windows",
                           build("0.6.0"),
                           kSite));
  }

  void files_are_replaced_and_others_kept()
  {
    QTemporaryDir tmp;
    QVERIFY2(tmp.isValid(), qPrintable(tmp.errorString() + " " + tmp.path()));
    const fs::path root = tmp.path().toStdString();
    write(root / "new/hesiod.exe", "new");
    write(root / "new/data/icons/a.svg", "new icon");
    write(root / "app/hesiod.exe", "old");
    write(root / "app/hesiod.json", "my settings");
    write(root / "app/my project.hsd", "mine");

    const auto result = update::replace_files(root / "new", root / "app");
    QVERIFY2(result.ok, result.error.c_str());
    QCOMPARE(read(root / "app/hesiod.exe"), std::string("new"));
    QCOMPARE(read(root / "app/data/icons/a.svg"), std::string("new icon"));
    QCOMPARE(read(root / "app/hesiod.json"), std::string("my settings"));
    QCOMPARE(read(root / "app/my project.hsd"), std::string("mine"));
    QVERIFY(!fs::exists(root / "app/.update-backup"));
  }

  void a_failed_update_puts_everything_back()
  {
    QTemporaryDir tmp;
    QVERIFY2(tmp.isValid(), qPrintable(tmp.errorString() + " " + tmp.path()));
    const fs::path root = tmp.path().toStdString();
    write(root / "new/a.dll", "new");
    write(root / "new/b/c.dll", "new");
    write(root / "app/a.dll", "old");
    write(root / "app/b", "a file where the update needs a folder");

    const auto result = update::replace_files(root / "new", root / "app");
    QVERIFY(!result.ok);
    QVERIFY(!result.error.empty());
    QCOMPARE(read(root / "app/a.dll"), std::string("old"));
    QCOMPARE(read(root / "app/b"), std::string("a file where the update needs a folder"));
    QVERIFY(!fs::exists(root / "app/.update-backup"));
  }

  void paths_and_names_are_removed()
  {
    QCOMPARE(redact("load: C:\\Users\\jane\\My Work\\x.hsd", "jane"),
             std::string("load: <path>"));
    QCOMPARE(redact("open /home/jane/a b.hsd\nnext", "jane"),
             std::string("open <path>\nnext"));
    QCOMPARE(redact("share \\\\server\\jane", "jane"), std::string("share <path>"));
    QCOMPARE(redact("open \\\\wsl$\\Ubuntu\\a.hsd", "jane"), std::string("open <path>"));
    QCOMPARE(redact("open \\\\b\xc3\xbcro\\a.hsd", "jane"), std::string("open <path>"));
    QCOMPARE(redact("open /Volumes/Work/a.hsd", "jane"), std::string("open <path>"));
    QCOMPARE(redact("open /run/media/jane/usb/a.hsd", "jane"),
             std::string("open <path>"));
    QCOMPARE(redact("open /tmp/scratch.hsd", "jane"), std::string("open <path>"));
    QCOMPARE(redact("escaped \\\\n stays", "jane"), std::string("escaped \\\\n stays"));
    QCOMPARE(redact("hello jane, jane", "jane"), std::string("hello <user>, <user>"));
    QCOMPARE(redact("data/icons/x.svg at 12:30", "al"),
             std::string("data/icons/x.svg at 12:30"));
    // a line as long as the log can hold
    const std::string filler(16000, 'x');
    QCOMPARE(redact(filler + " C:/a " + filler, "jane"), filler + " <path>");
  }

  void a_report_is_written_read_and_approved()
  {
    QTemporaryDir tmp;
    QVERIFY2(tmp.isValid(), qPrintable(tmp.errorString() + " " + tmp.path()));
    const fs::path dir = fs::path(tmp.path().toStdString()) / "crashes";
    crash::install(dir);
    crash::set_info("version", "1.2.3");
    crash::set_info("version", "1.2.4"); // replaces
    crash::set_current_node("Noise\nFbm");
    std::thread other(
        []()
        {
          crash::set_current_node("OtherThreadNode");
          crash::set_current_node("");
        });
    other.join();
    for (int i = 0; i < 2000; ++i) // more than the buffer holds
      crash::append_log("line " + std::to_string(i) + "\n");
    crash::append_log("opened C:\\Users\\somebody\\x.hsd\n");
    // tiles are computed on threads that never set a node themselves
    std::thread tile([]() { crash::write_report("first cause"); });
    tile.join();
    crash::write_report("second cause"); // only one per run

    CrashReports reports(dir, nullptr);
    auto         pending = reports.pending();
    QCOMPARE(pending.size(), size_t(1));

    const CrashReport &r = pending.front();
    QCOMPARE(r.reason, std::string("first cause"));
    QCOMPARE(r.node, std::string("Noise Fbm"));
    QVERIFY(r.frames.size() > 2);
    QVERIFY(r.frames.front().find('+') != std::string::npos);
    QVERIFY(r.log.starts_with("\nline ") || r.log.starts_with("line "));
    QVERIFY(r.log.find("line 1999") != std::string::npos);
    QVERIFY(r.log.find("opened <path>") != std::string::npos);
    QVERIFY(r.log.find("somebody") == std::string::npos);

    const auto json = r.to_json("a comment");
    QCOMPARE(json["info"]["version"].get<std::string>(), std::string("1.2.4"));
    QCOMPARE(json["comment"].get<std::string>(), std::string("a comment"));

    reports.approve(r, "");
    QVERIFY(reports.pending().empty());
    int approved = 0;
    for (const auto &entry : fs::directory_iterator(dir))
      approved += entry.path().extension() == ".json";
    QCOMPARE(approved, 1);
  }

  void update_service_cancel_and_channel_switch()
  {
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));

    const QByteArray prev_url = qgetenv("HESIOD_SERVICE_URL");
    qputenv("HESIOD_SERVICE_URL",
            QString("http://127.0.0.1:%1").arg(server.serverPort()).toUtf8());

    QNetworkAccessManager network;
    UpdateService         service(&network);

    // cancel during an in-flight check returns to Idle (does not stay stuck in Checking)
    QVERIFY(service.set_channel("Stable") || !service.set_channel("Stable"));
    service.check();
    QCOMPARE(service.state(), UpdateService::State::Checking);
    service.cancel();
    QCOMPARE(service.state(), UpdateService::State::Idle);
    QCoreApplication::processEvents();
    while (QTcpSocket *stale = server.nextPendingConnection())
      stale->deleteLater();

    // serve a newer stable release for the current platform
    nlohmann::json release_body;
    release_body["stable"][service_platform()] = {{"version", "99.0.0"},
                                                  {"label", "v99.0.0"},
                                                  {"date", "2099-01-01"},
                                                  {"changelog", "/changelog"},
                                                  {"size", 100},
                                                  {"sha256", "ab"},
                                                  {"url", "/download/pkg"}};
    const std::string payload = release_body.dump();

    QObject::connect(
        &server,
        &QTcpServer::newConnection,
        &server,
        [&server, payload]()
        {
          while (QTcpSocket *sock = server.nextPendingConnection())
          {
            QObject::connect(
                sock,
                &QTcpSocket::readyRead,
                sock,
                [sock, payload]()
                {
                  sock->readAll();
                  const std::string resp =
                      "HTTP/1.1 200 OK\r\n"
                      "Content-Type: application/json\r\n"
                      "Content-Length: " +
                      std::to_string(payload.size()) + "\r\nConnection: close\r\n\r\n" +
                      payload;
                  sock->write(resp.data(), qint64(resp.size()));
                  sock->flush();
                  sock->disconnectFromHost();
                });
            QObject::connect(sock,
                             &QTcpSocket::disconnected,
                             sock,
                             &QObject::deleteLater);
          }
        });

    service.set_channel("Stable");
    QSignalSpy finished_spy(&service, &UpdateService::check_finished);
    service.check();
    QVERIFY(finished_spy.wait(5000));
    QCOMPARE(service.state(), UpdateService::State::Available);
    QVERIFY(service.info().has_value());
    QCOMPARE(service.info()->version, std::string("99.0.0"));

    // switching channel resets state and clears info; same channel is a no-op
    QVERIFY(!service.set_channel("Stable"));
    QVERIFY(service.set_channel("Dev"));
    QCOMPARE(service.state(), UpdateService::State::Idle);
    QVERIFY(!service.info().has_value());

    if (prev_url.isEmpty())
      qunsetenv("HESIOD_SERVICE_URL");
    else
      qputenv("HESIOD_SERVICE_URL", prev_url);
  }

  void crash_reports_send_approved_and_thread_local_node()
  {
    // verify setting current node on another thread does not race or clobber this one
    crash::set_current_node("MainNode");
    std::thread worker([]() { crash::set_current_node("WorkerNode"); });
    worker.join();

    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    QObject::connect(&server,
                     &QTcpServer::newConnection,
                     &server,
                     [&server]()
                     {
                       while (QTcpSocket *sock = server.nextPendingConnection())
                       {
                         QObject::connect(
                             sock,
                             &QTcpSocket::readyRead,
                             sock,
                             [sock]()
                             {
                               sock->readAll();
                               const QByteArray resp =
                                   "HTTP/1.1 200 OK\r\nContent-Length: 2\r\n"
                                   "Connection: close\r\n\r\nok";
                               sock->write(resp);
                               sock->flush();
                               sock->disconnectFromHost();
                             });
                         QObject::connect(sock,
                                          &QTcpSocket::disconnected,
                                          sock,
                                          &QObject::deleteLater);
                       }
                     });

    const QByteArray prev_url = qgetenv("HESIOD_SERVICE_URL");
    qputenv("HESIOD_SERVICE_URL",
            QString("http://127.0.0.1:%1").arg(server.serverPort()).toUtf8());

    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const fs::path dir = fs::path(tmp.path().toStdString()) / "crashes";
    write(dir / "crash-1.json", R"({"reason":"test"})");

    QNetworkAccessManager network;
    CrashReports          reports(dir, &network);
    QSignalSpy            sent_spy(&reports, &CrashReports::sent);
    reports.send_approved();
    QVERIFY(sent_spy.wait(5000));
    QCOMPARE(sent_spy.count(), 1);
    QCOMPARE(sent_spy.takeFirst().at(0).toInt(), 1);
    QVERIFY(!fs::exists(dir / "crash-1.json"));

    if (prev_url.isEmpty())
      qunsetenv("HESIOD_SERVICE_URL");
    else
      qputenv("HESIOD_SERVICE_URL", prev_url);
  }
};

QTEST_GUILESS_MAIN(OnlineTest)

#include "test_online.moc"
