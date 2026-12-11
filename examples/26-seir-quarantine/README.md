# SEIR with quarantine, isolation and contact tracing

`ModelSEIRQuarantine`, rebuilt from its parts. `seir_quarantine.hpp` has the
whole model in about 60 lines:

- **the disease**: SEIR, whose infected become severe (hospitalized) or recover;
- **the statuses** (`set_public_health()`): Free, Quarantined, Isolated and
  Hospitalized, with the rules that end a quarantine and an isolation, isolate
  an onset in quarantine, and admit and discharge the severe;
- **the intervention** (`InterventionContactTracing`): detects each infected
  agent with probability 1 / "Detection delay" a day, from the day after its
  onset, isolates it if it is willing, and quarantines the susceptible and
  exposed contacts found in the logs of every layer, within "Contact tracing
  window" days, each with probability "Contact tracing probability".

The layers are the user's: here households (a mixing layer) and workplaces (a
small-world network), both traced. The parameters keep the class's names
("Detection delay", "Quarantine period", ...). `main.cpp` runs the model with
and without quarantine and prints how many agents were infected, quarantined
and isolated.

The rebuild gives exactly the histories `ModelSEIRQuarantine` gave (test
`63a`). The docs page `docs/impl/quarantine-models.md` explains each piece.
