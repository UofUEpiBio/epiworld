// Records the histories of ModelSEIRQuarantine, for configurations and seeds
// (see seirquarantine-histories.hpp), into
// tests/resources/seirquarantine-histories.txt.
//
// The file was recorded at commit 2d34b4db with the class
// `epimodels::ModelSEIRQuarantine`, before Phase 7b replaced it by the
// intervention. Test 63a checks that the rebuild (examples/26-seir-quarantine)
// reproduces every record exactly.
//
// To rerun (from the repository root):
//
//   g++ -std=c++17 -O2 -Iinclude -Itests -DNO_CATCH_MAIN \
//     tests/tools/gen-seirquarantine-histories.cpp -o /tmp/gen
//   /tmp/gen > tests/resources/seirquarantine-histories.txt

#define NO_CATCH_MAIN
#include "../seirquarantine-histories.hpp"

using namespace epiworld;

int main()
{

    for (const auto & config : seirq_configs())
        for (int seed : seirq_seeds())
        {

            epimodels::ModelSEIRQuarantine model(
                "Flu", seirq_n, 0.01,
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
