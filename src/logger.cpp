#include "logger.hpp"
#include <iostream>
#include <chrono>
#include <ctime>
#include <iomanip>
#include <sstream>

namespace ts {

// singleton access - the usual "just give me the one logger" pattern
logger& logger::instance() {
    static logger inst;
    return inst;
}

logger::~logger() {
    if (file_stream_.is_open()) {
        file_stream_.close();
    }
}

void logger::init(const std::string& log_file_path, log_level min_level) {
    std::lock_guard<std::mutex> lock(mtx_);

    // if we already opened a file, close it first so we don't leak handles
    if (file_stream_.is_open()) {
        file_stream_.close();
    }

    file_stream_.open(log_file_path, std::ios::app);
    if (!file_stream_.is_open()) {
        // can't really log this failure... ironic
        std::cerr << "WARNING: failed to open log file: " << log_file_path << std::endl;
    }

    min_level_ = min_level;
    initialized_ = true;
}

void logger::log(log_level level, const std::string& message) {
    if (level < min_level_) {
        return;
    }

    std::lock_guard<std::mutex> lock(mtx_);

    // build the formatted line: [TIMESTAMP] [LEVEL] message
    std::string timestamp = current_timestamp();
    std::string lvl_str = level_to_string(level);
    std::string line = "[" + timestamp + "] [" + lvl_str + "] " + message;

    // always print to stdout so you can see what's happening in the terminal
    std::cout << line << std::endl;

    // also write to the log file if it's open
    if (file_stream_.is_open()) {
        file_stream_ << line << std::endl;
        // flush on warn/error so we don't lose important stuff if we crash
        if (level >= log_level::warn) {
            file_stream_.flush();
        }
    }
}

void logger::debug(const std::string& message) { log(log_level::debug, message); }
void logger::info(const std::string& message)  { log(log_level::info, message); }
void logger::warn(const std::string& message)  { log(log_level::warn, message); }
void logger::error(const std::string& message) { log(log_level::error, message); }

std::string logger::level_to_string(log_level level) {
    switch (level) {
        case log_level::debug: return "DEBUG";
        case log_level::info:  return "INFO ";
        case log_level::warn:  return "WARN ";
        case log_level::error: return "ERROR";
    }
    return "?????"; // should never happen but compilers complain
}

std::string logger::current_timestamp() {
    // get wall clock time and format it nicely
    auto now = std::chrono::system_clock::now();
    auto time_t_now = std::chrono::system_clock::to_time_t(now);
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        now.time_since_epoch()) % 1000;

    std::tm tm_buf{};
    localtime_r(&time_t_now, &tm_buf);

    std::ostringstream oss;
    oss << std::put_time(&tm_buf, "%Y-%m-%d %H:%M:%S")
        << '.' << std::setfill('0') << std::setw(3) << ms.count();
    return oss.str();
}

} // namespace ts
