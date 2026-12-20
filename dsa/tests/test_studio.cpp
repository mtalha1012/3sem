#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <stdexcept>
#include <string>

#include "src/http.h"
#include "src/json.h"
#include "src/studio.h"
#include "src/text.h"
#include "tests/check.h"
#include "tests/common.h"

// One JSON value read back from an answer, only what the tests need
struct JsonValue {
    // Kind of value, n for null, b for true or false, d for a number, s for text, a for an array, o for an object
    char type = 'n';
    bool flag = false;
    double num = 0;
    std::string text;
    // Keys of an object, in the same order as its items
    Vec<std::string> keys;
    Vec<JsonValue> items;

    bool has(const std::string& k) const { return type == 'o' && keys.contains(k); }

    // The value of one key of an object
    const JsonValue& get(const std::string& k) const {
        int i = keys.index_of(k);
        if (type != 'o' || i < 0) {
            throw std::runtime_error("no key " + k);
        }
        return items[i];
    }

    int size() const { return items.size(); }
    const JsonValue& operator[](int i) const { return items[i]; }
};

// A strict little JSON reader, it throws on anything our writer should never produce
class JsonReader {
public:
    explicit JsonReader(const std::string& text) : s_(text) {}

    JsonValue read_all() {
        JsonValue v = value();
        skip_space();
        if (pos_ != s_.size()) {
            throw std::runtime_error("text after the JSON value");
        }
        return v;
    }

private:
    const std::string& s_;
    size_t pos_ = 0;

    void skip_space() {
        while (pos_ < s_.size() && (s_[pos_] == ' ' || s_[pos_] == '\n' || s_[pos_] == '\r' || s_[pos_] == '\t')) {
            pos_++;
        }
    }

    char peek() {
        skip_space();
        if (pos_ >= s_.size()) {
            throw std::runtime_error("JSON ends too early");
        }
        return s_[pos_];
    }

    void expect(char ch) {
        if (peek() != ch) {
            throw std::runtime_error(std::string("expected ") + ch);
        }
        pos_++;
    }

    bool word(const char* w) {
        size_t n = std::strlen(w);
        if (s_.compare(pos_, n, w) != 0) {
            return false;
        }
        pos_ += n;
        return true;
    }

    JsonValue value() {
        char ch = peek();
        JsonValue v;
        if (ch == '{' || ch == '[') {
            pos_++;
            v.type = ch == '{' ? 'o' : 'a';
            char close = ch == '{' ? '}' : ']';
            if (peek() == close) {
                pos_++;
                return v;
            }
            while (true) {
                if (v.type == 'o') {
                    if (peek() != '"') {
                        throw std::runtime_error("object key is not text");
                    }
                    v.keys.push(text());
                    expect(':');
                }
                v.items.push(value());
                if (peek() == ',') {
                    pos_++;
                    continue;
                }
                expect(close);
                return v;
            }
        }
        if (ch == '"') {
            v.type = 's';
            v.text = text();
            return v;
        }
        if (word("true")) {
            v.type = 'b';
            v.flag = true;
            return v;
        }
        if (word("false")) {
            v.type = 'b';
            return v;
        }
        if (word("null")) {
            return v;
        }
        if (ch != '-' && (ch < '0' || ch > '9')) {
            throw std::runtime_error("bad JSON value");
        }
        const char* start = s_.c_str() + pos_;
        char* end = nullptr;
        v.type = 'd';
        v.num = std::strtod(start, &end);
        pos_ += static_cast<size_t>(end - start);
        return v;
    }

    std::string text() {
        pos_++;
        std::string out;
        while (true) {
            if (pos_ >= s_.size()) {
                throw std::runtime_error("text never ends");
            }
            char ch = s_[pos_++];
            if (ch == '"') {
                return out;
            }
            if (static_cast<unsigned char>(ch) < 0x20) {
                throw std::runtime_error("raw control character in text");
            }
            if (ch != '\\') {
                out += ch;
                continue;
            }
            char e = s_[pos_++];
            if (e == 'n') {
                out += '\n';
            } else if (e == 't') {
                out += '\t';
            } else if (e == 'r') {
                out += '\r';
            } else if (e == 'u') {
                out += static_cast<char>(std::strtol(s_.substr(pos_, 4).c_str(), nullptr, 16));
                pos_ += 4;
            } else {
                out += e;
            }
        }
    }
};

