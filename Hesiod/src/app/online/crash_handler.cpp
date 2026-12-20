/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <algorithm>
#include <atomic>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <cwchar>
#include <exception>
#include <mutex>
#include <stdexcept>
#include <system_error>

#include <QStandardPaths>
#include <QString>

#include "hesiod/app/online/crash_handler.hpp"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <dlfcn.h>
#include <execinfo.h>
#include <fcntl.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#endif

namespace fs = std::filesystem;

namespace hesiod::crash
{

namespace
{

constexpr size_t kLogSize = 16 * 1024;
constexpr int    kMaxFrames = 48;
constexpr int    kMaxNodes = 64;
constexpr int    kMaxInfo = 8;

struct InfoSlot
{
  char key[24];
  char value[200];
};

char                g_log[kLogSize];
std::atomic<size_t> g_log_head{0};
std::mutex          g_log_mutex;
InfoSlot            g_info[kMaxInfo];
std::atomic<int>    g_info_count{0};
std::mutex          g_node_mutex;
char                g_nodes[kMaxNodes][96]; // being computed, empty when free
thread_local int    g_node_slot = -1;       // the one this thread computes
std::atomic<bool>   g_written{false};

#ifdef _WIN32
wchar_t g_directory[1024];
#else
char g_directory[1024];
#endif

// one line per field, so control characters are not let through
size_t copy_text(char *to, size_t size, std::string_view from)
{
  const size_t n = std::min(size - 1, from.size());
  for (size_t i = 0; i < n; ++i)
    to[i] = static_cast<unsigned char>(from[i]) < 0x20 ? ' ' : from[i];
  to[n] = '\0';
  return n;
}

// --- output without allocation

struct Writer
{
#ifdef _WIN32
  HANDLE file = INVALID_HANDLE_VALUE;
  bool   open() const { return this->file != INVALID_HANDLE_VALUE; }
#else
  int  file = -1;
  bool open() const { return this->file >= 0; }
#endif

  void raw(const char *data, size_t size)
  {
#ifdef _WIN32
    DWORD written = 0;
    ::WriteFile(this->file, data, static_cast<DWORD>(size), &written, nullptr);
#else
    while (size > 0)
    {
      const ssize_t n = ::write(this->file, data, size);
      if (n <= 0)
        return;
      data += n;
      size -= static_cast<size_t>(n);
    }
#endif
  }
  void text(const char *s) { this->raw(s, std::strlen(s)); }
  void text(std::string_view s) { this->raw(s.data(), s.size()); }

