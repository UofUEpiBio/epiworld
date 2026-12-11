#include "../../include/epiworld/epiworld.hpp"
#include "../../include/measles/measles.hpp"
#include "../../include/cli/cli.hpp"
#include "../../include/bench/bench.hpp"
#include "../../include/stats/stats.hpp"
#include "../26-seir-quarantine/seir_quarantine.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <string>
#include <vector>

using namespace epiworld;

// Benchmarks the contact-sampling step of the network and mixing models, with
// no post-sampling callback installed. It is the "before" and "after" of the
// post-sampling hook work (issue #276): a change that only adds an unused
// hook must not slow these models down. The file uses only the long-standing
// public API, so it compiles against any version and two builds can be timed
// side by side (see compare.sh).
//
// Usage: main [--sizes 20000] [--reps 5] [--days 40]
//             [--scenarios L,U,S,E,Q,M]
//
// L: ModelSEIR on a Watts-Strogatz network (mean degree 10), pulling on every
//    day.
// U: the same model, pushing on every day.
// S: ModelSIR on a mixing layer, 10 equal groups (8 contacts a day within a
//    group, 0.5 with each other group).
// E: ModelSEIR, same layer.
// Q: SEIR with quarantine (examples/26-seir-quarantine), same layer, traced
//    by the contact-tracing intervention.
// M: ModelMeaslesMixing, one group, 15 contacts a day, quarantine and contact
//    tracing on (specialized one- and two-pool samplers).
//
// For each cell it prints the median (Q1, Q3) CPU milliseconds per run, the
// median final size, and a checksum of every replicate's daily counts and
// transmissions -- equal checksums mean bit-identical runs.

struct Options {
    std::vector< size_t > sizes = {20000};
    int reps = 5;
    int days = 40;
    std::vector< std::string > scenarios = {"L", "U", "S", "E", "Q", "M"};
};

static const size_t N_GROUPS = 10u;

static Options parse(int argc, char ** argv)
{
    Options o;
    // 100 initial cases, and every mixing group needs agents
    cli::Parser(
        "Times the contact sampling of the network and mixing models."
    )
        .add_size_list("--sizes", o.sizes, "Population sizes", 1000)
        .add_int("--reps", o.reps, "Replicates per cell", 1)
        .add_int("--days", o.days, "Days per run", 1)
        .add_list(
            "--scenarios", o.scenarios, "Scenarios to run",
            {"L", "U", "S", "E", "Q", "M"}
        )
        .parse(argc, argv);
    return o;
}

// Scenarios -------------------------------------------------------------------

// Column-major, N_GROUPS x N_GROUPS
static std::vector< double > contact_matrix()
{
    std::vector< double > cm(N_GROUPS * N_GROUPS, 0.5);
    for (size_t g = 0u; g < N_GROUPS; ++g)
        cm[g * N_GROUPS + g] = 8.0;
    return cm;
}

// A mixing layer over equal groups of agents (the last one takes the rest)
static void add_mixing(Model & model, size_t n)
{
    size_t size = n / N_GROUPS;
    std::vector< size_t > groups(n);
    for (size_t i = 0u; i < n; ++i)
        groups[i] = std::min(i / size, N_GROUPS - 1u);

    auto mixing = layer::mixing("mixing");
    mixing->set_groups(assign::labels(groups), N_GROUPS);
    mixing->set_contact_matrix(contact_matrix());
    model.add_layer(mixing);
}

typedef measles::ModelMeaslesMixing ModelMeasles;

static ModelMeasles build_measles(size_t n)
{
    ModelMeasles model(
        static_cast< epiworld_fast_uint >(n),
        100.0 / static_cast< double >(n), // Initial prevalence
        0.1,  // Transmission rate
        0.9,  // Vaccination efficacy
        0.3,  // Vaccination reduction recovery rate
        7.0,  // Incubation period
        4.0,  // Prodromal period
        5.0,  // Rash period
        0.2,  // Hospitalization rate
        7.0,  // Hospitalization duration
        3.0,  // Days undetected
        21,   // Quarantine period
        0.8,  // Quarantine willingness
        0.8,  // Isolation willingness
        4,    // Isolation period
        0.0,  // Proportion vaccinated
        1.0,  // Contact tracing success rate
        4u    // Contact tracing days window
    );

    // Everyone in one group, meeting 15 others a day
    auto mixing = layer::mixing("mixing");
    mixing->set_groups(assign::labels(std::vector< size_t >(n, 0u)), 1u);
    mixing->set_contact_matrix({15.0});
    model.add_layer(mixing);

    return model;
}

