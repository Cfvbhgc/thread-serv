#ifndef THREAD_SERV_LOGGER_HPP
#define THREAD_SERV_LOGGER_HPP

#include <string>
#include <mutex>
#include <fstream>

namespace ts {

enum class log_level {
    debug,
    info,
    warn,
    error
};

class logger {
public:
    static logger& instance();

    void init(const std::string& log_file_path, log_level min_level = log_level::info);
    void log(log_level level, const std::string& message);
    void debug(const std::string& message);
    void info(const std::string& message);
    void warn(const std::string& message);
    void error(const std::string& message);

private:
    logger() = default;
    ~logger();
    logger(const logger&) = delete;
    logger& operator=(const logger&) = delete;

    std::string level_to_string(log_level level);
    std::string current_timestamp();

    std::mutex mtx_;
    std::ofstream file_stream_;
    log_level min_level_ = log_level::info;
    bool initialized_ = false;
};

} // namespace ts

#endif
