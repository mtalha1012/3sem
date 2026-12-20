#include "src/http.h"

#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <thread>

#include "ds/vec.h"
#include "src/json.h"
#include "src/text.h"

// Windows has Winsock and every other system has POSIX sockets, the calls are almost the same
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
using SocketType = SOCKET;
static const SocketType NO_SOCKET = INVALID_SOCKET;
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
using SocketType = int;
static const SocketType NO_SOCKET = -1;
#endif

int head_end(const std::string& data) {
    size_t at = data.find("\r\n\r\n");
    if (at == std::string::npos) {
        return -1;
    }
    return static_cast<int>(at) + 4;
}

// The text with every capital letter made small
static std::string lower(const std::string& s) {
    std::string out = s;
    for (char& ch : out) {
        if (ch >= 'A' && ch <= 'Z') {
            ch = static_cast<char>(ch - 'A' + 'a');
        }
    }
    return out;
}

bool parse_head(const std::string& head, HttpRequest& req) {
    Vec<std::string> lines = split_lines(head);
    if (lines.empty()) {
        return false;
    }
    // The request line is the method, the target and the version
    Vec<std::string> first = split_words(lines[0]);
    if (first.size() != 3) {
        return false;
    }
    req.method = first[0];
    req.target = first[1];
    req.content_length = 0;
    for (int i = 1; i < lines.size(); i++) {
        size_t colon = lines[i].find(':');
        if (colon == std::string::npos) {
            continue;
        }
        std::string name = lower(strip(lines[i].substr(0, colon)));
        if (name != "content-length") {
            continue;
        }
        std::string value = strip(lines[i].substr(colon + 1));
        if (!is_digits(value) || value.size() > 9) {
            return false;
        }
        req.content_length = std::atoi(value.c_str());
    }
    return true;
}

void split_target(const std::string& target, std::string& path, std::string& query) {
    std::string rest = target.substr(0, target.find('#'));
    size_t mark = rest.find('?');
    if (mark == std::string::npos) {
        path = rest;
        query = "";
        return;
    }
    path = rest.substr(0, mark);
    query = rest.substr(mark + 1);
}

// Value of one hex digit, or minus one when it is not a hex digit
static int hex_value(char ch) {
    if (ch >= '0' && ch <= '9') {
        return ch - '0';
    }
    if (ch >= 'a' && ch <= 'f') {
        return ch - 'a' + 10;
    }
    if (ch >= 'A' && ch <= 'F') {
        return ch - 'A' + 10;
    }
    return -1;
}

std::string url_decode(const std::string& s, bool plus_is_space) {
    std::string out;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '+' && plus_is_space) {
            out += ' ';
            continue;
        }
        if (s[i] == '%' && i + 2 < s.size() && hex_value(s[i + 1]) >= 0 && hex_value(s[i + 2]) >= 0) {
            out += static_cast<char>(hex_value(s[i + 1]) * 16 + hex_value(s[i + 2]));
            i += 2;
            continue;
        }
        out += s[i];
    }
    return out;
}

HashMap<std::string, std::string> parse_query(const std::string& query) {
    HashMap<std::string, std::string> out;
    for (const std::string& part : split_on(query, '&')) {
        size_t eq = part.find('=');
        // A part with no equals sign or no value is left out, like Python parse qsl
        if (eq == std::string::npos || eq + 1 == part.size()) {
            continue;
        }
        out.put(url_decode(part.substr(0, eq), true), url_decode(part.substr(eq + 1), true));
    }
    return out;
}

std::string status_text(int status) {
    if (status == 200) {
        return "OK";
    }
    if (status == 400) {
        return "Bad Request";
    }
    if (status == 404) {
        return "Not Found";
    }
    if (status == 413) {
        return "Payload Too Large";
    }
    if (status == 422) {
        return "Unprocessable Entity";
    }
    if (status == 500) {
        return "Internal Server Error";
    }
    return "Unknown";
}

std::string response_text(const HttpResponse& r) {
    std::string head = "HTTP/1.1 " + std::to_string(r.status) + " " + status_text(r.status) + "\r\n";
    head += "Content-Type: " + r.type + "\r\n";
    head += "Content-Length: " + std::to_string(r.body.size()) + "\r\n";
    head += "Cache-Control: no-store\r\n";
    head += "Connection: close\r\n";
    head += "\r\n";
    return head + r.body;
}

// The socket handle from the plain number we keep in the header
static SocketType as_socket(long long handle) {
    return static_cast<SocketType>(handle);
}

