/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <format>
#include <fstream>

#include <QString>
#include <QtGlobal>

#include "nlohmann/json.hpp"

#include "hesiod/app/online/build_info.hpp"
#include "hesiod/logger.hpp"

namespace hesiod
{

const BuildInfo &BuildInfo::current()
{
  static const BuildInfo info = []()
  {
    BuildInfo out;
    out.version = std::format("{}.{}.{}",
                              HESIOD_VERSION_MAJOR,
                              HESIOD_VERSION_MINOR,
                              HESIOD_VERSION_PATCH);
    try
    {
      std::ifstream f("data/build_info.json");
      if (!f)
        return out;
      const nlohmann::json json = nlohmann::json::parse(f);
      out.commit = json.value("commit", "");
      out.date = json.value("date", "");
      out.channel = json.value("channel", "dev");
    }
    catch (const std::exception &e)
    {
      Logger::log()->warn("BuildInfo::current: {}", e.what());
    }
    return out;
  }();
  return info;
}

std::string service_url()
{
  std::string url = qEnvironmentVariable("HESIOD_SERVICE_URL").toStdString();
  if (url.empty())
    url = "https://hesiodengine.com";
  while (url.ends_with('/'))
    url.pop_back();
  return url;
}

std::string service_platform()
{
#if defined(Q_OS_WIN)
  return "windows";
#elif defined(Q_OS_MACOS)
  return "macos";
#else
  return "linux";
#endif
}

std::string service_user_agent()
{
  return std::format("Hesiod/{} ({})", BuildInfo::current().version, service_platform());
}

} // namespace hesiod
