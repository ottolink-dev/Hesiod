/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#pragma once
#include <filesystem>
#include <optional>
#include <string>

// The last step of an update. A running executable cannot overwrite itself, so
// the new version does it: the copy unpacked in the staging folder is started
// with --apply-update, waits for the old process to end, puts its own files in
// the installation folder and starts the result.
//
// Every file it replaces is set aside first. If anything fails on the way the
// old files go back, so the outcome is always a complete version.
namespace hesiod::update
{

struct ApplyResult
{
  bool        ok = false;
  std::string error;
};

// Copies the tree `from` over `to`. Files in `to` that the update does not bring
// (settings of a portable copy, the user's own projects) are left alone.
ApplyResult replace_files(const std::filesystem::path &from,
                          const std::filesystem::path &to);

// Handles `--apply-update <from> <to> <pid>`. Returns the exit code when this
// process was started for that, nothing for a normal start. Call first in main().
std::optional<int> run_apply_mode(int argc, char **argv);

// Started by the application as it quits. False when it could not be started.
bool start_apply_process(const std::filesystem::path &staged,
                         const std::filesystem::path &install);

// The outcome of the last update, left for the version that starts next. Reading
// it removes it.
std::optional<ApplyResult> take_last_result(const std::filesystem::path &install);

} // namespace hesiod::update
