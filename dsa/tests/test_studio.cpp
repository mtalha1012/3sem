#include <cmath>
#include <string>

#include "src/http.h"
#include "src/json.h"
#include "tests/check.h"

TEST(json_escapes_quotes_backslash_and_control_characters) {
    CHECK_EQ(json_quote("plain"), std::string("\"plain\""));
    CHECK_EQ(json_quote("say \"hi\""), std::string("\"say \\\"hi\\\"\""));
    CHECK_EQ(json_quote("a\\b"), std::string("\"a\\\\b\""));
    CHECK_EQ(json_quote("one\ntwo\tthree\r"), std::string("\"one\\ntwo\\tthree\\r\""));
    CHECK_EQ(json_quote(std::string("bell\x07") + '\0'), std::string("\"bell\\u0007\\u0000\""));
    CHECK_EQ(json_quote("\x1f"), std::string("\"\\u001f\""));
    // Text that is not plain ASCII passes through unchanged
    CHECK_EQ(json_quote("\xc3\xa9"), std::string("\"\xc3\xa9\""));
}

TEST(json_numbers_are_short_and_never_nan) {
    CHECK_EQ(json_number(20), std::string("20"));
    CHECK_EQ(json_number(0.1), std::string("0.1"));
    CHECK_EQ(json_number(240.7), std::string("240.7"));
    CHECK_EQ(json_number(-3.5), std::string("-3.5"));
    CHECK_EQ(json_number(std::nan("")), std::string("null"));
    CHECK_EQ(json_number(HUGE_VAL), std::string("null"));
    // Every number reads back as the same double
    double third = 1.0 / 3.0;
    CHECK_EQ(std::stod(json_number(third)), third);
}

TEST(json_writer_puts_commas_between_items) {
    JsonWriter w;
    w.begin_object();
    w.string_field("name", "x");
    w.key("list");
    w.begin_array();
    w.integer(1);
    w.number(2.5);
    w.boolean(true);
    w.null_value();
    w.begin_object();
    w.end_object();
    w.begin_array();
    w.end_array();
    w.end_array();
    w.bool_field("ok", false);
    w.int_field("count", 3);
    w.number_field("cost", 1.25);
    w.end_object();
    CHECK_EQ(w.text(), std::string("{\"name\":\"x\",\"list\":[1,2.5,true,null,{},[]],\"ok\":false,\"count\":3,"
                                   "\"cost\":1.25}"));
}

TEST(json_error_body) {
    CHECK_EQ(json_error("no \"file\""), std::string("{\"error\":\"no \\\"file\\\"\"}"));
}

TEST(request_head_is_parsed) {
    HttpRequest req;
    std::string head = "POST /api/solve?gates=sop HTTP/1.1\r\nHost: 127.0.0.1\r\ncontent-length: 12\r\n\r\n";
    CHECK(parse_head(head, req));
    CHECK_EQ(req.method, std::string("POST"));
    CHECK_EQ(req.target, std::string("/api/solve?gates=sop"));
    CHECK_EQ(req.content_length, 12);
    HttpRequest get;
    CHECK(parse_head("GET / HTTP/1.1\r\nHost: x\r\n\r\n", get));
    CHECK_EQ(get.content_length, 0);
}

TEST(bad_request_heads_are_refused) {
    HttpRequest req;
    CHECK(!parse_head("", req));
    CHECK(!parse_head("GET\r\n\r\n", req));
    CHECK(!parse_head("GET / HTTP/1.1\r\nContent-Length: lots\r\n\r\n", req));
    CHECK(!parse_head("GET / HTTP/1.1\r\nContent-Length: -4\r\n\r\n", req));
}

TEST(head_end_is_found) {
    CHECK_EQ(head_end("GET / HTTP/1.1\r\n\r\nbody"), 18);
    CHECK_EQ(head_end("GET / HTTP/1.1\r\nHost"), -1);
}

TEST(target_splits_into_path_and_query) {
    std::string path;
    std::string query;
    split_target("/api/solve?gates=sop&time=5", path, query);
    CHECK_EQ(path, std::string("/api/solve"));
    CHECK_EQ(query, std::string("gates=sop&time=5"));
    split_target("/app.css", path, query);
    CHECK_EQ(path, std::string("/app.css"));
    CHECK_EQ(query, std::string(""));
    split_target("/a?b=1#top", path, query);
    CHECK_EQ(query, std::string("b=1"));
}

TEST(url_decoding) {
    CHECK_EQ(url_decode("a%20b", false), std::string("a b"));
    CHECK_EQ(url_decode("a+b", true), std::string("a b"));
    CHECK_EQ(url_decode("a+b", false), std::string("a+b"));
    CHECK_EQ(url_decode("%2e%2E", false), std::string(".."));
    // A broken escape stays as it is
    CHECK_EQ(url_decode("100%", false), std::string("100%"));
    CHECK_EQ(url_decode("%zz", false), std::string("%zz"));
}

TEST(query_is_parsed_like_python) {
    HashMap<std::string, std::string> q = parse_query("a=1&b=x+y%21&c=&d&a=2");
    CHECK_EQ(q.get("a"), std::string("2"));
    CHECK_EQ(q.get("b"), std::string("x y!"));
    // Blank values are dropped like Python parse qsl does
    CHECK(!q.contains("c"));
    CHECK(!q.contains("d"));
    CHECK(parse_query("").empty());
}

TEST(response_has_length_and_closes) {
    HttpResponse r{404, "application/json; charset=utf-8", "{}"};
    std::string text = response_text(r);
    CHECK(text.find("HTTP/1.1 404 Not Found\r\n") == 0);
    CHECK(text.find("Content-Length: 2\r\n") != std::string::npos);
    CHECK(text.find("Connection: close\r\n") != std::string::npos);
    CHECK(text.find("\r\n\r\n{}") == text.size() - 6);
}
