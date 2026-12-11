#ifndef EPIWORLD_GLOBALEVENTS_CONTACTTRACING_MEAT_HPP
#define EPIWORLD_GLOBALEVENTS_CONTACTTRACING_MEAT_HPP

// Standard library headers are included at global scope by epiworld.hpp (this
// file is included from within `namespace epiworld`, so system headers must not
// be re-included here).
#include "contacttracing-bones.hpp"

inline int StageRef::resolve(const NaturalHistory & nh) const
{
    if (empty())
        throw std::logic_error("A stage is needed, by name or by id.");
    if (!name.empty())
        return nh.stage_id(name);
    if (static_cast< size_t >(id) >= nh.get_n_stages())
        throw std::range_error(
            "There is no stage " + std::to_string(id) + " in the disease \"" +
            nh.get_name() + "\"."
        );
    return id;
}

inline InterventionContactTracing::InterventionContactTracing(
    std::string disease_name,
    std::string name
) : GlobalEvent(nullptr, std::move(name)), disease(std::move(disease_name))
{
}

inline InterventionContactTracing & InterventionContactTracing::detected_stage(
    StageRef stage
)
{
    detected = std::move(stage);
    return *this;
}

inline InterventionContactTracing & InterventionContactTracing::detection_delay(
    Value days
)
{
    delay = std::move(days);
    return *this;
}

inline InterventionContactTracing & InterventionContactTracing::detection_starts(
    DetectionStart from
)
{
    start = from;
    return *this;
}

inline InterventionContactTracing &
InterventionContactTracing::detection_needs_isolation(bool yes)
{
    needs_isolation = yes;
    return *this;
}

inline InterventionContactTracing & InterventionContactTracing::case_on_entering(
    StageRef stage
)
{
    entering.push_back(std::move(stage));
    return *this;
}

inline InterventionContactTracing &
InterventionContactTracing::case_on_onset_in_quarantine(bool yes)
{
    onset_in_quarantine = yes;
    return *this;
}

inline InterventionContactTracing &
InterventionContactTracing::case_after_tracing_started(Value probability)
{
    after_started = std::move(probability);
    return *this;
}

inline InterventionContactTracing & InterventionContactTracing::infectious_since(
    ValueFun date
)
{
    infectious_since_fun = std::move(date);
    return *this;
}

inline InterventionContactTracing & InterventionContactTracing::isolation_period(
    Value days
)
{
    isolation = std::move(days);
    return *this;
}

inline InterventionContactTracing &
InterventionContactTracing::isolation_willingness(Value probability)
{
    isolation_will = std::move(probability);
    return *this;
}

inline InterventionContactTracing &
InterventionContactTracing::quarantine_willingness(
    Value probability,
    WillingnessDraw when
)
{
    quarantine_will = std::move(probability);
    quarantine_draw = when;
    return *this;
}

inline InterventionContactTracing &
InterventionContactTracing::quarantine_stages(std::vector< StageRef > stages)
{
    quarantine_stages_ = std::move(stages);
    return *this;
}

inline InterventionContactTracing & InterventionContactTracing::exempt_tools(
    std::vector< std::string > names
)
{
    exempt = std::move(names);
    return *this;
}

inline InterventionContactTracing &
InterventionContactTracing::exempt_if_protected(bool yes)
{
    exempt_protected = yes;
    return *this;
}

inline InterventionContactTracing & InterventionContactTracing::trace_layers(
    std::vector< std::string > names
)
{
    layers = std::move(names);
    return *this;
}

inline InterventionContactTracing & InterventionContactTracing::trace_contacts(
    Value period_,
    Value window,
    TraceWindow anchor,
    Value success
)
{
    contacts = Contacts{
        std::move(period_), std::move(window), std::move(success), anchor
    };
    return *this;
}

inline InterventionContactTracing & InterventionContactTracing::trace_group(
    std::string layer,
    Value period_
)
{
    group_layer  = std::move(layer);
    group_period = std::move(period_);
    return *this;
}

inline InterventionContactTracing & InterventionContactTracing::trace_everyone(
    Value period_
)
{
    everyone_period = std::move(period_);
    return *this;
}

inline Duration InterventionContactTracing::quarantine_duration(
    std::string event_name
)
{
    return Duration(DurationFun(
        [event_name](Agent & agent, Model & model) -> int {

            auto * ct = get_from(model, event_name);
            if (ct == nullptr)
                throw std::logic_error(
                    "The quarantine lasts the days the intervention \"" +
                    event_name + "\" sets, but the model has none by that name."
                );

            const int days = ct->get_quarantine_period(
                static_cast< size_t >(agent.get_id())
            );
            if (days < 0)
                throw std::logic_error(
                    "Agent " + std::to_string(agent.get_id()) + " was "
                    "quarantined, but not by the intervention \"" + event_name +
                    "\", so no quarantine period was set for it."
                );

            return days;

        }
    ));
}

