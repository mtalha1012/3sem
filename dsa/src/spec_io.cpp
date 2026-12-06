#include "src/spec_io.h"

#include "src/text.h"

// True for a letter or underscore, which may start a name
static bool name_start(char ch) {
    return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || ch == '_';
}

// True for a character that may continue a name
static bool name_part(char ch) {
    return name_start(ch) || (ch >= '0' && ch <= '9');
}

Vec<std::string> tokenize(const std::string& raw) {
    std::string text = strip(raw);
    Vec<std::string> tokens;
    size_t pos = 0;
    while (pos < text.size()) {
        char ch = text[pos];
        if (ch == ' ' || ch == '\t') {
            pos++;
        } else if (name_start(ch)) {
            size_t end = pos;
            while (end < text.size() && name_part(text[end])) {
                end++;
            }
            tokens.push(text.substr(pos, end - pos));
            pos = end;
        } else if (ch == '0' || ch == '1' || ch == '!' || ch == '&' || ch == '^' || ch == '|' || ch == '(' ||
                   ch == ')') {
            tokens.push(std::string(1, ch));
            pos++;
        } else {
            throw std::runtime_error(std::string("unexpected character '") + ch + "'");
        }
    }
    return tokens;
}

uint64_t parse_expr(const std::string& text, const Vec<std::string>& inputs) {
    Vec<std::string> tokens = tokenize(text);
    MaskHooks hooks(inputs.size());
    ExprParser<MaskHooks> parser(tokens, inputs, hooks);
    return parser.parse();
}

// Read row numbers and check each one fits the table
static Vec<int> parse_rows(const Vec<std::string>& words, int first, int n) {
    Vec<int> rows;
    for (int i = first; i < words.size(); i++) {
        if (!is_digits(words[i])) {
            throw std::runtime_error("row '" + words[i] + "' is not a number");
        }
        int row = words[i].size() > 6 ? 1 << 30 : parse_int(words[i]);
        if (row >= (1 << n)) {
            throw std::runtime_error("row " + words[i] + " is too big for " + std::to_string(n) + " inputs");
        }
        rows.push(row);
    }
    return rows;
}

// The text after the first two words of a line, with leading spaces removed
static std::string after_two_words(const std::string& line) {
    size_t pos = 0;
    for (int word = 0; word < 2; word++) {
        while (pos < line.size() && (line[pos] == ' ' || line[pos] == '\t')) {
            pos++;
        }
        while (pos < line.size() && line[pos] != ' ' && line[pos] != '\t') {
            pos++;
        }
    }
    return strip(line.substr(pos));
}

// Handle one line of a circuit file
static void read_spec_line(const std::string& line, Spec& s, Vec<bool>& defined, bool& named) {
    Vec<std::string> words = split_words(line);
    const std::string& key = words[0];
    if (key == "name") {
        if (words.size() < 2) {
            throw std::runtime_error("name needs a value");
        }
        s.name = words[1];
        named = true;
    } else if (key == "inputs") {
        s.inputs.clear();
        for (int i = 1; i < words.size(); i++) {
            s.inputs.push(words[i]);
        }
        if (s.inputs.size() < 1 || s.inputs.size() > 6) {
            throw std::runtime_error("a circuit needs 1 to 6 inputs");
        }
    } else if (key == "outputs") {
        s.outputs.clear();
        for (int i = 1; i < words.size(); i++) {
            s.outputs.push(words[i]);
        }
        if (s.outputs.size() < 1 || s.outputs.size() > 8) {
            throw std::runtime_error("a circuit needs 1 to 8 outputs");
        }
        s.on.resize(s.outputs.size(), 0);
        s.dc.resize(s.outputs.size(), 0);
        s.exprs.resize(s.outputs.size());
        defined.resize(s.outputs.size(), false);
    } else if (key == "minterms" || key == "expr" || key == "dontcares") {
        if (s.inputs.empty() || s.outputs.empty()) {
            throw std::runtime_error("inputs and outputs must come first");
        }
        std::string out = words.size() > 1 ? words[1] : "";
        int k = s.output_index(out);
        if (k == -1) {
            throw std::runtime_error("unknown output '" + out + "'");
        }
        int n = s.n();
        if (key == "dontcares") {
            s.dc[k] = mask_from_rows(parse_rows(words, 2, n));
            return;
        }
        if (defined[k]) {
            throw std::runtime_error("output " + out + " is defined twice");
        }
        if (key == "minterms") {
            s.on[k] = mask_from_rows(parse_rows(words, 2, n));
        } else {
            std::string rest = words.size() > 2 ? after_two_words(line) : "";
            if (rest.empty() || rest[0] != '=') {
                throw std::runtime_error("expected = after the output name");
            }
            s.on[k] = parse_expr(rest.substr(1), s.inputs);
            s.exprs[k] = strip(rest.substr(1));
        }
        defined[k] = true;
    } else {
        throw std::runtime_error("unknown keyword '" + key + "'");
    }
}

Spec parse_spec(const Vec<std::string>& lines) {
    Spec s;
    Vec<bool> defined;
    bool named = false;
    for (int number = 1; number <= lines.size(); number++) {
        std::string line = drop_comment(lines[number - 1]);
        if (line.empty()) {
            continue;
        }
        try {
            read_spec_line(line, s, defined, named);
        } catch (const std::exception& err) {
            throw std::runtime_error("line " + std::to_string(number) + ": " + err.what());
        }
    }
    if (!named || s.inputs.empty() || s.outputs.empty()) {
        throw std::runtime_error("the file needs name, inputs and outputs lines");
    }
    for (int k = 0; k < s.outputs.size(); k++) {
        if (!defined[k]) {
            throw std::runtime_error("output " + s.outputs[k] + " has no minterms or expr line");
        }
        s.on[k] &= ~s.dc[k];
    }
    return s;
}

Spec parse_spec_text(const std::string& text) {
    Vec<std::string> lines = split_on(text, '\n');
    for (std::string& line : lines) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
    }
    return parse_spec(lines);
}

Spec load_spec(const std::string& path) {
    return parse_spec(read_lines(path));
}
