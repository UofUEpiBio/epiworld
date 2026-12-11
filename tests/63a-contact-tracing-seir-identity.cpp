#include "tests.hpp"
#include "seirquarantine-histories.hpp"
#include "../examples/26-seir-quarantine/seir_quarantine.hpp"

using namespace epiworld;

// The SEIR quarantine model rebuilt from the disease, the statuses and the
// contact-tracing intervention (examples/26-seir-quarantine) gives exactly the
// histories recorded from `ModelSEIRQuarantine`, the class it replaced: the
// counts by day, status and stage, the transitions, and the transition matrix,
// for ten configurations (a network, a mixing layer, both; detection delay 0,
// long and negative; isolation and quarantine off; partial tracing; a short
// window) and two seeds each (tests/resources/seirquarantine-histories.txt,
// tests/tools/gen-seirquarantine-histories.cpp).
EPIWORLD_TEST_CASE("Contact tracing reproduces ModelSEIRQuarantine", "[contact-tracing-identity]") {

    // The records by "configuration seed"
    std::map< std::string, std::string > recorded;
    {
        std::ifstream in("seirquarantine-histories.txt");
        REQUIRE(in.good());
        std::string line, key;
        while (std::getline(in, line))
        {
            if (line.rfind("## ", 0u) == 0u)
            {
                key = line.substr(3u);
                continue;
            }
            recorded[key] += line + "\n";
        }
    }
    REQUIRE(recorded.size() == seirq_configs().size() * seirq_seeds().size());

    for (const auto & config : seirq_configs())
        for (int seed : seirq_seeds())
        {

            Model model(seirq_n);
            SEIRQuarantine::build(
                model, "Flu", 0.01,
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

            const std::string key = config.name + " " + std::to_string(seed);
            const std::string got = seirq_run(model, config, seed);

            INFO("Configuration and seed: " << key);
            REQUIRE(recorded.count(key) == 1u);
            CHECK(got == recorded[key]);

        }

}
