/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#pragma once
#include <string>

namespace hesiod
{

// What this copy of Hesiod is: written by CMake to data/build_info.json next to
// the executable, read once at run time. A missing file (a build without git, a
// hand-made package) leaves the commit and date empty and everything that needs
// them degrades to comparing version numbers.
struct BuildInfo
{
  std::string version;         // "0.7.0"
  std::string commit;          // full or short sha, empty when unknown
  std::string date;            // day of that commit, "2026-12-20", empty when unknown
  std::string channel = "dev"; // "stable" for tagged releases, else "dev"

  static const BuildInfo &current();
};

// "https://hesiodengine.com", or HESIOD_SERVICE_URL from the environment to test
// against a local `wrangler dev`. Never ends with a slash.
std::string service_url();

// "Hesiod/0.7.0 (windows)"
std::string service_user_agent();

// "windows", "macos" or "linux", as the website names the builds
std::string service_platform();

} // namespace hesiod
