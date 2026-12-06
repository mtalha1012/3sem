#include "src/optimize.h"

#include "ds/hash_map.h"
#include "ds/sort.h"
#include "src/cgp.h"
#include "src/clock.h"
#include "src/minimize.h"
#include "src/netlist.h"
#include "src/place.h"
#include "src/synth.h"

// A key that is the same for two circuits with the same gates and outputs
static Vec<int> circuit_key(const Circuit& c) {
    Vec<int> key;
    for (const Gate& g : c.gates) {
        key.push(g.kind);
        key.push(g.a);
        key.push(g.b);
    }
    key.push(-100);
    for (int sid : c.outputs) {
        key.push(sid);
    }
    return key;
}

// One candidate circuit with its chip cost, sorted by chip cost then gate count
struct Candidate {
    Circuit c;
    double chips = 0;
    // Every method that made this circuit
    Vec<std::string> sources;
};

Build solve(const Spec& spec, const Catalog& cat, const SolveOptions& opt) {
    double began = now_seconds();
    Stats stats;

    // Step 1, the minimized circuit and the formulas as written give first answers and a cost to beat
    Vec<Circuit> starts;
    starts.push(prune(sop_circuit(spec)));
    // Which method made each candidate, in the same order as the candidates
    Vec<std::string> sources;
    sources.push("sop");
    bool has_expr = false;
    for (const std::string& e : spec.exprs) {
        has_expr = has_expr || !e.empty();
    }
    if (has_expr) {
        starts.push(prune(formula_circuit(spec)));
        sources.push("formula");
    }
    double start_cost = -1;
    for (const Circuit& c : starts) {
        double price = chip_cost(c.gates, cat, opt.morph);
        if (start_cost < 0 || price < start_cost) {
            start_cost = price;
        }
    }

    // Step 2, A star gate search with part of the time
    double t = now_seconds();
    SynthOptions so;
    so.strategy = "astar";
    so.k = 3;
    so.time_limit = SYNTH_SHARE * opt.time_limit;
    so.upper_bound = start_cost;
    so.morph = opt.morph;
    SynthResult found = synthesize(spec, cat, so);
    stat_real(stats, "seconds_astar", now_seconds() - t);
    stat_int(stats, "astar_expanded", found.stats.get("expanded"));
    stat_int(stats, "astar_proven", found.proven ? 1 : 0);
    Vec<Circuit> candidates = starts;
    for (const Circuit& c : found.circuits) {
        candidates.push(c);
        sources.push("astar");
    }

    // Step 3, genetic programming from the best circuit so far
    t = now_seconds();
    int pick = 0;
    for (int i = 1; i < candidates.size(); i++) {
        double a = chip_cost(candidates[i].gates, cat, opt.morph);
        double b = chip_cost(candidates[pick].gates, cat, opt.morph);
        if (a < b || (a == b && candidates[i].gates.size() < candidates[pick].gates.size())) {
            pick = i;
        }
    }
    double cgp_time = CGP_SHARE * opt.time_limit;
    // When nothing fits on the board yet, genetic programming gets most of the time that is left
    if (bill_chips(chip_bill(candidates[pick].gates, cat, opt.morph)) > board_capacity(spec)) {
        double rest = 0.85 * opt.time_limit - (now_seconds() - began);
        cgp_time = rest > cgp_time ? rest : cgp_time;
    }
    stat_real(stats, "seconds_cgp_budget", cgp_time);
    CgpOptions co;
    co.time_limit = cgp_time;
    co.rng_seed = opt.seed;
    co.morph = opt.morph;
    CgpResult evolved = cgp_optimize(spec, cat, candidates[pick], co);
    candidates.push(evolved.best);
    sources.push("cgp");
    stat_real(stats, "seconds_cgp", now_seconds() - t);

    // Step 4, drop repeated circuits but remember every method that made each one
    HashMap<Vec<int>, Candidate> unique;
    for (int i = 0; i < candidates.size(); i++) {
        Circuit c = prune(candidates[i]);
        Vec<int> key = circuit_key(c);
        if (!unique.contains(key)) {
            unique.put(key, Candidate{c, chip_cost(c.gates, cat, opt.morph), Vec<std::string>()});
        }
        Candidate& same = unique[key];
        if (!same.sources.contains(sources[i])) {
            same.sources.push(sources[i]);
        }
    }
    Vec<Candidate> ordered = unique.values();
    sort_vec(ordered, [](const Candidate& a, const Candidate& b) {
        if (a.chips != b.chips) {
            return a.chips < b.chips;
        }
        return a.c.gates.size() < b.c.gates.size();
    });
    stat_int(stats, "candidates", ordered.size());
    // What happened to each candidate, in sorted order
    Vec<std::string> outcomes;
    outcomes.resize(ordered.size(), "skipped");

    // Step 5, build candidates from cheapest chips up, and skip any whose chips alone cost more than the best build
    t = now_seconds();
    bool have_best = false;
    Build best;
    int best_k = -1;
    int tried = 0;
    int skipped = 0;
    int too_big = 0;
    for (int k = 0; k < ordered.size(); k++) {
        if (have_best && ordered[k].chips >= best.cost.total() - 1e-9) {
            skipped++;
            continue;
        }
        double left = opt.time_limit - (now_seconds() - began);
        left = left > 1.0 ? left : 1.0;
        BuildOptions bo;
        bo.morph = opt.morph;
        bo.strip_aware = opt.strip_aware;
        bo.improve = opt.improve;
        bo.mode = opt.mode;
        bo.seed = opt.seed;
        bo.iters = 2000;
        bo.time_limit = left / (ordered.size() - k);
        Build b;
        try {
            b = build_circuit(ordered[k].c, spec, cat, bo);
        } catch (const BoardFullError&) {
            too_big++;
            outcomes[k] = "too_big";
            continue;
        }
        tried++;
        outcomes[k] = b.verified ? "built" : "failed";
        if (b.verified && (!have_best || b.cost.total() < best.cost.total() - 1e-9)) {
            best = b;
            best_k = k;
            have_best = true;
        }
    }
    stat_int(stats, "tried", tried);
    stat_int(stats, "skipped", skipped);
    stat_int(stats, "too_big", too_big);
    stat_real(stats, "seconds_build", now_seconds() - t);
    if (!have_best) {
        throw BoardFullError("no candidate circuit fits on one board and verifies");
    }

    // Step 6, the chip cost is proven lowest only if A star finished and we kept a circuit that cheap
    double proven_cost = found.circuits.empty() ? start_cost : chip_cost(found.circuits[0].gates, cat, opt.morph);
    double best_chips = chip_cost(best.circuit.gates, cat, opt.morph);
    best.proven_cheapest = found.proven && opt.mode == "price" && best_chips <= proven_cost + 1e-9;
    stat_real(stats, "seconds", now_seconds() - began);
    for (const std::string& key : stats.keys()) {
        best.stats.put(key, stats.get(key));
    }
    if (opt.trace != nullptr) {
        outcomes[best_k] = "best";
        SearchTrace& trace = *opt.trace;
        trace.candidates.clear();
        for (int k = 0; k < ordered.size(); k++) {
            TraceCandidate item;
            item.sources = ordered[k].sources;
            item.gates = ordered[k].c.gates.size();
            item.bill = chip_bill(ordered[k].c.gates, cat, opt.morph);
            item.chip_cost = ordered[k].chips;
            item.outcome = outcomes[k];
            trace.candidates.push(item);
        }
        trace.has_astar = true;
        trace.astar = found.stats;
        trace.astar_proven = found.proven;
        trace.has_cgp = true;
        trace.cgp_history = evolved.best_cost;
    }
    return best;
}
