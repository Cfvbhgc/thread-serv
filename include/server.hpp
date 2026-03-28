#ifndef THREAD_SERV_SERVER_HPP
#define THREAD_SERV_SERVER_HPP

#include <string>
#include <functional>
#include <atomic>
#include "thread_pool.hpp"
#include "http_parser.hpp"
#include "cache.hpp"
#include "file_handler.hpp"

namespace ts {

struct server_config {
    int port = 8080;
    std::string host = "0.0.0.0";
    size_t thread_count = 4;
    std::string static_dir = "./www";
    std::string log_file = "thread_serv.log";
    size_t cache_max_bytes = 10 * 1024 * 1024; // 10 MB
    int cache_ttl_seconds = 300;
};

using route_handler = std::function<http_response(const http_request&)>;

class server {
public:
    explicit server(const server_config& config);
    ~server();

    void add_route(const std::string& method, const std::string& path, route_handler handler);
    void run();
    void stop();

private:
    void handle_client(int client_fd);
    std::string read_request(int client_fd);
    void send_response(int client_fd, const http_response& resp);
    http_response route_request(const http_request& req);

    server_config config_;
    int listen_fd_ = -1;
    std::atomic<bool> running_{false};

    std::unique_ptr<thread_pool> pool_;
    std::unique_ptr<lru_cache> cache_;
    std::unique_ptr<file_handler> file_handler_;

    struct route_key {
        std::string method;
        std::string path;
    };
    std::vector<std::pair<route_key, route_handler>> routes_;
};

} // namespace ts

#endif
