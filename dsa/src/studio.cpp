#include "src/studio.h"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <system_error>

#include "ds/sort.h"
#include "src/build.h"
#include "src/catalog.h"
#include "src/cgp.h"
#include "src/clock.h"
#include "src/guide.h"
#include "src/json.h"
#include "src/minimize.h"
#include "src/netlist.h"
#include "src/optimize.h"
#include "src/place.h"
#include "src/spec_io.h"
#include "src/svg.h"
#include "src/synth.h"
#include "src/text.h"
#include "src/truth.h"
#include "src/wire.h"

// A line with only this word starts a chip file inside a request body
static const char* const CATALOG_MARK = "@catalog";

Vec<std::string> gate_methods() {
    return {"best", "sop", "canonical", "formula", "astar", "ucs", "greedy", "cgp"};
}

Vec<std::string> improve_methods() {
    return {"none", "hc", "sa", "tabu"};
}

Vec<std::string> cost_modes() {
    return {"price", "expected"};
}

Vec<std::string> library_names() {
    return {"half_adder", "full_adder", "half_subtractor", "comparator_2bit", "decoder_2to4",
            "mux_2to1",   "majority_3", "parity_even_4",   "dice",            "gray_to_binary"};
}

// Paths of the chip file, one library circuit and its saved build
static std::string chips_path(const StudioPaths& paths) {
    return paths.data + "/chips.txt";
}
static std::string circuit_file(const StudioPaths& paths, const std::string& name) {
    return paths.data + "/circuits/" + name + ".txt";
}
static std::string cache_file(const StudioPaths& paths, const std::string& name) {
    return paths.ui + "/cache/" + name + ".json";
}

// True when a file can be opened for reading
static bool file_exists(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return in.good();
}

// A JSON answer, and an error answer like the Python version
static HttpResponse json_answer(int status, const std::string& body) {
    return HttpResponse{status, JSON_TYPE, body};
}
static HttpResponse error_answer(int status, const std::string& message) {
    return json_answer(status, json_error(message));
}

StudioOptions read_options(const HashMap<std::string, std::string>& query) {
    StudioOptions o;
    o.gates = query.get_or("gates", "best");
    if (!gate_methods().contains(o.gates)) {
        throw std::runtime_error("unknown gate method " + o.gates);
    }
    std::string improve = query.get_or("improve", "");
    o.improve = !improve.empty() ? improve : (o.gates == "best" ? "tabu" : "none");
    if (!improve_methods().contains(o.improve)) {
        throw std::runtime_error("unknown improvement method " + o.improve);
    }
    o.mode = query.get_or("mode", "price");
    if (!cost_modes().contains(o.mode)) {
        throw std::runtime_error("unknown cost mode " + o.mode);
    }
    try {
        o.time = parse_double(query.get_or("time", "20"));
        o.seed = parse_int(query.get_or("seed", "0"));
    } catch (const std::exception&) {
        throw std::runtime_error("time must be a number and seed a whole number");
    }
    // Written so that a time that is not a number also fails
    if (!(o.time > 0 && o.time <= 600)) {
        throw std::runtime_error("time must be between 0 and 600 seconds");
    }
    o.morph = query.get_or("morph", "1") != "0";
    o.strip_aware = query.get_or("strip", "1") != "0";
    return o;
}

std::string mask_hex(uint64_t mask) {
    const char* digits = "0123456789abcdef";
    std::string text;
    // Take four bits at a time from the low end, and zero still gives one digit
    do {
        text.insert(text.begin(), digits[mask & 0xF]);
        mask >>= 4;
    } while (mask != 0);
    return text;
}

bool split_body(const std::string& body, std::string& circuit, std::string& catalog) {
    size_t start = 0;
    while (start < body.size()) {
        // One line with its line ending
        size_t newline = body.find('\n', start);
        size_t next = newline == std::string::npos ? body.size() : newline + 1;
        if (strip(body.substr(start, next - start)) == CATALOG_MARK) {
            circuit = body.substr(0, start);
            catalog = body.substr(next);
            return true;
        }
        start = next;
    }
    circuit = body;
    catalog = "";
    return false;
}

