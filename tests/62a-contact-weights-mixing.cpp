#include "tests.hpp"

using namespace epiworld;

// Fractional contact weights on mixing layers (Phase 7a). Half of the agents
// are infectious and nothing changes (transmission 0), so the contacts the
// layer logs are the contacts that happened. With the susceptible stage of
// weight a and the infectious stage of weight b, a contact between two agents
// happens with probability a * b times the one it has at weight 1: the logged
// contacts scale by a * b, across groups and within groups, in a pull and in
// a push.

namespace {

constexpr size_t N = EPI_TEST_SIZE(2000u, 600u);
constexpr int DAYS = EPI_TEST_SIZE(8, 6);
constexpr int S = 0, I = 1;

// The contacts a layer logs over the run
size_t n_contacts(
    TransmissionMode mode,
    bool within,
    double w_susceptible,
    double w_infectious
)
{

    Virus v("Virus");
    v.add_stage("Susceptible");
    v.add_stage("Infected", stage::infectious);
    v.set_contact(S, w_susceptible);
    v.set_contact(I, w_infectious);
    v.infection(S, I, 0.0);

    Model model(N);
    model.verbose_off();
    model.set_transmission_mode(mode);
    model.add_virus(v, assign::counts({{I, N / 2u}}));

    auto mix = layer::mixing("mix");
    if (within)
    {
        std::vector< size_t > g(N);
        for (size_t i = 0u; i < N; ++i)
            g[i] = i / 10u;
        mix->set_groups(assign::labels(g), N / 10u);
        mix->set_contact_prob(0.6);
    }
    else
    {
        model.add_param(4.0, "Contacts");
        mix->set_groups(assign::labels(std::vector< size_t >(N, 0u)), 1u);
        mix->set_contact_matrix({1.0});
        mix->set_contact_rate("Contacts");
    }
    mix->enable_tracing(10000u);
    model.add_layer(mix);

    model.run(DAYS, 2024);

    auto & log = mix->get_tracing();
    size_t n = 0u;
    for (size_t a = 0u; a < N; ++a)
        n += log.get_n_contacts(a);
    return n;

}

}

EPIWORLD_TEST_CASE("Fractional contact weights thin a mixing layer", "[contact-weights]") {

    for (auto mode : {TransmissionMode::pull, TransmissionMode::push})
    for (bool within : {false, true})
    {

        const double all =
            static_cast< double >(n_contacts(mode, within, 1.0, 1.0));
        REQUIRE(all > 1000.0);

        // One stage thinned, the other, and both (they multiply)
        for (const auto & w : std::vector< std::pair< double, double > >{
            {1.0, 0.4}, {0.5, 1.0}, {0.5, 0.4}
        })
        {
            const double thinned =
                static_cast< double >(n_contacts(mode, within, w.first, w.second));
            REQUIRE_THAT(
                thinned / all,
                Catch::Matchers::WithinRel(w.first * w.second, 0.1)
            );
        }

        // Weight 0 is not a tiny weight: the agents are out of every layer
        REQUIRE(n_contacts(mode, within, 1.0, 0.0) == 0u);

    }

}