// Read JSON text into a value
static JsonValue parse_json(const std::string& text) {
    return JsonReader(text).read_all();
}

// Text values of a JSON array
static Vec<std::string> texts(const JsonValue& v) {
    Vec<std::string> out;
    for (const JsonValue& item : v.items) {
        out.push(item.text);
    }
    return out;
}

// Ask the studio one question with the default folders
static HttpResponse ask(const std::string& method, const std::string& target, const std::string& body = "") {
    return studio_handle(StudioPaths(), method, target, body);
}

// True when two numbers are equal up to rounding
static bool near(double a, double b) {
    return std::fabs(a - b) < 1e-6;
}

static const std::string HALF_ADDER = read_file_text(circuit_path("half_adder"));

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

TEST(json_reader_in_this_test_reads_what_the_writer_writes) {
    JsonValue v = parse_json("{\"a\":[1,true,null,\"x\\\"y\"],\"b\":{}}");
    CHECK_EQ(v.get("a").size(), 4);
    CHECK_EQ(v.get("a")[0].num, 1.0);
    CHECK(v.get("a")[1].flag);
    CHECK_EQ(v.get("a")[3].text, std::string("x\"y"));
    CHECK(v.get("b").type == 'o');
}

TEST(options_have_command_line_defaults) {
    StudioOptions o = read_options(HashMap<std::string, std::string>());
    CHECK_EQ(o.gates, std::string("best"));
    CHECK_EQ(o.improve, std::string("tabu"));
    CHECK_EQ(o.mode, std::string("price"));
    CHECK(o.morph);
    CHECK(o.strip_aware);
    CHECK_EQ(o.time, 20.0);
    CHECK_EQ(o.seed, 0);
    HashMap<std::string, std::string> q;
    q.put("gates", "sop");
    CHECK_EQ(read_options(q).improve, std::string("none"));
    q.put("morph", "0");
    q.put("strip", "0");
    q.put("time", "2.5");
    q.put("seed", "7");
    StudioOptions changed = read_options(q);
    CHECK(!changed.morph);
    CHECK(!changed.strip_aware);
    CHECK_EQ(changed.time, 2.5);
    CHECK_EQ(changed.seed, 7);
}

TEST(bad_option_is_an_error) {
    HashMap<std::string, std::string> gates;
    gates.put("gates", "magic");
    CHECK_THROWS(read_options(gates), "unknown gate method magic");
    HashMap<std::string, std::string> improve;
    improve.put("improve", "fast");
    CHECK_THROWS(read_options(improve), "unknown improvement method");
    HashMap<std::string, std::string> mode;
    mode.put("mode", "cheap");
    CHECK_THROWS(read_options(mode), "unknown cost mode");
    HashMap<std::string, std::string> soon;
    soon.put("time", "soon");
    CHECK_THROWS(read_options(soon), "time must be a number");
    HashMap<std::string, std::string> seed;
    seed.put("seed", "1.5");
    CHECK_THROWS(read_options(seed), "seed a whole number");
    HashMap<std::string, std::string> zero;
    zero.put("time", "0");
    CHECK_THROWS(read_options(zero), "between 0 and 600");
    HashMap<std::string, std::string> big;
    big.put("time", "601");
    CHECK_THROWS(read_options(big), "between 0 and 600");
}

TEST(body_splits_off_a_catalog) {
    std::string circuit;
    std::string catalog;
    CHECK(split_body("name x\n@catalog\nwire 1 0 0 0\n", circuit, catalog));
    CHECK_EQ(circuit, std::string("name x\n"));
    CHECK_EQ(catalog, std::string("wire 1 0 0 0\n"));
    CHECK(split_body("name x\r\n  @catalog \r\nwire\r\n", circuit, catalog));
    CHECK_EQ(circuit, std::string("name x\r\n"));
    CHECK_EQ(catalog, std::string("wire\r\n"));
    CHECK(!split_body("name x\n", circuit, catalog));
    CHECK_EQ(circuit, std::string("name x\n"));
}