// A list of texts, of whole numbers and of real numbers
static void write_texts(JsonWriter& w, const Vec<std::string>& items) {
    w.begin_array();
    for (const std::string& item : items) {
        w.string_value(item);
    }
    w.end_array();
}
static void write_ints(JsonWriter& w, const Vec<int>& items) {
    w.begin_array();
    for (int item : items) {
        w.integer(item);
    }
    w.end_array();
}
static void write_numbers(JsonWriter& w, const Vec<double>& items) {
    // A long curve keeps only evenly spaced points and the last one, enough for a chart
    const int MAX_POINTS = 400;
    int n = items.size();
    w.begin_array();
    if (n <= MAX_POINTS) {
        for (double item : items) {
            w.number(item);
        }
    } else {
        for (int k = 0; k < MAX_POINTS; k++) {
            long long i = static_cast<long long>(k) * (n - 1) / (MAX_POINTS - 1);
            w.number(items[static_cast<int>(i)]);
        }
    }
    w.end_array();
}

// Row name of a hole as the Python version writes it, like T plus, a to j, or B minus
static std::string row_name(int row) {
    if (row == ROW_TP) {
        return "T+";
    }
    if (row == ROW_TM) {
        return "T-";
    }
    if (row == ROW_BP) {
        return "B+";
    }
    if (row == ROW_BM) {
        return "B-";
    }
    return std::string(1, static_cast<char>('a' + row - ROW_A));
}

// A hole as a pair of its row name and column
static void write_hole(JsonWriter& w, const Hole& h) {
    w.begin_array();
    w.string_value(row_name(h.row));
    w.integer(h.col);
    w.end_array();
}

// A spec as plain lists and objects
static void write_spec(JsonWriter& w, const Spec& spec) {
    w.begin_object();
    w.string_field("name", spec.name);
    w.key("inputs");
    write_texts(w, spec.inputs);
    w.key("outputs");
    write_texts(w, spec.outputs);
    w.key("on");
    w.begin_object();
    for (int k = 0; k < spec.outputs.size(); k++) {
        w.key(spec.outputs[k]);
        write_ints(w, rows_of(spec.on[k]));
    }
    w.end_object();
    w.key("dc");
    w.begin_object();
    for (int k = 0; k < spec.outputs.size(); k++) {
        w.key(spec.outputs[k]);
        write_ints(w, rows_of(spec.dc[k]));
    }
    w.end_object();
    // Only outputs given as a formula have an expression
    w.key("exprs");
    w.begin_object();
    for (int k = 0; k < spec.outputs.size(); k++) {
        if (!spec.exprs[k].empty()) {
            w.string_field(spec.outputs[k], spec.exprs[k]);
        }
    }
    w.end_object();
    w.end_object();
}

// A list of implicants, each a pair of its value and dash mask
static void write_implicants(JsonWriter& w, const Vec<Implicant>& list) {
    w.begin_array();
    for (const Implicant& p : list) {
        w.begin_array();
        w.integer(p.value);
        w.integer(p.dash);
        w.end_array();
    }
    w.end_array();
}

// Every prime implicant and the chosen cover of each output, for the K maps
static void write_minimize(JsonWriter& w, const Spec& spec) {
    w.begin_object();
    for (int k = 0; k < spec.outputs.size(); k++) {
        w.key(spec.outputs[k]);
        w.begin_object();
        w.key("primes");
        write_implicants(w, prime_implicants(spec.n(), spec.on[k], spec.dc[k]));
        w.key("cover");
        write_implicants(w, sop_terms(spec.n(), spec.on[k], spec.dc[k]));
        w.end_object();
    }
    w.end_object();
}

