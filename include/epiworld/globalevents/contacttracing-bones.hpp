#ifndef EPIWORLD_GLOBALEVENTS_CONTACTTRACING_BONES_HPP
#define EPIWORLD_GLOBALEVENTS_CONTACTTRACING_BONES_HPP

// Standard library headers are included at global scope by epiworld.hpp; this
// file is only ever included from within `namespace epiworld`.
#include "../config.hpp"

/**
 * @brief A stage of a disease, by name or by id (explicit: a name is never
 * taken for an id, nor the reverse).
 * @ingroup globalevents
 */
class StageRef {
public:
    std::string name; ///< The stage's label ("" if given by id)
    int id = -1;      ///< The stage's id (-1 if given by name)

    StageRef() = default;
    StageRef(int stage_id) : id(stage_id) {}
    StageRef(std::string label) : name(std::move(label)) {}
    StageRef(const char * label) : name(label) {}

    /// Whether neither a name nor an id was given.
    bool empty() const { return name.empty() && (id < 0); }

    /// The stage's id in a natural history (throws if there is no such stage).
    int resolve(const NaturalHistory & nh) const;
};

/// Who is quarantined by the case's contacts: the order of the scopes is
/// their priority (see `InterventionContactTracing`).
enum class TraceScope : int { everyone = 0, contacts = 1, group = 2 };

/// From which day a free agent in the detected stage can be detected.
enum class DetectionStart {
    onset_day,      ///< The day it enters the stage
    day_after_onset ///< The day after
};

/// What the days of the contacts' window are counted from.
enum class TraceWindow {
    since_detection, ///< A contact counts if `today - date <= window`
    around_onset     ///< A contact counts if `|onset - date| <= window`
};

/// When an agent's willingness to quarantine is drawn.
enum class WillingnessDraw {
    once_per_run, ///< At the start of the run, for every agent
    per_event     ///< Each time the agent is to be quarantined
};

/// A case: an agent whose detection started contact tracing.
struct ContactTracingCase {
    size_t agent;         ///< The agent's id
    int date_infectious;  ///< The day public health considers it infectious
};

/**
 * @brief Contact tracing, quarantine and isolation: one global event for the
 * loops the quarantine models used to repeat.
 * @ingroup globalevents
 *
 * @details Every day, after the model's transitions, the intervention
 *
 * 1. **detects** cases among the agents (in id order): free agents of the
 *    disease in the detected stage, each with the daily probability
 *    `1 / delay` (`detection_delay()`; negative: never; 0: at once, with no
 *    random draw), from the day of the onset or the day after
 *    (`detection_starts()`); and, as extra triggers, an agent entering a
 *    stage that day (`case_on_entering()`), entering the detected stage while
 *    quarantined (`case_on_onset_in_quarantine()`), or entering it while free
 *    once tracing has started, with a probability
 *    (`case_after_tracing_started()`). A detected free agent is isolated
 *    (fires "Isolated") if isolation is on (`isolation_period()` not
 *    negative) and it is willing (`isolation_willingness()`, drawn once per
 *    run). Each case, in the order it happened, is recorded with the day it
 *    is considered infectious (`infectious_since()`; default: the onset),
 *    for interventions that read it (`get_cases()`);
 * 2. **traces**, case after case, who is found, by the scopes that are on
 *    (each has its own quarantine period, evaluated for the case; a
 *    negative period turns the scope off): the case's group in a mixing layer (`trace_group()`), the case's
 *    contacts in the logs of the traced layers (`trace_contacts()`), and
 *    everyone (`trace_everyone()`). The contacts of a case are drawn in this
 *    order: found with the success probability, then the window, and the
 *    agent's filters come when acting. An agent found by several scopes or
 *    cases has the highest scope (group over contacts over everyone) and,
 *    among the cases that found it by that scope, the longest period;
 * 3. **acts** on each agent found, once: a free agent in one of the
 *    `quarantine_stages()` that is not exempt (`exempt_tools()`,
 *    `exempt_if_protected()`) and willing (`quarantine_willingness()`) is
 *    quarantined (fires "Quarantined", for the period of its scope: see
 *    `quarantine_duration()`); one in the detected stage is isolated if
 *    isolation is on and it is willing.
 *
 * Every number is a `Value`: a number, a model parameter's name (read when
 * used, so it can change between runs), or a function. The model must have
 * statuses with the external transitions "Quarantined" and "Isolated" (see
 * `public_health_statuses()`). Several diseases: detection and tracing follow
 * the intervention's disease only.
 *
 * **Layers.** The intervention turns tracing on, at the start of every run,
 * for the layers it reads (`trace_layers()`; default every layer) when
 * `trace_contacts()` is on.
 *
 * **Random streams.** Willingness is drawn at the end of `Model::reset()`,
 * agent by agent: quarantine, then isolation (a draw only for each willingness
 * given).
 *
 * **Where the state lives.** The intervention is the model's global event, so
 * every copy of a model (and each thread of `run_multiple()`) owns its state.
 * Find it with `get_from()`:
 *
 * @code{.cpp}
 * InterventionContactTracing ct("Flu");
 * ct.detected_stage("Infected")
 *   .detection_delay("Detection delay")
 *   .isolation_period("Isolation period")
 *   .quarantine_stages({"Susceptible", "Exposed"})
 *   .trace_contacts("Quarantine period", "Contact tracing window",
 *       TraceWindow::since_detection, "Contact tracing probability");
 * model.add_globalevent(ct);
 * @endcode
 */