TEST(parse_gives_spec_and_kmap_covers) {
    HttpResponse r = ask("POST", "/api/parse", HALF_ADDER);
    CHECK_EQ(r.status, 200);
    CHECK_EQ(r.type, std::string(JSON_TYPE));
    JsonValue data = parse_json(r.body);
    const JsonValue& spec = data.get("spec");
    CHECK(texts(spec.get("inputs")) == split_words("A B"));
    CHECK_EQ(spec.get("on").get("C").size(), 1);
    CHECK_EQ(spec.get("on").get("C")[0].num, 3.0);
    CHECK_EQ(spec.get("exprs").get("S").text, std::string("A ^ B"));
    const JsonValue& c = data.get("minimize").get("C");
    CHECK_EQ(c.get("cover").size(), 1);
    CHECK_EQ(c.get("cover")[0][0].num, 3.0);
    CHECK_EQ(c.get("cover")[0][1].num, 0.0);
    bool found = false;
    for (const JsonValue& p : c.get("primes").items) {
        found = found || (p[0].num == 3.0 && p[1].num == 0.0);
    }
    CHECK(found);
}

TEST(parse_error_names_the_line) {
    HttpResponse r = ask("POST", "/api/parse", "name x\ninputs A\noutputs F\nexpr F = A &\n");
    CHECK_EQ(r.status, 400);
    CHECK(parse_json(r.body).get("error").text.find("line 4") != std::string::npos);
}

TEST(solve_result_has_every_part) {
    HttpResponse answer = ask("POST", "/api/solve?gates=sop&time=5", HALF_ADDER);
    CHECK_EQ(answer.status, 200);
    JsonValue r = parse_json(answer.body);
    for (const char* key : {"engine", "seconds", "options", "spec", "minimize", "verified", "proven", "problems",
                            "cost", "bill", "circuit", "signals", "chips", "slots", "io", "wires", "stats",
                            "history", "trace", "files"}) {
        if (!r.has(key)) {
            std::cout << "  missing key " << key << "\n";
        }
        CHECK(r.has(key));
    }
    CHECK_EQ(r.get("engine").text, std::string("cpp"));
    CHECK(r.get("verified").type == 'b' && r.get("verified").flag);
    const JsonValue& files = r.get("files");
    CHECK_EQ(files.size(), 3);
    CHECK(files.has("guide.txt") && files.has("board.svg") && files.has("stats.txt"));
    CHECK(files.get("board.svg").text.find("<svg") == 0);
    const JsonValue& cost = r.get("cost");
    CHECK(near(cost.get("total").num, cost.get("chips").num + cost.get("wires").num + cost.get("risk").num));
    double count = 0;
    for (const JsonValue& item : r.get("bill").items) {
        count += item.get("count").num;
    }
    CHECK_EQ(count, static_cast<double>(r.get("chips").size()));
    CHECK_EQ(r.get("slots").size(), r.get("circuit").get("gates").size());
    Vec<std::string> kinds;
    for (const JsonValue& x : r.get("io").items) {
        kinds.push(x.get("kind").text);
    }
    CHECK(kinds == split_words("switch switch led led"));
    Vec<std::string> names = {"VCC", "GND"};
    for (const JsonValue& sig : r.get("signals").items) {
        names.push(sig.get("name").text);
    }
    for (const JsonValue& x : r.get("wires").items) {
        CHECK(names.contains(x.get("net").text));
    }
    const JsonValue& first = r.get("trace").get("candidates")[0];
    CHECK(texts(first.get("sources")) == split_words("sop"));
    CHECK_EQ(first.get("outcome").text, std::string("best"));
    const JsonValue& options = r.get("options");
    CHECK_EQ(options.get("gates").text, std::string("sop"));
    CHECK_EQ(options.get("improve").text, std::string("none"));
    CHECK_EQ(options.get("time").num, 5.0);
    CHECK(options.get("strip_aware").flag);
}

