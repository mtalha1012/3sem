#include "src/build.h"

#include <sstream>
#include <stdexcept>

#include "ds/sort.h"
#include "src/clock.h"
#include "src/improve.h"
#include "src/netlist.h"
#include "src/text.h"
#include "src/verify.h"

void stat_int(Stats& stats, const std::string& key, double value) {
    stats.put(key, StatValue{value, false});
}

void stat_real(Stats& stats, const std::string& key, double value) {
    stats.put(key, StatValue{value, true});
}

bool is_improve_method(const std::string& name) {
    return name == "none" || name == "hc" || name == "sa" || name == "tabu";
}

Build build_circuit(const Circuit& c_in, const Spec& spec, const Catalog& cat, const BuildOptions& opt) {
    if (!is_improve_method(opt.improve)) {
        throw std::runtime_error("unknown improvement method " + opt.improve);
    }
    double start = now_seconds();
    Circuit c = prune(c_in);
    HashMap<std::string, double> place_stats;
    Placement p = place(c, spec, cat, opt.morph, opt.strip_aware, &place_stats);
    Vec<double> history;
    Wiring w = wire(c, spec, p, cat, opt.route);
    if (opt.improve != "none") {
        ImproveResult better = improve(c, spec, p, cat, opt.improve, opt.iters, opt.seed, opt.mode, opt.morph,
                                       opt.strip_aware, opt.time_limit);
        history = better.history;
        // Improvement scores straight wires, so keep it only if it is also cheaper with routed wires
        Wiring better_wiring = wire(c, spec, better.best, cat, opt.route);
        if (cost(better.best, better_wiring, cat, opt.mode).total() < cost(p, w, cat, opt.mode).total()) {
            p = better.best;
            w = better_wiring;
        }
    }
    Build b;
    VerifyResult check = verify(spec, p, w, cat);
    b.spec = spec;
    b.circuit = c;
    b.placement = p;
    b.wiring = w;
    b.cost = cost(p, w, cat, opt.mode);
    b.verified = check.ok;
    b.problems = check.problems;
    b.history = history;
    b.mode = opt.mode;
    int length = 0;
    for (const Wire& x : w.wires) {
        length += wire_length(x);
    }
    stat_int(b.stats, "gates", c.gates.size());
    stat_int(b.stats, "chips", p.chips.size());
    stat_int(b.stats, "wires", w.wires.size());
    stat_int(b.stats, "wire_length", length);
    stat_int(b.stats, "place_nodes", place_stats.get_or("nodes", 0));
    stat_int(b.stats, "place_backtracks", place_stats.get_or("backtracks", 0));
    stat_real(b.stats, "seconds", now_seconds() - start);
    return b;
}

std::string placed_bill_text(const Placement& p) {
    HashMap<std::string, int> bill;
    for (const PlacedChip& chip : p.chips) {
        bill[chip.part] += 1;
    }
    if (bill.empty()) {
        return "no chips";
    }
    Vec<std::string> parts = bill.keys();
    sort_vec(parts);
    std::string text;
    for (int i = 0; i < parts.size(); i++) {
        text += (i == 0 ? "" : ", ") + std::to_string(bill.get(parts[i])) + " x " + parts[i];
    }
    return text;
}

// A whole number statistic without decimals, a real one with four
static std::string stat_text(const StatValue& v) {
    if (v.real) {
        return fixed(v.value, 4);
    }
    return std::to_string(static_cast<long long>(v.value));
}

void write_stats(const Build& b, const std::string& path) {
    write_file_text(path, stats_text(b));
}

std::string stats_text(const Build& b) {
    std::ostringstream out;
    out << "circuit=" << b.spec.name << "\n";
    out << "verified=" << (b.verified ? "true" : "false") << "\n";
    out << "proven_cheapest=" << (b.proven_cheapest ? "true" : "false") << "\n";
    out << "mode=" << b.mode << "\n";
    out << "chip_bill=" << placed_bill_text(b.placement) << "\n";
    out << "cost_chips=" << fixed(b.cost.chips, 2) << "\n";
    out << "cost_wires=" << fixed(b.cost.wires, 2) << "\n";
    out << "cost_risk=" << fixed(b.cost.risk, 2) << "\n";
    out << "cost_total=" << fixed(b.cost.total(), 2) << "\n";
    for (const std::string& key : b.stats.keys()) {
        out << key << "=" << stat_text(b.stats.get(key)) << "\n";
    }
    for (const std::string& problem : b.problems) {
        out << "problem=" << problem << "\n";
    }
    out << "note=Failure probabilities and repair cost are our own assumptions, not measured values.\n";
    return out.str();
}