class InterventionContactTracing final : public GlobalEvent {
private:

    std::string disease;

    // Detection
    StageRef detected;
    Value delay;
    DetectionStart start = DetectionStart::day_after_onset;
    bool needs_isolation = false;
    std::vector< StageRef > entering;
    bool onset_in_quarantine = false;
    Value after_started;
    ValueFun infectious_since_fun;

    // Isolation, willingness
    Value isolation;
    Value isolation_will;
    Value quarantine_will;
    WillingnessDraw quarantine_draw = WillingnessDraw::once_per_run;

    // Who is quarantined
    std::vector< StageRef > quarantine_stages_;
    std::vector< std::string > exempt;
    bool exempt_protected = false;

    // The scopes
    std::vector< std::string > layers;
    struct Contacts {
        Value period;
        Value window;
        Value success;
        TraceWindow anchor = TraceWindow::since_detection;
    };
    std::optional< Contacts > contacts;
    std::string group_layer;
    Value group_period;
    Value everyone_period;

    // Resolved at reset
    int did = -1;
    int detected_id = -1;
    std::vector< int > entering_id;
    std::vector< int > quarantine_id;
    int free_status = 0;
    int quarantined_status = 0;
    int tr_quarantined = -1;
    int tr_isolated = -1;
    std::vector< size_t > traced_layers;

    // This run's state
    std::vector< bool > willing_quarantine;
    std::vector< bool > willing_isolation;
    std::vector< int > case_episode;   ///< Episode of the agent's last case (0: none)
    std::vector< int > period;         ///< Days of the quarantine set for the agent (-1: none)
    std::vector< ContactTracingCase > cases;
    bool tracing_started = false;
    std::vector< int > found_scope;    ///< Highest scope that found the agent (-1: none)
    std::vector< int > found_period;   ///< That scope's period, from the case that found it
    std::vector< size_t > found;       ///< Agents found today, in order

    void check(const Model & model) const;
    void isolate_if_on(Agent & agent, Model * model);
    void add_case(Agent & agent, Model * model);
    void find(size_t id, TraceScope scope, int days);
    void trace(const ContactTracingCase & c, Model * model);
    void act(Model * model);
    bool is_exempt(Agent & agent, Model * model) const;

public:

