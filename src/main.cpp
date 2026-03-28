#include "server.hpp"
#include "logger.hpp"
#include "http_parser.hpp"

#include <iostream>
#include <cstdlib>
#include <string>
#include <cstring>

// print usage and bail
static void print_usage(const char* prog) {
    std::cerr << "usage: " << prog << " [options]\n"
              << "options:\n"
              << "  -p, --port PORT        port to listen on (default: 8080)\n"
              << "  -t, --threads NUM      worker thread count (default: 4)\n"
              << "  -d, --dir PATH         static files directory (default: ./www)\n"
              << "  -l, --log FILE         log file path (default: thread_serv.log)\n"
              << "  --cache-size MB        max cache size in MB (default: 10)\n"
              << "  --cache-ttl SEC        cache TTL in seconds (default: 300)\n"
              << "  -h, --help             show this message\n";
}

// dead simple arg parser - nothing fancy, just walks argv looking for flags
static ts::server_config parse_args(int argc, char* argv[]) {
    ts::server_config config;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];

        if ((arg == "-p" || arg == "--port") && i + 1 < argc) {
            config.port = std::atoi(argv[++i]);
        } else if ((arg == "-t" || arg == "--threads") && i + 1 < argc) {
            config.thread_count = std::atoi(argv[++i]);
        } else if ((arg == "-d" || arg == "--dir") && i + 1 < argc) {
            config.static_dir = argv[++i];
        } else if ((arg == "-l" || arg == "--log") && i + 1 < argc) {
            config.log_file = argv[++i];
        } else if (arg == "--cache-size" && i + 1 < argc) {
            config.cache_max_bytes = static_cast<size_t>(std::atoi(argv[++i])) * 1024 * 1024;
        } else if (arg == "--cache-ttl" && i + 1 < argc) {
            config.cache_ttl_seconds = std::atoi(argv[++i]);
        } else if (arg == "-h" || arg == "--help") {
            print_usage(argv[0]);
            std::exit(0);
        } else {
            std::cerr << "unknown option: " << arg << "\n";
            print_usage(argv[0]);
            std::exit(1);
        }
    }

    return config;
}

int main(int argc, char* argv[]) {
    // parse command line args
    ts::server_config config = parse_args(argc, argv);

    // fire up the logger first so everything else can use it
    ts::logger::instance().init(config.log_file, ts::log_level::debug);
    ts::logger::instance().info("=== thread-serv starting up ===");

    // create the server
    ts::server srv(config);

    // register a couple of example API routes to show how it works.
    // in a real app you'd probably load these from a config or something.

    // simple health check endpoint
    srv.add_route("GET", "/api/health", [](const ts::http_request& /*req*/) {
        ts::http_response resp;
        resp.status_code = 200;
        resp.status_text = "OK";
        resp.body = R"({"status": "ok", "server": "thread-serv"})";
        resp.set_content_type("application/json");
        return resp;
    });

    // echo endpoint - POST a body and get it back. useful for testing.
    srv.add_route("POST", "/api/echo", [](const ts::http_request& req) {
        ts::http_response resp;
        resp.status_code = 200;
        resp.status_text = "OK";

        // build a json response with the request details
        // HACK: manually building json is ugly but I don't want to pull
        // in a json library for a demo project. don't do this in production.
        std::string json = "{\n";
        json += "  \"method\": \"" + req.method + "\",\n";
        json += "  \"path\": \"" + req.path + "\",\n";
        json += "  \"query\": \"" + req.query_string + "\",\n";
        json += "  \"body_length\": " + std::to_string(req.body.size()) + ",\n";
        json += "  \"body\": \"" + req.body + "\",\n";
        json += "  \"headers\": {";

        bool first = true;
        for (const auto& [k, v] : req.headers) {
            if (!first) json += ",";
            json += "\n    \"" + k + "\": \"" + v + "\"";
            first = false;
        }
        json += "\n  }\n}";

        resp.body = json;
        resp.set_content_type("application/json");
        return resp;
    });

    // POST endpoint that just says thanks - demonstrates POST handling
    srv.add_route("POST", "/api/submit", [](const ts::http_request& req) {
        ts::http_response resp;
        resp.status_code = 200;
        resp.status_text = "OK";
        resp.body = R"({"received": true, "bytes": )" + std::to_string(req.body.size()) + "}";
        resp.set_content_type("application/json");
        return resp;
    });

    // let it rip
    srv.run();

    ts::logger::instance().info("=== thread-serv exited ===");
    return 0;
}
