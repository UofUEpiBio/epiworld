#include "seir_quarantine.hpp"

using namespace epiworld;

// SEIR with quarantine, isolation and contact tracing, built from its parts
// (seir_quarantine.hpp): the SEIR disease, the public-health statuses, and the
// contact-tracing intervention. Households and workplaces are the layers; the
// intervention traces both.

// The agents that took the transition `name` over the run
static int took(const Model & model, const std::string & name)
{
    std::vector< int > date, counts;
    std::vector< std::string > transition;
    model.get_db().get_hist_transitions(date, transition, counts);

    int total = 0;
    for (size_t i = 0u; i < date.size(); ++i)
        if (transition[i] == name)
            total += counts[i];
    return total;
}

int main()
{

    const size_t n = 10000u;

    std::vector< size_t > household(n);
    for (size_t i = 0u; i < n; ++i)
        household[i] = i / 4u;

    // Isolation and quarantine off ("Isolation period" and "Quarantine
    // period" negative), and on
    for (int days : {-1, 7})
    {

        Model model(n);
        SEIRQuarantine::build(
            model,
            "Flu",
            0.005,  // prevalence
            0.05,   // transmission probability
            3.0,    // latent period
            0.2,    // recovery rate
            0.05,   // hospitalization rate
            5.0,    // hospitalization period
            2.0,    // detection delay
            days,   // quarantine period
            0.8,    // quarantine willingness
            0.9,    // isolation willingness
            days    // isolation period
        );

        auto home = layer::mixing("household");
        home->set_groups(assign::labels(household), n / 4u);
        home->set_contact_prob({0.5});
        model.add_layer(home);
        model.add_layer(layer::network("work", graph::smallworld(8, 0.05)));

        model.run(100, 2131);

        std::printf(
            "%s: %i infected, %i quarantined, %i isolated\n",
            (days < 0) ? "No quarantine" : "Quarantine",
            took(model, "Susceptible -> Exposed"),
            took(model, "Quarantined"),
            took(model, "Isolated")
        );

    }

    return 0;

}
