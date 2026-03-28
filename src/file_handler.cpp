#include "file_handler.hpp"
#include "logger.hpp"
#include <fstream>
#include <sstream>
#include <sys/stat.h>

namespace ts {

file_handler::file_handler(const std::string& root_dir, lru_cache& cache)
    : root_dir_(root_dir), cache_(cache) {

    // make sure root_dir doesn't end with a slash (we add one later)
    if (!root_dir_.empty() && root_dir_.back() == '/') {
        root_dir_.pop_back();
    }

    logger::instance().info("file handler serving from: " + root_dir_);
}

http_response file_handler::serve(const http_request& req) {
    std::string resolved = resolve_path(req.path);

    // security check: make sure the resolved path is still under our root
    if (!is_path_safe(resolved)) {
        logger::instance().warn("blocked path traversal attempt: " + req.path);
        return http_parser::make_error(403, "nice try");
    }

    // check cache first - this is the whole point of having a cache
    auto cached = cache_.get(resolved);
    if (cached.has_value()) {
        logger::instance().debug("cache hit: " + resolved);
        http_response resp;
        resp.status_code = 200;
        resp.status_text = "OK";
        resp.body = cached->data;
        resp.headers["Content-Type"] = cached->content_type;
        resp.headers["X-Cache"] = "HIT";
        return resp;
    }

    // not in cache, try reading from disk
    auto content = read_file(resolved);
    if (!content.has_value()) {
        return http_parser::make_error(404, "file not found: " + req.path);
    }

    std::string content_type = http_parser::guess_content_type(resolved);

    // stuff it in the cache for next time
    cache_.put(resolved, content.value(), content_type);

    http_response resp;
    resp.status_code = 200;
    resp.status_text = "OK";
    resp.body = std::move(content.value());
    resp.headers["Content-Type"] = content_type;
    resp.headers["X-Cache"] = "MISS";
    return resp;
}

std::string file_handler::resolve_path(const std::string& request_path) {
    std::string path = request_path;

    // default to index.html for directory requests
    if (path.empty() || path == "/") {
        path = "/index.html";
    }

    // check if the path points to a directory (ends with /) and append index.html
    if (path.back() == '/') {
        path += "index.html";
    }

    return root_dir_ + path;
}

std::optional<std::string> file_handler::read_file(const std::string& full_path) {
    // check if file exists and is a regular file (not a directory or symlink to weird stuff)
    struct stat st{};
    if (stat(full_path.c_str(), &st) != 0) {
        return std::nullopt;
    }

    if (!S_ISREG(st.st_mode)) {
        // it exists but it's not a regular file (directory, device, etc.)
        return std::nullopt;
    }

    // HACK: we read the whole file into memory at once. fine for a static site
    // server but would be bad for large files. should use sendfile() or chunked
    // reads for anything serious.
    std::ifstream file(full_path, std::ios::binary);
    if (!file.is_open()) {
        return std::nullopt;
    }

    std::ostringstream oss;
    oss << file.rdbuf();
    return oss.str();
}

bool file_handler::is_path_safe(const std::string& resolved) {
    // the simplest path traversal check: make sure the resolved path
    // starts with our root directory. this catches ../../../etc/passwd
    // and similar shenanigans.

    // we also reject any path that still contains ".." after resolution.
    // a proper implementation would use realpath() but that requires the
    // file to exist, which makes the error message confusing for 404s.

    if (resolved.find("..") != std::string::npos) {
        return false;
    }

    // make sure it's under our root
    return resolved.substr(0, root_dir_.size()) == root_dir_;
}

} // namespace ts
