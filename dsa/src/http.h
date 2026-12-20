#pragma once

#include <functional>
#include <string>

#include "ds/hash_map.h"

// Content type of every API answer
const char* const JSON_TYPE = "application/json; charset=utf-8";

// Seconds to wait for a slow or silent browser connection before giving up on it
const int READ_TIMEOUT_SECONDS = 1;

// Biggest request head and body we accept, a circuit file is far smaller
const int MAX_HEAD_BYTES = 64 * 1024;
const int MAX_BODY_BYTES = 1024 * 1024;

// The first line and the headers we need from one request
struct HttpRequest {
    std::string method;
    // The path and query exactly as sent, like api solve with its options
    std::string target;
    int content_length = 0;
};

// One answer, a status code, its content type and the body
struct HttpResponse {
    int status = 200;
    std::string type;
    std::string body;
};

// Answers one request given its method, target and body
using HttpHandler = std::function<HttpResponse(const std::string&, const std::string&, const std::string&)>;

// Position just after the blank line that ends the head, or minus one when it has not arrived yet
int head_end(const std::string& data);

// Read the request line and the content length from a head, false when the head is broken
bool parse_head(const std::string& head, HttpRequest& req);

// Split a target at the question mark into the path and the query, dropping any fragment
void split_target(const std::string& target, std::string& path, std::string& query);

// Turn percent escapes back into bytes, and a plus into a space when asked
std::string url_decode(const std::string& s, bool plus_is_space);

// Read a query string into names and values, the last value wins and blank values are dropped
HashMap<std::string, std::string> parse_query(const std::string& query);

// The short reason text for a status code
std::string status_text(int status);

// The whole answer as it goes on the wire, with Content Length and Connection close
std::string response_text(const HttpResponse& r);

// A small HTTP server on the loopback address, every request is answered on its own thread
class HttpServer {
public:
    // Start listening, port 0 picks a free port, throws when the port cannot be used
    explicit HttpServer(int port);
    ~HttpServer();
    HttpServer(const HttpServer&) = delete;
    HttpServer& operator=(const HttpServer&) = delete;

    // The port we really listen on
    int port() const { return port_; }

    // Answer requests until the program is stopped, the handler is called from many threads at once
    void run(const HttpHandler& handler);

private:
    // The socket handle kept as a plain number so this header needs no system headers
    long long listener_ = -1;
    int port_ = 0;

    // Read one request, call the handler and send the answer, then close the connection
    void answer(long long client, const HttpHandler& handler);
};
