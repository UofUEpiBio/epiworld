#include "tests.hpp"

using namespace epiworld;

// A contact weight given by a model parameter (Phase 7a): it is read at every
// step, so a global event changes it mid-run. Half of the agents are
// infectious ("Infectious contact" is their weight) and nothing changes
// (transmission 0). The contacts a day follow the weight: they drop to a
// quarter when the parameter goes from 1 to 0.25 (after day 4), and to none
// when it goes to 0 (after day 8): a parameter of 0 thins every contact, the
// agents stay in the layer. A thinned contact is not logged, so the layer's
// log (contact tracing) holds the contacts that happened.
//
// `set_contact_reduction()` makes the weight 1 minus the parameter: 0.75 there
// gives the same run as a weight of 0.25.
//
// Weights outside [0, 1] are rejected: a number when it is set, a parameter
// when the model reads it.

namespace {

constexpr size_t N = EPI_TEST_SIZE(2000u, 600u);
constexpr int S = 0, I = 1;

Virus make_virus()
{
    Virus v("Virus");
    v.add_stage("Susceptible");
    v.add_stage("Infected", stage::infectious);
    v.infection(S, I, 0.0);
    return v;
}

Model make_model(Virus v, double weight)
{
    Model model(N);
    model.verbose_off();
    model.add_param(weight, "Infectious contact");
    model.add_virus(std::move(v), assign::counts({{I, N / 2u}}));
    add_random_mixing(model, 4.0);
    return model;
}

}

EPIWORLD_TEST_CASE("A contact weight given by a parameter", "[contact-weights]") {

    Virus v = make_virus();
    v.set_contact(I, "Infectious contact");
    REQUIRE(v.get_natural_history()->get_contact_param(I) == "Infectious contact");

    Model model = make_model(v, 1.0);
    auto & mix = model.get_layer_as< layer::Mixing >("random mixing");
    mix.enable_tracing(10000u);

    for (int day : {4, 8})
        model.add_globalevent([day](Model * m) {
            m->set_param("Infectious contact", (day == 4) ? 0.25 : 0.0);
        }, "Weight", day);

    model.run(12, 2024);

    // Contacts a day, from the log
    std::vector< double > per_day(13, 0.0);
    auto & log = mix.get_tracing();
    for (size_t a = 0u; a < N; ++a)
        for (size_t k = 0u; k < log.get_n_contacts(a); ++k)
            per_day[static_cast< size_t >(log.get_contact(a, k).second)] += 1.0;

    auto mean = [&](size_t first, size_t last) {
        double total = 0.0;
        for (size_t d = first; d <= last; ++d)
            total += per_day[d];
        return total / static_cast< double >(last - first + 1u);
    };

    // The parameter changes at the end of a day; the next one reads it
    REQUIRE(mean(1u, 4u) > static_cast< double >(N) / 2.0);
    REQUIRE_THAT(mean(5u, 8u) / mean(1u, 4u), Catch::Matchers::WithinRel(0.25, 0.15));
    for (size_t d = 9u; d <= 12u; ++d)
        REQUIRE(per_day[d] == 0.0);

    // Still there: nobody left, the weight only thins
    size_t n_infected = 0u;
    for (const auto & a : model.get_agents())
        n_infected += (a.get_virus() != nullptr) ? 1u : 0u;
    REQUIRE(n_infected == N / 2u);

    // 1 minus the parameter: the same contacts as the weight it gives
    auto contacts = [](Virus x, double value) {
        Model m = make_model(std::move(x), value);
        auto & layer = m.get_layer_as< layer::Mixing >("random mixing");
        layer.enable_tracing(10000u);
        m.run(4, 7);
        size_t n = 0u;
        for (size_t a = 0u; a < N; ++a)
            n += layer.get_tracing().get_n_contacts(a);
        return n;
    };
    Virus reduced = make_virus();
    reduced.set_contact_reduction(I, "Infectious contact");
    REQUIRE(reduced.get_natural_history()->is_contact_reduction(I));
    const size_t n_reduced = contacts(reduced, 0.75);
    REQUIRE(n_reduced > 0u);
    REQUIRE(n_reduced == contacts(v, 0.25));

    // A number outside [0, 1] is rejected where it is set
    Virus bad = make_virus();
    REQUIRE_THROWS_AS(bad.set_contact(I, 1.5), std::invalid_argument);
    REQUIRE_THROWS_AS(bad.set_contact(I, -0.1), std::invalid_argument);

    // A parameter, when the model reads it (at the start of the run and
    // later), and the parameter has to exist
    Virus param = make_virus();
    param.set_contact(I, "Infectious contact");
    Model above = make_model(param, 1.5);
    REQUIRE_THROWS_AS(above.run(2, 1), std::range_error);

    Model late = make_model(param, 1.0);
    late.add_globalevent([](Model * m) {
        m->set_param("Infectious contact", -0.5);
    }, "Weight", 1);
    REQUIRE_THROWS_AS(late.run(4, 1), std::range_error);

    Virus missing = make_virus();
    missing.set_contact(I, "No such parameter");
    Model absent = make_model(missing, 1.0);
    REQUIRE_THROWS_AS(absent.run(2, 1), std::logic_error);

}
