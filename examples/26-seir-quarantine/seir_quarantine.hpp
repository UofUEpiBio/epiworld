#ifndef EPIWORLD_EXAMPLES_SEIR_QUARANTINE_HPP
#define EPIWORLD_EXAMPLES_SEIR_QUARANTINE_HPP

#include "../../include/epiworld/epiworld.hpp"

/**
 * @brief The SEIR model with quarantine, isolation and contact tracing that
 * `ModelSEIRQuarantine` was, built from its parts: the disease, the
 * public-health statuses and the contact-tracing intervention.
 *
 * @details Build it into a model of `n` agents and add the layers (of any
 * kind: the intervention traces every layer):
 *
 * @code{.cpp}
 * epiworld::Model model(10000);
 * SEIRQuarantine::build(model, "Flu", 0.01, 0.05, 7.0, 0.14, 0.05, 7.0, 3.0,
 *     14, 0.8, 0.5, 7);
 * model.add_layer(...);
 * model.run(100, 123);
 * @endcode
 *
 * The parameters have the class's names ("Detection delay", "Quarantine
 * period", ...), so they can be changed between runs.
 */
class SEIRQuarantine
{
public:

    // Stages of the disease
    static constexpr int SUSCEPTIBLE = 0;
    static constexpr int EXPOSED     = 1;
    static constexpr int INFECTED    = 2;
    static constexpr int SEVERE      = 3;
    static constexpr int RECOVERED   = 4;

    // Statuses
    static constexpr int FREE         = 0;
    static constexpr int QUARANTINED  = 1;
    static constexpr int ISOLATED     = 2;
    static constexpr int HOSPITALIZED = 3;

    /**
     * @param model A model of `n` agents, without anything else.
     * @param vname Name of the virus.
     * @param prevalence Initial share of infected (exposed) agents.
     * @param transmission_prob Probability of transmission per contact.
     * @param latent_period Mean latent period (days; geometric).
     * @param recovery_rate Daily probability of recovery while infected.
     * @param hospitalization_rate Daily probability of becoming severe.
     * @param hospitalization_period Mean days severe (in hospital).
     * @param detection_delay Mean days until an infected agent is detected
     * (negative: never; 0: at once).
     * @param quarantine_period Days of quarantine (negative: no quarantine).
     * @param quarantine_willingness Share of agents willing to quarantine.
     * @param isolation_willingness Share of agents willing to isolate.
     * @param isolation_period Days of isolation from the onset (negative: no
     * isolation).
     * @param contact_tracing_prob Probability that a contact is traced.
     * @param contact_tracing_window Days back the contacts are traced.
     */
    static void build(
        epiworld::Model & model,
        const std::string & vname,
        epiworld_double prevalence,
        epiworld_double transmission_prob,
        epiworld_double latent_period,
        epiworld_double recovery_rate,
        epiworld_double hospitalization_rate,
        epiworld_double hospitalization_period,
        epiworld_double detection_delay,
        epiworld_fast_int quarantine_period,
        epiworld_double quarantine_willingness,
        epiworld_double isolation_willingness,
        epiworld_fast_int isolation_period,
        epiworld_double contact_tracing_prob = 1.0,
        epiworld_fast_uint contact_tracing_window = 4u
    )
    {

        using namespace epiworld;

        model.add_param(transmission_prob, "Transmission probability");
        model.add_param(recovery_rate, "Recovery rate");
        model.add_param(latent_period, "Latent period");
        model.add_param(hospitalization_rate, "Hospitalization rate");
        model.add_param(hospitalization_period, "Hospitalization period");
        model.add_param(detection_delay, "Detection delay");
        model.add_param(quarantine_period, "Quarantine period");
        model.add_param(quarantine_willingness, "Quarantine willingness");
        model.add_param(isolation_willingness, "Isolation willingness");
        model.add_param(isolation_period, "Isolation period");
        model.add_param(contact_tracing_prob, "Contact tracing probability");
        model.add_param(contact_tracing_window, "Contact tracing window");

        // The disease: SEIR, whose infected become severe (hospitalized) or
        // recover
        Virus virus(vname);
        virus.add_stage("Susceptible");
        virus.add_stage("Exposed", stage::carrier);
        virus.add_stage("Infected", stage::infectious);
        virus.add_stage("Severe", stage::carrier);
        virus.add_stage("Recovered");
        virus.infection(SUSCEPTIBLE, EXPOSED, "Transmission probability");
        virus.after(EXPOSED, INFECTED, Duration::geometric("Latent period"));
        virus.rate(INFECTED, RECOVERED, "Recovery rate").effect(Effect::recovery);
        virus.rate(INFECTED, SEVERE, "Hospitalization rate");
        virus.rate(SEVERE, RECOVERED, Value::inverse("Hospitalization period"));
        model.add_virus(virus, assign::share(prevalence));

        // Where agents are, and how it links to the disease
        set_public_health(
            model,
            PublicHealth(vname, "Infected", "Isolation period")
                .severe_stage("Severe")
        );

        // Detection of the infected, isolation, and tracing of their contacts
        InterventionContactTracing tracing(vname);
        tracing
            .detected_stage("Infected")
            .detection_delay("Detection delay")
            .isolation_period("Isolation period")
            .isolation_willingness("Isolation willingness")
            .quarantine_willingness("Quarantine willingness")
            .quarantine_stages({"Susceptible", "Exposed"})
            .exempt_if_protected()
            .trace_contacts(
                "Quarantine period",
                "Contact tracing window",
                TraceWindow::since_detection,
                "Contact tracing probability"
            );
        model.add_globalevent(tracing);

        model.set_name("SEIR with Quarantine");

    }

};

#endif