    /**
     * @param disease_name The disease it follows (by name).
     * @param name The event's name (the model finds the intervention by it).
     */
    explicit InterventionContactTracing(
        std::string disease_name,
        std::string name = "Contact tracing"
    );

    /// @name Detection
    ///@{
    /// The stage that is detected, by name or id (required).
    InterventionContactTracing & detected_stage(StageRef stage);
    /// Mean days until a free agent in the detected stage is detected
    /// (negative: never; 0: at once, with no draw).
    InterventionContactTracing & detection_delay(Value days);
    InterventionContactTracing & detection_starts(DetectionStart from);
    /// Detection by the delay needs isolation on (`isolation_period()` not
    /// negative).
    InterventionContactTracing & detection_needs_isolation(bool yes = true);
    /// An agent entering `stage` (that day) is a case, even if its infection
    /// was detected before.
    InterventionContactTracing & case_on_entering(StageRef stage);
    /// An agent entering the detected stage while quarantined is a case.
    InterventionContactTracing & case_on_onset_in_quarantine(bool yes = true);
    /// Once a day has had a case, a free agent entering the detected stage is
    /// a case with this probability (and is isolated, if isolation is on).
    InterventionContactTracing & case_after_tracing_started(Value probability);
    /// The day a case is considered infectious (truncated to a day); default:
    /// the day it entered the detected stage.
    InterventionContactTracing & infectious_since(ValueFun date);
    ///@}

    /// @name Isolation and willingness
    ///@{
    /// Days of isolation of the detected (negative: no isolation). Only
    /// whether it is on matters here: the status's rule counts the days.
    InterventionContactTracing & isolation_period(Value days);
    /// Probability that an agent isolates, drawn once per run (default:
    /// everyone is willing, with no draw).
    InterventionContactTracing & isolation_willingness(Value probability);
    /// Probability that an agent quarantines (default: everyone is willing,
    /// with no draw).
    InterventionContactTracing & quarantine_willingness(
        Value probability,
        WillingnessDraw when = WillingnessDraw::once_per_run
    );
    ///@}

    /// @name Who is quarantined
    ///@{
    /// The stages (of the disease) whose free agents are quarantined when
    /// found; a found agent in the detected stage is isolated instead.
    InterventionContactTracing & quarantine_stages(std::vector< StageRef > stages);
    /// Agents with a tool of one of these names are not quarantined.
    InterventionContactTracing & exempt_tools(std::vector< std::string > names);
    /// Agents with a tool that targets the disease are not quarantined.
    InterventionContactTracing & exempt_if_protected(bool yes = true);
    ///@}

    /// @name The scopes
    ///@{
    /// The layers whose logs are read (default: every layer).
    InterventionContactTracing & trace_layers(std::vector< std::string > names);
    /// The case's contacts in the logs: quarantined for `period` days
    /// (negative: off), each found with probability `success` if within
    /// `window` days (see `TraceWindow`).
    InterventionContactTracing & trace_contacts(
        Value period,
        Value window,
        TraceWindow anchor,
        Value success = Value(1.0)
    );
    /// The case's group in the mixing layer `layer`.
    InterventionContactTracing & trace_group(std::string layer, Value period);
    /// Everyone.
    InterventionContactTracing & trace_everyone(Value period);
    ///@}

    /// Today's cases, in the order they happened (cleared every day; empty
    /// before the first day).
    const std::vector< ContactTracingCase > & get_cases() const { return cases; }

    /// Days of quarantine set for the agent this run (-1: none).
    int get_quarantine_period(size_t agent_id) const { return period.at(agent_id); }

    /// Who is willing to quarantine and to isolate this run (empty: all).
    const std::vector< bool > & get_quarantine_willingness() const
    {
        return willing_quarantine;
    }
    const std::vector< bool > & get_isolation_willingness() const
    {
        return willing_isolation;
    }

    /**
     * @brief The duration of "Quarantine ends": the days set for the agent by
     * the intervention called `event_name` of its model.
     */
    static Duration quarantine_duration(std::string event_name = "Contact tracing");

