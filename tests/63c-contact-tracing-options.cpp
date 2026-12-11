#include "tests.hpp"

using namespace epiworld;

// The options of the contact-tracing intervention on small fixed models, where
// nothing is drawn that matters (a transmission probability of 0, detection
// at once, tracing and willingness of 1) and the outcomes are fixed: agent 0
// is infected on day 1 and detected on day 2 (the day after its onset), 40
// agents in a ring and in households of four. What is checked comes from the
// public outputs: the status of every agent at the end of each day, the day's
// cases (read by an intervention added after the tracing, as PEP will), and
// the transitions.
namespace {

const size_t n = 40u;
const int days = 14;

// What a run leaves
struct Run {
    /// status[d][i]: the status of agent i at the end of day d
    std::vector< std::vector< int > > status;
    /// The cases of each day: (agent, day infectious)
    std::vector< std::vector< std::pair< size_t, int > > > cases;
    std::vector< int > quarantined_total; ///< "Quarantined" transitions, by day

    /// Agents in a status at the end of a day
    std::set< size_t > at(int status_id, int day) const
    {
        std::set< size_t > out;
        for (size_t i = 0u; i < n; ++i)
            if (status[static_cast< size_t >(day)][i] == status_id)
                out.insert(i);
        return out;
    }

    /// The last day an agent was quarantined (-1: never)
    int last_quarantined(size_t i) const
    {
        int last = -1;
        for (int d = 1; d <= days; ++d)
            if (status[static_cast< size_t >(d)][i] == 1)
                last = d;
        return last;
    }
};

const int FREE = 0, QUARANTINED = 1, ISOLATED = 2;

enum Layers { ring = 1, households = 2, early = 4, late = 8 };

// The seeded agents (by id) and the days from exposure to onset of each; the
// days from onset to the severe stage (long: never); and whether the latent
// stage is infectious already
struct Seeds {
    std::map< size_t, int > latent;
    int severe_after = 1000;
    bool infectious_latent = false;
};

/**
 * Builds the model, runs it, and records the run.
 * @param seeds The seeded agents.
 * @param layers The layers (ring: each agent meets its two neighbors;
 * households of four; early: agent 0 meets agents 1 and 39, on day 4 only;
 * late: agent 0 meets agents 20 and 21, on day 5 only).
 */
Run run_options(
    const Seeds & seeds,
    int layers,
    const std::function< void(InterventionContactTracing &) > & configure,
    const PublicHealth & health = PublicHealth("Flu", "Infected", 30),
    const std::function< void(Model &) > & more = nullptr
)
{

    Model model(n);
    model.add_param(0.0, "Transmission probability");

    Virus virus("Flu");
    virus.add_stage("Susceptible");
    virus.add_stage("Exposed", seeds.infectious_latent ? stage::infectious : stage::carrier);
    virus.add_stage("Infected", stage::infectious);
    virus.add_stage("Severe", stage::carrier);
    virus.add_stage("Recovered");
    virus.infection(0, 1, "Transmission probability");
    virus.after(1, 2, Duration([seeds](Agent & p, Model &) -> int {
        return seeds.latent.at(static_cast< size_t >(p.get_id()));
    }));
    virus.after(2, 3, Duration::fixed(seeds.severe_after));
    virus.after(3, 4, Duration::fixed(3));
    std::vector< size_t > ids;
    for (const auto & l : seeds.latent)
        ids.push_back(l.first);
    model.add_virus(virus, assign::agents(ids));

    set_public_health(model, health);

    InterventionContactTracing tracing("Flu");
    configure(tracing);
    model.add_globalevent(tracing);

    if (layers & ring)
    {
        std::vector< int > source, target;
        for (size_t i = 0u; i < n; ++i)
        {
            source.push_back(static_cast< int >(i));
            target.push_back(static_cast< int >((i + 1u) % n));
        }
        model.add_layer(layer::network(
            "ring", AdjList(source, target, static_cast< int >(n), false)
        ));
    }

    if (layers & households)
    {
        std::vector< size_t > hh(n);
        for (size_t i = 0u; i < n; ++i)
            hh[i] = i / 4u;
        auto home = layer::mixing("households");
        home->set_groups(assign::labels(hh), n / 4u);
        home->set_contact_prob(1.0);
        model.add_layer(home);
    }

    // Agent 0's contacts on one day only
    auto one_day = [&](const char * name, int day, int a, int b) {
        auto net = layer::network(name, AdjList(
            std::vector< int >{0, 0}, std::vector< int >{a, b},
            static_cast< int >(n), false
        ));
        net->set_schedule([day](int d) { return d == day; });
        model.add_layer(net);
    };
    if (layers & early)
        one_day("early", 4, 1, 39);
    if (layers & late)
        one_day("late", 5, 20, 21);

    if (more)
        more(model);

    // The record is made after the tracing, every day
    Run run;
    run.status.assign(static_cast< size_t >(days) + 1u, {});
    run.cases.assign(static_cast< size_t >(days) + 1u, {});
    model.add_globalevent([&run](Model * m) {
        const size_t d = static_cast< size_t >(m->today());
        for (const auto & a : m->get_agents())
            run.status[d].push_back(m->get_status(a));
        for (const auto & c :
            InterventionContactTracing::get_from(*m)->get_cases())
            run.cases[d].push_back({c.agent, c.date_infectious});
    }, "record");

    model.verbose_off();
    model.run(days, 1);

    std::vector< int > date, counts;
    std::vector< std::string > transition;
    model.get_db().get_hist_transitions(date, transition, counts);
    run.quarantined_total.assign(static_cast< size_t >(days) + 1u, 0);
    for (size_t i = 0u; i < date.size(); ++i)
        if (transition[i] == "Quarantined")
            run.quarantined_total[static_cast< size_t >(date[i])] += counts[i];

    return run;

}

using Ids = std::set< size_t >;

// A detection of agent 0 at once from the day after its onset, with the
// quarantined stages
void base(InterventionContactTracing & ct)
{
    ct.detected_stage("Infected")
        .detection_delay(0.0)
        .isolation_period(30)
        .quarantine_stages({"Susceptible", "Exposed"});
}

}

