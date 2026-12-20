/* Copyright (c) 2023 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <mutex>

#include <spdlog/sinks/base_sink.h>

#include "hesiod/app/online/crash_handler.hpp"
#include "hesiod/logger.hpp"

namespace hesiod
{

namespace
{

// keeps the last lines in memory for a crash report
class CrashSink final : public spdlog::sinks::base_sink<std::mutex>
{
protected:
  void sink_it_(const spdlog::details::log_msg &msg) override
  {
    spdlog::memory_buf_t line;
    this->formatter_->format(msg, line);
    crash::append_log(std::string_view(line.data(), line.size()));
  }
  void flush_() override {}
};

} // namespace

// Initialize the static member
std::shared_ptr<spdlog::logger> Logger::instance = nullptr;

std::shared_ptr<spdlog::logger> &Logger::log()
{
  if (!instance)
  {
    instance = spdlog::stdout_color_mt("console_hesiod");
    instance->sinks().push_back(std::make_shared<CrashSink>());
    instance->set_pattern("[hesiod] [%H:%M:%S] [%^---%L---%$] %v");
    instance->set_level(spdlog::level::trace);

    // flush every record: redirected to a file the sink is block-buffered, so
    // an abnormal exit (abort, fast-fail) would otherwise discard the very
    // lines that explain it
    instance->flush_on(spdlog::level::trace);
  }
  return instance;
}

} // namespace hesiod
