/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <chrono>
#include <fstream>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include "hesiod/app/online/update_apply.hpp"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <shellapi.h>
#endif

namespace fs = std::filesystem;

namespace hesiod::update
{

namespace
{

constexpr const char *kBackupDir = ".update-backup";
constexpr const char *kResultFile = ".update-result";

bool is_transient_lock_error(const std::error_code &ec)
{
#ifdef _WIN32
  switch (ec.value())
  {
  case ERROR_ACCESS_DENIED:
  case ERROR_SHARING_VIOLATION:
  case ERROR_LOCK_VIOLATION:
  case ERROR_USER_MAPPED_FILE:
    return true;
  default:
    return false;
  }
#else
  const std::error_condition cond = ec.default_error_condition();
  return cond == std::errc::permission_denied ||
         cond == std::errc::device_or_resource_busy ||
         cond == std::errc::text_file_busy ||
         cond == std::errc::resource_unavailable_try_again;
#endif
}

// A virus scanner or the process that just ended can hold a file for a moment.
template <typename F> std::error_code with_retries(F &&action)
{
  std::error_code ec;
  for (int attempt = 0; attempt < 40; ++attempt)
  {
    ec.clear();
    action(ec);
    if (!ec || !is_transient_lock_error(ec))
      return ec;
    std::this_thread::sleep_for(std::chrono::milliseconds(250));
  }
  return ec;
}

std::string shown(const fs::path &path)
{
  const std::u8string text = path.generic_u8string();
  return std::string(text.begin(), text.end());
}

} // namespace

ApplyResult replace_files(const fs::path &from, const fs::path &to)
{
  std::error_code ec;
  if (!fs::is_directory(from, ec) || !fs::is_directory(to, ec))
    return {false, "the update or the installation folder is missing"};

  // the list first: nothing is touched when the new files cannot all be read
  std::vector<fs::path> files;
  for (auto it = fs::recursive_directory_iterator(from, ec);
       !ec && it != fs::recursive_directory_iterator();
       it.increment(ec))
    if (it->is_regular_file())
      files.push_back(it->path().lexically_relative(from));
  if (ec)
    return {false, "the update could not be read: " + ec.message()};
  if (files.empty())
    return {false, "the update is empty"};

  const fs::path backup = to / kBackupDir;
  fs::remove_all(backup, ec);
  ec.clear();

  std::vector<fs::path> moved;  // set aside, to put back
  std::vector<fs::path> placed; // new files, to remove
  std::string           error;

  for (const fs::path &file : files)
  {
    const fs::path target = to / file;

    if (fs::exists(target, ec))
    {
      fs::create_directories((backup / file).parent_path(), ec);
      ec = with_retries([&](std::error_code &e)
                        { fs::rename(target, backup / file, e); });
      if (ec)
      {
        error = shown(file) + ": " + ec.message();
        break;
      }
      moved.push_back(file);
    }

    fs::create_directories(target.parent_path(), ec);
    placed.push_back(file);
    ec = with_retries(
        [&](std::error_code &e)
        { fs::copy_file(from / file, target, fs::copy_options::overwrite_existing, e); });
    if (ec)
    {
      error = shown(file) + ": " + ec.message();
      break;
    }
  }

  if (error.empty())
  {
    fs::remove_all(backup, ec);
    return {true, ""};
  }

  // put the old version back
  bool restored = true;
  for (const fs::path &file : placed)
    fs::remove(to / file, ec);
  for (const fs::path &file : moved)
    if (with_retries([&](std::error_code &e)
                     { fs::rename(backup / file, to / file, e); }))
      restored = false;

  if (restored)
    fs::remove_all(backup, ec);
  else
    error += " (some of the previous files are still in " + shown(backup) + ")";
  return {false, error};
}

std::optional<ApplyResult> take_last_result(const fs::path &install)
{
  const fs::path file = install / kResultFile;
  ApplyResult    result;
  {
    std::ifstream f(file);
    std::string   status;
    if (!f || !std::getline(f, status))
      return std::nullopt;
    result.ok = status == "ok";
    std::getline(f, result.error);
  }
  std::error_code ec;
  fs::remove(file, ec);
  // normally gone already; a file still in use at that moment can keep it around
  if (result.ok)
    fs::remove_all(install / kBackupDir, ec);
  return result;
}

#ifdef _WIN32

namespace
{

constexpr const wchar_t *kFlag = L"--apply-update";

// Arguments are quoted by hand because CreateProcess takes one string; a folder
// path cannot contain a quote, and a trailing backslash would escape ours.
std::wstring quoted(const fs::path &path)
{
  std::wstring text = path.wstring();
  while (text.size() > 3 && (text.back() == L'\\' || text.back() == L'/'))
    text.pop_back();
  if (!text.empty() && text.back() == L'\\')
    text.push_back(L'\\');
  return L"\"" + text + L"\"";
}

bool start_process(const fs::path     &exe,
                   const std::wstring &arguments,
                   const fs::path     &cwd)
{
  std::wstring        command = quoted(exe) + arguments;
  STARTUPINFOW        startup{};
  PROCESS_INFORMATION process{};
  startup.cb = sizeof(startup);
  if (!::CreateProcessW(exe.c_str(),
                        command.data(),
                        nullptr,
                        nullptr,
                        FALSE,
                        CREATE_NO_WINDOW,
                        nullptr,
                        cwd.c_str(),
                        &startup,
                        &process))
    return false;
  ::CloseHandle(process.hThread);
  ::CloseHandle(process.hProcess);
  return true;
}

} // namespace

std::optional<int> run_apply_mode(int argc, char **)
{
  if (argc < 5)
    return std::nullopt;

  // argv is in the system code page and loses characters; ask for the original
  int                       count = 0;
  wchar_t                 **arguments = ::CommandLineToArgvW(::GetCommandLineW(), &count);
  std::vector<std::wstring> args(arguments, arguments + (arguments ? count : 0));
  ::LocalFree(arguments);
  if (args.size() < 5 || args[1] != kFlag)
    return std::nullopt;

  const fs::path from = args[2];
  const fs::path to = args[3];
  const DWORD    pid = std::wcstoul(args[4].c_str(), nullptr, 10);

  ApplyResult result;
  bool        ended = true;
  if (HANDLE old_process = ::OpenProcess(SYNCHRONIZE, FALSE, pid))
  {
    ended = ::WaitForSingleObject(old_process, 120000) == WAIT_OBJECT_0;
    ::CloseHandle(old_process);
  }
  if (ended)
    result = replace_files(from, to);
  else
    result.error = "Hesiod was still running";

  {
    std::ofstream f(to / kResultFile, std::ios::trunc);
    f << (result.ok ? "ok" : "failed") << "\n" << result.error << "\n";
  }

  // whichever version is there now; it loads data/ relative to its folder
  if (ended)
    start_process(to / "hesiod.exe", L"", to);
  return result.ok ? 0 : 1;
}

bool start_apply_process(const fs::path &staged, const fs::path &install)
{
  return start_process(staged / "hesiod.exe",
                       std::wstring(L" ") + kFlag + L" " + quoted(staged) + L" " +
                           quoted(install) + L" " +
                           std::to_wstring(::GetCurrentProcessId()),
                       staged);
}

#else

// The other platforms are packaged as a single file (AppImage) or a signed
// bundle; there the application points to the download page instead.
std::optional<int> run_apply_mode(int, char **) { return std::nullopt; }

bool start_apply_process(const fs::path &, const fs::path &) { return false; }

#endif

} // namespace hesiod::update