inline InterventionContactTracing * InterventionContactTracing::get_from(
    Model & model,
    const std::string & name
)
{
    if (!model.has_globalevent(name))
        return nullptr;
    return dynamic_cast< InterventionContactTracing * >(
        &model.get_globalevent(name)
    );
}

inline std::unique_ptr< GlobalEvent > InterventionContactTracing::clone_ptr() const
{
    return std::make_unique< InterventionContactTracing >(*this);
}

inline void InterventionContactTracing::prepare(Model * m)
{

    // The layers whose logs are read, traced from the start of the run (the
    // layers read it when they reset)
    traced_layers.clear();
    if (layers.empty())
        for (size_t i = 0u; i < m->get_n_layers(); ++i)
            traced_layers.push_back(i);
    else
        for (const auto & name : layers)
            traced_layers.push_back(m->get_layer_id(name));

    if (contacts)
        for (size_t i : traced_layers)
            if (!m->get_layer(i).is_tracing())
                m->get_layer(i).enable_tracing();

}

inline void InterventionContactTracing::reset(Model * m)
{

    // What the options name
    did = m->disease_id(disease);
    const NaturalHistory & nh = *m->get_natural_history(did);
    detected_id = detected.resolve(nh);

    auto resolve = [&nh](const std::vector< StageRef > & refs) {
        std::vector< int > ids;
        for (const auto & r : refs)
            ids.push_back(r.resolve(nh));
        return ids;
    };
    entering_id   = resolve(entering);
    quarantine_id = resolve(quarantine_stages_);

    if (m->get_statuses() == nullptr)
        throw std::logic_error(
            "Contact tracing needs the model's statuses (see "
            "public_health_statuses())."
        );
    free_status        = m->get_statuses()->stage_id("Free");
    quarantined_status = m->get_statuses()->stage_id("Quarantined");
    tr_quarantined     = m->transition_id("Quarantined");
    tr_isolated        = m->transition_id("Isolated");

    if (contacts || !group_layer.empty() || everyone_period.is_set())
        if (quarantine_id.empty())
            throw std::logic_error(
                "Contact tracing needs the stages to quarantine "
                "(quarantine_stages())."
            );

    if (!group_layer.empty() && (dynamic_cast< layer::Mixing * >(
            &m->get_layer(group_layer)) == nullptr))
        throw std::logic_error(
            "The layer \"" + group_layer + "\" has no groups: trace_group() "
            "needs a mixing layer."
        );

    // This run
    const size_t n = m->size();
    case_episode.assign(n, 0);
    period.assign(n, -1);
    found_scope.assign(n, -1);
    found_period.assign(n, -1);
    found.clear();
    cases.clear();
    tracing_started = false;

    // Who is willing, drawn once per run, agent by agent: quarantine, then
    // isolation
    willing_quarantine.assign(n, true);
    willing_isolation.assign(n, true);
    const bool draw_q = quarantine_will.is_set() &&
        (quarantine_draw == WillingnessDraw::once_per_run);
    for (size_t i = 0u; i < n; ++i)
    {
        Agent & agent = m->get_agent(i);
        if (draw_q)
            willing_quarantine[i] = m->runif() < quarantine_will.eval(agent, *m);
        if (isolation_will.is_set())
            willing_isolation[i] = m->runif() < isolation_will.eval(agent, *m);
    }

}

inline void InterventionContactTracing::isolate_if_on(
    Agent & agent,
    Model * model
)
{
    if (
        isolation.is_set() &&
        (isolation.eval(agent, *model) >= 0.0) &&
        willing_isolation[static_cast< size_t >(agent.get_id())]
    )
        model->fire(tr_isolated, agent);
}

inline void InterventionContactTracing::add_case(
    Agent & agent,
    Model * model
)
{
    const size_t id = static_cast< size_t >(agent.get_id());
    case_episode[id] = model->get_episode(id, did);
    cases.push_back({
        id,
        infectious_since_fun ?
            static_cast< int >(infectious_since_fun(agent, *model)) :
            model->get_stage_entered(id, detected_id, did)
    });
}

/// A period in whole days; any negative value is -1 (the scope is off)
inline int quarantine_days(epiworld_double days)
{
    return (days < 0.0) ? -1 : static_cast< int >(std::lround(days));
}

inline void InterventionContactTracing::find(
    size_t id,
    TraceScope scope,
    int days
)
{
    const int sc = static_cast< int >(scope);
    if (found_scope[id] < 0)
        found.push_back(id);
    if (sc > found_scope[id])
        found_period[id] = days;
    else if (sc == found_scope[id])
        found_period[id] = std::max(found_period[id], days);
    found_scope[id] = std::max(found_scope[id], sc);
}

