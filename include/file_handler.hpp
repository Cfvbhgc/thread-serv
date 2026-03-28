#ifndef THREAD_SERV_FILE_HANDLER_HPP
#define THREAD_SERV_FILE_HANDLER_HPP

#include <string>
#include <optional>
#include "http_parser.hpp"
#include "cache.hpp"

namespace ts {

class file_handler {
public:
    explicit file_handler(const std::string& root_dir, lru_cache& cache);

    http_response serve(const http_request& req);

private:
    std::string resolve_path(const std::string& request_path);
    std::optional<std::string> read_file(const std::string& full_path);
    bool is_path_safe(const std::string& resolved);

    std::string root_dir_;
    lru_cache& cache_;
};

} // namespace ts

#endif