    /// The intervention of the model called `name` (`nullptr`: none).
    static InterventionContactTracing * get_from(
        Model & model,
        const std::string & name = "Contact tracing"
    );

    void operator()(Model * m, int day) override;
    void prepare(Model * m) override;
    void reset(Model * m) override;
    std::unique_ptr< GlobalEvent > clone_ptr() const override;

};

class PublicHealth;

inline Statuses public_health_statuses(
    const Model & model,
    const PublicHealth & spec
);

inline void public_health_links(
    Model & model,
    const PublicHealth & spec
);

/**
 * @brief What `public_health_statuses()` needs: the disease, the stage of the
 * onset, and the rules that count days.
 * @ingroup globalevents
 *
 * @details The statuses (Free, Quarantined, Isolated, Hospitalized) take their
 * agents out of every layer by default (contact weight 0); change it with
 * `contact_weights()`, e.g. Quarantined at 1 to quarantine from one layer only
 * (with `ContactLayer::exclude_status()`).
 */
class PublicHealth {
private:

    friend Statuses public_health_statuses(const Model &, const PublicHealth &);
    friend void public_health_links(Model &, const PublicHealth &);

    std::string disease;
    StageRef onset;
    Value isolation_days;
    StageRef severe;
    Duration quarantine_days = InterventionContactTracing::quarantine_duration();
    double quarantined = 0.0;
    double isolated = 0.0;
    double hospitalized = 0.0;

public:

    /**
     * @param disease_name The disease (by name).
     * @param onset_stage Its stage whose entry, while quarantined, isolates the
     * agent, and from which the days of isolation count.
     * @param isolation_period Days of isolation from the onset.
     */
    PublicHealth(
        std::string disease_name,
        StageRef onset_stage,
        Value isolation_period
    ) :
        disease(std::move(disease_name)),
        onset(std::move(onset_stage)),
        isolation_days(std::move(isolation_period))
    {}

    /// The stage that needs hospital care: entering it admits the agent (and
    /// records a hospitalization), and leaving it discharges the agent.
    PublicHealth & severe_stage(StageRef stage)
    {
        severe = std::move(stage);
        return *this;
    }

    /// The duration of "Quarantine ends" (default: what the intervention
    /// sets, see `InterventionContactTracing::quarantine_duration()`).
    PublicHealth & quarantine_period(Duration days)
    {
        quarantine_days = std::move(days);
        return *this;
    }

    /// The statuses' contact weights (default 0: out of every layer).
    PublicHealth & contact_weights(
        double quarantined_weight,
        double isolated_weight,
        double hospitalized_weight
    )
    {
        quarantined  = quarantined_weight;
        isolated     = isolated_weight;
        hospitalized = hospitalized_weight;
        return *this;
    }

};

/**
 * @brief The public-health statuses and their rules.
 * @ingroup globalevents
 *
 * @details Free, Quarantined, Isolated and Hospitalized, with the transitions
 * "Quarantined" and "Isolated" (external: the intervention fires them),
 * "Quarantine ends", "Onset in quarantine", "Isolation ends", and, with a
 * severe stage, "Admitted" and "Discharged". The model needs the disease
 * (`Model::add_virus()`) before the call. Add what else the model needs, then
 * `Model::set_statuses()` and `public_health_links()`; or call
 * `set_public_health()` for both.
 */
inline Statuses public_health_statuses(
    const Model & model,
    const PublicHealth & spec
);

/// The reactions that link the disease and the statuses (onset in quarantine
/// isolates; entering the severe stage admits and records a hospitalization;
/// leaving it discharges). Call it after `Model::set_statuses()`.
inline void public_health_links(
    Model & model,
    const PublicHealth & spec
);

/// `public_health_statuses()`, `Model::set_statuses()` and
/// `public_health_links()`.
inline void set_public_health(
    Model & model,
    const PublicHealth & spec
);

#endif
