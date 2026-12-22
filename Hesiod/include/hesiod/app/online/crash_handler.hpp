/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#pragma once
#include <filesystem>
#include <string>
#include <string_view>

// Writes a small text report when Hesiod crashes. Nothing here sends anything:
// the report waits in a folder on this computer, and the next start asks what
// to do with it (see CrashReportDialog).
//
// The report is written from inside a broken process, so this file allocates
// nothing at that point and uses neither Qt nor the logger: everything it needs
// is copied into fixed buffers while the application is still healthy.
namespace hesiod::crash
{

// where reports are written: the per-user data folder, or next to the executable
// in portable mode. Works before QApplication exists.
std::filesystem::path default_directory();

void install(const std::filesystem::path &directory);

// Graphics drivers and plugins may replace the process-wide handler while they
// load; call once they have.
void rearm();

// short facts repeated in the report, e.g. ("gpu", "RTX 5080")
void set_info(std::string_view key, std::string_view value);

// type of the node being computed, empty between nodes
void set_current_node(std::string_view node_type);

// the last lines logged, kept in memory (see Logger)
void append_log(std::string_view line);

// For failures that were caught but still end the application. At most one
// report is written per run, so the first cause wins.
void write_report(std::string_view reason);

// Crash on purpose: "access", "abort", "throw" or "overflow". Used to test the
// whole chain, through the HESIOD_CRASH_TEST environment variable.
void trigger(std::string_view kind);

} // namespace hesiod::crash