static bench::Timing run_scenario(const std::string & scen, size_t n, const Options & o)
{
    const double prevalence = 100.0 / static_cast< double >(n);

    if (scen == "L" || scen == "U")
    {
        epimodels::ModelSEIR model("Benchmark pathogen", n, prevalence, 0.05, 4.0, 0.2);
        model.seed(20260930);
        model.add_layer(layer::network(
            "network", rgraph_smallworld(n, 10, 0.05, false, model)
        ));
        model.set_transmission_mode(scen == "L" ? "pull" : "push");
        return bench::time_runs(model, o.days, o.reps);
    }

    if (scen == "S")
    {
        epimodels::ModelSIR model(
            "Benchmark pathogen", static_cast< epiworld_fast_uint >(n),
            prevalence, 0.05, 0.2
        );
        model.seed(20260930);
        add_mixing(model, n);
        return bench::time_runs(model, o.days, o.reps);
    }

    if (scen == "E")
    {
        epimodels::ModelSEIR model(
            "Benchmark pathogen", static_cast< epiworld_fast_uint >(n),
            prevalence, 0.05, 4.0, 0.2
        );
        model.seed(20260930);
        add_mixing(model, n);
        return bench::time_runs(model, o.days, o.reps);
    }

    if (scen == "Q")
    {
        Model model(static_cast< size_t >(n));
        SEIRQuarantine::build(
            model,
            "Benchmark pathogen",
            prevalence, 0.05, 4.0, 0.2,
            0.05, // Hospitalization rate
            5.0,  // Hospitalization period
            2.0,  // Detection delay
            7,    // Quarantine period
            0.8,  // Quarantine willingness
            0.8,  // Isolation willingness
            5     // Isolation period
        );
        model.seed(20260930);
        add_mixing(model, n);
        // The uninfected cells (stage x 4 statuses + status): susceptible,
        // free or quarantined
        return bench::time_runs(
            model, o.days, o.reps,
            {SEIRQuarantine::SUSCEPTIBLE * 4 + SEIRQuarantine::FREE,
             SEIRQuarantine::SUSCEPTIBLE * 4 + SEIRQuarantine::QUARANTINED}
        );
    }

    ModelMeasles model = build_measles(n);
    model.seed(20260930);
    return bench::time_runs(
        model, o.days, o.reps,
        {static_cast< size_t >(model.SUSCEPTIBLE * 4 + model.FREE),
             static_cast< size_t >(model.SUSCEPTIBLE * 4 + model.QUARANTINED)}
    );
}

int main(int argc, char ** argv)
{

    Options o = parse(argc, argv);

    std::printf(
        "epiworld %d.%d.%d | days=%d reps=%d\n",
        EPIWORLD_VERSION_MAJOR, EPIWORLD_VERSION_MINOR, EPIWORLD_VERSION_PATCH,
        o.days, o.reps
    );
    std::printf(
        "%-9s %8s %10s %10s %10s %11s %18s\n",
        "scenario", "n", "median_ms", "q1_ms", "q3_ms", "final_size", "checksum"
    );

    for (auto & scen : o.scenarios)
    {
        for (auto n : o.sizes)
        {
            bench::Timing res = run_scenario(scen, n, o);

            std::printf(
                "%-9s %8zu %10.3f %10.3f %10.3f %11.0f %018llx\n",
                scen.c_str(), n,
                stats::quantile(res.ms, 0.5), stats::quantile(res.ms, 0.25), stats::quantile(res.ms, 0.75),
                stats::quantile(res.final_size, 0.5),
                static_cast< unsigned long long >(res.checksum)
            );
            std::fflush(stdout);
        }
    }

    return 0;

}
