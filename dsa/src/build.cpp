#include "src/build.h"

#include <sstream>
#include <stdexcept>

#include "ds/sort.h"
#include "src/clock.h"
#include "src/improve.h"
#include "src/netlist.h"
#include "src/parallel.h"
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

// Put the best routed boards first
static void sort_boards(Vec<RoutedBoard>& boards, const Catalog& cat, const std::string& mode) {
    sort_vec(boards, [&](const RoutedBoard& x, const RoutedBoard& y) {
        return route_key(x, cat, mode) < route_key(y, cat, mode);
    });
}

// Route every placement with every wire order, then tidy only the best few boards
static RoutedBoard route_choices(const Circuit& c, const Spec& spec, const Vec<Placement>& choices, const Catalog& cat,
                                 const BuildOptions& opt, double seconds) {
    int n = choices.size();
    Vec<RoutedBoard> boards = run_jobs<RoutedBoard>(ROUTE_SEEDS * n, [&](int k) {
        const Placement& q = choices[k % n];
        return RoutedBoard{q, wire(c, spec, q, cat, true, false, k / n)};
    });
    TidyOptions tidy;
    tidy.mode = opt.mode;
    tidy.morph = opt.morph;
    tidy.strip_aware = opt.strip_aware;
    for (int keep : TIDY_KEEP) {
        sort_boards(boards, cat, opt.mode);
        int count = keep < boards.size() ? keep : boards.size();
        // Boards that are tidied one after another each get a smaller part of the time of the round
        double each = TIDY_SHARE * seconds / TIDY_ROUNDS * lanes(count) / count;
        tidy.seconds = each > 1.0 ? each : 1.0;
        boards = run_jobs<RoutedBoard>(count, [&](int k) { return swap_search(c, spec, boards[k], cat, tidy); });
    }
    sort_boards(boards, cat, opt.mode);
    return boards[0];
}

Build build_circuit(const Circuit& c_in, const Spec& spec, const Catalog& cat, const BuildOptions& opt) {
    if (!is_improve_method(opt.improve)) {
        throw std::runtime_error("unknown improvement method " + opt.improve);
    }
    double start = now_seconds();
    double seconds = opt.time_limit < 0 ? UNTIMED_SECONDS : opt.time_limit;
    Circuit c = prune(c_in);
    HashMap<std::string, double> place_stats;
    Placement first = place(c, spec, cat, opt.morph, opt.strip_aware, &place_stats);
    Vec<double> history;
    // Placements to route, best first
    Vec<Placement> choices = {first};
    if (opt.improve != "none") {
        ImproveResult better = improve(c, spec, first, cat, opt.improve, opt.iters, opt.seed, opt.mode, opt.morph,
                                       opt.strip_aware);
        history = better.history;
        // The search scores straight wires, so the start placement stays as a second choice for the router
        if (objective(c, spec, better.best, cat, opt.mode) < objective(c, spec, first, cat, opt.mode) - 1e-9) {
            choices = opt.route ? Vec<Placement>{better.best, first} : Vec<Placement>{better.best};
        }
    }
    RoutedBoard board;
    if (opt.route) {
        board = route_choices(c, spec, choices, cat, opt, seconds);
        // A last look at every wire, kept only when the board stays correct and does not get worse
        RoutedBoard looked{board.placement, polish(c, spec, board.placement, cat, board.wiring)};
        bool worse = route_key(board, cat, opt.mode) < route_key(looked, cat, opt.mode);
        if (!worse && verify(spec, looked.placement, looked.wiring, cat).ok) {
            board = looked;
        }
    } else {
        board = RoutedBoard{choices[0], wire(c, spec, choices[0], cat, false)};
    }
    const Placement& p = board.placement;
    const Wiring& w = board.wiring;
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
    stat_int(b.stats, "gates", c.gates.size());
    stat_int(b.stats, "chips", p.chips.size());
    stat_int(b.stats, "wires", w.wires.size());
    stat_real(b.stats, "wire_length", total_length(w));
    stat_int(b.stats, "wire_overlaps", w.overlaps);
    stat_int(b.stats, "wire_crossings", w.crossings);
    stat_int(b.stats, "unrouted", w.unrouted);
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