TEST(signal_masks_match_the_spec) {
    JsonValue r = parse_json(ask("POST", "/api/solve?gates=sop", HALF_ADDER).body);
    int s_id = static_cast<int>(r.get("circuit").get("outputs").get("S").num);
    std::string mask;
    for (const JsonValue& sig : r.get("signals").items) {
        // Every mask is hex text, because a browser cannot hold 64 bits in a number
        CHECK(sig.get("mask").type == 's');
        if (static_cast<int>(sig.get("id").num) == s_id) {
            mask = sig.get("mask").text;
        }
    }
    CHECK_EQ(mask, std::string("6"));
}

TEST(mask_hex_is_lowercase_without_a_prefix) {
    CHECK_EQ(mask_hex(0), std::string("0"));
    CHECK_EQ(mask_hex(240), std::string("f0"));
    CHECK_EQ(mask_hex(0xABCull), std::string("abc"));
    CHECK_EQ(mask_hex(0xFFFFFFFFFFFFFFFFull), std::string("ffffffffffffffff"));
}

TEST(six_input_parity_builds_with_two_chips) {
    std::string body = "name parity6\ninputs A B C D E F\noutputs P\nexpr P = A ^ B ^ C ^ D ^ E ^ F\n";
    HttpResponse answer = ask("POST", "/api/solve?gates=formula&time=5", body);
    CHECK_EQ(answer.status, 200);
    JsonValue r = parse_json(answer.body);
    CHECK(r.get("verified").type == 'b' && r.get("verified").flag);
    // Five XOR gates fit on two 7486 chips
    CHECK_EQ(r.get("chips").size(), 2);
    int p_id = static_cast<int>(r.get("circuit").get("outputs").get("P").num);
    std::string mask;
    for (const JsonValue& sig : r.get("signals").items) {
        if (static_cast<int>(sig.get("id").num) == p_id) {
            mask = sig.get("mask").text;
        }
    }
    // The table needs all 64 rows, so the top half must be there too
    CHECK_EQ(mask, std::string("6996966996696996"));
}

TEST(seven_inputs_or_nine_outputs_are_400) {
    HttpResponse wide = ask("POST", "/api/parse", "name x\ninputs A B C D E F G\noutputs P\nexpr P = A\n");
    CHECK_EQ(wide.status, 400);
    CHECK(parse_json(wide.body).get("error").text.find("a circuit needs 1 to 6 inputs") != std::string::npos);
    HttpResponse tall = ask("POST", "/api/parse", "name x\ninputs A\noutputs P Q R S T U V W X\n");
    CHECK_EQ(tall.status, 400);
    CHECK(parse_json(tall.body).get("error").text.find("a circuit needs 1 to 8 outputs") != std::string::npos);
}

TEST(best_records_every_candidate) {
    JsonValue r = parse_json(ask("POST", "/api/solve?gates=best&time=3", HALF_ADDER).body);
    const JsonValue& trace = r.get("trace");
    int best = 0;
    Vec<std::string> allowed = {"best", "built", "failed", "skipped", "too_big"};
    for (const JsonValue& c : trace.get("candidates").items) {
        best += c.get("outcome").text == "best" ? 1 : 0;
        CHECK(allowed.contains(c.get("outcome").text));
        CHECK(c.get("sources").size() >= 1);
    }
    CHECK_EQ(best, 1);
    CHECK(trace.has("astar"));
    CHECK(trace.get("astar").has("expanded") && trace.get("astar").has("proven"));
    CHECK(trace.get("cgp_history").size() > 0);
}

TEST(catalog_override_changes_the_price) {
    std::string catalog = read_file_text(CHIPS);
    size_t at = catalog.find("chip 7486 XOR 60");
    CHECK(at != std::string::npos);
    catalog.replace(at, std::strlen("chip 7486 XOR 60"), "chip 7486 XOR 37");
    std::string body = "name x\ninputs A B\noutputs F\nexpr F = A^B\n@catalog\n" + catalog;
    JsonValue r = parse_json(ask("POST", "/api/solve?gates=formula", body).body);
    CHECK(near(r.get("cost").get("chips").num, 37));
}

TEST(bad_catalog_is_400) {
    HttpResponse r = ask("POST", "/api/solve?gates=sop", HALF_ADDER + "@catalog\nchip 7400 BLAH 1 0\n");
    CHECK_EQ(r.status, 400);
    CHECK(parse_json(r.body).get("error").text.find("the chip prices line 1") != std::string::npos);
}

