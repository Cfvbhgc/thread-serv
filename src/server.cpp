#include "server.hpp"
#include "logger.hpp"

#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <cstring>
#include <csignal>
#include <sstream>

namespace ts {

// global pointer for signal handler to reach the running server instance.
// yes, globals are bad. but signal handlers don't give you a choice.
static server* g_server_instance = nullptr;

static void signal_handler(int sig) {
    if (g_server_instance) {
        logger::instance().info("caught signal " + std::to_string(sig) + ", shutting down");
        g_server_instance->stop();
    }
}

server::server(const server_config& config) : config_(config) {
    // set up the global instance pointer for signal handling
    g_server_instance = this;

    // initialize all the subsystems
    cache_ = std::make_unique<lru_cache>(config_.cache_max_bytes, config_.cache_ttl_seconds);
    file_handler_ = std::make_unique<file_handler>(config_.static_dir, *cache_);
    pool_ = std::make_unique<thread_pool>(config_.thread_count);
}

server::~server() {
    stop();
    if (g_server_instance == this) {
        g_server_instance = nullptr;
    }
}

void server::add_route(const std::string& method, const std::string& path, route_handler handler) {
    routes_.push_back({{method, path}, std::move(handler)});
    logger::instance().info("registered route: " + method + " " + path);
}

void server::run() {
    // create the listening socket
    listen_fd_ = socket(AF_INET, SOCK_STREAM, 0);
    if (listen_fd_ < 0) {
        logger::instance().error("failed to create socket: " + std::string(strerror(errno)));
        return;
    }

    // allow address reuse so we can restart quickly without "address already in use"
    int opt = 1;
    setsockopt(listen_fd_, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    // HACK: on macOS we also need SO_REUSEPORT to avoid issues when
    // restarting the server quickly. linux is fine without it but it
    // doesn't hurt to set it there too.
#ifdef SO_REUSEPORT
    setsockopt(listen_fd_, SOL_SOCKET, SO_REUSEPORT, &opt, sizeof(opt));
#endif

    // bind to the configured address and port
    struct sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(config_.port);
    inet_pton(AF_INET, config_.host.c_str(), &addr.sin_addr);

    if (bind(listen_fd_, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) < 0) {
        logger::instance().error("bind failed: " + std::string(strerror(errno)));
        close(listen_fd_);
        listen_fd_ = -1;
        return;
    }

    // start listening with a reasonable backlog
    if (listen(listen_fd_, 128) < 0) {
        logger::instance().error("listen failed: " + std::string(strerror(errno)));
        close(listen_fd_);
        listen_fd_ = -1;
        return;
    }

    running_.store(true);

    // install signal handlers for graceful shutdown
    std::signal(SIGINT, signal_handler);
    std::signal(SIGTERM, signal_handler);
    // ignore SIGPIPE so writing to a closed socket doesn't kill us
    std::signal(SIGPIPE, SIG_IGN);

    logger::instance().info("server listening on " + config_.host + ":" + std::to_string(config_.port));
    logger::instance().info("serving static files from: " + config_.static_dir);
    logger::instance().info("thread pool size: " + std::to_string(config_.thread_count));

    // main accept loop
    while (running_.load()) {
        struct sockaddr_in client_addr{};
        socklen_t client_len = sizeof(client_addr);

        int client_fd = accept(listen_fd_, reinterpret_cast<struct sockaddr*>(&client_addr), &client_len);

        if (client_fd < 0) {
            if (running_.load()) {
                // only log if we're not shutting down, otherwise it's expected
                logger::instance().warn("accept failed: " + std::string(strerror(errno)));
            }
            continue;
        }

        // log the connection source
        char client_ip[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &client_addr.sin_addr, client_ip, sizeof(client_ip));
        // // debug: log every connection
        // int client_port = ntohs(client_addr.sin_port);
        // logger::instance().debug("connection from " + std::string(client_ip) + ":" + std::to_string(client_port));

        // hand the connection off to the thread pool
        pool_->submit([this, client_fd]() {
            handle_client(client_fd);
        });
    }

    logger::instance().info("server stopped");
}

void server::stop() {
    bool expected = true;
    if (!running_.compare_exchange_strong(expected, false)) {
        return; // already stopped or never started
    }

    // close the listening socket to unblock accept()
    if (listen_fd_ >= 0) {
        close(listen_fd_);
        listen_fd_ = -1;
    }

    // shut down the thread pool (waits for in-flight requests to finish)
    if (pool_) {
        pool_->shutdown();
    }
}

void server::handle_client(int client_fd) {
    // read the raw request from the socket
    std::string raw = read_request(client_fd);

    if (raw.empty()) {
        close(client_fd);
        return;
    }

    // parse it into a structured request object
    http_request req;
    http_response resp;

    if (!http_parser::parse_request(raw, req)) {
        resp = http_parser::make_error(400, "could not parse your request");
    } else {
        // try to route it
        resp = route_request(req);
    }

    // send the response back and close the connection
    send_response(client_fd, resp);
    close(client_fd);

    // log the request/response (apache-ish format)
    logger::instance().info(req.method + " " + req.path + " -> " + std::to_string(resp.status_code));
}

std::string server::read_request(int client_fd) {
    // read up to 8KB for the request. this is plenty for headers + small POST bodies.
    // for large uploads you'd want to stream, but this is a simple server.
    constexpr size_t buf_size = 8192;
    char buffer[buf_size];

    std::string result;
    ssize_t bytes_read;

    // we do a single read here. for a production server you'd loop until
    // you see the end of headers (\r\n\r\n) and then read content-length
    // more bytes. but this works for typical browser requests.
    bytes_read = recv(client_fd, buffer, buf_size - 1, 0);

    if (bytes_read <= 0) {
        return "";
    }

    buffer[bytes_read] = '\0';
    result.assign(buffer, bytes_read);

    // if there's a content-length and we haven't read all the body yet,
    // try one more read. this is a simplification.
    auto header_end = result.find("\r\n\r\n");
    if (header_end != std::string::npos) {
        // check for content-length in a quick and dirty way
        auto cl_pos = result.find("Content-Length:");
        if (cl_pos == std::string::npos) {
            cl_pos = result.find("content-length:");
        }

        if (cl_pos != std::string::npos) {
            size_t val_start = cl_pos + 16; // length of "Content-Length: "
            auto val_end = result.find("\r\n", val_start);
            if (val_end != std::string::npos) {
                size_t content_length = std::stoul(result.substr(val_start, val_end - val_start));
                size_t body_received = result.size() - (header_end + 4);

                // keep reading until we have the full body (or give up after 1MB)
                while (body_received < content_length && result.size() < 1024 * 1024) {
                    bytes_read = recv(client_fd, buffer, buf_size - 1, 0);
                    if (bytes_read <= 0) break;
                    result.append(buffer, bytes_read);
                    body_received += bytes_read;
                }
            }
        }
    }

    return result;
}

void server::send_response(int client_fd, const http_response& resp) {
    std::string raw = resp.serialize();

    // send the whole response. for large responses we might need to loop,
    // but send() on a blocking socket usually handles reasonable sizes fine.
    size_t total_sent = 0;
    while (total_sent < raw.size()) {
        ssize_t sent = send(client_fd, raw.data() + total_sent, raw.size() - total_sent, 0);
        if (sent < 0) {
            // client probably disconnected, nothing we can do
            logger::instance().warn("send failed: " + std::string(strerror(errno)));
            return;
        }
        total_sent += sent;
    }
}

http_response server::route_request(const http_request& req) {
    // check custom routes first
    for (const auto& [key, handler] : routes_) {
        if (key.method == req.method && key.path == req.path) {
            try {
                return handler(req);
            } catch (const std::exception& e) {
                logger::instance().error("route handler threw: " + std::string(e.what()));
                return http_parser::make_error(500, "internal server error");
            }
        }
    }

    // no custom route matched - for GET requests, try serving a static file
    if (req.method == "GET") {
        return file_handler_->serve(req);
    }

    // POST (or other methods) with no matching route = 404
    if (req.method == "POST") {
        return http_parser::make_error(404, "no handler for POST " + req.path);
    }

    // anything else we don't support
    return http_parser::make_error(405, "method not allowed: " + req.method);
}

} // namespace ts