// Every chip type with its slots and every wire price, as two keys of the open object
static void write_catalog_fields(JsonWriter& w, const Catalog& cat) {
    w.key("chips");
    w.begin_array();
    for (const ChipType& c : cat.chips.values()) {
        w.begin_object();
        w.string_field("part", c.part);
        w.string_field("kind", kind_name(c.kind));
        w.number_field("price", c.price);
        w.number_field("p_fail", c.p_fail);
        w.key("slots");
        w.begin_array();
        for (const Slot& s : c.slots) {
            w.begin_object();
            w.key("inputs");
            write_ints(w, s.inputs);
            w.int_field("output", s.output);
            w.end_object();
        }
        w.end_array();
        w.end_object();
    }
    w.end_array();
    w.key("wire");
    w.begin_object();
    w.number_field("price_per_wire", cat.wire.price_per_wire);
    w.number_field("price_per_hole", cat.wire.price_per_hole);
    w.number_field("p_fail", cat.wire.p_fail);
    w.number_field("repair_cost", cat.wire.repair_cost);
    w.end_object();
}

// A chip bill as part number to count
static void write_bill_counts(JsonWriter& w, const HashMap<std::string, int>& bill) {
    w.begin_object();
    for (const std::string& part : bill.keys()) {
        w.int_field(part, bill.get(part));
    }
    w.end_object();
}

// What the search did, leaving out the methods that did not run
static void write_trace(JsonWriter& w, const SearchTrace& trace) {
    w.begin_object();
    w.key("candidates");
    w.begin_array();
    for (const TraceCandidate& c : trace.candidates) {
        w.begin_object();
        w.key("sources");
        write_texts(w, c.sources);
        w.int_field("gates", c.gates);
        w.key("bill");
        write_bill_counts(w, c.bill);
        w.number_field("chip_cost", c.chip_cost);
        w.string_field("outcome", c.outcome);
        w.end_object();
    }
    w.end_array();
    if (trace.has_astar) {
        w.key("astar");
        w.begin_object();
        for (const std::string& key : trace.astar.keys()) {
            w.number_field(key, trace.astar.get(key));
        }
        w.bool_field("proven", trace.astar_proven);
        w.end_object();
    }
    if (trace.has_cgp) {
        w.key("cgp_history");
        write_numbers(w, trace.cgp_history);
    }
    if (!trace.note.empty()) {
        w.string_field("note", trace.note);
    }
    w.end_object();
}

// One finished solve with its search trace and how long it took
struct Solved {
    Build build;
    SearchTrace trace;
    double seconds = 0;
};

// Pick the logic circuit for one gate method like the command line does, and say if its chip cost is proven lowest
static Circuit choose_circuit(const Spec& spec, const Catalog& cat, const StudioOptions& o, SearchTrace& trace,
                              bool& proven) {
    proven = false;
    if (o.gates == "sop") {
        return sop_circuit(spec);
    }
    if (o.gates == "canonical") {
        return canonical_circuit(spec);
    }
    if (o.gates == "formula") {
        return formula_circuit(spec);
    }
    if (o.gates == "cgp") {
        CgpOptions co;
        co.time_limit = o.time;
        co.rng_seed = o.seed;
        co.morph = o.morph;
        CgpResult r = cgp_optimize(spec, cat, sop_circuit(spec), co);
        trace.has_cgp = true;
        trace.cgp_history = r.best_cost;
        return r.best;
    }
    SynthOptions so;
    so.strategy = o.gates;
    so.time_limit = o.time;
    so.morph = o.morph;
    SynthResult r = synthesize(spec, cat, so);
    trace.has_astar = true;
    trace.astar = r.stats;
    trace.astar_proven = r.proven;
    if (!r.circuits.empty()) {
        proven = r.proven && o.gates != "greedy";
        return r.circuits[0];
    }
    trace.note = o.gates + " found no circuit in time, so the SOP circuit was used";
    return sop_circuit(spec);
}