  void number(uint64_t value, unsigned base)
  {
    char  buffer[24];
    char *p = buffer + sizeof(buffer);
    do
    {
      *--p = "0123456789abcdef"[value % base];
      value /= base;
    } while (value);
    this->raw(p, static_cast<size_t>(buffer + sizeof(buffer) - p));
  }
  void hex(uint64_t value)
  {
    this->text("0x");
    this->number(value, 16);
  }
};

// "hesiod.exe+0x1a2b": the module and the offset in it, never a path
void write_address(Writer &out, uintptr_t address)
{
#ifdef _WIN32
  PVOID base = nullptr;
  ::RtlPcToFileHeader(reinterpret_cast<PVOID>(address), &base);
  if (base)
  {
    static wchar_t path[1024];
    const DWORD    n = ::GetModuleFileNameW(static_cast<HMODULE>(base), path, 1024);
    DWORD          start = n;
    while (start > 0 && path[start - 1] != L'\\' && path[start - 1] != L'/')
      --start;
    char name[128];
    int  len = 0;
    for (DWORD i = start; i < n && len < 127; ++i)
      name[len++] = path[i] < 0x80 ? static_cast<char>(path[i]) : '?';
    out.raw(name, static_cast<size_t>(len));
    out.text("+");
    out.hex(address - reinterpret_cast<uintptr_t>(base));
    return;
  }
#else
  Dl_info info{};
  if (::dladdr(reinterpret_cast<void *>(address), &info) && info.dli_fname)
  {
    const char *name = std::strrchr(info.dli_fname, '/');
    out.text(name ? name + 1 : info.dli_fname);
    out.text("+");
    out.hex(address - reinterpret_cast<uintptr_t>(info.dli_fbase));
    return;
  }
#endif
  out.hex(address);
}

void write_log(Writer &out)
{
  const size_t head = g_log_head.load(std::memory_order_acquire);
  size_t       from = head > kLogSize ? head - kLogSize : 0;

  // the oldest line is usually cut: start at the next one
  if (from > 0)
  {
    while (from < head && g_log[from % kLogSize] != '\n')
      ++from;
    if (from < head)
      ++from;
  }

  while (from < head)
  {
    const size_t at = from % kLogSize;
    const size_t n = std::min(kLogSize - at, head - from);
    out.raw(g_log + at, n);
    from += n;
  }
}

Writer open_report()
{
  Writer out;
#ifdef _WIN32
  static wchar_t path[1200];
  size_t         n = std::wcslen(g_directory);
  if (n >= std::size(path))
    n = std::size(path) - 1;
  std::wmemcpy(path, g_directory, n);

  auto put = [&n](const wchar_t *s)
  {
    while (*s && n < std::size(path) - 1)
      path[n++] = *s++;
  };
  auto put_number = [&put](uint64_t value)
  {
    wchar_t  digits[24];
    wchar_t *p = digits + std::size(digits) - 1;
    *p = L'\0';
    do
    {
      *--p = static_cast<wchar_t>(L'0' + value % 10);
      value /= 10;
    } while (value);
    put(p);
  };

  put(L"\\crash-");
  put_number(static_cast<uint64_t>(std::time(nullptr)));
  put(L"-");
  put_number(static_cast<uint64_t>(::GetCurrentProcessId()));
  put(L".txt");
  path[n] = L'\0';

  out.file = ::CreateFileW(path,
                           GENERIC_WRITE,
                           0,
                           nullptr,
                           CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL,
                           nullptr);
#else
  static char path[1200];
  size_t      n = std::strlen(g_directory);
  std::memcpy(path, g_directory, n);
  auto put = [&n](const char *s)
  {
    while (*s && n < sizeof(path) - 1)
      path[n++] = *s++;
  };
  auto put_number = [&put](uint64_t value)
  {
    char  digits[24];
    char *p = digits + sizeof(digits) - 1;
    *p = '\0';
    do
    {
      *--p = static_cast<char>('0' + value % 10);
      value /= 10;
    } while (value);
    put(p);
  };
  put("/crash-");
  put_number(static_cast<uint64_t>(std::time(nullptr)));
  put("-");
  put_number(static_cast<uint64_t>(::getpid()));
  put(".txt");
  path[n] = '\0';
  out.file = ::open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
#endif
  return out;
}

// A node hands its tiles to threads that have no node of their own: a crash there
// is in one of the nodes being computed, so all of them are named.
void write_node(Writer &out, int slot)
{
  if (slot >= 0)
  {
    out.text(g_nodes[slot]);
    return;
  }
  const char *separator = "";
  for (const auto &node : g_nodes)
    if (node[0])
    {
      out.text(separator);
      out.text(node);
      separator = ", ";
    }
}

void write_body(Writer &out, const uintptr_t *frames, int count, int node_slot)
{
  out.text("\ntime=");
  out.number(static_cast<uint64_t>(std::time(nullptr)), 10);
  const int n_info = std::min(g_info_count.load(), kMaxInfo);
  for (int i = 0; i < n_info; ++i)
  {
    out.text("\n");
    out.text(g_info[i].key);
    out.text("=");
    out.text(g_info[i].value);
  }
  out.text("\nnode=");
  write_node(out, node_slot);
  for (int i = 0; i < count; ++i)
  {
    out.text("\nframe=");
    write_address(out, frames[i]);
  }
  out.text("\nlog:\n");
  write_log(out);
}

void close_report(Writer &out)
{
#ifdef _WIN32
  ::FlushFileBuffers(out.file);
  ::CloseHandle(out.file);
#else
  ::close(out.file);
#endif
}

#ifdef _WIN32

// --- Windows

const char *exception_name(DWORD code)
{
  switch (code)
  {
  case EXCEPTION_ACCESS_VIOLATION:
    return "access violation";
  case EXCEPTION_STACK_OVERFLOW:
    return "stack overflow";
  case EXCEPTION_ILLEGAL_INSTRUCTION:
    return "illegal instruction";
  case EXCEPTION_INT_DIVIDE_BY_ZERO:
    return "integer division by zero";
  case EXCEPTION_IN_PAGE_ERROR:
    return "memory page could not be read";
  case EXCEPTION_ARRAY_BOUNDS_EXCEEDED:
    return "array bounds exceeded";
  case 0xC0000374:
    return "heap corruption";
  case 0xC06D007E:
    return "missing module";
  case 0xE06D7363:
    return "uncaught C++ exception";
  default:
    return "exception";
  }
}

// Walks the stack with the unwind tables every x64 module carries: it needs no
// debug symbols and no dbghelp. A damaged stack ends the walk, not the report.
int capture_frames(const CONTEXT *context, uintptr_t *frames)
{
  volatile int count = 0;
#ifdef _M_X64
  CONTEXT c = *context;
  __try
  {
    while (count < kMaxFrames)
    {
      frames[count] = c.Rip;
      count = count + 1;

      DWORD64                 base = 0;
      const PRUNTIME_FUNCTION entry = c.Rip ? ::RtlLookupFunctionEntry(c.Rip,
                                                                       &base,
                                                                       nullptr)
                                            : nullptr;
      if (entry)
      {
        PVOID   handler = nullptr;
        DWORD64 establisher = 0;
        ::RtlVirtualUnwind(UNW_FLAG_NHANDLER,
                           base,
                           c.Rip,
                           entry,
                           &c,
                           &handler,
                           &establisher,
                           nullptr);
      }
      else // a leaf function, or a call through a bad pointer
      {
        c.Rip = *reinterpret_cast<DWORD64 *>(c.Rsp);
        c.Rsp += 8;
      }
      if (!c.Rip)
        break;
    }
  }
  __except (EXCEPTION_EXECUTE_HANDLER)
  {
  }
#endif
  return count;
}

void write_windows_report(const CONTEXT          *context,
                          const EXCEPTION_RECORD *record,
                          std::string_view        reason,
                          int                     node_slot)
{
  static uintptr_t frames[kMaxFrames];

  Writer out = open_report();
  if (!out.open())
    return;

  out.text("reason=");
  if (record)
  {
    out.text(exception_name(record->ExceptionCode));
    out.text(" (");
    out.hex(record->ExceptionCode);
    out.text(")");
    if (record->ExceptionCode == EXCEPTION_ACCESS_VIOLATION &&
        record->NumberParameters >= 2)
    {
      const ULONG_PTR kind = record->ExceptionInformation[0];
      out.text(kind == 0 ? " reading " : kind == 1 ? " writing " : " executing ");
      out.hex(record->ExceptionInformation[1]);
    }
  }
  else
  {
    for (char c : reason)
      out.raw(static_cast<unsigned char>(c) < 0x20 ? " " : &c, 1);
  }

  write_body(out, frames, capture_frames(context, frames), node_slot);
  close_report(out);
}

struct StackOverflowContext
{
  EXCEPTION_POINTERS *info = nullptr;
  int                 node_slot = -1;
};

DWORD WINAPI report_thread(LPVOID parameter)
{
  const auto *ctx = static_cast<StackOverflowContext *>(parameter);
  write_windows_report(ctx->info->ContextRecord,
                       ctx->info->ExceptionRecord,
                       {},
                       ctx->node_slot);
  return 0;
}

LONG WINAPI on_unhandled_exception(EXCEPTION_POINTERS *info)
{
  if (!g_written.exchange(true))
  {
    if (info->ExceptionRecord->ExceptionCode == EXCEPTION_STACK_OVERFLOW)
    {
      // no stack left here: write from a thread that has its own
      StackOverflowContext ctx{info, g_node_slot};
      if (HANDLE thread = ::CreateThread(nullptr, 0, report_thread, &ctx, 0, nullptr))
      {
        ::WaitForSingleObject(thread, 5000);
        ::CloseHandle(thread);
      }
    }
    else
      write_windows_report(info->ContextRecord, info->ExceptionRecord, {}, g_node_slot);
  }
  return EXCEPTION_CONTINUE_SEARCH; // Windows ends the process as it always did
}

void report_here(std::string_view reason)
{
  if (g_written.exchange(true))
    return;
  CONTEXT context;
  ::RtlCaptureContext(&context);
  write_windows_report(&context, nullptr, reason, g_node_slot);
}

void on_invalid_parameter(const wchar_t *,
                          const wchar_t *,
                          const wchar_t *,
                          unsigned int,
                          uintptr_t)
{
  report_here("invalid parameter passed to the C runtime");
  std::abort();
}

void on_pure_call()
{
  report_here("pure virtual function call");
  std::abort();
}

#else

// --- Linux, macOS

const char *signal_name(int number)
{
  switch (number)
  {
  case SIGSEGV:
    return "SIGSEGV, invalid memory access";
  case SIGBUS:
    return "SIGBUS, invalid memory access";
  case SIGFPE:
    return "SIGFPE, arithmetic error";
  case SIGILL:
    return "SIGILL, illegal instruction";
  case SIGABRT:
    return "abort";
  default:
    return "signal";
  }
}

void report_here(std::string_view reason)
{
  if (g_written.exchange(true))
    return;
  Writer out = open_report();
  if (!out.open())
    return;

  static void *addresses[kMaxFrames];
  const int    count = ::backtrace(addresses, kMaxFrames);

  out.text("reason=");
  for (char c : reason)
    out.raw(static_cast<unsigned char>(c) < 0x20 ? " " : &c, 1);
  write_body(out, reinterpret_cast<uintptr_t *>(addresses), count, g_node_slot);
  close_report(out);
}

void on_signal(int number)
{
  // backstop so a deadlocked dladdr/backtrace inside a fault cannot hang exit
  ::alarm(5);
  report_here(signal_name(number));
  std::signal(number, SIG_DFL); // end the way the system would have ended it
  std::raise(number);
}

#endif

#ifdef _WIN32
void on_abort(int) { report_here("abort"); }
#endif

[[noreturn]] void on_terminate()
{
  if (std::exception_ptr current = std::current_exception())
  {
    try
    {
      std::rethrow_exception(current);
    }
    catch (const std::exception &e)
    {
      static char      reason[512];
      const size_t     prefix_len = copy_text(reason,
                                              sizeof(reason),
                                              "uncaught exception: ");
      const char      *what = e.what();
      if (what && prefix_len < sizeof(reason) - 1)
        copy_text(reason + prefix_len, sizeof(reason) - prefix_len, what);
      report_here(reason);
    }
    catch (...)
    {
      report_here("uncaught exception of unknown type");
    }
  }
  else
    report_here("std::terminate");
  std::abort();
}

fs::path executable_directory()
{
#ifdef _WIN32
  wchar_t     path[2048];
  const DWORD n = ::GetModuleFileNameW(nullptr, path, 2048);
  return fs::path(std::wstring(path, n)).parent_path();
#elif defined(__APPLE__)
  char     path[2048];
  uint32_t size = sizeof(path);
  return ::_NSGetExecutablePath(path, &size) == 0 ? fs::path(path).parent_path()
                                                  : fs::path();
#else
  std::error_code ec;
  return fs::read_symlink("/proc/self/exe", ec).parent_path();
#endif
}

volatile bool g_keep_recursing = true;

int overflow_stack(int depth)
{
  volatile char block[4096];
  block[0] = static_cast<char>(depth);
  if (!g_keep_recursing)
    return block[0];
  return overflow_stack(depth + 1) + block[0];
}

} // namespace

fs::path default_directory()
{
  std::error_code ec;
  const fs::path  exe = executable_directory();
  if (!exe.empty() &&
      (fs::exists(exe / "hesiod.json", ec) || fs::exists(exe / "portable.flag", ec)))
    return exe / "crashes";

  const QString dir = QStandardPaths::writableLocation(
      QStandardPaths::AppLocalDataLocation);
  if (dir.isEmpty())
    return {};
#ifdef _WIN32
  return fs::path(dir.toStdWString()) / "crashes";
#else
  return fs::path(dir.toStdString()) / "crashes";
#endif
}

void install(const fs::path &directory)
{
  if (directory.empty())
    return;
  std::error_code ec;
  fs::create_directories(directory, ec);

  const auto &native = directory.native();
  if (ec || native.size() >= std::size(g_directory))
    return;
  std::copy(native.begin(), native.end(), g_directory);
  g_directory[native.size()] = 0;

  std::set_terminate(on_terminate);
#ifdef _WIN32
  std::signal(SIGABRT, on_abort);
  ::_set_invalid_parameter_handler(on_invalid_parameter);
  ::_set_purecall_handler(on_pure_call);
#else
  // its own stack, so that running out of the normal one is reported too
  static char alternate[64 * 1024];
  stack_t     stack{};
  stack.ss_sp = alternate;
  stack.ss_size = sizeof(alternate);
  ::sigaltstack(&stack, nullptr);

  // the first call may load a library: not something to do while crashing
  void *warm_up[1];
  ::backtrace(warm_up, 1);
#endif
  rearm();
}

void rearm()
{
  if (!g_directory[0])
    return;
#ifdef _WIN32
  ::SetUnhandledExceptionFilter(on_unhandled_exception);
#else
  struct sigaction action{};
  action.sa_handler = on_signal;
  action.sa_flags = SA_ONSTACK | SA_RESETHAND;
  sigemptyset(&action.sa_mask);
  for (int number : {SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGABRT})
    ::sigaction(number, &action, nullptr);
#endif
}

void set_info(std::string_view key, std::string_view value)
{
  const int count = g_info_count.load();
  for (int i = 0; i < count; ++i)
    if (key == g_info[i].key)
    {
      copy_text(g_info[i].value, sizeof(g_info[i].value), value);
      return;
    }
  if (count >= kMaxInfo)
    return;
  copy_text(g_info[count].key, sizeof(g_info[count].key), key);
  copy_text(g_info[count].value, sizeof(g_info[count].value), value);
  g_info_count.store(count + 1);
}

void set_current_node(std::string_view node_type)
{
  std::lock_guard<std::mutex> lock(g_node_mutex);
  for (int i = 0; i < kMaxNodes && g_node_slot < 0; ++i)
    if (!g_nodes[i][0])
      g_node_slot = i;
  if (g_node_slot < 0)
    return;
  copy_text(g_nodes[g_node_slot], sizeof(g_nodes[g_node_slot]), node_type);
  if (node_type.empty())
    g_node_slot = -1;
}

void append_log(std::string_view line)
{
  if (line.size() >= kLogSize)
    line = line.substr(0, kLogSize - 1);

  // Serialize writers so g_log_head only advances after bytes are in place;
  // write_log() never takes this lock during a crash.
  std::lock_guard<std::mutex> lock(g_log_mutex);
  const size_t                at = g_log_head.load(std::memory_order_relaxed);
  for (size_t i = 0; i < line.size(); ++i)
    g_log[(at + i) % kLogSize] = line[i];
  g_log_head.store(at + line.size(), std::memory_order_release);
}

void write_report(std::string_view reason)
{
  if (g_directory[0])
    report_here(reason);
}

void trigger(std::string_view kind)
{
  if (kind == "access")
  {
    volatile int *nowhere = nullptr;
    *nowhere = 1;
  }
  else if (kind == "abort")
    std::abort();
  else if (kind == "throw")
    throw std::runtime_error("crash test");
  else if (kind == "overflow")
    overflow_stack(0);
}

} // namespace hesiod::crash