EPIWORLD_TEST_CASE("Contact tracing: options", "[contact-tracing-options]") {

    // -- Contacts of every layer, by default -----------------------------------
    // Agent 0 is infected on day 1 and detected (and isolated) on day 2; its
    // two ring neighbors and its three housemates are in the logs of the two
    // layers, so they are quarantined, and nobody else; the case, with the
    // day it became infectious (its onset)
    {
        const auto r = run_options(Seeds{{{0u, 1}}}, ring | households, [](auto & ct) {
            base(ct);
            ct.trace_contacts(7, 4, TraceWindow::since_detection);
        });

        REQUIRE(r.cases[1].empty());
        REQUIRE(r.cases[2] == std::vector< std::pair< size_t, int > >{{0u, 1}});
        REQUIRE(r.at(ISOLATED, 2) == Ids{0u});
        REQUIRE(r.at(QUARANTINED, 2) == Ids{1u, 2u, 3u, 39u});

        // One day after the quarantine's 7 days, they are free
        REQUIRE(r.at(QUARANTINED, 8) == Ids{1u, 2u, 3u, 39u});
        REQUIRE(r.at(QUARANTINED, 9).empty());
    }

    // -- The layers traced ---------------------------------------------------------
    // Only the household layer: the ring neighbors (but 1, a housemate) are
    // not found
    {
        const auto r = run_options(Seeds{{{0u, 1}}}, ring | households, [](auto & ct) {
            base(ct);
            ct.trace_layers({"households"})
                .trace_contacts(7, 4, TraceWindow::since_detection);
        });
        REQUIRE(r.at(QUARANTINED, 2) == Ids{1u, 2u, 3u});
    }

    // -- The case's group ----------------------------------------------------------
    // Its household, in the layer named, whether or not the layer is traced
    {
        const auto r = run_options(Seeds{{{0u, 1}}}, ring | households, [](auto & ct) {
            base(ct);
            ct.trace_group("households", 5);
        });
        REQUIRE(r.at(QUARANTINED, 2) == Ids{1u, 2u, 3u});
        REQUIRE(r.last_quarantined(2u) == 2 + 5 - 1);
    }

    // -- Everyone ----------------------------------------------------------------
    // Every free susceptible agent, for 4 days; the case is isolated
    {
        const auto r = run_options(Seeds{{{0u, 1}}}, ring, [](auto & ct) {
            base(ct);
            ct.trace_everyone(4);
        });
        Ids all;
        for (size_t i = 1u; i < n; ++i)
            all.insert(i);
        REQUIRE(r.at(QUARANTINED, 2) == all);
        REQUIRE(r.at(ISOLATED, 2) == Ids{0u});
        REQUIRE(r.at(QUARANTINED, 5) == all);
        REQUIRE(r.at(QUARANTINED, 6).empty());
    }

    // -- Priority and periods ----------------------------------------------------
    // Group (10 days) over contacts (6) over everyone (3): the housemates 1,
    // 2 and 3 (1 is also a contact) have the group's period, the other ring
    // neighbor 39 the contacts', and the rest the everyone's. A negative
    // period turns a scope off: with the group's off (and the contacts from
    // the ring only), 2 and 3 have the everyone's.
    {
        auto three = [](auto & ct) {
            base(ct);
            ct.trace_group("households", 10)
                .trace_contacts(6, 4, TraceWindow::since_detection)
                .trace_everyone(3);
        };
        const auto r = run_options(Seeds{{{0u, 1}}}, ring | households, three);
        for (size_t i = 1u; i < n; ++i)
        {
            const int period = (i <= 3u) ? 10 : ((i == 39u) ? 6 : 3);
            INFO("agent " << i);
            REQUIRE(r.last_quarantined(i) == 2 + period - 1);
        }

        const auto off = run_options(Seeds{{{0u, 1}}}, ring | households, [](auto & ct) {
            base(ct);
            ct.trace_group("households", -1)
                .trace_layers({"ring"})
                .trace_contacts(6, 4, TraceWindow::since_detection)
                .trace_everyone(3);
        });
        REQUIRE(off.last_quarantined(1u) == 2 + 6 - 1);
        REQUIRE(off.last_quarantined(2u) == 2 + 3 - 1);
        REQUIRE(off.last_quarantined(3u) == 2 + 3 - 1);
        REQUIRE(off.last_quarantined(39u) == 2 + 6 - 1);
    }

    // -- Willingness: once per run, or at each event -----------------------------
    // A willingness that is 1 at the start of the run and 0 from day 2: drawn
    // once per run, everyone is willing; drawn at each event, no one is
    {
        ValueFun fun = [](Agent &, Model & m) -> epiworld_double {
            return (m.today() < 2) ? 1.0 : 0.0;
        };
        auto with = [&](WillingnessDraw when) {
            return run_options(Seeds{{{0u, 1}}}, ring, [&](auto & ct) {
                base(ct);
                ct.quarantine_willingness(fun, when)
                    .trace_contacts(7, 4, TraceWindow::since_detection);
            });
        };
        REQUIRE(with(WillingnessDraw::once_per_run).at(QUARANTINED, 2) == Ids{1u, 39u});
        REQUIRE(with(WillingnessDraw::per_event).at(QUARANTINED, 2).empty());
    }

    // -- Exemptions ----------------------------------------------------------------
    // Everyone is quarantined but the holders of a tool by name (agents 5 to
    // 9: "Shot") and, with exempt_if_protected(), of any tool (10 to 14:
    // "Mask")
    {
        auto tools = [](Model & m) {
            Tool shot("Shot");
            Tool mask("Mask");
            m.add_tool(shot, assign::agents({5u, 6u, 7u, 8u, 9u}));
            m.add_tool(mask, assign::agents({10u, 11u, 12u, 13u, 14u}));
        };
        auto configure = [](bool protected_) {
            return [protected_](InterventionContactTracing & ct) {
                base(ct);
                ct.trace_everyone(4).exempt_tools({"Shot"}).exempt_if_protected(protected_);
            };
        };

        const auto by_name = run_options(
            Seeds{{{0u, 1}}}, ring, configure(false), PublicHealth("Flu", "Infected", 30), tools
        );
        Ids expected;
        for (size_t i = 1u; i < n; ++i)
            if ((i < 5u) || (i > 9u))
                expected.insert(i);
        REQUIRE(by_name.at(QUARANTINED, 2) == expected);

        const auto any_tool = run_options(
            Seeds{{{0u, 1}}}, ring, configure(true), PublicHealth("Flu", "Infected", 30), tools
        );
        for (size_t i = 10u; i <= 14u; ++i)
            expected.erase(i);
        REQUIRE(any_tool.at(QUARANTINED, 2) == expected);
    }

    // -- Entering a stage is a case ---------------------------------------------------
    // No detection by delay: the day agent 0 becomes severe (day 3, a day after
    // its onset) is a case, infectious since its onset (day 1)
    {
        const auto r = run_options(Seeds{{{0u, 1}}, 2}, ring, [](auto & ct) {
            ct.detected_stage("Infected")
                .isolation_period(30)
                .quarantine_stages({"Susceptible", "Exposed"})
                .case_on_entering("Severe")
                .trace_contacts(7, 4, TraceWindow::since_detection);
        });
        for (int d : {1, 2})
            REQUIRE(r.cases[static_cast< size_t >(d)].empty());
        REQUIRE(r.cases[3] == std::vector< std::pair< size_t, int > >{{0u, 1}});
        REQUIRE(r.at(QUARANTINED, 3) == Ids{1u, 39u});
        REQUIRE(r.quarantined_total[2] == 0);
    }

    // A detected case (day 2, the day after its onset) entering Severe (day
    // 3) is a case again
    {
        const auto r = run_options(Seeds{{{0u, 1}}, 2}, ring, [](auto & ct) {
            base(ct);
            ct.case_on_entering("Severe")
                .trace_contacts(7, 4, TraceWindow::since_detection);
        });
        REQUIRE(r.cases[2] == std::vector< std::pair< size_t, int > >{{0u, 1}});
        REQUIRE(r.cases[3] == std::vector< std::pair< size_t, int > >{{0u, 1}});
    }

    // -- A scope's period is the case's ----------------------------------------------
    // 5 days for agent 0's contacts, though the function gives them -1
    {
        const auto r = run_options(Seeds{{{0u, 1}}}, ring, [](auto & ct) {
            base(ct);
            ct.trace_contacts(
                Value([](Agent & p, Model &) -> epiworld_double {
                    return (p.get_id() == 0) ? 5.0 : -1.0;
                }),
                4,
                TraceWindow::since_detection
            );
        });
        REQUIRE(r.at(QUARANTINED, 2) == Ids{1u, 39u});
        REQUIRE(r.last_quarantined(1u) == 6);
        REQUIRE(r.last_quarantined(39u) == 6);
    }

    // -- When detection starts, and whether it needs isolation --------------------
    // From the onset day (day 1) or the day after; with isolation off (a
    // negative period) the agent is detected but not isolated, unless
    // detection needs isolation, which then detects no one
    {
        auto detect = [](DetectionStart from, bool needs, int isolation) {
            return run_options(Seeds{{{0u, 1}}}, ring, [=](auto & ct) {
                ct.detected_stage("Infected")
                    .detection_delay(0.0)
                    .isolation_period(isolation)
                    .quarantine_stages({"Susceptible", "Exposed"})
                    .detection_starts(from)
                    .detection_needs_isolation(needs);
            });
        };
        const std::vector< std::pair< size_t, int > > agent0 = {{0u, 1}};

        const auto same_day = detect(DetectionStart::onset_day, false, 30);
        REQUIRE(same_day.cases[1] == agent0);
        REQUIRE(same_day.at(ISOLATED, 1) == Ids{0u});

        const auto next_day = detect(DetectionStart::day_after_onset, false, -1);
        REQUIRE(next_day.cases[1].empty());
        REQUIRE(next_day.cases[2] == agent0);
        REQUIRE(next_day.at(ISOLATED, 2).empty());

        const auto needs = detect(DetectionStart::day_after_onset, true, -1);
        for (const auto & day : needs.cases)
            REQUIRE(day.empty());
    }

    // -- The day infectious is the user's -------------------------------------------
    // Two days before the onset
    {
        const auto r = run_options(Seeds{{{0u, 1}}}, ring, [](auto & ct) {
            base(ct);
            ct.infectious_since([](Agent & p, Model & m) -> epiworld_double {
                return m.get_stage_entered(p.get_id(), 2, 0) - 2;
            });
        });
        REQUIRE(r.cases[2] == std::vector< std::pair< size_t, int > >{{0u, -1}});
    }

    // -- Onset in quarantine ------------------------------------------------------------
    // Agent 7 is exposed from day 0 and has its onset on day 5, quarantined
    // (as everyone, on day 2): a case, if asked, infectious since day 5. The
    // statuses isolate it either way.
    {
        auto onset = [](bool as_case) {
            return run_options(Seeds{{{0u, 1}, {7u, 5}}}, ring, [as_case](auto & ct) {
                base(ct);
                ct.trace_everyone(20).case_on_onset_in_quarantine(as_case);
            });
        };
        const auto yes = onset(true), no = onset(false);
        REQUIRE(yes.cases[5] == std::vector< std::pair< size_t, int > >{{7u, 5}});
        REQUIRE(no.cases[5].empty());
        REQUIRE(yes.at(ISOLATED, 5) == Ids{0u, 7u});
        REQUIRE(no.at(ISOLATED, 5) == Ids{0u, 7u});
    }

    // -- A free onset, once tracing has started -------------------------------------
    // Agent 9 has its onset on day 4, free, after the tracing of agent 0 on day
    // 2: with a probability of 1 it is a case at once and isolated that day,
    // instead of the next day (by the delay); agent 0's own onset (day 1) was
    // before tracing started
    {
        auto free_onset = [](bool after_started) {
            return run_options(Seeds{{{0u, 1}, {9u, 4}}}, ring, [after_started](auto & ct) {
                base(ct);
                if (after_started)
                    ct.case_after_tracing_started(1.0);
            });
        };
        const auto yes = free_onset(true), no = free_onset(false);
        REQUIRE(yes.cases[1].empty());
        REQUIRE(yes.cases[4] == std::vector< std::pair< size_t, int > >{{9u, 4}});
        REQUIRE(yes.at(ISOLATED, 4) == Ids{0u, 9u});
        REQUIRE(no.cases[4].empty());
        REQUIRE(no.cases[5] == std::vector< std::pair< size_t, int > >{{9u, 4}});
        REQUIRE(no.at(ISOLATED, 4) == Ids{0u});
    }

    // -- The window ------------------------------------------------------------------------
    // Agent 0 is infectious from the start and has its onset on day 4 (detected
    // on day 5). Its contacts 1 and 39 are logged on day 4, and 20 and 21 on
    // day 5. A window of 0 days: from the detection, only the day's contacts
    // count (20, 21); around the onset, only the onset day's (1, 39).
    {
        auto window = [](TraceWindow anchor) {
            return run_options(Seeds{{{0u, 4}}, 1000, true}, early | late, [anchor](auto & ct) {
                base(ct);
                ct.trace_contacts(7, 0, anchor);
            });
        };
        REQUIRE(window(TraceWindow::since_detection).at(QUARANTINED, 5) == Ids{20u, 21u});
        REQUIRE(window(TraceWindow::around_onset).at(QUARANTINED, 5) == Ids{1u, 39u});
    }

}