inline void InterventionContactTracing::trace(
    const ContactTracingCase & c,
    Model * model
)
{

    Agent & agent = model->get_agent(c.agent);

    // Each scope's period is the case's (negative: the scope is off)
    const auto days_of = [&](const Value & v) {
        return quarantine_days(v.eval(agent, *model));
    };

    // The case's group
    const int group_days = group_layer.empty() ? -1 : days_of(group_period);
    if (group_days >= 0)
    {
        const auto & mixing = static_cast< const layer::Mixing & >(
            model->get_layer(group_layer)
        );
        const size_t g = mixing.get_group(c.agent);
        if (g != layer::Mixing::NO_GROUP)
            for (size_t member : mixing.members_of(g))
                find(member, TraceScope::group, group_days);
    }

    // The case's contacts: the success draw, then the window
    const int contact_days = contacts ? days_of(contacts->period) : -1;
    if (contact_days >= 0)
    {

        const epiworld_double success = contacts->success.eval(agent, *model);
        const epiworld_double window  = contacts->window.eval(agent, *model);
        const bool from_onset = contacts->anchor == TraceWindow::around_onset;
        const int onset = model->get_stage_entered(c.agent, detected_id, did);

        // In the order the layers were given (a log keeps each agent's last
        // contacts only)
        for (size_t layer_i : traced_layers)
        {

            auto & log = model->get_layer(layer_i).get_tracing();
            const size_t n_contacts = std::min(
                log.get_n_contacts(c.agent), log.get_max_contacts()
            );

            for (size_t contact_i = 0u; contact_i < n_contacts; ++contact_i)
            {

                if (model->runif() > success)
                    continue;

                auto [contact_id, contact_date] = log.get_contact(c.agent, contact_i);

                const double days = from_onset ?
                    std::abs(static_cast< double >(onset - contact_date)) :
                    static_cast< double >(model->today() - contact_date);
                if (days > window)
                    continue;

                find(contact_id, TraceScope::contacts, contact_days);

            }

        }

    }

}

inline bool InterventionContactTracing::is_exempt(
    Agent & agent,
    Model * model
) const
{

    for (const auto & name : exempt)
        if (agent.has_tool(std::string_view(name)))
            return true;

    if (exempt_protected && (agent.get_n_tools() > 0u))
        for (const auto & v : model->get_viruses())
            if (v->get_disease() == did)
                for (size_t k = 0u; k < agent.get_n_tools(); ++k)
                    if (agent.get_tool(static_cast< int >(k))->targets(*v))
                        return true;

    return false;

}

inline void InterventionContactTracing::act(Model * model)
{

    for (size_t id : found)
    {

        found_scope[id] = -1;

        Agent & agent = model->get_agent(id);
        if (model->get_status(agent) != free_status)
            continue;

        const int s = model->get_stage(agent, did);
        const bool is_case_stage = (s == detected_id);
        if (
            !is_case_stage &&
            (std::find(quarantine_id.begin(), quarantine_id.end(), s) ==
                quarantine_id.end())
        )
            continue;

        if (is_exempt(agent, model))
            continue;

        if (quarantine_draw == WillingnessDraw::per_event)
        {
            if (
                quarantine_will.is_set() &&
                (model->runif() >= quarantine_will.eval(agent, *model))
            )
                continue;
        }
        else if (!willing_quarantine[id])
            continue;

        if (is_case_stage)
        {
            isolate_if_on(agent, model);
            continue;
        }

        period[id] = found_period[id];
        model->fire(tr_quarantined, agent);

    }

    found.clear();

}