// Close one socket
static void close_socket(SocketType s) {
#ifdef _WIN32
    closesocket(s);
#else
    close(s);
#endif
}

// Stop a read from waiting forever on a browser connection that sends nothing
static void set_read_timeout(SocketType s, int seconds) {
#ifdef _WIN32
    DWORD ms = static_cast<DWORD>(seconds) * 1000;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&ms), sizeof(ms));
#else
    timeval tv;
    tv.tv_sec = seconds;
    tv.tv_usec = 0;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
#endif
}

// Read whatever has arrived and add it to the data, false when the browser closed or went quiet
static bool read_more(SocketType s, std::string& data) {
    char buffer[4096];
    int got = static_cast<int>(recv(s, buffer, static_cast<int>(sizeof(buffer)), 0));
    if (got <= 0) {
        return false;
    }
    data.append(buffer, static_cast<size_t>(got));
    return true;
}

// Send every byte of the text, a send may take only part of it
static void send_all(SocketType s, const std::string& text) {
    size_t done = 0;
    while (done < text.size()) {
        int part = static_cast<int>(text.size() - done);
        int sent = static_cast<int>(send(s, text.data() + done, part, 0));
        if (sent <= 0) {
            return;
        }
        done += static_cast<size_t>(sent);
    }
}

HttpServer::HttpServer(int port) {
#ifdef _WIN32
    WSADATA data;
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0) {
        throw std::runtime_error("cannot start Windows sockets");
    }
#else
    // Writing to a browser that already left must not stop the program
    signal(SIGPIPE, SIG_IGN);
#endif
    SocketType s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == NO_SOCKET) {
        throw std::runtime_error("cannot make a socket");
    }
#ifndef _WIN32
    // Let a restarted server use the port again at once
    int yes = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
#endif
    // Listen on the loopback address only, so no other computer can reach the server
    sockaddr_in addr;
    std::memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<unsigned short>(port));
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t size = static_cast<socklen_t>(sizeof(addr));
    if (bind(s, reinterpret_cast<sockaddr*>(&addr), size) != 0 || listen(s, 16) != 0) {
        close_socket(s);
        throw std::runtime_error("cannot listen on port " + std::to_string(port) + ", is it already in use");
    }
    // Ask which port we got, this matters when port 0 picked a free one
    getsockname(s, reinterpret_cast<sockaddr*>(&addr), &size);
    port_ = ntohs(addr.sin_port);
    listener_ = static_cast<long long>(s);
}

HttpServer::~HttpServer() {
    if (listener_ != -1) {
        close_socket(as_socket(listener_));
    }
#ifdef _WIN32
    WSACleanup();
#endif
}

void HttpServer::run(const HttpHandler& handler) {
    while (true) {
        SocketType client = accept(as_socket(listener_), nullptr, nullptr);
        if (client == NO_SOCKET) {
            continue;
        }
        // A long solve must not hold up the page while it asks for progress
        std::thread([this, client, &handler]() { answer(static_cast<long long>(client), handler); }).detach();
    }
}

void HttpServer::answer(long long handle, const HttpHandler& handler) {
    SocketType client = as_socket(handle);
    set_read_timeout(client, READ_TIMEOUT_SECONDS);
    // Read until the blank line that ends the head
    std::string data;
    int end = head_end(data);
    while (end == -1) {
        if (static_cast<int>(data.size()) > MAX_HEAD_BYTES || !read_more(client, data)) {
            close_socket(client);
            return;
        }
        end = head_end(data);
    }
    HttpRequest req;
    HttpResponse res;
    if (!parse_head(data.substr(0, static_cast<size_t>(end)), req)) {
        res = HttpResponse{400, JSON_TYPE, json_error("the request could not be read")};
    } else if (req.content_length > MAX_BODY_BYTES) {
        res = HttpResponse{413, JSON_TYPE, json_error("the request body is too big")};
    } else {
        // Then read the body, which is Content Length bytes after the head
        while (static_cast<int>(data.size()) - end < req.content_length) {
            if (!read_more(client, data)) {
                close_socket(client);
                return;
            }
        }
        std::string body = data.substr(static_cast<size_t>(end), static_cast<size_t>(req.content_length));
        try {
            res = handler(req.method, req.target, body);
        } catch (const std::exception& err) {
            res = HttpResponse{500, JSON_TYPE, json_error(err.what())};
        }
    }
    send_all(client, response_text(res));
    close_socket(client);
}
