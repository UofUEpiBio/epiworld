#ifndef TESTS_SEIRQUARANTINE_HISTORIES_HPP
#define TESTS_SEIRQUARANTINE_HISTORIES_HPP

// The recorded histories of `ModelSEIRQuarantine` (the class Phase 7b removed)
// and what is needed to compare a model with them: the configurations, the
// layers, and how a run is recorded. Each run is one line of
// `resources/seirquarantine-histories.txt`: a checksum of its full history
// (counts by day, status and stage; transitions by day; the transition
// matrix) and a few totals to read. `tools/gen-seirquarantine-histories.cpp`
// writes the file, and `63a-contact-tracing-seir-identity.cpp` reads it.
//
// The histories were recorded from the class at commit 2d34b4db; commit
// ca5162fb of epiworld#394 has them in full, as text.

#include <cstdint>
#include <cstdio>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "tests.hpp"

/// One configuration of the quarantine model (the rest is shared).
struct SeirqConfig {
    std::string name;
    std::string layers;           ///< "network", "mixing" or "both"
    double detection_delay;
    int    quarantine_period;
    double quarantine_willingness;
    double isolation_willingness;
    int    isolation_period;
    double tracing_prob;
    unsigned int tracing_window;
};

constexpr size_t seirq_n    = 2000u;
constexpr int    seirq_days = 36;

inline const std::vector< int > & seirq_seeds()
{
    static const std::vector< int > seeds = {101, 202};
    return seeds;
}

inline const std::vector< SeirqConfig > & seirq_configs()
{
    //                       name              layers     delay qper qw   iw   iper prob win
    static const std::vector< SeirqConfig > configs = {
        {"network",          "network", 2.0,  7, 0.8, 0.9,  6, 1.0, 4u},
        {"mixing",           "mixing",  2.0,  7, 0.8, 0.9,  6, 1.0, 4u},
        {"both-layers",      "both",    2.0,  7, 0.8, 0.9,  6, 1.0, 4u},
        {"delay-zero",       "network", 0.0,  7, 0.8, 0.9,  6, 1.0, 4u},
        {"delay-long",       "both",    5.0,  7, 0.8, 0.9,  6, 1.0, 4u},
        {"delay-negative",   "network", -1.0, 7, 0.8, 0.9,  6, 1.0, 4u},
        {"isolation-off",    "both",    2.0,  7, 0.8, 0.9, -1, 1.0, 4u},
        {"quarantine-off",   "network", 2.0, -1, 0.8, 0.9,  6, 1.0, 4u},
        {"tracing-partial",  "both",    2.0, 10, 0.8, 0.9,  6, 0.5, 2u},
        {"window-short",     "network", 1.0,  7, 0.5, 0.5, 14, 1.0, 1u}
    };
    return configs;
}

/// Adds the layers of a configuration (a small-world network, four groups of
/// a mixing layer, or both).
inline void seirq_add_layers(epiworld::Model & model, const std::string & layers)
{
    using namespace epiworld;

    if (layers != "mixing")
        model.add_layer(layer::network(
            "network", rgraph_smallworld(seirq_n, 6u, 0.1, false, model)
        ));

    if (layers != "network")
    {

        // Four groups of 500; 8 contacts a day within, 0.5 with each other
        std::vector< double > cm(16u, 0.5);
        for (size_t g = 0u; g < 4u; ++g)
            cm[g * 4u + g] = 8.0;

        auto mix = layer::mixing("mixing");
        mix->set_groups(assign::labels(blocks({0u, 500u, 1000u, 1500u, 2000u})), 4u);
        mix->set_contact_matrix(cm);
        model.add_layer(mix);

    }
}

/**
 * A run as text: the counts by day, status and stage; the transitions by day;
 * and the transition matrix, nonzero rows only, with the names as a table (the
 * rows use their positions) so that the file stays small.
 */
inline std::string seirq_record(const epiworld::Model & model)
{
    std::ostringstream out;
    std::map< std::string, size_t > code;
    std::vector< std::string > names;
    auto id = [&](const std::string & s) {
        auto it = code.find(s);
        if (it == code.end())
        {
            it = code.emplace(s, names.size()).first;
            names.push_back(s);
        }
        return it->second;
    };

    std::ostringstream rows;

    {
        std::vector< int > date, counts;
        std::vector< std::string > status, stage;
        model.get_db().get_hist_total(&date, &status, &stage, &counts);
        rows << "H\n";
        for (size_t i = 0u; i < date.size(); ++i)
            if (counts[i] != 0)
                rows << date[i] << ' ' << id(status[i]) << ' ' << id(stage[i])
                     << ' ' << counts[i] << '\n';
    }

    {
        std::vector< int > date, counts;
        std::vector< std::string > transition;
        model.get_db().get_hist_transitions(date, transition, counts);
        rows << "T\n";
        for (size_t i = 0u; i < date.size(); ++i)
            if (counts[i] != 0)
                rows << date[i] << ' ' << id(transition[i]) << ' ' << counts[i]
                     << '\n';
    }

    {
        std::vector< int > date, counts;
        std::vector< std::string > sf, gf, st, gt;
        model.get_db().get_hist_transition_matrix(sf, gf, st, gt, date, counts, true);
        rows << "M\n";
        for (size_t i = 0u; i < date.size(); ++i)
            rows << date[i] << ' ' << id(sf[i]) << ' ' << id(gf[i]) << ' '
                 << id(st[i]) << ' ' << id(gt[i]) << ' ' << counts[i] << '\n';
    }

    out << "N";
    for (const auto & s : names)
        out << '|' << s;
    out << '\n' << rows.str();
    return out.str();
}

/// FNV-1a, 64 bits: the same on every platform.
inline uint64_t seirq_checksum(const std::string & text)
{
    uint64_t h = 14695981039346656037ull;
    for (unsigned char c : text)
    {
        h ^= c;
        h *= 1099511628211ull;
    }
    return h;
}

/**
 * Runs a configuration on a model built by the caller (without layers), and
 * records it as one line: the configuration and seed, the checksum of the
 * full record, and the totals of four transitions.
 */
inline std::string seirq_run(
    epiworld::Model & model,
    const SeirqConfig & config,
    int seed
)
{
    seirq_add_layers(model, config.layers);
    model.verbose_off();
    model.run(seirq_days, seed);

    std::vector< int > date, counts;
    std::vector< std::string > transition;
    model.get_db().get_hist_transitions(date, transition, counts);
    std::map< std::string, int > total;
    for (size_t i = 0u; i < date.size(); ++i)
        total[transition[i]] += counts[i];

    char hash[17];
    std::snprintf(hash, sizeof(hash), "%016llx",
        static_cast< unsigned long long >(seirq_checksum(seirq_record(model))));

    std::ostringstream out;
    out << config.name << ' ' << seed << ' ' << hash
        << " infected=" << total["Susceptible -> Exposed"]
        << " quarantined=" << total["Quarantined"]
        << " isolated=" << total["Isolated"]
        << " admitted=" << total["Admitted"];
    return out.str();
}

#endif
