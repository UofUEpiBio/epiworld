#include "tests.hpp"

using namespace epiworld;

// Fractional contact weights on a network layer, from a stage and from a
// status, pulled and pushed (Phase 7a). The network is drawn once and the
// same seed gives the same infectious agents, nothing changes (transmission
// 0), so the contacts a day at weight 1 are the susceptible-infectious ties,
// all of them, every day. With the infectious stage of weight 0.8 and the
// status "Masked" of weight 0.5 (everyone is masked from day 2 on), a tie is
// a contact with probability 0.8 * 0.5 * 0.5 = 0.2.

namespace {

constexpr size_t N = EPI_TEST_SIZE(2000u, 600u);
constexpr int DAYS = EPI_TEST_SIZE(8, 6);
constexpr int S = 0, I = 1;

// The ties of a ring where each agent meets the five on each side
AdjList ring()
{
    std::vector< int > source, target;
    for (size_t i = 0u; i < N; ++i)
        for (size_t k = 1u; k <= 5u; ++k)
        {
            source.push_back(static_cast< int >(i));
            target.push_back(static_cast< int >((i + k) % N));
        }
    return AdjList(source, target, N, false);
}

// The contacts the layer logs from day 3 (the weights are in force)
size_t n_contacts(const AdjList & graph, const char * mode, bool weighted)
{

    Virus v("Virus");
    v.add_stage("Susceptible");
    v.add_stage("Infected", stage::infectious);
    v.infection(S, I, 0.0);
    if (weighted)
        v.set_contact(I, 0.8);

    Model model(N);
    model.verbose_off();
    model.add_virus(v, assign::counts({{I, N / 2u}}));
    model.set_transmission_mode(mode);

    auto net = layer::network("ring", graph);
    net->enable_tracing(10000u);
    model.add_layer(net);

    Statuses st;
    st.add_status("Free");
    st.add_status("Masked");
    st.external(0, 1, "Mask");
    if (weighted)
        st.set_contact(1, 0.5);
    model.set_statuses(st);

    model.add_globalevent([](Model * m) {
        const int mask = m->transition_id("Mask");
        for (auto & a : m->get_agents())
            m->fire(mask, a);
    }, "Mask", 1);

    model.run(DAYS, 2024);

    auto & log = net->get_tracing();
    size_t n = 0u;
    for (size_t a = 0u; a < N; ++a)
        for (size_t k = 0u; k < log.get_n_contacts(a); ++k)
            n += (log.get_contact(a, k).second >= 3) ? 1u : 0u;
    return n;

}

}

EPIWORLD_TEST_CASE("Fractional contact weights thin a network layer", "[contact-weights]") {

    const AdjList graph = ring();

    for (const char * mode : {"pull", "push"})
    {

        const double all = static_cast< double >(n_contacts(graph, mode, false));
        const double thinned = static_cast< double >(n_contacts(graph, mode, true));

        REQUIRE(all > 1000.0);
        REQUIRE_THAT(thinned / all, Catch::Matchers::WithinRel(0.2, 0.1));

    }

}
