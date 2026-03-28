#ifndef THREAD_SERV_HTTP_PARSER_HPP
#define THREAD_SERV_HTTP_PARSER_HPP

#include <string>
#include <unordered_map>

namespace ts {

struct http_request {
    std::string method;
    std::string path;
    std::string version;
    std::unordered_map<std::string, std::string> headers;
    std::string body;
    std::string query_string;
};

struct http_response {
    int status_code = 200;
    std::string status_text = "OK";
    std::unordered_map<std::string, std::string> headers;
    std::string body;

    void set_content_type(const std::string& ct);
    std::string serialize() const;
};

class http_parser {
public:
    static bool parse_request(const std::string& raw, http_request& out);
    static http_response make_error(int code, const std::string& message);
    static std::string guess_content_type(const std::string& path);
};

} // namespace ts

#endif