// Solve one circuit and keep its search trace, throws BoardFullError when it does not fit
static Solved run_solve(const Spec& spec, const Catalog& cat, const StudioOptions& o) {
    Solved out;
    if (o.gates == "best") {
        SolveOptions so;
        so.time_limit = o.time;
        so.mode = o.mode;
        so.morph = o.morph;
        so.strip_aware = o.strip_aware;
        so.improve = o.improve;
        so.seed = o.seed;
        so.trace = &out.trace;
        out.build = solve(spec, cat, so);
        return out;
    }
    bool proven = false;
    Circuit c = choose_circuit(spec, cat, o, out.trace, proven);
    BuildOptions bo;
    bo.morph = o.morph;
    bo.strip_aware = o.strip_aware;
    bo.improve = o.improve;
    bo.mode = o.mode;
    bo.seed = o.seed;
    out.build = build_circuit(c, spec, cat, bo);
    out.build.proven_cheapest = proven && o.mode == "price";
    // The single method asked for made the only candidate
    Circuit pruned = prune(c);
    TraceCandidate item;
    item.sources.push(o.gates);
    item.gates = pruned.gates.size();
    item.bill = chip_bill(pruned.gates, cat, o.morph);
    item.chip_cost = chip_cost(pruned.gates, cat, o.morph);
    item.outcome = out.build.verified ? "best" : "failed";
    out.trace.candidates.push(item);
    return out;
}

// The chips on the board as a parts bill, sorted by part number
static void write_bill(JsonWriter& w, const Build& b, const Catalog& cat) {
    HashMap<std::string, int> counts;
    for (const PlacedChip& chip : b.placement.chips) {
        counts[chip.part] += 1;
    }
    Vec<std::string> parts = counts.keys();
    sort_vec(parts);
    w.begin_array();
    for (const std::string& part : parts) {
        const ChipType& type = cat.chips.get(part);
        w.begin_object();
        w.string_field("part", part);
        w.string_field("kind", kind_name(type.kind));
        w.int_field("count", counts.get(part));
        w.number_field("price", type.price);
        w.end_object();
    }
    w.end_array();
}

// The logic circuit, a NOT gate has null as its second input
static void write_circuit(JsonWriter& w, const Circuit& c, const Spec& spec) {
    w.begin_object();
    w.int_field("n_inputs", c.n_inputs);
    w.key("gates");
    w.begin_array();
    for (const Gate& g : c.gates) {
        w.begin_object();
        w.string_field("kind", kind_name(g.kind));
        w.int_field("a", g.a);
        w.key("b");
        if (g.b == NO_INPUT) {
            w.null_value();
        } else {
            w.integer(g.b);
        }
        w.end_object();
    }
    w.end_array();
    w.key("outputs");
    w.begin_object();
    for (int k = 0; k < spec.outputs.size(); k++) {
        w.int_field(spec.outputs[k], c.outputs[k]);
    }
    w.end_object();
    w.end_object();
}

// Every signal with its readable name and its truth table as hex text
static void write_signals(JsonWriter& w, const Circuit& c, const Spec& spec) {
    HashMap<int, std::string> names = signal_names(c, spec);
    Vec<uint64_t> values = signal_values(c, spec.n());
    w.begin_array();
    for (int sid = 0; sid < c.n_inputs + c.gates.size(); sid++) {
        w.begin_object();
        w.int_field("id", sid);
        w.string_field("name", names.get(sid));
        w.string_field("mask", mask_hex(signal_mask(values, sid, spec.n())));
        w.end_object();
    }
    w.end_array();
}

