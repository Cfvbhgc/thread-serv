#include "http_parser.hpp"
#include "logger.hpp"
#include <sstream>
#include <algorithm>

namespace ts {

bool http_parser::parse_request(const std::string& raw, http_request& out) {
    // find the end of the request line (first \r\n)
    std::istringstream stream(raw);
    std::string request_line;

    if (!std::getline(stream, request_line)) {
        return false;
    }

    // strip trailing \r if present (HTTP uses \r\n line endings)
    if (!request_line.empty() && request_line.back() == '\r') {
        request_line.pop_back();
    }

    // parse "GET /path HTTP/1.1" into its three parts
    std::istringstream req_stream(request_line);
    if (!(req_stream >> out.method >> out.path >> out.version)) {
        logger::instance().warn("malformed request line: " + request_line);
        return false;
    }

    // split path and query string at the '?'
    auto qpos = out.path.find('?');
    if (qpos != std::string::npos) {
        out.query_string = out.path.substr(qpos + 1);
        out.path = out.path.substr(0, qpos);
    }

    // // debug: dump the parsed request line
    // logger::instance().debug("method=" + out.method + " path=" + out.path + " qs=" + out.query_string);

    // now parse headers until we hit an empty line
    std::string header_line;
    while (std::getline(stream, header_line)) {
        // strip \r
        if (!header_line.empty() && header_line.back() == '\r') {
            header_line.pop_back();
        }

        // empty line = end of headers, body follows
        if (header_line.empty()) {
            break;
        }

        // split on first ':'
        auto colon = header_line.find(':');
        if (colon == std::string::npos) {
            // weird header with no colon, skip it
            continue;
        }

        std::string key = header_line.substr(0, colon);
        std::string value = header_line.substr(colon + 1);

        // trim leading whitespace from value (there's usually a space after the colon)
        size_t start = value.find_first_not_of(" \t");
        if (start != std::string::npos) {
            value = value.substr(start);
        }

        // lowercase the header name for easier lookup later
        std::transform(key.begin(), key.end(), key.begin(), ::tolower);
        out.headers[key] = value;
    }

    // read the body if content-length is set
    auto cl_it = out.headers.find("content-length");
    if (cl_it != out.headers.end()) {
        size_t content_length = 0;
        try {
            content_length = std::stoul(cl_it->second);
        } catch (...) {
            // bad content-length, just ignore the body
            return true;
        }

        // grab whatever's left in the stream as the body start
        std::string remaining;
        std::getline(stream, remaining, '\0');
        out.body = remaining;

        // HACK: if we didn't get the full body yet, that's a problem.
        // in practice we should loop on recv() but for now we just
        // take what we got. works fine for small payloads.
        if (out.body.size() > content_length) {
            out.body.resize(content_length);
        }
    }

    return true;
}

http_response http_parser::make_error(int code, const std::string& message) {
    http_response resp;
    resp.status_code = code;

    // map common codes to their standard text
    switch (code) {
        case 400: resp.status_text = "Bad Request"; break;
        case 403: resp.status_text = "Forbidden"; break;
        case 404: resp.status_text = "Not Found"; break;
        case 405: resp.status_text = "Method Not Allowed"; break;
        case 413: resp.status_text = "Payload Too Large"; break;
        case 500: resp.status_text = "Internal Server Error"; break;
        default:  resp.status_text = "Error"; break;
    }

    // build a simple HTML error page
    resp.body = "<!DOCTYPE html><html><head><title>"
        + std::to_string(code) + " " + resp.status_text
        + "</title></head><body><h1>" + std::to_string(code)
        + " " + resp.status_text + "</h1><p>"
        + message + "</p></body></html>";

    resp.headers["Content-Type"] = "text/html; charset=utf-8";
    return resp;
}

std::string http_parser::guess_content_type(const std::string& path) {
    // find the file extension
    auto dot = path.rfind('.');
    if (dot == std::string::npos) {
        return "application/octet-stream";
    }

    std::string ext = path.substr(dot);
    // lowercase it for matching
    std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);

    // the usual suspects. not exhaustive but covers most static site needs.
    if (ext == ".html" || ext == ".htm") return "text/html; charset=utf-8";
    if (ext == ".css")  return "text/css; charset=utf-8";
    if (ext == ".js")   return "application/javascript; charset=utf-8";
    if (ext == ".json") return "application/json; charset=utf-8";
    if (ext == ".xml")  return "application/xml; charset=utf-8";
    if (ext == ".txt")  return "text/plain; charset=utf-8";
    if (ext == ".png")  return "image/png";
    if (ext == ".jpg" || ext == ".jpeg") return "image/jpeg";
    if (ext == ".gif")  return "image/gif";
    if (ext == ".svg")  return "image/svg+xml";
    if (ext == ".ico")  return "image/x-icon";
    if (ext == ".woff") return "font/woff";
    if (ext == ".woff2") return "font/woff2";
    if (ext == ".ttf")  return "font/ttf";
    if (ext == ".pdf")  return "application/pdf";
    if (ext == ".zip")  return "application/zip";
    if (ext == ".webp") return "image/webp";

    // fallback for anything we don't recognize
    return "application/octet-stream";
}

// build the raw HTTP response string from the struct
void http_response::set_content_type(const std::string& ct) {
    headers["Content-Type"] = ct;
}

std::string http_response::serialize() const {
    std::ostringstream oss;

    // status line
    oss << "HTTP/1.1 " << status_code << " " << status_text << "\r\n";

    // copy headers so we can inject content-length without mutating the const object
    auto hdrs = headers;
    hdrs["Content-Length"] = std::to_string(body.size());
    hdrs["Connection"] = "close"; // we don't do keep-alive (yet)
    hdrs["Server"] = "thread-serv/0.1";

    for (const auto& [key, value] : hdrs) {
        oss << key << ": " << value << "\r\n";
    }

    oss << "\r\n";
    oss << body;

    return oss.str();
}

} // namespace ts
