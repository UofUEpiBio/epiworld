# Implementation Documentation

This module contains information about the implementation of epiworld, and how
you can extend it with your own modules and code.

## Architecture and Design

- [Library Architecture](library-architecture.md) — modular structure of the `Agent` and `Model` classes, the "bones and meat" pattern, and file organization.
- [Performance Optimization](performance-optimization.md) — profiling, memory layout, inlining, and OpenMP parallelization.
- [Queueing System](queueing-system.md) — the `Queue` class that selectively activates agents for efficient per-step processing.

## Extending Epiworld

- [Extending the Library](extending-the-library.md) — custom agent behaviors, network rewiring, global events, and data collection strategies.
- [Extending the Library with Models](extending-the-library-with-models.md) — declaring a natural history (stages, transitions, statuses, reactions) and building models on it.
- [Natural History and Statuses](natural-history-and-statuses.md) — the kinds of transitions (rate, after, external, infection), how they are evaluated and compete, durations, statuses.

## Models and Simulation

- [Core Simulation Models](core-simulation-models.md) — pre-built models (SIS, SIR, SEIR, quarantine, and more) and their diagrams.
- [Mixing by Group](mixing-and-entity-distribution.md) — contact matrices, groupings, and mixing within groups.
- [Sampling Contacts](sampling-contacts.md) — binomial contact sampling optimization in mixing models.
- [Contact Layers](contact-layers.md) — where contacts come from: networks, mixing by group, layers of your own, and how they combine.
- [Migrating to 1.0](migrating-to-1.0.md) — the changes from epiworld 0.x, with the old code next to the new.
- [Math Functions](math-functions.md) — `epiworld::math`: `log1m()` (the hazard of an exposure, computed by epiworld itself), the logistic and logit, geometric skipping, and the distributions.
- [Combining Exposures](combining-exposures.md) — independent exposures (1.0.0) versus the roulette of 0.x when an agent has several infectious contacts.
- [Push and Pull Transmission](transmission-sampling.md) — why pushing infection hazards from infectious agents gives the same outcomes as susceptibles pulling from their neighbors, and how `epiworld` picks the cheaper of the two at each step.
- [Quarantine, Isolation, and Contact Tracing](quarantine-isolation-and-contact-tracing.md) — statuses, reactions and the layers' contact logs.
- [Quarantine Models from Their Parts](quarantine-models.md) — the contact-tracing intervention, the public-health statuses, and SEIR with quarantine rebuilt.
- [Virus and Tool Distribution Functions](virus-and-tool-distribution.md) — placing viruses, tools, initial stages and groups with `assign`.

## Data and Analysis

- [Data Collection and Analysis](data-collection-and-analysis.md) — the `DataBase` class, recording during simulations, exporting data, and basic analysis.
- [Generation Interval and Reproductive Number Calculation](generation-interval-and-reproductive-number.md) — computing generation intervals and reproductive numbers.

## Simulation Execution

- [Reproducibility and `run_multiple`](reproducibility-and-run-multiple.md) — single and multiple simulation runs, seeding, and parallel execution.
- [Random Number Generation and Statistical Functions](random-number-generation.md) — RNG utilities, statistical distributions, and the LFMCMC module.
- [Events and Multi-Event Handling](events-and-multi-event-handling.md) — how the day's changes are queued and applied.