// The chip slot of every gate with its pins
static void write_slots(JsonWriter& w, const Build& b, const Catalog& cat) {
    const Placement& p = b.placement;
    w.begin_array();
    for (int gi = 0; gi < b.circuit.gates.size(); gi++) {
        SlotRef ref = p.slot_of.get(gi);
        const Slot& slot = cat.chips.get(p.chips[ref.chip].part).slots[ref.slot];
        w.begin_object();
        w.int_field("gate", gi);
        w.int_field("chip", ref.chip);
        w.int_field("slot", ref.slot);
        w.bool_field("morphed", p.morphed.contains(gi));
        w.key("inputs");
        write_ints(w, input_pins(slot, p.swapped.contains(gi)));
        w.int_field("output", slot.output);
        w.end_object();
    }
    w.end_array();
}

// Switches then LEDs, each with the hole its lead plugs into
static void write_io(JsonWriter& w, const Build& b) {
    w.begin_array();
    for (int pass = 0; pass < 2; pass++) {
        const Vec<std::string>& names = pass == 0 ? b.spec.inputs : b.spec.outputs;
        for (const std::string& name : names) {
            w.begin_object();
            w.string_field("name", name);
            w.string_field("kind", pass == 0 ? "switch" : "led");
            w.key("hole");
            write_hole(w, b.wiring.io_hole.get(name));
            w.end_object();
        }
    }
    w.end_array();
}

// A grid point as the name of its row or lane and its column, lanes sit half way between two columns or rows
static void write_point(JsonWriter& w, int point) {
    w.begin_array();
    w.string_value(line_name(point));
    w.number(grid().col2[point] / 2.0);
    w.end_array();
}

// Every wire with its ends, the corners of its path and its length
static void write_wires(JsonWriter& w, const Wiring& wiring) {
    w.begin_array();
    for (const Wire& x : wiring.wires) {
        w.begin_object();
        w.string_field("net", x.net);
        w.key("a");
        write_hole(w, x.a);
        w.key("b");
        write_hole(w, x.b);
        w.key("path");
        w.begin_array();
        for (int point : x.path) {
            write_point(w, point);
        }
        w.end_array();
        w.number_field("length", wire_length(x));
        w.end_object();
    }
    w.end_array();
}

// Everything the page needs to draw and explain one build
static std::string result_json(const Solved& s, const Catalog& cat, const StudioOptions& o) {
    const Build& b = s.build;
    JsonWriter w;
    w.begin_object();
    w.string_field("engine", ENGINE);
    w.number_field("seconds", std::round(s.seconds * 10000) / 10000);
    w.key("options");
    w.begin_object();
    w.string_field("gates", o.gates);
    w.string_field("improve", o.improve);
    w.string_field("mode", o.mode);
    w.bool_field("morph", o.morph);
    w.bool_field("strip_aware", o.strip_aware);
    w.number_field("time", o.time);
    w.int_field("seed", o.seed);
    w.end_object();
    w.key("spec");
    write_spec(w, b.spec);
    w.key("minimize");
    write_minimize(w, b.spec);
    w.bool_field("verified", b.verified);
    w.bool_field("proven", b.proven_cheapest);
    w.key("problems");
    write_texts(w, b.problems);
    w.key("cost");
    w.begin_object();
    w.number_field("chips", b.cost.chips);
    w.number_field("wires", b.cost.wires);
    w.number_field("risk", b.cost.risk);
    w.number_field("total", b.cost.total());
    w.end_object();
    w.key("bill");
    write_bill(w, b, cat);
    w.key("circuit");
    write_circuit(w, b.circuit, b.spec);
    w.key("signals");
    write_signals(w, b.circuit, b.spec);
    w.key("chips");
    w.begin_array();
    for (const PlacedChip& chip : b.placement.chips) {
        w.begin_object();
        w.string_field("part", chip.part);
        w.string_field("kind", kind_name(cat.chips.get(chip.part).kind));
        w.int_field("col", chip.col);
        w.end_object();
    }
    w.end_array();
    w.key("slots");
    write_slots(w, b, cat);
    w.key("io");
    write_io(w, b);
    w.key("wires");
    write_wires(w, b.wiring);
    // Whole number statistics stay whole, like in the stats file
    w.key("stats");
    w.begin_object();
    for (const std::string& key : b.stats.keys()) {
        StatValue v = b.stats.get(key);
        if (v.real) {
            w.number_field(key, v.value);
        } else {
            w.int_field(key, static_cast<long long>(v.value));
        }
    }
    w.end_object();
    w.key("history");
    write_numbers(w, b.history);
    w.key("trace");
    write_trace(w, s.trace);
    w.key("files");
    w.begin_object();
    w.string_field("guide.txt", guide_text(b));
    w.string_field("board.svg", svg_text(b));
    w.string_field("stats.txt", stats_text(b));
    w.end_object();
    w.end_object();
    return w.text();
}

