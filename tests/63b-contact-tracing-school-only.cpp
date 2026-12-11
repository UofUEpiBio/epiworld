#include "tests.hpp"

using namespace epiworld;

// Contact tracing on its own: a plain SEIR disease, the public-health statuses
// and the intervention, with households (everyone in a household meets every
// housemate every day) and a school (the children, in classes). Each household
// has three children and a parent. Quarantine from school only: Quarantined
// has contact weight 1 and the school layer excludes it, so the quarantined
// stay out of school and keep their household contacts; the intervention
// traces the school layer only, so a parent, who is never at school, is never
// found. Tracing every layer (the control) finds parents too.
namespace {

const size_t n_households = 300u;
const size_t n_agents     = n_households * 4u;

// The ids: agent 4h + 3 is the parent of household h
bool is_parent(size_t id) { return id % 4u == 3u; }

struct Outcome {
    std::vector< bool > ever_quarantined;
    size_t school_with_quarantined  = 0u; ///< Logged school contacts with the quarantined
    size_t school_contacts          = 0u;
    size_t household_with_quarantined = 0u;
};

Outcome run_school(const std::vector< std::string > & traced)
{

    Model model(n_agents);

    model.add_param(0.25, "Transmission probability");
    model.add_param(0.25, "Recovery rate");
    model.add_param(2.0, "Latent period");
    model.add_param(0.0, "Detection delay");
    model.add_param(7.0, "Quarantine period");
    model.add_param(5.0, "Isolation period");
    model.add_param(3.0, "Contact tracing window");

    Virus virus("Flu");
    virus.add_stage("Susceptible");
    virus.add_stage("Exposed", stage::carrier);
    virus.add_stage("Infected", stage::infectious);
    virus.add_stage("Recovered");
    virus.infection(0, 1, "Transmission probability");
    virus.after(1, 2, Duration::geometric("Latent period"));
    virus.rate(2, 3, "Recovery rate");
    model.add_virus(virus, assign::count(10u));

    // Quarantined agents are still in the layers; the school excludes them
    set_public_health(
        model,
        PublicHealth("Flu", "Infected", "Isolation period")
            .contact_weights(1.0, 0.0, 0.0)
    );

    InterventionContactTracing tracing("Flu");
    tracing
        .detected_stage("Infected")
        .detection_delay("Detection delay")
        .isolation_period("Isolation period")
        .quarantine_stages({"Susceptible", "Exposed"})
        .trace_contacts(
            "Quarantine period",
            "Contact tracing window",
            TraceWindow::since_detection
        );
    if (!traced.empty())
        tracing.trace_layers(traced);
    model.add_globalevent(tracing);

    // Households: groups of four, everyone meets everyone (probability 1)
    std::vector< size_t > household(n_agents);
    for (size_t i = 0u; i < n_agents; ++i)
        household[i] = i / 4u;
    auto home = layer::mixing("household");
    home->set_groups(assign::labels(household), n_households);
    home->set_contact_prob(1.0);
    home->enable_tracing();
    model.add_layer(home);

    // School: the children in classes of 15, meeting each classmate with
    // probability 0.4
    std::vector< size_t > classroom(n_agents, layer::Mixing::NO_GROUP);
    size_t k = 0u;
    for (size_t i = 0u; i < n_agents; ++i)
        if (!is_parent(i))
            classroom[i] = (k++) / 15u;
    auto school = layer::mixing("school");
    school->set_groups(assign::labels(classroom), k / 15u);
    school->set_contact_prob(0.4);
    school->exclude_status("Quarantined");
    school->enable_tracing();
    model.add_layer(school);

    // Who is quarantined on each day, at the end of the day (the day after,
    // they are the ones kept out)
    Outcome out;
    out.ever_quarantined.assign(n_agents, false);
    std::vector< std::vector< bool > > quarantined(41u);
    model.add_globalevent([&](Model * m) {
        auto & q = quarantined[static_cast< size_t >(m->today())];
        q.assign(n_agents, false);
        for (const auto & a : m->get_agents())
            if (m->get_status(a) == 1) // Quarantined
                q[a.get_id()] = out.ever_quarantined[a.get_id()] = true;
    }, "who is quarantined");

    model.verbose_off();
    model.run(40, 2026);

    // Logged contacts of the day d+1 are those of the agents out at the end
    // of day d: a contact on day d involves no one quarantined at the end of
    // day d - 1
    auto count = [&](const char * name, size_t & with_q, size_t & total) {
        auto & log = model.get_layer(name).get_tracing();
        for (size_t i = 0u; i < n_agents; ++i)
            for (const auto & rec : log.get_contacts(i))
                for (int d : rec.get_times())
                {
                    ++total;
                    const auto & q = quarantined[static_cast< size_t >(d - 1)];
                    if (!q.empty() && (q[i] || q[rec.get_contact_id()]))
                        ++with_q;
                }
    };
    size_t unused = 0u;
    count("school", out.school_with_quarantined, out.school_contacts);
    count("household", out.household_with_quarantined, unused);

    return out;

}

}

EPIWORLD_TEST_CASE("Contact tracing: quarantine from school only", "[contact-tracing-school]") {

    // Tracing the school only
    const auto school = run_school({"school"});

    size_t children = 0u, parents = 0u;
    for (size_t i = 0u; i < n_agents; ++i)
        (is_parent(i) ? parents : children) += school.ever_quarantined[i];

    // Children are quarantined; parents are never found
    REQUIRE(children > 0u);
    REQUIRE(parents == 0u);

    // The quarantined are never in a school contact, but they are in
    // household ones
    REQUIRE(school.school_contacts > 0u);
    REQUIRE(school.school_with_quarantined == 0u);
    REQUIRE(school.household_with_quarantined > 0u);

    // Tracing every layer finds parents too (through the household log)
    const auto both = run_school({});

    size_t parents_both = 0u;
    for (size_t i = 0u; i < n_agents; ++i)
        parents_both += is_parent(i) && both.ever_quarantined[i];
    REQUIRE(parents_both > 0u);
    REQUIRE(both.school_with_quarantined == 0u);

}
