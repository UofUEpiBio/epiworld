# Quarantine Models from Their Parts

In 1.0, quarantine, isolation and contact tracing are building blocks, not model classes. A model with a public-health response is the disease, the **statuses** (Free, Quarantined, Isolated, Hospitalized), the **layers** (who meets whom) and one **intervention** that detects cases and traces their contacts. `ModelSEIRQuarantine` was the first such model; this page rebuilds it. (The measles quarantine models follow the same way once `ModelMeasles` takes any layers: Phase 7c.)

## The pieces

- **The disease** is a `Virus` with stages and transitions: here SEIR, whose infected become severe or recover (see [Natural History and Statuses](natural-history-and-statuses.md)).
- **The statuses** come from one function, `set_public_health()`, which declares Free, Quarantined, Isolated and Hospitalized with their rules and links them to the disease:
    - "Quarantine ends" after the days the contact-tracing intervention set for the agent;
    - "Isolation ends" a number of days after the onset (entering the onset stage, whatever the stage then);
    - "Onset in quarantine": an agent quarantined when it reaches the onset stage is isolated that day;
    - with a severe stage, entering it admits the agent and records a hospitalization ("Admitted"), and leaving it discharges ("Discharged").

  The statuses take their agents out of every layer (contact weight 0) unless `PublicHealth::contact_weights()` says otherwise. To add transitions of your own, call `public_health_statuses()`, add to the `Statuses` it returns, then `Model::set_statuses()` and `public_health_links()`.
- **The layers** are the user's: networks, mixing by group, or both.
- **The intervention**, `InterventionContactTracing`, is a global event. Every day it detects cases, isolates them, traces who they found, and quarantines (or isolates) those found.

## SEIR with quarantine

The whole model is in `examples/26-seir-quarantine/seir_quarantine.hpp`; the tests use the same header. Without its parameters and documentation:

```cpp
// The disease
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

// The statuses and how they link to the disease
set_public_health(
    model,
    PublicHealth(vname, "Infected", "Isolation period").severe_stage("Severe")
);

// Detection, isolation and contact tracing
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
```

and, with the layers, used as the class was:

```cpp
Model model(10000);
SEIRQuarantine::build(model, "Flu", 0.01, 0.05, 7.0, 0.14, 0.05, 7.0, 3.0, 14, 0.8, 0.5, 7);
model.add_layer(layer::network("work", graph::smallworld(8, 0.05)));
model.run(100, 123);
```

The rebuild gives the histories `ModelSEIRQuarantine` gave, draw for draw (test `63a`, against histories recorded from the class). What the intervention does, in the class's terms:

1. **Detection.** Each free agent in "Infected" is detected with probability 1 / "Detection delay" a day, from the day after its onset (a negative delay never detects; 0 detects at once, with no random draw). A detected agent willing to isolate (a draw once per run) is isolated, if "Isolation period" is not negative.
2. **Tracing.** For each case of the day, in the log of every layer (the intervention turns tracing on, at the start of each run): each contact is found with probability "Contact tracing probability", and counts if it is within "Contact tracing window" days of the detection.
3. **Acting.** Each agent found, once: a free agent in Susceptible or Exposed that is not protected (no tool for the disease) and is willing to quarantine is quarantined for "Quarantine period" days; one in Infected is isolated if it is willing to isolate.

## The options

Every number is a `Value`: a number, the name of a model parameter (read when used, so it can change between runs), or a function of the agent and the model. A scope with a negative quarantine period is off.

| Step | Options |
|---|---|
| Detection | `detected_stage()` (by name or id), `detection_delay()`, `detection_starts()` (`onset_day` or `day_after_onset`), `detection_needs_isolation()`; extra triggers: `case_on_entering(stage)`, `case_on_onset_in_quarantine()`, `case_after_tracing_started(probability)` |
| Isolation | `isolation_period()` (negative: off), `isolation_willingness()` |
| Who is quarantined | `quarantine_stages()`, `exempt_tools()`, `exempt_if_protected()`, `quarantine_willingness(probability, WillingnessDraw)` (once per run, or at each event) |
| Scopes | `trace_contacts(period, window, TraceWindow, success)` in the logs of `trace_layers()` (default every layer); `trace_group(layer, period)`; `trace_everyone(period)`. An agent found by several is quarantined for the period of the highest: group, then contacts, then everyone |
| Output | `get_cases()`: the day's cases in order, each with the day it is considered infectious (`infectious_since()`; default: the onset) |

The order of draws for the contacts scope is fixed: the success draw, then the window, then the agent's filters (so a rebuild keeps the class's random stream). Several diseases: detection and tracing follow the intervention's disease only.

## Quarantine from one layer only

Contact weights and layer exclusions decide who is out, not the intervention. To quarantine from school while households keep running:

```cpp
set_public_health(
    model,
    PublicHealth("Flu", "Infected", "Isolation period")
        .contact_weights(1.0, 0.0, 0.0)  // quarantined: still in the layers
);
school->exclude_status("Quarantined");   // ...but out of school
// tracing only what happens at school
tracing.trace_layers({"school"}).trace_contacts(...);
```

Test `63b` runs this with households and a school, and checks that the quarantined are never in a school contact, keep their household ones, and that tracing the school never finds a parent, who is not at school.

## See Also

- [Quarantine, Isolation, and Contact Tracing](quarantine-isolation-and-contact-tracing.md) — statuses, reactions and the contact logs.
- [Migrating to 1.0](migrating-to-1.0.md) — the removed `ModelSEIRQuarantine`.
- [Contact Layers](contact-layers.md) — the layers and `exclude_status()`.
