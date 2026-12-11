// Records the histories of the SEIR quarantine model for the configurations and
// seeds of seirquarantine-histories.hpp, into
// tests/resources/seirquarantine-histories.txt.
//
// The file was recorded at commit 2d34b4db with the class
// `epimodels::ModelSEIRQuarantine`, before Phase 7b replaced it by the
// contact-tracing intervention (this program built the class then). Test 63a
// checks that the rebuild (examples/26-seir-quarantine) reproduces every
// record exactly; this program, which now builds the rebuild, writes the same
// file.
//
// To rerun (from the repository root):
//
//   g++ -std=c++17 -O2 -Iinclude -Itests tests/tools/gen-seirquarantine-histories.cpp -o /tmp/gen
//   /tmp/gen > tests/resources/seirquarantine-histories.txt

#define NO_CATCH_MAIN
#include "../seirquarantine-histories.hpp"
#include "../../examples/26-seir-quarantine/seir_quarantine.hpp"

using namespace epiworld;

int main()
{

    for (const auto & config : seirq_configs())
        for (int seed : seirq_seeds())
        {

            Model model(seirq_n);
            SEIRQuarantine::build(
                model,
                "Flu",
                0.01,  // prevalence
                0.15,  // transmission_prob
                2.0,   // latent_period
                0.2,   // recovery_rate
                0.05,  // hospitalization_rate
                5.0,   // hospitalization_period
                config.detection_delay,
                config.quarantine_period,
                config.quarantine_willingness,
                config.isolation_willingness,
                config.isolation_period,
                config.tracing_prob,
                config.tracing_window
            );

            std::printf("## %s %i\n", config.name.c_str(), seed);
            std::printf("%s", seirq_run(model, config, seed).c_str());

        }

    return 0;

}