inline void InterventionContactTracing::operator()(Model * m, int)
{

    const int today = m->today();
    cases.clear();

    // 1. The day's cases, in agent order
    for (auto & agent : m->get_agents())
    {

        const size_t id = static_cast< size_t >(agent.get_id());
        const int stage = m->get_stage(agent, did);

        const bool in_detected = (stage == detected_id);
        const bool entering_now =
            std::find(entering_id.begin(), entering_id.end(), stage) !=
                entering_id.end() &&
            (m->get_stage_entered(id, stage, did) == today);
        if (!in_detected && !entering_now)
            continue;

        // One detection per infection; entering a trigger stage is a case
        // each time
        const bool detected_before = case_episode[id] == m->get_episode(id, did);
        if (!entering_now && (detected_before || !in_detected))
            continue;

        bool is_case = false;
        if (in_detected && !detected_before)
        {

            const int status = m->get_status(agent);
            const int onset  = m->get_stage_entered(id, detected_id, did);

            // Detected by the delay
            if (
                delay.is_set() && (status == free_status) &&
                ((start == DetectionStart::onset_day) || (onset < today)) &&
                (!needs_isolation || (isolation.is_set() &&
                    (isolation.eval(agent, *m) >= 0.0)))
            )
            {
                const epiworld_double days = delay.eval(agent, *m);
                is_case = (days >= 0.0) &&
                    ((days == 0.0) || (m->runif() < 1.0 / days));
                if (is_case)
                    isolate_if_on(agent, m);
            }

            // Onset today, in quarantine or (once tracing started) free
            if (!is_case && (onset == today))
            {
                if (
                    onset_in_quarantine &&
                    (m->get_status_start_of_day(agent) == quarantined_status)
                )
                    is_case = true;
                else if (
                    after_started.is_set() && tracing_started &&
                    (status == free_status) &&
                    (m->runif() < after_started.eval(agent, *m))
                )
                {
                    is_case = true;
                    isolate_if_on(agent, m);
                }
            }

        }

        if (!is_case && entering_now)
            is_case = true;

        if (is_case)
            add_case(agent, m);

    }

    if (cases.empty())
        return;

    // 2. Who each case finds, then 3. acting on each agent found once
    int everyone_days = -1;
    for (const auto & c : cases)
    {
        trace(c, m);
        if (everyone_period.is_set())
            everyone_days = std::max(everyone_days, quarantine_days(
                everyone_period.eval(m->get_agent(c.agent), *m)
            ));
    }

    if (everyone_days >= 0)
        for (size_t id = 0u; id < m->size(); ++id)
            find(id, TraceScope::everyone, everyone_days);

    act(m);

    tracing_started = true;

}

inline Statuses public_health_statuses(
    const Model & model,
    const PublicHealth & spec
)
{

    const int onset = spec.onset.resolve(
        *model.get_natural_history(model.disease_id(spec.disease))
    );

    Statuses s;
    const int FREE         = s.add_status("Free");
    const int QUARANTINED  = s.add_status("Quarantined");
    const int ISOLATED     = s.add_status("Isolated");
    const int HOSPITALIZED = s.add_status("Hospitalized");
    s.set_contact(QUARANTINED, spec.quarantined);
    s.set_contact(ISOLATED, spec.isolated);
    s.set_contact(HOSPITALIZED, spec.hospitalized);

    s.external(FREE, QUARANTINED, "Quarantined");
    s.after(QUARANTINED, FREE, spec.quarantine_days).name("Quarantine ends");
    s.external(FREE, ISOLATED, "Isolated");
    s.external({FREE, QUARANTINED}, ISOLATED, "Onset in quarantine");
    s.after(
        ISOLATED, FREE,
        Duration::fixed(spec.isolation_days).since(onset).of(spec.disease)
    ).name("Isolation ends");

    if (!spec.severe.empty())
    {
        s.external({FREE, QUARANTINED, ISOLATED}, HOSPITALIZED, "Admitted");
        s.external(HOSPITALIZED, FREE, "Discharged");
    }

    return s;

}

inline void public_health_links(
    Model & model,
    const PublicHealth & spec
)
{

    const int did = model.disease_id(spec.disease);
    const NaturalHistory & nh = *model.get_natural_history(did);
    const int quarantined = model.get_statuses()->stage_id("Quarantined");

    // An onset in quarantine isolates
    model.react(
        Trigger::entered(spec.onset.resolve(nh)).of(spec.disease).was({quarantined}),
        model.transition_id("Onset in quarantine")
    );

    if (spec.severe.empty())
        return;

    // Entering the severe stage admits; each way out of it discharges
    const int severe = spec.severe.resolve(nh);
    const int discharge = model.transition_id("Discharged");
    model.react(
        Trigger::entered(severe).of(spec.disease),
        model.transition_id("Admitted")
    );
    model.react(
        Trigger::entered(severe).of(spec.disease),
        [](Agent & p, Model & m) { m.record_hospitalization(p); }
    );
    for (size_t t = 0u; t < nh.get_n_transitions(); ++t)
    {
        const auto & tr = nh.get_transition(static_cast< int >(t));
        if (
            (tr.kind == TransitionKind::infection) ||
            !nh.is_source(static_cast< int >(t), severe)
        )
            continue;
        if (tr.branch_to.empty() && (tr.to == severe))
            continue;
        if (
            std::find(tr.branch_to.begin(), tr.branch_to.end(), severe) !=
                tr.branch_to.end()
        )
            throw std::logic_error(
                "public_health_links(): the transition \"" + tr.name +
                "\" may stay in the severe stage, so leaving it is not a "
                "discharge; give the severe stage only transitions that leave it."
            );
        model.react(
            Trigger::fired(model.transition_id(tr.name, did)), discharge
        );
    }

}

inline void set_public_health(
    Model & model,
    const PublicHealth & spec
)
{
    model.set_statuses(public_health_statuses(model, spec));
    public_health_links(model, spec);
}

#endif