// Read a request body into a spec and a catalog, either may throw
static void read_body(const StudioPaths& paths, const std::string& body, Spec& spec, Catalog& cat) {
    std::string circuit;
    std::string catalog;
    bool has_catalog = split_body(body, circuit, catalog);
    spec = parse_spec_text(circuit);
    cat = has_catalog ? parse_catalog(catalog, "the chip prices") : parse_catalog(read_file_text(chips_path(paths)));
}

// Answer a solve request, the solve itself is kept for the caller
static HttpResponse solve_route(const StudioPaths& paths, const HashMap<std::string, std::string>& query,
                                const std::string& body, Solved& solved) {
    StudioOptions o;
    Spec spec;
    Catalog cat;
    try {
        o = read_options(query);
        read_body(paths, body, spec, cat);
    } catch (const std::exception& err) {
        return error_answer(400, err.what());
    }
    double began = now_seconds();
    try {
        solved = run_solve(spec, cat, o);
    } catch (const BoardFullError& err) {
        return error_answer(422, spec.name + " does not fit on one board, " + err.what());
    }
    solved.seconds = now_seconds() - began;
    return json_answer(200, result_json(solved, cat, o));
}

// The ten test circuits with their file text and spec
static std::string library_json(const StudioPaths& paths) {
    JsonWriter w;
    w.begin_array();
    for (const std::string& name : library_names()) {
        std::string text = read_file_text(circuit_file(paths, name));
        Vec<std::string> lines = split_lines(text);
        std::string first = lines.empty() ? "" : lines[0];
        // The title is the first comment line without its hash sign
        std::string title = first.rfind("# ", 0) == 0 ? first.substr(2) : name;
        w.begin_object();
        w.string_field("id", name);
        w.string_field("title", title);
        w.string_field("text", text);
        w.key("spec");
        write_spec(w, parse_spec_text(text));
        w.bool_field("cached", file_exists(cache_file(paths, name)));
        w.end_object();
    }
    w.end_array();
    return w.text();
}

// The chips, wire prices, methods and limits the page shows
static std::string info_json(const StudioPaths& paths) {
    std::string catalog_text = read_file_text(chips_path(paths));
    JsonWriter w;
    w.begin_object();
    w.string_field("engine", ENGINE);
    w.key("limits");
    w.begin_object();
    w.int_field("inputs", 6);
    w.int_field("outputs", 8);
    w.end_object();
    write_catalog_fields(w, parse_catalog(catalog_text));
    w.string_field("catalog_text", catalog_text);
    w.key("gates");
    write_texts(w, gate_methods());
    w.key("improve");
    write_texts(w, improve_methods());
    w.key("modes");
    write_texts(w, cost_modes());
    w.end_object();
    return w.text();
}

// The content type of a page file from its extension
static std::string content_type(const std::string& name) {
    size_t dot = name.rfind('.');
    std::string ext = dot == std::string::npos ? "" : name.substr(dot);
    std::string kind = "application/octet-stream";
    if (ext == ".html") {
        kind = "text/html";
    } else if (ext == ".css") {
        kind = "text/css";
    } else if (ext == ".js") {
        kind = "text/javascript";
    } else if (ext == ".svg") {
        kind = "image/svg+xml";
    } else if (ext == ".json") {
        kind = "application/json";
    } else if (ext == ".png") {
        kind = "image/png";
    } else if (ext == ".ico") {
        kind = "image/x-icon";
    } else if (ext == ".woff2") {
        kind = "font/woff2";
    } else if (ext == ".txt") {
        kind = "text/plain";
    }
    return kind + "; charset=utf-8";
}