TEST(board_full_is_422) {
    HttpResponse r = ask("POST", "/api/solve?gates=canonical", read_file_text(circuit_path("parity_even_4")));
    CHECK_EQ(r.status, 422);
    CHECK(parse_json(r.body).has("error"));
}

TEST(library_lists_the_ten_circuits) {
    HttpResponse r = ask("GET", "/api/library");
    CHECK_EQ(r.status, 200);
    JsonValue items = parse_json(r.body);
    Vec<std::string> ids;
    for (const JsonValue& x : items.items) {
        ids.push(x.get("id").text);
        CHECK(x.get("cached").type == 'b');
        CHECK(!x.get("text").text.empty());
    }
    CHECK(ids == ten_circuits());
    CHECK(library_names() == ten_circuits());
    const JsonValue& full = items[ids.index_of("full_adder")];
    CHECK(full.get("title").text.find("Full adder") == 0);
    CHECK(texts(full.get("spec").get("outputs")) == split_words("S Cout"));
}

TEST(info_lists_chips_and_methods) {
    JsonValue info = parse_json(ask("GET", "/api/info").body);
    CHECK_EQ(info.get("engine").text, std::string("cpp"));
    CHECK_EQ(info.get("limits").get("inputs").num, 6.0);
    CHECK_EQ(info.get("limits").get("outputs").num, 8.0);
    Vec<std::string> parts;
    for (const JsonValue& c : info.get("chips").items) {
        parts.push(c.get("part").text);
    }
    CHECK(parts.contains("7400") && parts.contains("7404"));
    CHECK_EQ(info.get("gates")[0].text, std::string("best"));
    CHECK_EQ(info.get("improve").size(), 4);
    CHECK_EQ(info.get("modes").size(), 2);
    CHECK_EQ(info.get("catalog_text").text, read_file_text(CHIPS));
    CHECK(info.get("wire").has("price_per_wire"));
}

TEST(progress_gives_the_stage) {
    HttpResponse r = ask("GET", "/api/progress", "");
    CHECK_EQ(r.status, 200);
    double stage = parse_json(r.body).get("stage").num;
    CHECK(stage >= 0 && stage <= 4);
}

TEST(unknown_path_is_404) {
    CHECK_EQ(ask("GET", "/api/nothing").status, 404);
    CHECK_EQ(ask("GET", "/api/cached?id=../secret").status, 404);
    CHECK_EQ(ask("GET", "/api/cached").status, 404);
    CHECK_EQ(ask("POST", "/index.html").status, 404);
    CHECK_EQ(parse_json(ask("GET", "/api/nothing").body).get("error").text, std::string("nothing at GET /api/nothing"));
}

TEST(page_files_come_only_from_the_ui_folder) {
    StudioPaths paths;
    paths.ui = "studio_test_ui";
    std::filesystem::create_directories(paths.ui);
    write_file_text(paths.ui + "/index.html", "<title>BreadWeaver</title>");
    write_file_text(paths.ui + "/app.css", "body {}");
    HttpResponse page = studio_handle(paths, "GET", "/", "");
    CHECK_EQ(page.status, 200);
    CHECK(page.type.find("text/html") == 0);
    CHECK(page.body.find("BreadWeaver") != std::string::npos);
    HttpResponse css = studio_handle(paths, "GET", "/app.css?v=2", "");
    CHECK_EQ(css.status, 200);
    CHECK(css.type.find("text/css") == 0);
    // Anything that climbs out of the folder or is not a file is refused
    for (const char* bad : {"/../CMakeLists.txt", "/%2e%2e/CMakeLists.txt", "/..%2fCMakeLists.txt",
                            "/..\\CMakeLists.txt", "/missing.js", "/C:/Windows/win.ini", "//etc/passwd",
                            "/cache"}) {
        HttpResponse r = studio_handle(paths, "GET", bad, "");
        if (r.status != 404) {
            std::cout << "  served " << bad << "\n";
        }
        CHECK_EQ(r.status, 404);
        CHECK_EQ(r.type, std::string(JSON_TYPE));
    }
    std::filesystem::remove_all(paths.ui);
}