// Send one file of the page, never anything outside the page folder
static HttpResponse page_file(const StudioPaths& paths, const std::string& url_path) {
    std::string name = url_decode(url_path, false);
    // Drop the slashes at the start, and an empty name means the main page
    size_t start = name.find_first_not_of('/');
    name = start == std::string::npos ? "" : name.substr(start);
    if (name.empty()) {
        name = "index.html";
    }
    // Two dots could climb out of the folder, and a backslash or colon could name another folder or drive
    bool unsafe = name.find("..") != std::string::npos || name.find('\\') != std::string::npos ||
                  name.find(':') != std::string::npos || name.find('\0') != std::string::npos;
    std::string file = paths.ui + "/" + name;
    std::error_code ignored;
    if (unsafe || !std::filesystem::is_regular_file(file, ignored)) {
        return error_answer(404, "no file " + name);
    }
    return HttpResponse{200, content_type(name), read_file_text(file)};
}

HttpResponse studio_handle(const StudioPaths& paths, const std::string& method, const std::string& target,
                           const std::string& body) {
    std::string path;
    std::string query_text;
    split_target(target, path, query_text);
    if (method == "GET" && target.rfind("/api/", 0) != 0) {
        return page_file(paths, path);
    }
    HashMap<std::string, std::string> query = parse_query(query_text);
    if (method == "GET" && path == "/api/info") {
        return json_answer(200, info_json(paths));
    }
    if (method == "GET" && path == "/api/progress") {
        JsonWriter w;
        w.begin_object();
        w.int_field("stage", build_stage);
        w.end_object();
        return json_answer(200, w.text());
    }
    if (method == "GET" && path == "/api/library") {
        return json_answer(200, library_json(paths));
    }
    if (method == "GET" && path == "/api/cached") {
        std::string name = query.get_or("id", "");
        // Only the ten library names are allowed, so the id can never point outside the cache folder
        if (!library_names().contains(name) || !file_exists(cache_file(paths, name))) {
            return error_answer(404, "no saved build for " + name);
        }
        return json_answer(200, read_file_text(cache_file(paths, name)));
    }
    if (method == "POST" && path == "/api/parse") {
        std::string circuit;
        std::string catalog;
        split_body(body, circuit, catalog);
        Spec spec;
        try {
            spec = parse_spec_text(circuit);
        } catch (const std::exception& err) {
            return error_answer(400, err.what());
        }
        JsonWriter w;
        w.begin_object();
        w.key("spec");
        write_spec(w, spec);
        w.key("minimize");
        write_minimize(w, spec);
        w.end_object();
        return json_answer(200, w.text());
    }
    if (method == "POST" && path == "/api/solve") {
        Solved solved;
        return solve_route(paths, query, body, solved);
    }
    return error_answer(404, "nothing at " + method + " " + path);
}

void precompute(const StudioPaths& paths, double seconds) {
    std::filesystem::create_directories(paths.ui + "/cache");
    HashMap<std::string, std::string> query;
    query.put("time", json_number(seconds));
    for (const std::string& name : library_names()) {
        std::string text = read_file_text(circuit_file(paths, name));
        Solved solved;
        HttpResponse r = solve_route(paths, query, text, solved);
        if (r.status != 200) {
            std::cout << name << ": " << r.body << "\n";
            continue;
        }
        write_file_text(cache_file(paths, name), r.body);
        std::cout << name << ": " << solved.build.placement.chips.size() << " chips, "
                  << fixed(solved.build.cost.total(), 2) << " PKR, " << fixed(solved.seconds, 1) << " s\n";
    }
}
