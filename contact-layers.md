# Contact layers: combining networks and mixing in one model

**Status:** Phases 0-2 and 3a done (#315-#319). Where things stand, and what
to do next, is in **Section 11 (Runbook)** -- an agent resuming this work
starts there. Written 2026-10-08; revised 2026-10-19 after the design review
(layers replace the in-`Agent` network and entities; per-layer queues; layer
weights and virus targets; release as 1.0.0 on `v1-layers`), and again the same
day (no compatibility shims; model parameters are the single source of truth
for scalars). Revised 2026-10-21 before Phase 2 (models create no layers;
population in the constructor; networks come from generators; rewiring in the
layer), and after 3a (wrappers follow each merged phase; runbook). Revised
2026-10-22: no `Affiliation` kind -- `layer::Mixing` also describes contacts
within groups only (5.1, 5.2, D9). Revised 2026-10-23: within groups, a
contact probability per pair (`q = 1`: cliques, no ties stored); one sampler
drawing distinct contacts for both forms; tracing within groups by a history
of moves and absences (D9, D11). Revised 2026-10-28: epiworld-benchmark
tracks the work with a 1.0.0 engine, rerun at every merged phase (Sections 6,
8, 11.7). Appendix A (2026-10-30) records the idea of quarantine, isolation
and tracing as layer-targeted interventions; reconciled with Phase 7 on
2026-11-17, when its last three questions were settled too.
**Goal:** let a single model draw transmission from several contact sources at
once -- e.g., mixing within households, a workplace network, and mixing in
public spaces -- each with its own structure, weight, and participation rules.

---

## 1. Motivation

Today a model transmits through exactly one mechanism:

- **Network models** (`ModelSIR`, `ModelSEIR`, ...): a single network stored in
  `Agent::neighbors`. Susceptibles pull from their neighbors
  (`default_update_susceptible`, `sampler::make_update_susceptible()`) or
  receive pushed infection odds (`include/epiworld/model-meat-transmission.hpp`).
- **Mixing models** (`ModelSIRMixing`, `ModelSEIRMixing`,
  `ModelSEIRMixingQuarantine`, the measles mixing models): a contact matrix
  across entities, sampled by `sampler::Mixing`
  (`include/epiworld/sampler-mixing.hpp`) or `SamplerMixing`
  (`include/measles/samplermixing.hpp`) inside a model-specific susceptible
  update function, with queuing off.

Realistic populations mix in several settings at once. An agent with the flu
who isolates stops going to work, school, and public places, but keeps
contacting their household. Neither engine can express that today.

Some settings also have **recurring** contacts that are neither a fixed network
nor fresh random mixing. A commuter who takes the 7:40 train meets largely the
same people every weekday because they share a schedule ("familiar
strangers"). Redrawing contacts every step misses that recurrence; a fixed
network overstates it.

### Limitations of the current code this plan removes

| Limitation | Where |
|---|---|
| One network per model; it lives inside `Agent` | `agent-bones.hpp` (`neighbors`, `neighbor_pos`, `n_neighbors`) |
| Mixing groups agents by their **first** entity only | `sampler-mixing.hpp:171,190,210` |
| A contact matrix is dense (`groups x groups`), so it cannot describe 100k households | `contactmatrix-bones.hpp` |
| Network and mixing cannot be combined | separate susceptible update functions |
| Participation is all-or-nothing by state, per model (e.g., "available states"); the measles sampler hard-codes one reduced-contact state; no per-layer control | `sampler-mixing.hpp`, `measles/samplermixing.hpp` |
| Transmission records do not say *where* (which setting) an infection happened | `DataBase::record_transmission(i, j, virus, date)` |
| Contact structure cannot change on a schedule (weekdays, shifts) or keep cohorts that persist across days | -- |

---

## 2. What other ABMs do

| Framework | Structure | Combination rule | Per-setting control |
|---|---|---|---|
| **Starsim** | `Network` and `MixingPool` are both `Route`s; any number of each. | Each route draws per edge independently; `finalize_infections()` keeps the first infection of each agent. | `beta` per disease per route (`{'mf': [0.25, 0.15]}`). `MixingPool` exposes agents to the *average* source, so it records no infector. |
| **Covasim** (from memory) | Named layers (`h`, `s`, `w`, `c`), each an edge list; community layer resampled daily. | Per-edge draws, deduplicated. | `beta_layer`, `iso_factor`, `quar_factor` per layer; `change_beta(layers=...)`, `clip_edges(...)`. |
| **OpenABM-Covid19** | Household (complete graphs, daily), workplace (Watts-Strogatz, 50% of ties sampled daily), random (redrawn daily, neg-binomial degree). | Hazard-based. | Network-type factor `B_n`; quarantine stops workplace and cuts random contacts; lockdown cuts work/random by 80% and raises household. |
| **EpiModel** | `multilayer` networks. | Infection modules loop over layers (`discord_edgelist(dat, at, network = k)`). | Per-layer formation models. |
| **FRED / JUNE / FluTE** (from memory) | Places/venues (household, school, workplace, neighborhood); no explicit edges. | Hazard summed over places. | Per-venue contact matrices (JUNE). |
| **seirsplus** (from memory) | One network plus a global-mixing probability `p`. | -- | -- |

Common pattern: **a named list of contact layers, each with its own intensity,
interventions that target layers by name, and infections attributed to a
layer.**

Note on Starsim/Covasim: their per-edge draws already include the source's
relative infectiousness, so P(infection) = 1 - prod(1 - p_j) is right. The weak
spot is attribution: when two contacts succeed in the same step, the first one
in route/edge order is recorded as the infector, regardless of who was more
infectious. epiworld picks the infector in proportion to each contact's weight
(odds today), which is better and should stay.

### Mobility and recurring contacts (transit)

How often you meet *the same* people again is a property of its own, separate
from how many contacts you have. Models place that recurrence at four levels:

| Recurrence | Examples | Mechanism |
|---|---|---|
| **Same individuals** (same seatmate daily) | OpenABM workplace; Covasim/Starsim static or long-lived edges; EpiModel | Fixed ties, a subset active each day (OpenABM: 50%). EpiModel and Starsim's `DynamicNetwork` make edge **duration** a parameter. |
| **Same cohort** (the 7:40 bus crowd) | Activity-based models such as MATSim-EpiSim (Mueller, Nagel) | Contacts are found among people sharing a vehicle or facility at the same time, from a transport simulation; schedules create the recurrence. |
| **Same pool** (riders from your station) | **JUNE** (checked in the source) | Commuters are assigned to a station; at each commute time slot they get a **random** vehicle at that station (`Station.get_commute_subgroup()` -> `randint`). Recurrence only at the station level. |
| **None** | Starsim `MixingPool`, Covasim community layer, epiworld `Mixing` | Contacts redrawn every step. |

Empirically, bus smart-card data (Sun et al. 2013, Singapore) show repeated
encounters that follow reproducible schedules ("familiar strangers"), but
which connect into one large, loose small-world network rather than isolated
cliques.

A mixing layer gets the contact *rate* and the group-level pattern right but
not the recurrence. Without recurrence a model overstates spread (an infectious
rider keeps meeting the same, increasingly infected or immune people;
fresh contacts do not saturate), smooths away cohort clustering, and makes
cohort-level tracing or quarantine meaningless. Mixing is adequate only where
turnover is high relative to contacts.

---

## 3. Settled decisions

1. **Layers are first-class objects of the model.** A layer is network-type or
   mixing-type (Section 5.1). There is **no network
   inside `Agent` and no implicit baseline network**: a model may have any
   number of layers of any kind, or none (no transmission). Models create no
   layers: the user adds the ones the model needs, and the default susceptible
   update draws from every layer the model has.
2. **Each layer owns a sampler** that answers "whom did agent `i` contact this
   step?". A network layer returns the agent's ties; a mixing layer samples
   from the population and returns the same kind of list -- as if it were a
   random graph (a stochastic block model) redrawn every step, of which only the
   edges touching infectious agents are ever realized.
3. **Layers own their groupings and replace entities.** A school layer is the
   school; an age-group mixing layer is the age groups. Entities exist today to
   give mixing models "common places"; once layers do that, entities have no
   job left in the core and are removed in 1.0.0 (by the end of Phase 3, D6).
4. **One draw per susceptible, one source of infection.** Contacts from all
   layers go into a single accumulator, and one draw decides whether the agent
   is infected and by whom (roulette across layers). Layers are independent
   sources; the single draw only enforces "one infector".
5. **Repeated contacts are repeated exposures.** The same pair appearing twice
   (twice in a layer, or once in each of two layers) counts twice. That is
   intended: they see each other more often.
6. **Layer weight (intensity).** Each layer has a scalar weight that encodes how
   much time a contact in it represents (family > transit), so no weighted
   graphs are needed. It multiplies the exposure of every contact in the layer.
   A weight is also what calibration targets.
7. **Viruses can be restricted to layers**, the same way tools target viruses
   (`Tool::add_target()`, bitmask, default "all"): an STI acts only on the
   sexual-contact layer. A layer skips viruses it does not carry.
8. **One queue per layer.** Each layer that supports it keeps its own queue
   (infectious-contact counts over its own structure), so a susceptible samples
   only the layers where it is exposed. A mixing layer that cannot queue does
   not disable the queue of the others.
9. **Contact tracing is per layer, opt-in, and recorded after sampling.** The
   contact log belongs to the layer (`layer.enable_tracing(max_contacts)`), so
   it resets, clones and runs in parallel with the layer, and the model keeps
   no tracer of its own (`use_contact_tracing`, `get_contact_tracing()` go, per
   point 18). Every layer's pull or push path reports each contact with an
   infectious agent to the layer's own log, tagged with the layer, so tracing
   needs no layer-specific logic and a layer that is not traced pays nothing.
   Layers differ in what tracing can mean (a school is traced by membership, a
   random mixing layer by what was sampled), so each has its own capacity and
   the models read each layer's success rate and window from model parameters
   (point 17); one layer's contacts never push another's out of a shared
   budget. It will change the random stream of a run when on; that is
   accepted. See D11 for the interface.
10. **Transmissions record their layer** (`layer` column; -1 for seeded or
    non-contact infections). This is a breaking change to outputs.
11. **Dirty-flag reset.** Every edit to a layer (add/remove a tie, move an agent
    between groups or venues) goes through the layer API. Whether it is
    permanent depends only on *when* it is made, not on an argument: an edit
    during a run marks the layer dirty, and `reset()` restores only dirty
    layers from their baseline; an edit between runs becomes the new baseline
    (`Model::run()` tells its layers when it runs). This also replaces copying
    the whole agent backup (ties included) on every replicate. Layers are never
    closed to edits. A network layer's baseline is its generator (point 20): a
    fixed graph is restored if dirty, and a random graph is simply redrawn, so
    edits to it last until the next draw.
12. **Recurrence is a first-class property of a layer.** Between a fixed network
    and mixing across groups sits *within-group* mixing (Section 5.2): contacts
    drawn fresh every step, but only among the members of an agent's group (a
    household, a classroom, a bus trip), so the same cohort recurs; groups can
    persist or change (persistence `q`, Phase 4).
13. **Layers can change over time**: schedules (weekdays), membership changes.
    All changes take effect at the end of a step (like state changes).
14. **A contact matrix's rate does not shrink when people leave a layer.** If
    classmates are quarantined, the remaining children keep contacting other
    children at the same rate. The denominator policy lives in one function so
    that this can be revisited (D2). Within groups the parameter is per pair
    instead (D9): the members still present keep meeting each other with the
    same probability, so their number of contacts falls with the group.
15. **Versioning: this is epiworld 1.0.0**, with breaking changes allowed
    (layer column in outputs, contact-matrix accessors move to the layer, entities removed).
    Work happens on an integration branch, `v1-layers` (Section 6).
16. **Combination rule.** Refactor phases keep today's roulette so existing
    results must stay identical; a dedicated step (Phase 6) switches the rule
    to independent exposures (D1) and updates expected results.
17. **Model parameters are the single source of truth for scalars.** A layer
    never stores its own copy of a number a user may calibrate or change: its
    weight, a persistence `q`, a reduced-contact factor are named model
    parameters, which the layer reads
    with a `ParamRef` (the same way `Virus::set_prob_infecting("name")` works).
    So calibration (LFMCMC), `set_param()` and global events reach layers with
    no layer-specific code, and parameters keep their usual semantics (they are
    not part of the layer's baseline or dirty flag). What is structure, not a
    scalar, stays in the layer: contact matrices and per-group contact
    probabilities, ties, groupings. Structure is edited with the layer's setters
    (`set_contact_matrix()`, `set_contact_prob()`, `set_group()`, `add_edge()`, ...)
    under the dirty-flag rules (point 11): between runs an edit is the new
    baseline (so ABC or LFMCMC can reuse one model), during a run it lasts for
    that run. The layer's weight, a model parameter, scales all of a layer's
    contacts, so one overall level is calibrated like any parameter.
    A layer may still default a parameter it needs (adding it to the model when
    absent), the way models add theirs in their constructors. The line between
    the two: a single number the layer reads **every step** (weight, `q`, a
    reduced-contact factor, rewiring rate) is a model parameter; values per
    group or per tie, and what is used **once per draw** (the arguments of a
    graph generator), are structure, like a contact matrix. A
    generator that should follow a parameter reads it itself (it receives the
    model).
18. **No compatibility shims.** The 1.0.0 API lives where the data lives: the
    model does not forward layer methods (no `model.set_contact_matrix()`; it
    is `model.get_layer_as<layer::Mixing<>>("mixing").set_contact_matrix()`),
    and agents do not forward network methods (D3). The bindings follow the
    same rule and follow the core: each wrapper has its own `v1-layers`
    branch, which ports each phase after it merges (Section 6). An API the
    core removes becomes a defunct stub in the wrappers (it errors and names
    the replacement), never a working alias.
19. **The population is given to the model's constructor**, and that is the only
    way to set it (`Model<> m(n)`, `ModelSIR<> m("flu", n, ...)`). Nothing
    about the population mentions networks: `agents_empty_graph()`,
    `agents_smallworld()`, `agents_from_edgelist()` and `agents_from_adjlist()`
    are removed. A different size is a new model.
20. **Networks come from generators.** A `layer::Network` holds a generator, a
    function that receives the model and returns a graph (an `AdjList`:
    each vertex's ties as compressed rows, built from an edge list by a
    counting sort, #339), and calls it at every reset, so every run and
    replicate draws a new network from its own seed. Generators live outside
    the layer (`graph::smallworld(k, p)`, wrappers of the `rgraph_*`
    functions), so adding one is writing a function. A fixed network is built
    from a graph instead (`layer::network(name, adjlist)`), read from a file or
    drawn once; it is restored at reset if dirty, from a copy taken before
    its first edit (a network never edited is held once). Rewiring follows the same pattern: the layer holds a
    rewiring function called at the end of each step (degree-preserving
    rewiring is the first; an ERGM-style rewirer can be another), reading its
    rate from a model parameter (point 17).
21. **Layers are shared pointers.** A layer is created by its factory
    (`layer::network()`, `layer::mixing()`; the constructors are protected) or,
    for a user-defined layer type, by `std::make_shared`, and
    `model.add_layer(ptr)` shares it: the caller's pointer and the model's are
    the same layer, so an edit through either is an edit of the model, and
    nothing is copied. Three rules keep that safe: a layer belongs to one
    model at most (`add_layer()` throws otherwise; add a copy); a model
    detaches its layers when it is destroyed or assigned to, so a pointer that
    outlives the model is a detached layer, not a dangling one; and a copy of
    the model (`run_multiple()`) clones its layers, so outside pointers stay
    with the original. The bindings hold the same pointer (pybind11's
    `shared_ptr` holder, an R external pointer to it), so an R or Python layer
    object is the model's layer.

---

## 4. Open decisions

### D1. Combination rule: roulette (odds) or independent exposures (hazard)

Both pool the contacts of all layers into one accumulator and pick at most one
infector; they differ in P(infection). Today `roulette()`
(`include/epiworld/misc.hpp`) treats exposures as independent Bernoullis
**conditioned on at most one success**:

    P(no infection) = 1 / (1 + R),  R = sum_j r_j,  r_j = p_j / (1 - p_j)
    P(infected by j) = r_j / (1 + R)

The alternative keeps a single infector but drops the conditioning (independent
exposures, competing risks):

    lambda_j = -log(1 - p_j)
    P(no infection) = exp(-sum_j lambda_j) = prod_j (1 - p_j)
    P(infected by j) = (lambda_j / sum lambda) * (1 - exp(-sum lambda))

Both are additive (sum of odds or sum of hazards), so composing layers, the
reservoir sampling of the infector, and push all work the same way with
either. They agree for one infectious contact and diverge as contacts pile up,
which is exactly what stacking layers does:

| Infectious contacts | Roulette | Independent |
|---|---|---|
| 1 x p=0.5 | 0.500 | 0.500 |
| 2 x p=0.5 | 0.667 | 0.750 |
| 3 x p=0.3 (household) | 0.563 | 0.657 |
| 10 x p=0.1 | 0.526 | 0.651 |

Independent layers imply independent exposures: with roulette, adding layers
saturates P(infection) (it is `R / (1 + R)`), so household secondary attack
rates are biased downward. A layer weight `s_L` multiplies the hazard
(`lambda_j * s_L`, i.e. "time in contact"), which also allows `s_L > 1`; under
roulette it would scale odds, which has no clean interpretation.

Cost, per (susceptible, infectious contact) pair, microbenchmark (CPU time,
4M values, 20 interleaved rounds, host clang -O2): odds 0.75 ns, hazard
(`log1p`) 4.68 ns, product 2.13 ns. Plus one `exp` per agent with any
infectious contact. These pairs already pay for tool reduction calls,
`get_prob_infecting()`, a uniform draw, and usually a cache miss, so the
difference is probably a few percent at most -- **to be confirmed on real
models** (Phase 0).

Recommendation: roulette during the refactor phases (identical results are the
safety net), then switch to independent exposures in Phase 6 as the only rule
(1.0.0 allows result changes). Keep a flag only if Phase 0 shows a cost that
matters. Add an end-to-end test against the analytic P(infection).

### D2. Participation: leaky isolation and exclusion

Wanted: an agent can be fully out of a layer (quarantine) or only partly out
("leaky" isolation: 90% of work time gone). Options:

- **(a) Exclusion flag + layer-targeted tools (recommended).** A per-agent,
  per-layer on/off flag (bitset) removes the agent from the layer's pools in
  both directions. Partial reduction reuses the tool machinery: a tool
  (`transmission_reduction` / `susceptibility_reduction`) gets *layer targets*,
  exactly like virus targets, so "isolation reduces work and school contacts by
  90%" is a tool that targets those layers. Lifetimes, distribution
  (`distribute_tool_to_set`), and stacking already exist; layers without
  targeted tools pay nothing. Drawback: the reduction thins the agent's
  exposure, it does not change who they meet.
- **(b) A per-agent, per-layer float weight.** More direct, one load and a
  multiply per infectious contact, but 4 bytes x agents x layers (16 MB at 1M
  agents and 4 layers) unless stored sparsely (only agents off the default 1.0),
  and a second place to express what tools already express.

**Revised 2026-11-17 (Phase 4a):** the exclusion is by status, per layer
(`exclude_status()`), not a per-agent flag: since NH-4, quarantine and
isolation are statuses, so the status says who is out, and the layers say
which statuses they exclude. The layer-targeted tools of (a) stay, for
partial participation (4b).

Contact rate when agents leave (settled, point 14): a contact matrix's rate
stays constant, so a mixing layer divides by the number of agents *present*,
not the original count (within groups, the probability per pair stays
constant instead, D9). For network layers the contacts with an excluded agent are simply lost
(the usual ABM behavior, e.g. Covasim's `clip_edges`, from memory). The
denominator is computed in one function so that frequency-dependent
alternatives can be added later.

### D3. Network convenience API (settled 2026-10-19)

With no network in `Agent`, `Agent::get_neighbors()`, `neighbors_view()`,
`Model::add_edge()`, `rm_edge()`, `has_edge()`, `agents_from_edgelist()`,
`agents_from_adjlist()`, `agents_smallworld()`, `rewire()`,
`write_edgelist()` become methods of `layer::Network` or generators (point 20),
and nothing else. No one-argument shorthand for "the only network layer"
(point 18).

### D4. Mixing layers and the queue

A public-space mixing layer connects every group, so its queue would be
"everyone" after the first case. Per-layer queues (point 8) mean it does not
disable the others, but pulling it for every susceptible each step is O(S).
The efficient route is push for mixing layers (Phase 5). Until then a mixing
layer is pulled for every susceptible, as today.

### D5. Directed networks

Today `directed` is model-wide and forces pull. Recommendation: per network
layer; a model pulls if any layer is directed.

### D6. Entities removal (settled 2026-10-19: remove, by the end of Phase 3)

Entities are removed, not kept as a parallel concept: every use moves to a
layer (entity-level tools and events, `Bubbles`, the measles school and mixing
models, #311). Distribution helpers become layer-membership builders; the
random ones keep today's behavior of redrawing at every `reset()` (3d-1:
grouping generators, `grouping::random()`). That removed the one shim left
from Phase 1, `layer::Mixing` building its grouping from the first entity.
The audit is now only a checklist of call sites, done at the start of the
removal.

### D7. Layer targets on tools: mask or list

Reuse the 63-bit mask of `Tool::add_target` (so at most 63 layers/viruses) or a
dynamic bitset. Recommendation: mask, same limits and wording as virus targets.

### D8. Persistence model for group memberships

Section 5.2 proposes "usual group with probability `q`, otherwise a random group
in the same pool", with `q` per layer. Alternatives: `q` per agent (strict vs
irregular commuters), or a user-supplied assignment function
`group(agent, step)` for data-driven schedules. Recommendation: per-layer `q`
plus an optional per-agent override, and the assignment function as the
general escape hatch.

### D9. Within-group contacts (settled 2026-10-22, revised 2026-10-23)

There is no separate affiliation layer: `layer::Mixing` describes contacts
either with a contact matrix (across groups) or with a **contact probability
per pair** `q` (within groups only): each member meets each other member of
its group with probability `q[g]` per day, whatever the size of the group (a
household of 3 meets `2q` people a day, one of 10 meets `9q`; each pair the
same). The probabilities are structure (point 17): a vector, or one number for
every group; bus trips and subway cars in one transit layer simply have
different `q`. `set_contact_prob()` edits them like `set_contact_matrix()`
edits a matrix.

- **Cliques without ties.** `q = 1` is "everyone meets everyone, every day":
  a household as a clique, stored as one group id per agent instead of
  `k(k - 1)` adjacency entries. There is no clique mode or sentinel; a clique
  is the top of the range.
- **Frequency vs intensity.** `q` is how often a pair meets; how much a
  contact transmits is the layer weight (a model parameter that scales the
  odds). `q` in `[0, 1]` is identifiable in calibration (a rate would
  saturate at the group size).
- **Absent members.** An unavailable member is simply not met; the others
  keep the same `q` (unlike a matrix, point 14).
- **One sampler.** Both forms meet each infectious member of a group
  independently with a probability `p` per pair: a binomial number of
  *distinct* members (a partial shuffle of the group's infectious pool; `p = 1`
  takes all of them, with no draws). Within groups `p = q[g]`; with a matrix
  `p = min(1, c(g, h) / others(h))`, `others(h)` being the available agents of
  `h` other than the agent itself. So a diagonal matrix with
  `c(g, g) = q * others(g)` is the same run as `q`. Drawing distinct contacts
  replaced the draws with replacement in 3b, which changed the results of
  matrix layers (the mixing models) then rather than in Phase 6.

### D10. Where schedules live

Either in the layer (`update()` reads a calendar: active days, per-agent
schedules) or in global events that set layer weights and flags. Layers own
routine schedules; global events own one-off interventions (closing schools).
Recommendation: both, with that split.

### D11. Contact tracing by layer

Settled (point 9): the log is owned by the layer, opt-in, with its own
capacity. Open:

- **Rows allocated lazily.** Today's `ContactTracing` is dense, `n_agents x
  max_contacts` slots of 16 bytes (about 320 MB at 1M agents and 20 slots, from
  the class description). A log per traced layer multiplies that. The log is
  keyed by the infectious agent, so rows can be allocated when an agent first
  appears as a source; narrower integer types are the other lever. Measure
  before choosing (memory and the cost of the lookup).
- **Structural tracing (settled 2026-10-23).** Within groups, tracing needs
  no contact log: the layer keeps a **history** of who was in which group, and
  who was absent, on which days, and tracing asks it "who shared a group with
  X, present, between days `d1` and `d2`" (`groupmates_of(agent, d1, d2)`:
  each contact with the days shared, so also the last one). With `q = 1` that
  is exactly who X met; with `q < 1` it is who X could have met, which is what
  "notify the household / class" means. The measles "high risk" branch
  (shares an entity with the case) becomes that query.
  - *What is stored.* Per agent, its spells: `(from day, group)`, appended when
    a move takes effect (end of step, so days are exact; only the step's net
    change is kept), and `(from day, absent / present)` when it enters or
    leaves an unavailable state or is isolated (Phase 4). Per group, who joined
    or left, and when. Agents that never move or leave cost nothing; leaving
    the layer (`NO_GROUP`) is a move like any other. It resets with the layer.
  - *Query.* The agent's spells in the window give `(group, days)`; for each,
    the candidates are the group's current members plus those who left it
    since, filtered by their own spells. Cost: the group sizes plus the moves
    in the window.
  - *Consequence.* Groups need not be immutable: a household move, a bubble
    entered and left, a return home are all traced.

  A network's current ties are not the contacts someone had last week, and
  `ModelSEIRNetworkQuarantine` traces from the log, so for networks the log
  stays the tool; the sampled-contact log stays opt-in for any layer
  (point 9).
  - *Log or history on a traced within-group layer (open, for 3d).* In 3c-2,
    `enable_tracing()` turns on both. Leaning (2026-10-28, favoring speed):
    a traced within-group layer keeps the history only, and its consumers
    use `groupmates_of()`. The log writes in the sampling loop at every
    contact; the history writes only at moves and absences. The cost is the
    meaning with `q < 1` ("could have met", not "met"), which changes
    `ModelSEIRQuarantine` runs with household layers. Measure the log's cost
    in 3d before switching.
- **Meaning of a contact.** The log holds sampled contacts with infectious
  agents. When the combination rule moves to independent exposures (D1,
  Phase 6) the recorder hooks into the individual exposure events so the meaning
  stays the same.
- **A shared tracing policy.** The consumers (`ModelSEIRMixingQuarantine`,
  `ModelSEIRNetworkQuarantine`, the measles mixing models, the PEP
  intervention) repeat one loop: cap at the tracking limit, draw a success per
  contact, apply a date window, filter by state. The order of the success draw
  relative to the other checks differs between them and sets the random stream,
  so a helper can share the iteration but not the draw. Extract a policy object
  (layers to read, per-layer success and window, action) only after the Phase 3
  port shows what is common; "tracing at school and in the community" in one
  model is the first real second user. Phase 7b extracts it: one
  contact-tracing intervention in the core, with its scopes and options
  (Section 6).
- **Per-layer actions** (quarantine from school only, keep household) need the
  per-layer participation of D2. Tracing with per-layer success rates works
  without it; D2 widens what the traced agents can be made to do.

---

## 5. Design

### 5.1 Layer kinds

| Kind | Describes | Storage | Example |
|---|---|---|---|
| `layer::Network` | explicit ties | per-agent tie lists (as today) | workplace, sexual partners |
| `layer::Mixing` | contacts drawn fresh each step, by group: across groups (a contact matrix) or within groups only (a contact probability per pair) | group id per agent + a `G x G` matrix, or `G` probabilities | age groups in public spaces (matrix); households (`q = 1`), classrooms, transit trips (`q < 1`) |

One class, two ways to give the contacts, one sampler: for an agent in group
`i`, each infectious member of group `g` is met with a probability `p` per
pair (a binomial number of distinct members, D9), with `p = min(1, c(i, g) /
others(g))` over every `g` with a matrix and `p = q[i]` over `g = i` only
within groups. A matrix suits a few groups that meet each other; it
cannot hold 100k households, and its sampler walks the whole row. Contact
probabilities suit many small groups: no matrix is stored, sampling costs only the agent's own
group, cohorts recur (Section 5.2), and since an infectious agent reaches only
its own group, the layer supports the queue (5.7). An agent belongs to one group
per layer; several memberships (a household and a classroom, a morning and an
evening trip) are several layers.

`Bubbles` with `BubbleTies::Complete` (cliques added and withdrawn) becomes a
within-group `Mixing` layer with `q = 1` in 3d: entering and leaving a bubble
are moves, so bubbles are traced through the history (D11). An agent is in one
group per layer, so overlapping bubbles need two layers.

Recurrence, from most to least: `Network` (same individuals), within-group
`Mixing` with `q = 1` (same cohort), with `q < 1` or one large group per route
(same pool), `Mixing` across groups (none).

### 5.2 Within-group mixing, recurrence, and schedules

**Groups.** A within-group mixing layer holds many small groups (a household;
the 7:40 departure of route 12), one per agent (or none), and a contact
probability per pair for each group (D9). Membership builders (3b) make the grouping from data (a group id per
agent, or the members of each group); `members_of(group)` and `get_group(agent)`
query it.

**Contacts within a group.** Each step, an agent in group `g` meets each
member of `g` who is present (not excluded) with probability `q[g]`, drawn
fresh: a binomial number of distinct members of the group's infectious pool,
the draw `Mixing` makes for any group (D9). Recurrence is at the cohort level: you meet the same
crowd, not necessarily the same seatmate. Dyad-level recurrence (same seatmate)
belongs in a `Network` layer.

**Persistence (Phase 4).** Each agent has a *usual* group, and groups are
gathered into *pools* (a route, a station, a school). Each step, with
probability `q` the agent attends its usual group; otherwise it attends another
group drawn from the same pool (a `set_group()` for that step):

- `q = 1`: fixed cohorts (households, classrooms, strict commuters);
- `0 < q < 1`: familiar strangers (mostly the same train, sometimes another);
- `q = 0`: random vehicle at your station each step (JUNE);
- one group per pool: route-level mixing.

Only agents who switch group cost anything per step (`O(riders x (1 - q))`
membership updates), plus `O(q x group size)` per infectious member. A membership change
notifies the queue, as `add_edge()`/`rm_edge()` do today
(`Queue::notify_edge_added/removed`).

**Schedules.** A layer can be active on some steps only (transit and work on
weekdays), and an agent's exclusion flag can follow its own schedule (a remote-work
day excludes that agent from the work layer). Both are evaluated in the layer's
`update()`; changes take effect at the end of the step like any other (point 13). With data instead of a
generative model (e.g., a co-rider network from smart-card records), use a
`Network` layer whose ties are each active with probability `a` per step -- the
OpenABM workplace approach, which is one more multiplier on `p` (thinning).

**Schools at city scale (settled 2026-11-02).** A city model with schools and
age mixing (the measles use case) is three layers: households (within groups,
`q` near 1), schools (within groups, **one group per school**), and the
community (a contact matrix across a few age groups, times "Contact rate").
Age mixing stays small however large the city. A matrix across the classrooms
of a whole city does not scale (`G x G` entries, a row walked per agent), so
school-level groups are the default: enrollment by school is the data usually
at hand, and sampling costs only the agent's own school. Per-school
probabilities `q[g] = c / (n_g - 1)` give about `c` school contacts a day
whatever the enrollment. Structure inside schools, when there is data for it,
is a second within-group layer of grades or classrooms (higher `q`) next to the
school layer (low `q`), accepting that classmates also meet, rarely, in the
school layer; one matrix layer per school only suits a handful of schools.

**Same-step exposures.** A step is a day: an agent's bus, workplace, and
household exposures on one day combine as simultaneous. That is fine with an
incubation period and is the same assumption as for all layers; finer time
slots (JUNE) are out of scope.

### 5.3 Interface (sketch)

```cpp
template<typename TSeq>
class ContactLayer {
public:
    virtual ~ContactLayer() = default;

    const std::string & get_name() const;
    size_t get_id() const;                // index in the model's layer list

    // Lifecycle
    virtual void reset(Model<TSeq> & m) = 0;    // restore if dirty (point 11)
    virtual void update(Model<TSeq> & m) = 0;   // once per step, before transmission
    virtual std::shared_ptr<ContactLayer<TSeq>> clone() const = 0; // run_multiple

    // Pull: append the contacts of `i` this step that carry a virus the
    // layer admits, repeats allowed. Returns how many were appended.
    virtual size_t sample(size_t i, Model<TSeq> & m, std::vector<size_t> & out) = 0;

    // Queue (per layer): is `i` exposed through this layer?
    virtual bool supports_queue() const { return false; }

    // Push (Phase 5): whom did carrier `j` contact?
    virtual bool can_push() const { return false; }
    virtual size_t sample_reverse(size_t j, Model<TSeq> & m, std::vector<size_t> & out);

    // Intensity (a model parameter, point 17) and viruses
    void   set_weight(std::string param); // layer weight (point 6)
    void   add_virus_target(const Virus<TSeq> & v);  // default: every virus

    // Dirty flag, set by every mutator of the derived classes
    bool is_dirty() const;
};
```

Only what a phase uses is added in that phase (no `sample_reverse` before
Phase 5, no weights before Phase 3). Virtual dispatch happens once per
(agent, layer) per step, not per contact.

**Reset order.** Layers reset first, right after the agents return to the
baseline state and before the agents-by-state index is built (its degree sums
count ties) and anything is distributed (entities, viruses, tools, initial
states, the global events' set-up): a redrawn network must exist before agents
get a virus (the queue follows ties), before seeding that depends on the
network, and before `Bubbles` sets itself up. `layer::Mixing` draws no random
numbers at reset; its fallback grouping from entities, which are distributed
later, is built at its first update instead, so its results are unchanged.

The model holds `std::vector<std::shared_ptr<ContactLayer<TSeq>>>` (point
21), with `add_layer(ptr)`, `get_layer(name|id)`, `get_layer_id(name)` (resolve names once,
use ids in hot loops). `Model`'s copy constructor and `clone_ptr()` must
deep-copy layers (`run_multiple()` clones models).

### 5.4 Combining layers in one draw

`default_update_susceptible` (and `sampler::UpdateSusceptible`) become
layer-aware: for a susceptible `i`, every layer appends contacts; each contact
`j` with a virus the layer admits contributes
`p_ij = (1 - sus_red_i) * p_v * (1 - trans_red_j)` (tool reductions, including
layer-targeted ones, D2) scaled by the layer weight, to the per-agent
accumulator; one draw decides infection and infector (rule from D1; the layer
weight scales odds under roulette, hazards after Phase 6). This is the same
accumulator the push path already uses (`PushTarget`: summed odds + weighted
reservoir), so pulling and pushing layers can be mixed in one step: reservoir
samples merge exactly.

Keep the arrays-then-`roulette()` code path for models whose only layer is a
single layer with weight 1 until Phase 3 benchmarks show whether it is needed.

### 5.5 Participation

See D2. Excluded agents are removed from a layer's pools and denominators in
both directions; with a matrix, the contact rates of the others stay constant
(point 14), and within groups their probability per pair does (D9). Partial
(leaky) reduction is a layer-targeted tool. Changes take effect at the end of
the step (point 13), so results do not depend on agent update order.

### 5.6 Neighbors per network layer

- `layer::Network::neighbors_view(i)` returns the existing non-allocating
  `NeighborsView`; `Agent` no longer stores ties (`neighbors`, `neighbor_pos`,
  `n_neighbors` are removed).
- `layer::Network` keeps per-agent tie lists so edits (`add_edge`, `rm_edge`,
  `swap_neighbors`/`rewire_degseq`) and **neighbor order** (which fixes the
  random stream) are preserved in the refactor phase.
- One way to read ties: `neighbors_view()` (the allocating `get_neighbors()`
  goes). One way to edit them: the layer's `add_edge()`, `rm_edge()` and the
  rewiring function, which keep the queue and degree sums in step.
- Bindings: a named list of per-layer neighbor vectors; edgelist I/O gets a
  layer column.

### 5.7 Queue

- The model keeps one queue, fed by every layer it can see
  (`ContactLayer::supports_queue()`): undirected networks and within-group
  `Mixing`. A carrier queues its ties and the members of its group in every
  such layer (counts add across layers); a tie or membership change notifies
  the queue (`Queue::notify_ties_changed()`, `notify_group_changed()`).
- A model with a layer the queue cannot see (a directed network, `Mixing` with
  a matrix) visits every agent, until push exists (D4).
- Per-layer queues (sampling a layer only where the agent is queued in it) were
  planned for 3b and dropped: with one queue, a 6,000-agent model with 600
  households visits 614 susceptibles in 30 days instead of 177,331, and a
  layer an agent has no infectious contact in costs almost nothing to sample
  (a within-group layer returns at once). Revisit with push (Phase 5) if
  profiling shows otherwise.
- Excluded agents (flag) simply produce no contacts; the queue stays
  conservative.

### 5.8 Push and pull

- Phases 1-4: push only for a model whose only layer is one undirected
  network layer (today's behavior). Everything else pulls.
- Phase 5: `sample_reverse()` for `Mixing` (for infectious `j` in group `g`,
  each available agent of group `h` is reached with the same probability per
  pair as pulling, `min(1, c(h, g) / others(g))`; within groups, `h = g` only and
  `q[g]`); each layer
  chooses push or pull by its own cost model, and their contributions merge in
  the shared accumulator.

### 5.9 Outputs

- `record_transmission(i, j, virus, date, layer)`; `get_transmissions()` gets a
  `layer` column (-1 for seeded/non-contact).
- The contact-tracing recorder (the layer's own log, point 9) and the
  post-sampling callback receive the layer of each contact.
- `write_edgelist()` / `get_edgelist()` per layer.

### 5.10 Compatibility

None promised across 0.x -> 1.0.0. Refactor phases (1-2) keep model-level
results identical (same seeds, same draws); the breaking surface is the API
(layers explicit, entities removed, contact-matrix accessors only on the layer, `layer`
column) and, in Phase 6, the combination rule. A migration note per phase goes
in the release notes.

---

## 6. Branching and phases

All work goes on the long-lived integration branch **`v1-layers`**, one PR per
phase into it. `master` stays releasable (0.x fixes keep landing there and are
merged into `v1-layers` regularly). `v1-layers` merges into `master` and is
released as 1.0.0 when Phase 7 is done. Version bumps: none per phase on
`v1-layers`; the first commit there sets the development version to 1.0.0.

**No version bumps until the release, in any repository.** epiworld stays at
1.0.0, epiworldR, epiworldpy and epiworldjs at `1.0.0-0`, and measles at
`0.5.0-0` until each is released; no phase or port bumps them, not even to
let one package require another's newer build (e.g., measles requiring the
epiworldR build with a new rule). Express that ordering instead: merge the
dependent PR after the one it needs, say so in both PR bodies, and rely on
`Remotes: ...@v1-layers` and the `VERSIONS` files to name the commit.

**Wrappers follow the core, one merged phase at a time.** epiworldR,
epiworldpy, epiworldjs and the measles R package each keep a `v1-layers`
branch (version `1.0.0-0`; measles its own next minor, depending on
epiworldR's branch). Their `main` branches keep tracking epiworld `master`.
The work is sequential:

1. **C++ phase PR** into epiworld `v1-layers`. Before it merges, each wrapper
   is *compiled and tested* against the PR's headers (no wrapper code is
   written yet); a binding that cannot be written cleanly changes the C++ API
   while it still can. `downstream.yml` automates this check once it exists
   (non-blocking).
2. **After the C++ PR merges**, one PR per wrapper ports the phase, vendoring
   the merge commit, in this order: **epiworldR**, then **epiworldpy**, then
   **epiworldjs**, then the **measles** package (after the epiworldR PR has
   merged, since it builds against epiworldR's `v1-layers`). What the R port
   settles (names, defunct messages) carries over to Python and JS.
3. **Lag at most one phase.** The next C++ phase may start while the wrappers
   port the previous one, but not the one after: C++ phase N+1 does not merge
   until every wrapper has merged phase N-1 (in practice, keep them on N).

**epiworldRShiny is ported once, after the registry** (added 2026-10-28). It
binds no C++ and vendors no headers: it builds models through epiworldR and
measles (`Imports: epiworldR, measles`). A per-phase port would rewrite its
model calls twice (for layers, then for the registry's one constructor), so it
gets one port once construction is final (after "Model registry"). Until then,
epiworldR's `epiworldRShiny-cran` CI job, which checks the CRAN release of the
app against epiworldR, fails: its examples call `ModelSEIRCONN()`, defunct
since the consolidation. The port happens before any release, because CRAN
checks reverse dependencies (Section 9).

**The benchmark follows the core too** (added 2026-10-28), as a measurement,
not a port. [epiworld-benchmark](https://github.com/UofUEpiBio/epiworld-benchmark)
keeps a `v1-layers` branch with one more engine, `epiworld-v1`: each scenario's
C++ runner written for the 1.0.0 API and compiled against a pinned commit of
epiworld `v1-layers`. Its other engines stay at their 0.x pins, so every rerun
compares the same model, on the same networks and seeds, under 0.x and under
the work in progress. Only the C++ library is tracked until 1.0.0; epiworldR
and epiworldpy join at the release. The stages are in Section 8, the procedure
in 11.7.

- The wrappers mirror the core API and add none of their own. What the core
  removes becomes a defunct stub (R `.Defunct()`, collected in one file and
  one help page; Python and JS raise or throw), with one message table per
  wrapper that also feeds the migration notes. The stubs stay through 1.x.
- Every wrapper vendors epiworld and measles headers from the same epiworld
  commit, and records it in a `VERSIONS` file (Section 11.3).
- `master` -> `v1-layers` merges in epiworld are mirrored by `main` ->
  `v1-layers` merges in the wrappers.

Each phase ships on its own and keeps the suite green. Phases 1-2 are refactors:
the test is that existing model-level results stay identical.

### Phase 0 -- benchmark the combination rule (independent; any time)

- Implement the hazard rule behind a flag on a scratch branch.
- Run SEIR network (pull and push) and SEIR mixing at 1e5-1e6 agents; CPU time,
  interleaved, in the devcontainer.
- Output: overhead numbers for D1.

**Result (2026-10-19, devcontainer, g++ -O2, CPU time, variants interleaved,
scratch branch `phase0-hazard-bench`).** Hazard rule behind
`EPI_TRANSMISSION_HAZARD` at every transmission draw (pull in all models, push
accumulator and final draw). Benchmark: `examples/20-transmission-benchmark`
with two new scenarios (F: `ModelSEIRMixing`, three groups; G: `ModelSEIR`,
`p = 0.06`) and a count of infectious contacts evaluated, so the comparison is
CPU ns **per contact** (whole-run time is confounded: the rules produce
different epidemic sizes).

| Scenario | n | Mode | ns/contact roulette | ns/contact hazard | ratio |
|---|---|---|---|---|---|
| B SEIR network | 100k | pull | 124.6 | 126.4 | 1.015 |
| B SEIR network | 100k | push | 68.6 | 72.3 | 1.054 |
| E heterogeneous SEIR | 165k | pull | 409.6 | 423.9 | 1.035 |
| E heterogeneous SEIR | 165k | push | 427.2 | 428.8 | 1.004 |
| F SEIR mixing | 100k | pull | 281.8 | 270.2 | 0.959 |
| G SEIR network | 100k | pull | 203.4 | 206.3 | 1.014 |
| G SEIR network | 100k | push | 212.7 | 210.4 | 0.990 |
| F SEIR mixing | 1M | pull | 843.8 | 765.8 | 0.908 |
| G SEIR network | 1M | pull | 344.4 | 306.8 | 0.891 |
| G SEIR network | 1M | push | 339.4 | 382.7 | 1.128 |

- Medians of 8 rounds (100k-165k) or 3 rounds (1M). The machine is loaded:
  per-cell spread between rounds is 10-70%, so differences below about 5-10%
  cannot be resolved. The 100k-165k cells have a median ratio of 1.014, with
  no consistent direction; the 1M cells (3 rounds) scatter from 0.89 to 1.13.
- Consistent with the microbenchmark: about 4 ns extra per contact on 70-400 ns
  of work per contact, i.e., 1-2%.
- Correctness (star graph, 10 contacts from two viruses, p = 0.3 and 0.05; 40,000
  replicates; `check-rule.cpp`): P(infection) and the infector split match the
  analytic values for both rules in pull and push (roulette 0.707 vs 0.706;
  hazard 0.870 vs 0.870; share of virus A 0.875 vs 0.874 under hazard).
- Decision for D1: the overhead is not measurable on real models, so there is
  no reason to keep two rules beyond the refactor phases. Proceed as planned
  (roulette until Phase 6, then independent exposures as the only rule).

### Phase 1 -- layer interface + `layer::Mixing`

- Add `ContactLayer`, the model's layer list, `add_layer()`/`get_layer()`/
  `get_layer_as<T>()`, and the dirty-flag baseline/reset machinery (as built:
  no model-level forwarders, no `as_baseline` argument; per-layer queue hooks
  deferred to Phase 2, their first user).
- Move `sampler::Mixing` into `layer::Mixing` with its own explicit grouping (no
  `get_entity(0)`).
- Port `ModelSIRMixing`, `ModelSEIRMixing`, `ModelSEIRMixingQuarantine`.
- As built: `layer::Mixing` holds the contact matrix and its baseline itself;
  `ContactMatrix` moved to `include/measles/` (the two measles mixing models
  still inherit it) and goes with the measles port in Phase 3.
  `Model::sample_virus(agent, contacts, n)` is the first piece of the
  accumulator (5.4): exposures of a list of contacts plus the one draw. The
  five mixing models (epiworld and measles) use it.
- Files: new `contactlayer-bones.hpp`, `layer-mixing.hpp`;
  `sampler-mixing.hpp`, `contactmatrix-*.hpp`, `models/*mixing*.hpp`,
  `model-bones.hpp`, `model-meat.hpp`.
- Tests: existing `05*-mixing`, `06*`, `08-mixing-entities`, `17*` pass with
  identical results; new: an agent's group in the layer differs from its first
  entity; a layer edited during a run is restored on `reset()` (dirty flag),
  and an edit between runs becomes the new baseline.

### Phase 2 -- `layer::Network`

1. Population: every model takes `n` in its constructor (point 19).
2. Ties leave `Agent` for `layer::Network`, which holds the generator, the
   ties and `directed` (points 20, D5).
3. Network functions leave `Model`: `add_edge`, `rm_edge`, `has_edge`,
   `neighbors_view`, edgelist output and rewiring are the layer's (D3).
4. The default susceptible update pulls from every network layer through
   `Model::sample_virus()` (with one layer, results are identical).
5. The queue and push follow every network layer (counts and odds add across
   layers; any directed layer means pull and no queue, D5). Layers reset
   before the distributions (5.3).
6. Port the network models, `Bubbles` (it names the layer it edits, until
   Phase 3), `randgraph.hpp`, and the tests.
- The network pull goes through `Model::sample_virus()` too:
  `collect_neighbor_viruses` becomes `layer::Network::sample()` (contact ids,
  like `Mixing::sample()`), and `sample_virus_single` is removed. As built:
  `make_update_susceptible(exclude)` stays, because which states do not
  transmit (SEIR's exposed) is a property of the disease model, not of a
  contact structure; moving it into each layer would make users configure
  every layer they add. It pulls from every network layer.
- Tests: the whole suite unchanged in results (notably `15`, `20*`, `33*`,
  `34*`, `35*`, `36a`; random graphs drawn once become fixed layers);
  new: a network split into two layers matches the single layer in
  distribution; a redrawn network differs across replicates and repeats with
  the seed. Benchmark: no regression in pull or push (CPU time, interleaved).
- Risk: largest phase (about 200 references to `neighbors` in `include/`, 47 in
  `agent-meat.hpp`). Neighbor order must be preserved exactly.

### Phase 3 -- several layers in one model, entities removed

Phase 3 is built as four PRs into `v1-layers`, in this order:

- **3a. The accumulator** (as built): `ContactLayer::sample()` is virtual and
  appends contacts to a vector; `Model::sample_virus(agent)` collects the
  contacts of *every* layer (networks and mixing) into one draw. A layer has a
  weight (`set_weight(param)`; the odds of its contacts are multiplied by it
  under roulette, 0 turns the layer off, 1 changes nothing) and virus targets
  (`add_virus_target()`, a lineage bitmask like the tools'). The layer id of the
  winning contact travels with the infection: `Model` keeps it in
  `sampled_layer` after each draw, `Agent::set_virus()` takes it into the event,
  and `get_transmissions()` / the `transmission` output get a `layer` column
  (-1 for seeds and events). A model with a layer that is not a network, or with
  a directed network, always pulls and visits every agent (no queue) until
  per-layer queues exist (3b). The SIR, SEIR and SEIR-quarantine mixing models
  use the generic path; the measles models keep their own sampler until 3d.
  Draw-for-draw identical to Phase 2 for every model in the identity harness.
  Post-sampling and contact tracing receive the layer in 3c.
  Follow-up (#319, found reviewing epiworldR #216): the sampler's scratch
  arrays (`array_double_tmp`, `array_virus_tmp`, `array_layer_tmp`) were fixed
  at 2,048 slots and only bounds-checked under `EPI_DEBUG`, so an agent with
  more exposures than that across its layers corrupted memory. They now grow
  (`Model::reserve_tmp()`), in the generic path and in every model with its
  own sampler; there is no ceiling on an agent's exposures, and the 1,024
  neighbor limit of `Bubbles` is gone.
- **3b. Within-group `Mixing` (a contact probability per pair), seen by the
  queue; one sampler drawing distinct contacts (D9).**
- **3c. Contact tracing into the layers** (point 9, D11), in two PRs
  (settled 2026-10-24):
  - **3c-1. Layer logs.** `enable_tracing(max_contacts)` on any layer: the
    layer logs the contacts it samples (pull, push and the models' own
    samplers), under the carrier, in a `ContactTracing` that starts empty at
    every run. `ModelSEIRMixingQuarantine` traces its mixing layer and
    `ModelSEIRNetworkQuarantine` its network layers (turned on at reset); both
    read every traced layer's log, layer by layer, and no longer install the
    post-sampling recorder. Draw-for-draw identical for a model with one
    traced layer; with several, each layer keeps its own `max_contacts`
    (before, one log was shared). The measles models do not sample from
    layers until 3d, so they keep the model's log (`contact_tracing_on()`)
    and the PEP intervention reads it; 3d removes it with them.
  - **3c-2. Group history** (as built). A within-group `Mixing` layer with
    tracing on (`enable_tracing()`, as for the logs) keeps, for the run, the
    spells `(from day, group, present)` of each agent, contiguous per agent,
    and the departures from each group: a step's net move is
    recorded when `update()` applies it, and an absence when the agent enters
    or leaves one of the model's excluded states (`set_excluded_states()`;
    Phase 4 adds isolation), both from the next day.
    `groupmates_of(agent, d1, d2, out)` fills `out` (reused across calls, as
    `sample()` does) with each groupmate once, with the last day and the
    number of days they shared a group, both present (days after today are
    left out). Agents that never change group or presence
    add nothing; untraced and matrix layers keep no history
    (`groupmates_of()` throws), and editing the grouping between runs drops
    it. The history covers whole runs: tracing turned on during a run starts
    it at the next one (the earlier moves are unknown), so a query throws
    instead of guessing. Models that read it turn tracing on at reset, as
    `ModelSEIRQuarantine` does for the logs.
- **3d. Entities removed, measles models and the example model on layers**
  (the acceptance tests of D11), in three PRs (settled 2026-10-28):
  - **3d-1. Groupings** (as built). `layer::Mixing::set_groups()` takes a
    vector (fixed) or a `Grouping` generator drawn at every reset, as a
    network takes a `graph::` generator; `grouping::random(sizes,
    as_proportion)` draws what the random entity distribution
    (`distribute_entity_randomly(..., to_unassigned = true)`, epiworldR's
    `entity()` default) drew, group by group from the agents left -- the same
    groups and the same random stream for a seed (checked against entities
    over 5 seeds, counts and proportions). The entity fallback of
    `layer::Mixing` is gone: a mixing layer needs `set_groups()`. Moves
    between runs on a drawn grouping throw (they would be lost).
    `groupmates_of()` windows start on day 1.
  - **3d-1b. Networks built without maps** (#339, as built; a fix the
    benchmark rule of Section 8 called for, not a phase). `AdjList` holds
    compressed rows (sorted, without repeats) instead of a `std::map` per
    vertex, so a layer loads an edge list with one counting sort; its
    constructor is unchanged (the wrappers only re-vendor), `get_dat()` goes
    and `operator()(i)` returns a row. A fixed layer copies its graph for
    reset only before the first edit. `rgraph_smallworld()` rewires on
    sorted rows, and both rewirings pick egos by bisection
    (`pick_cumulative()`) instead of a scan of every agent per attempt.
    The same draws throughout: old and new code agree on histories,
    transmissions and edge lists (fixed, generated, rewired, edited, and
    `run_multiple()`) and on small-world graphs up to 100,000 agents.
  - **3d-2. Measles models read their groups from a layer** and keep their
    own samplers (with replacement, the rash pool at rate `r`); their
    contacts go to the layer's log, and the PEP intervention reads the layer
    logs. The risk-quarantine model's "high risk" (same group as the case)
    reads the layer's `members_of()`. Settled 2026-10-28:
    - The user adds the layer, as for the base models: the mixing models
      lose their `contact_matrix` argument and take the one mixing layer
      with a contact matrix the user adds (`add_layer(model,
      layer::mixing(...))`); reset throws if there is none, or if there are
      other layers (their own sampler would ignore them). The school model
      (one group) builds its own layer, until the measles consolidation.
    - A matrix layer makes the model visit every agent (D4), which
      `ModelMeaslesMixing`'s queue did not: it skipped the vaccinated agents
      found immune at reset (kept: the susceptible update skips fully
      protected agents) and, by a bug, the initial carriers once they
      recovered, which stayed in Isolated Recovered for good. The port is
      checked against the old model with that bug fixed (identical runs);
      the fix also goes to `master`.
    - Moving the measles models to the generic sampler is the measles
      consolidation, after Phase 4 (see there).
  - **3d-3. Entities removed** (class, agent memberships, the entity tool,
    virus and sampling helpers), with the model's own contact tracer;
    `Bubbles` complete ties on a within-group layer; the example model. In
    two PRs (settled 2026-10-30):
    - **3d-3a** (as built): `Entity` and its distribution functions,
      `Agent`'s memberships, the entity events (`AddEntity`,
      `RemoveEntity`; `Event` and `_add_event()` lose the entity
      argument), `AgentsSample` from an entity or from an agent's entities
      (sampling from the model stays), `distribute_tool_to_entities()` and
      `distribute_virus_to_entities()` (replaced by the `_to_groups()`
      versions of 3d-2), and the model's contact tracer
      (`contact_tracing_on()`, `get_contact_tracing()`,
      `make_contact_tracing_post_sampling()`; a layer keeps its own log).
      Draw for draw identical for everything that remains.
    - **3d-3b** (as built): `Bubbles` with `BubbleTies::Complete` moves
      agents in a within-group `Mixing` layer, the household layer, instead
      of adding clique ties to a network. Settled 2026-11-02:
      - `Bubbles::make_layer()` builds the layer (named in `set_ties()`):
        one group per household (`household_id`), `q = 1`. The user adds it
        (`model.add_layer(bubbles.make_layer())`), as every layer.
      - The bubble layer *is* the household layer, so a model has no second
        household layer (which would double household contacts): outside
        the policy window households meet in full; while it is in force each
        agent is in its bubble's group (a bubble never splits a household);
        when it lifts, agents go back to the group they had at reset. Unlike
        the clique ties, households now meet before and after the window.
      - Layers add up: bubblemates also tied in a network layer meet in both.
      - How often bubblemates meet (settled the same day): contact
        probabilities per pair (D9: numbers, not model parameters).
        `make_layer(q_household)` sets the households'; `set_ties(Complete,
        layer, q_bubble)` the one Bubbles gives a bubble that merged
        households while the policy is in force (a household on its own
        keeps its own), through `set_contact_prob()`, restored when it
        lifts. One probability per group, so in a merged bubble housemates
        meet at `q_bubble` too; the finer split (subgroups with their own
        rate) waits for a study that needs it. No `layer::Mixing` changes.
      - Moves are the layer's edits (end of step; a reset restores the
        households; a traced layer records them), so the tie books go: no
        `HeldTies`, no hand-over between policies, no
        `get_created_ties()`/`restore_network()`. Two `Complete` policies
        need two layers (sharing one throws), and `Complete` runs within
        `Model::run()`. The grouping reads network layers only, so it is the
        same draw for draw under either `BubbleTies`.
      The example model is `examples/23-layers` (households, a work network,
      public spaces with an age contact matrix).

The list below is the whole of Phase 3.

- The accumulator (5.4) for every kind of layer (Phase 2 does networks);
  layer weights; virus targets per layer; the queue following within-group
  layers (5.7); layer id in
  transmission records, contact tracing and post-sampling; within-group
  `layer::Mixing` (a contact probability per pair, as a vector or one number;
  `set_contact_prob()` / `get_contact_prob()`; groups from `set_groups()`,
  fixed until persistence in Phase 4; `members_of()` / `get_group()`).
- Contact tracing moves into the layers (point 9, D11): `enable_tracing()` on
  a layer, the model's tracer and its shims removed, the consumers reading each
  layer's log with per-layer parameters. Within-group layers keep the history
  of moves and absences and answer `groupmates_of(agent, d1, d2)` (D11).
- Layer-membership builders (groupings drawn at random or by size) and
  membership I/O replace the entity distribution functions; remove
  entities (D6), including the entity fallback of `layer::Mixing`, the
  entity-level tools and events, and `Bubbles` as an entity (its complete ties
  become a within-group `Mixing` layer with `q = 1`, see 5.1). The measles models move to layers here (their
  reduced-contact state reads a model parameter, point 17).
- An example model: households (within-group `Mixing`) + workplace (`Network`)
  + public spaces (`Mixing` with a matrix).
- Acceptance: `ModelMeaslesMixingRiskQuarantine` (school traced by membership,
  community by log) is rebuilt on layers and stays draw-for-draw identical,
  which also shows the per-layer tracing design holds (the SEIR quarantine
  models are merged into one before 3d, see "Model consolidation"). Then a
  model with tracing at school and in the community with different success
  rates, as the first test of per-layer policies.
- Tests (end-to-end, about three files):
  - a within-group `Mixing` layer is the same run as the same layer built
    with the equivalent diagonal contact matrix; `q = 1` infects every
    housemate of a certain carrier; with `q < 1` a carrier meets
    Binomial(others, `q`) housemates (`48a`);
  - a combined model attributes transmissions to the expected layers (a
    layer with weight 0, or one that excludes the virus, records none).

### Model consolidation -- one model per compartmental structure (after the 3c-1 ports)

Settled 2026-10-25. Contacts now come from layers, so a model's states,
parameters and update rules describe the course of infection and its layers
describe who meets whom. A model can still carry several viruses, which share
its states. Models that differ only in where contacts come from go:

| Removed | Replaced by |
|---|---|
| `ModelSIRMixing`, `ModelSEIRMixing` | `ModelSIR`, `ModelSEIR` + a mixing layer (contact matrix) |
| `ModelSIRCONN`, `ModelSEIRCONN`, `ModelSIRDCONN`, `ModelSEIRDCONN` | `ModelSIR`, `ModelSEIR`, `ModelSIRD`, `ModelSEIRD` + a one-group mixing layer |
| `ModelSEIRMixingQuarantine`, `ModelSEIRNetworkQuarantine` | `ModelSEIRQuarantine`, on any layers, tracing each of them |

About 2,500 of the 5,426 lines in `include/epiworld/models/`, plus their
bindings in every wrapper. It also removes the `*CONN` models from the risk
"Layers a model ignores" (Section 9). SIS, SISD, SIRLogit, SURV, DiffNet and
the measles models stay: they differ in their states and rules, not only in
the contacts.

**Rules (from the user, 2026-10-25).**

- Where the old models differ, keep what agrees with epidemiological theory;
  the old implementations are not a reference to reproduce.
- Every number a user may set or calibrate is a model parameter (point 17).
- Where one model is more flexible than the other, the merged one keeps that
  flexibility.

**What the check found** (scratch harness on `phase3c-layer-tracing`,
2026-10-25; 10,000 agents):

- `ModelSIRMixing` and `ModelSIR` + the same layer are draw-for-draw identical
  (5 seeds).
- `ModelSEIRMixing` and `ModelSEIR` + the same layer differ only because
  `ModelSEIR` recovers with `runif() < "Recovery rate"`: it ignores the virus's
  recovery probability and the tools' recovery enhancers, unlike every other
  model. With that fixed (Infected uses `default_update_exposed`, as in
  `ModelSIR`) they are draw-for-draw identical (5 seeds). This is a bug on
  `master` too, fixed there first in its own PR (#327).
- `*CONN` models sample infectious contacts with replacement (rate `c / n`);
  a one-group mixing layer samples distinct ones (rate `c / (n - 1)`). The
  final sizes agree (contact rate 4, transmission 0.05, recovery 1/7, 300
  runs): SIR mean 4,246 vs 4,245 (sd 380 vs 378), SEIR 1,943 vs 1,950 (sd 410
  vs 396). But the layer costs 1.6 to 2 times the CPU time; in a callgrind
  profile, `Mixing::sample()` / `draw()` and the binomial draw per
  susceptible lead. Close that gap before the `*CONN` models go.

**Sampling with replacement goes** (settled 2026-10-25). A `*CONN` model
draws its contacts from the infectious agents with replacement, and a person
drawn twice enters the draw twice, so their chance of infecting goes up. That
is not a model of meeting someone more often: how many times a pair meets is
left to chance, and the user cannot set it. Repeated or more intense contact is
said explicitly, with a layer's weight or contact probability. Every layer
draws distinct contacts (D9).

**What the core needs first.**

1. **The contact level is a model parameter** (settled 2026-10-25). In the
   `*CONN` models "Contact rate" is a parameter (global events and calibration
   change it); in a layer the matrix is structure (point 17). A mixing layer
   can take its contact level from a parameter: its contacts are the parameter
   times the matrix (the `*CONN` replacement: a 1 x 1 matrix of 1 and "Contact
   rate"). This is the contact-level counterpart of `set_weight(param)`, which
   scales the odds, and it binds the same way: the layer keeps the parameter's
   name as a `ParamRef` (as `weight_ref` does) and reads the model's value
   at the end of every step, after the global events (in `update()`, which
   sets up the day's draws), never a copy taken when the layer is added. A
   global event or a calibration step that changes "Contact rate" therefore
   changes the contacts drawn on the next day. Acceptance test: a run whose global
   event sets "Contact rate" to 0 on day k has no new exposures after day k,
   while the same seed without the event has some.
2. **Which states transmit, said once** (settled 2026-10-25). A mixing layer
   lists its infectious and available states by id (`layer::mixing(name,
   infectious, available)`), and network sampling takes a separate exclude
   list (`make_update_susceptible({EXPOSED})`); a user adding a layer to
   `ModelSEIR` must know those ids. Instead, a model declares once which of
   its states transmit (in SEIR only Infected; Exposed carries the virus but
   does not), and every layer reads that: networks and mixing alike. Every
   other agent can be met. Taking agents out of a layer is participation (D2,
   Phase 4): exclusion, and leaky isolation as layer-targeted tools. Until then
   `ModelSEIRQuarantine` keeps its isolated, quarantined and hospitalized
   agents out of the layers, as the mixing quarantine model does today; D2
   replaces that mechanism.

   The interim contract, so a generic layer holds no eligibility policy:

   - The public constructor loses both state lists: `layer::mixing(name)`.
     A generic layer samples every agent in the group (everyone counts in the
     denominator), and only agents in the model's transmitting states infect.
   - Two cases stay distinct. *Non-transmitting* agents can be met but cannot
     infect (they still take a share of each susceptible's contacts).
     *Excluded* agents are not met at all: they leave the denominator, so the
     contacts go to the others. Only exclusion needs a policy.
   - Until D2, exclusion is private to `ModelSEIRQuarantine`: an internal
     (not public, not bound by the wrappers) setter on its layers lists the
     excluded states. In SEIRQuarantine: Susceptible, Exposed and Recovered
     are met and do not transmit; Infected is met and transmits; Isolated,
     Detected Hospitalized, Hospitalized, Quarantined Susceptible,
     Quarantined Exposed and Isolated Recovered are excluded. On a network
     layer exclusion means the tie is skipped. D2 removes the internal setter
     and the quarantine model moves to exclusion and layer-targeted tools.
3. **The one-group cost** (above). Done in the consolidation PR: a layer
   with a contact matrix sets up each day's binomial draws (one per pair of
   groups) in `update()`, instead of building the distribution at every
   draw. The random numbers are the same (the Mixing replacements stay draw
   for draw identical). One group, 10,000 agents, 100 days, 20 runs: 0.31 s
   vs 0.26 s CPU for `ModelSIRCONN` (was 1.6 to 2 times); the rest is the
   generic layer path (weights, targets, tracing), which the old model did
   not have.

**The merged models.**

- **Parameter names say what the code does**, in the terms epidemiology uses
  (settled 2026-10-25). Most are daily rates: the probability per day of
  leaving a state, so the mean time in it is 1 / rate days. One set for SIR,
  SEIR, SIRD, SEIRD and the quarantine model. Proposed (to confirm in the PR):

  | Now | Proposed | What the code does |
  |---|---|---|
  | "Transmission rate", "Prob. Transmission" | "Transmission probability" | Probability that one contact with an infectious agent infects (per contact, not per day). |
  | "Recovery rate", "Prob. Recovery" | "Recovery rate" | Daily probability of recovering while infectious; mean infectious period 1 / rate. |
  | "Incubation days", "Avg. Incubation days" | "Latent period" | Mean days in Exposed (daily probability 1 / period). Epidemiology calls the time until infectious the latent period; the incubation period ends at symptoms. |
  | "Contact rate" | "Contact rate" | Expected contacts per day. |
  | "Death rate" | "Death rate" | Daily probability of dying while infectious. |
  | "Hospitalization rate", "Hospitalization period" | unchanged | Daily probability; mean days in hospital. |
  | "Days undetected" | "Detection delay" | Mean days infectious before detection (daily probability 1 / delay; 0 detects at once, a negative value never). |
  | "Contact tracing success rate" | "Contact tracing probability" | Probability that a contact is traced (per contact). |
  | "Contact tracing days prior" | "Contact tracing window" | Days before detection whose contacts are traced. |
  | "Quarantine period", "Isolation period", the two willingness parameters | unchanged | Days; the probability that an agent complies (drawn once per agent). |

- `ModelSEIRQuarantine` keeps the network model's ten states ("Detected
  Hospitalized" separate from "Hospitalized"), samples through the generic
  path (so layer weights, virus targets, and push on networks work; the
  network model's own sampler ignored them), with only Infected transmitting
  (item 2). It traces every layer it is given. The mixing model's unused
  `day_exposed` goes.
- The `*CONN`-only `generation_time_expected()` and `get_n_infected()` go
  (no wrapper binds them, no test uses them).

**Order.** The `ModelSEIR` recovery fix on `master` (#327, merged into
`v1-layers`); one epiworld PR with the core items and the consolidation; then
the wrapper ports. Then 3c-2.

**Tests** (end-to-end, in the suite): `ModelSIR`/`ModelSEIR` + a matrix
layer reproduces the histories the Mixing models gave, draw for draw
(recorded before they go); the "Contact rate" global-event test (item 1);
`ModelSEIRQuarantine` on a network plus a mixing layer quarantines contacts
from both.

**Acceptance check** (run once in the consolidation PR, with the old models
still in the tree; the script and its output go in the PR description). For
each replacement -- SIRCONN, SEIRCONN, SIRDCONN, SEIRDCONN, and each old
quarantine model against `ModelSEIRQuarantine` on the equivalent layer:

- 1,000 runs per model, seeds 1 to 1,000, 10,000 agents, 100 days, the
  parameters of the measurement above (quarantine models: their test-suite
  parameters).
- Statistics: final size (agents ever infected) and peak prevalence.
- Pass: for each statistic, the standardized mean difference
  |mean_old - mean_new| / pooled sd is at most 0.1, and the sd ratio is
  between 0.9 and 1.1.
- The CONN replacements must pass (the switch to distinct contacts changes
  the rate from c / n to c / (n - 1), which is within this threshold at these
  sizes). A quarantine model may fail only where the difference is traced to
  a deliberate change listed above (only Infected transmits, the generic
  sampler); the PR reports the failing statistic and its cause, and the user
  decides.

Result (consolidation PR, 2026-10-27): every replacement passes. The
quarantine models ran with realistic parameters rather than the test suite's
(transmission 1, which infects everyone at once): transmission 0.1, latent
period 4, recovery 1/7, hospitalization 0.01 for 7 days, detection delay 3,
quarantine 14 days, willingness 0.8 and 0.8, isolation 10 days, tracing 0.8
over 4 days; one mixing group with 4 contacts a day, or a small-world network
(k = 8, p = 0.1). The largest standardized difference is 0.084 (SIRD final
size); sd ratios 0.945 to 1.012. The mixing quarantine model is draw for draw
identical to `ModelSEIRQuarantine` on the same layer.

### Phase 4 -- participation, tools, schedules, persistence

Split on 2026-11-17 into four steps, each with its wrapper ports and a
benchmark rerun. 4a and 4b are what Phase 7 needs.

**4a -- participation** (exclusion by status per layer, closing a layer).

- A layer excludes the agents in given statuses (`exclude_status()`), in both
  directions: e.g., the school layer excludes "Quarantined", while households
  and the community keep them (added 2026-11-17 for Phase 7's tracing
  intervention, Appendix A). Who is out is the status, so the status history
  already counts them. A status or stage of contact weight 0 stays out of
  every layer.
- **D2 revised (2026-11-17): no per-agent flag.** Since NH-4, quarantine and
  isolation are statuses, so "out of these layers" is a status the layers
  exclude, and `isolate(agent, keep = ...)` is a status transition plus the
  layers that do not exclude it. One mechanism instead of two, and nothing to
  store per agent and layer. Partial ("leaky") participation stays with
  layer-targeted tools (4b).
- A mixing layer counts only the agents present (its contact rate stays
  constant; within groups, the probability per pair does), and records the
  absences in its within-group history (D11) from the layer's own exclusions.
- `close()` / `reopen()`: a closed layer samples no contacts (so it logs none
  and transmits nothing), and its closed days are not days shared in
  `groupmates_of()`. It takes effect at the end of the step, like any edit; a
  closure made during a run lasts that run, one made between runs, every run.
  A weight of 0 stays what it was: contacts happen but do not transmit.
- The order of interventions (Appendix A, question 2): global events already
  run at the end of the day in the order they were added, each one's changes
  applied before the next; 4a documents and tests it.
- Tests (end-to-end):
  - the infected isolated on infection, the community excluding "Isolated":
    every infection is in a household (a community network pulled and
    pushed, and a mixing layer, with and without the queue); without the
    exclusion the community transmits;
  - a school closed by global events from day 6 to 15 logs and transmits
    nothing then, its closed days are not shared, and same-day events apply
    in the order added; closures between runs last every run;
  - with half the population out of a mixing layer, the carriers met per
    present agent match the contact rate times the carriers' share among those
    present (not half of it).

**4b -- tools that target layers** (D7: a 64-bit mask, like the disease
targets).

- `Tool::add_layer_target(layer)` (with `set_`, `get_` and
  `clear_layer_targets()`), by name, resolved to a mask at the start of the
  run (an unknown name is an error; layer ids up to 63). The tool's contact
  effects (susceptibility and transmission reduction) act on contacts through
  those layers only; the recovery enhancer and death reduction are not about
  contacts and are left alone. An infection not drawn from a layer sees only
  the tools without layer targets.
- The contact mixers (`susceptibility_reduction_mixer()`,
  `transmission_reduction_mixer()`) and `Agent::get_*_reduction()` take the
  layer of the contact (-1: none). Pull and push pass it; so does
  `ModelSIRLogit`'s own sampler, which now also honors 4a's closures and
  excluded statuses, and skips carriers of contact weight 0 (it let them
  transmit before: a fix that changes its results only for such models).
  `ModelDiffNet`'s exposure loop does the same (layer, closures,
  exclusions), and now reads the transmission reduction of the neighbor, not
  of the adopting agent (a fix: it changes DiffNet's results with tools that
  reduce transmission). The measles mixing models refuse tools with layer
  targets until Phase 7 (their sampler does not pass its layer). Layer targets resolve at every reset, with or without a
  natural history,
  and for a tool added during a run.
- **Bubbles stay as they are** (decided 2026-11-17). Their out-of-bubble
  damping already acts per pair (bubblemates are left alone in every layer),
  and taking bubble members out of other layers is now a status the other
  layers exclude (4a). Changing `Bubbles` itself would change the results of
  a validated intervention for no new capability.
- Test (end-to-end): a perfect mask worn at work only: no transmission at
  work, the home layer carries the epidemic (pulled and pushed); the same
  mask without layer targets stops every transmission; the effect is 1
  through work and 0 through home or outside any layer; an unknown layer is
  an error.

**4c -- schedules and persistence.** Schedules (D10: routine ones in the
layer, one-off closures as global events), persistence (D8: per-layer `q`, a
per-agent override, an assignment function), membership changes notified to
the layer queue. An example model: the Phase 3 model plus a transit layer
(morning and evening trips, route pools, `q < 1`, weekdays only). Tests: no
transit-layer transmission on inactive steps; with `q = 1` every transit
transmission is between members of the same usual group, with `q = 0`
transmissions also cross groups in a pool. As built:

- **Schedules, on every layer** (`ContactLayer::set_schedule()`): a cycle of
  days (`{true x 5, false x 2}`: weekdays, day 1 a Monday) or a function of
  the day; `clear_schedule()`, `is_scheduled(day)`. A day off the schedule is
  a day closed: the same flag, set at the end of the day before
  (`apply_closure()`), so the samplers that honor closures (pull, push,
  `ModelSIRLogit`, `ModelDiffNet`, the measles sampler) honor schedules with
  no change, and the days off are not days shared in `groupmates_of()`.
  `is_closed()` says whether the layer has contacts today, for either
  reason. A schedule is a setting (between runs; during a run, an error),
  `close()` the one-off intervention of a global event. A per-agent schedule
  (a remote-work day) is an assignment (below) in a mixing layer, or a
  status the layer excludes (4a).
- **Persistence, in within-group mixing layers** (`layer::Mixing`): the
  grouping is each agent's usual group; `set_pools()` gathers groups into
  pools, and `set_persistence(q)` (one `q`, or one per agent) sends an agent
  to another group of its pool, uniformly, with probability `1 - q`, that day
  only. With one `q` the switchers are found with geometric gaps, so a day
  costs a draw per switcher; with one per agent, a draw per agent with
  `q < 1`. `set_assignment(f)` is the general form: `f(agent, usual, model)`
  gives every agent's group every day (`NO_GROUP`: out of the layer that
  day). A layer has one or the other (an error otherwise). The groups of
  tomorrow are drawn at the end of the day and applied as moves, so they
  notify the queue and enter the history (`set_group()` during a run moves
  the usual group). No draws without persistence: identical results.
- **Parameters that follow a cycle** (`Model::set_param_cycle(pname,
  values)`, added at the user's request, 2026-11-18): on day `d` the
  parameter is `values[(d - 1) % size]`, set when the day is prepared (in
  `next()`, after the global events of the day before) and at `reset()`.
  This is the calendar the NH-close decisions deferred, kept small: a weekly
  contact rate (`set_contact_rate()`) or weight (`set_weight()`), e.g. more
  public contacts on weekends (FRED's +50%), with no new mechanism in the
  layers. A global event that sets the parameter gives the same run (the
  test checks it); a one-off profile (a ramp) stays a global event. Within-
  group `q` is not tied to a parameter: a weekend change there is intensity
  (the weight). The docs warn about double counting (rates from weekly-
  averaged data already include the weekends; a weekday-only layer's
  weekday rate is `7/5` of the weekly mean).
- The example is `examples/24-transit` (work and two transit layers on
  weekdays, 25 routes of 8 trips, `q = 0.8`; a public contact rate of 4 on
  weekdays and 6 on weekends).
- Tests (end-to-end): `57a-layer-schedule` (weekdays and a function: no
  contacts logged and no transmission off the schedule, the home layer goes
  on; a closure on top of the schedule; a setting across runs; a weekly
  contact rate and a three-day weight cycle, with each day's value and the
  same run as global events; errors) and
  `57b-layer-persistence` (`q = 1`: every transit transmission within a usual
  trip, the same run as without persistence; `q = 0`: transmissions cross
  trips but never routes; `q = 0.7`: 30% away a day; `q` per agent; an
  assignment out of the layer on odd days; the queue on and off give the
  same run; errors).

**4d -- an ERGM-style rewirer (example)**: tie dissolution plus
Metropolis-Hastings toggles on given coefficients; estimation stays in R's
`ergm`/`tergm`. Only an example: it can move after 1.0.0 if time is short.
As built (2026-11-19): `examples/25-ergm-rewirer`, a plain function
`stergm(group, proposals)` returning a `layer::Network::Rewiring`, so no
library code. Each day it runs a separable temporal ERGM step: formation is
`proposals` Metropolis-Hastings toggles on the dyads not tied yesterday,
under `edges`, `nodematch("group")` and `concurrent` evaluated on the
formation network (a tie formed today can be toggled off again); dissolution
ends each of yesterday's ties with probability `1 / D`. The coefficients and
`D` are model parameters (`"Formation edges"`, `"Formation match"`,
`"Formation concurrent"`, `"Tie duration"`). A first version used a
`triangle` term, which did nothing visible: uniform dyad proposals in a sparse
network almost never pick two agents with a shared partner (a TNT-style
proposal would be needed), so the example uses `concurrent`, the classic
STERGM term. The program runs an SIS infection on a static network and on the
STERGM one: within-group ties rise from about 50% to 80% and concurrency
falls from 19% to 10%. The same PR fixes `Model::run()` leaving
`is_running()` set after a run that throws (GCC 13 at `-O2` dropped the
`RunningGuard` destructor's store; now an explicit `try`/`catch`), with
`tests/58a-run-after-error.cpp`.

### Measles consolidation

Moved to Phase 7, the plan's final step before the 1.0.0 release (2026-11-16).

### Phase 5 -- push for mixing layers

- `sample_reverse()` for `Mixing` (both forms); per-layer push/pull choice
  and cost model (revisit `EPI_TRANSMISSION_AGENT_COST` and kappa).
- Benchmark: push vs pull for mixing layers early in an outbreak.

As built (2026-11-19). Decided with the user: **one choice per step**, not
per layer (a step pushes or pulls every layer; a mixed step would still visit
every susceptible for the pulled layers and need the push reservoir merged
into each pull draw, for little gain), and `"auto"` may push mixing layers, so
models with mixing layers get a different random stream by default (the same
distribution; `"pull"` reproduces the old one).

- `ContactLayer::supports_push()` and `sample_reverse(source, model, out)`:
  the agents `source` meets, each with the probability its own pull would
  meet `source`. Undirected networks keep their direct push along the ties
  (identical streams for models without mixing layers); `Mixing` implements
  it: within groups, `Bin(|g|, q[g])` members of the carrier's group; with a
  matrix, `Bin(|h|, min(1, rate * c(h, g) / others(g)))` members of each
  group `h`, `others` as in `daily_build()`. Members are drawn by a partial
  shuffle that is undone, so their order (which other draws depend on) is
  kept.
- `has_pull_only_layer()` is now "some layer cannot be pushed" (a directed
  network or a layer type without `sample_reverse()`). The push loop walks
  every layer in order; it filters by the queue only when the queue applies
  (no matrix layer), as a pull does.
- The cost model adds `EPI_TRANSMISSION_DRAW_COST` (4) ties per binomial
  draw per visited agent (`n_groups` draws per mixing layer with a matrix,
  1 within groups) on both sides. Measured (docs/impl/transmission-sampling.md,
  "Mixing layers"): a push is 7-14x cheaper at 0.1% prevalence with a matrix,
  the crossover is near 20%, and `"auto"` switches there; kappa and
  `EPI_TRANSMISSION_AGENT_COST` unchanged.
- Test: `59a-push-mixing` (day-one infections against `c * p` and
  `(m - 1) * q * p`, pushed and pulled; an asymmetric matrix by group, which a
  transposed index fails; the same mean final size pushed and pulled for a
  network plus matrix plus households model; auto pushes early; a schedule
  and tracing pushed).

### Model registry (#312) -- after Phase 3

- Once entities are gone, model construction is final: land the registry
  (`make_model()` / `list_models()`) on `v1-layers`, with the measles models
  registered too.
- The wrappers replace their per-model bindings with the registry (one
  generic constructor); epiworldjs drops its own `cpp/registry.hpp`.
- Then epiworldRShiny is ported, once (see Section 6): its apps build every
  model with layers and the registry's constructor.
- **As built** (settled 2026-11-03):
  - The registry is a core component (`registry-bones.hpp`,
    `registry-meat.hpp`): `ParamInfo`, `ModelArgs`, `ModelInfo`
    and `ModelRegistry`, a value rather than global state. Each
    registered model defines its entry next to its constructor, as a static
    `model_info()`, and each library registers its models in its umbrella
    header, next to their includes: `epimodels::register_models(registry)`
    in `models.hpp`, `measles::register_models(registry)` in `measles.hpp`
    (the core does not include `include/measles`). A registry starts empty;
    every model then has the same API: `list_models()`, `get_model_info(id)`
    and `make_model(id, values, virus_name)`.
  - `make_model()` builds the model only. It has no layers, which the user adds
    as for a model built directly; epiworldjs keeps its population presets
    (random mixing, a contact matrix, a network) on top of the registry.
  - Each `ParamInfo` carries both names: `arg`, the argument every wrapper
    takes (`transmission_prob`, epiworldR's names), and `name`, the model
    parameter it sets (`"Transmission probability"`; empty for `n` and the
    prevalence). It also has the default, hard limits (checked before
    building), whether the value is whole, and a description. Values are
    numbers only: with entities gone and contact matrices on the layers, no
    registered model takes anything else.
  - A virus a user adds to a registered model is a strain of the model's own:
    a copy of `get_virus(0)` with its own name and, if need be, its own
    parameters (`Virus::use_param()`), so it has the same stages (V-1 dropped
    the sequence it also needed). A model still carries
    any number of viruses: this replaces epiworldR's per-model `add_virus.*`
    methods. (#356 gave each entry its `InfectionStates`, the init, post and
    removed states of the old API; #363 removed them with that API: see
    `natural-history.md`.)
  - Registered: SIS, SIR, SEIR, SISD, SIRD, SEIRD, SEIRQuarantine, SURV, and
    the three measles models (Phase 7: `SEIRQuarantine` leaves the registry,
    and the measles entries become recipes, builder functions without a
    class). `ModelSIRLogit` and `ModelDiffNet` take data
    arrays and keep their own bindings.
  - The defaults follow the wrappers' examples (epiworldjs' registry and the
    measles R package). JS slider steps are not in the core.
  - Measles' natural history lives in the model, not the virus, so a second
    virus in a measles model inherits its timing: #355, independent of the
    registry.

### Variants by id, no sequence template -- after NH-2, before NH-3 (added 2026-11-06)

Genetic sequences were meant for mutating viruses, but nothing uses them as
sequences: every model, test, example and wrapper uses the default
`TSeq = int`, and the tests that mutate (41, 42b, 52b) or tell viruses apart
(42c) use the sequence as a counter. They cost a template parameter on every
class (66 headers), a hasher, `default_sequence()`, and a guess that broke a
test in #363: `add_virus()` treats a virus whose sequence is on record as
that variant, so a copy of the model's virus silently merges with it. Two
PRs, in this order:

- **V-1: variants by id** (changes behavior and the API).
  - A variant gets an id when it is created, by `add_virus()` (always a new
    variant) or by a mutation, and records its parent's id. The lineages
    and the tools' lineage targets (42b, 42c) work on those ids.
  - A mutation function says whether the virus mutated and may change its
    parameters (`use_param()`); the engine gives the new variant its id and
    parent.
  - Removed: `set_sequence()`, `get_sequence()`, the hasher, the
    `default_sequence()` specializations, the merge by sequence, and the
    sequence columns of the outputs. A strain of a model's virus is a copy
    with its own name (the registry's recipe loses its `set_sequence()`).
- **V-2: no `TSeq` template.** `Model<TSeq>`, `Virus<TSeq>`, `Agent<TSeq>`
  and the rest become plain classes (`Model<>` becomes `Model`). Mechanical,
  but it touches every header and every wrapper, so it goes in alone, when
  no other code PR is open on `v1-layers`.

**When.** Right after #363 (NH-1 and NH-2) merges, before NH-3 (docs, model
diagrams, the benchmark runners) and NH-4 (the wrapper ports). The docs are
then written once against the final types, and each wrapper ports the
natural history, the variants and the plain classes in one pass (Section
11.5). Both PRs come before Phase 4.

### Phase 6 -- independent exposures, docs

- Switch the combination rule to independent exposures (D1) in one commit that
  updates the expected results; add the analytic P(infection) test.
- Wrappers: the port of Phase 6 updates expected values for the new rule.
- Docs: new `docs/impl/contact-layers.md`; update
  `mixing-and-entity-distribution.md`, `queueing-system.md`,
  `transmission-sampling.md`; migration guide.

As built, in two PRs:

- **6a, the rule.** Transmission (`Model::sample_virus()`, pull and push)
  sums hazards `-w log(1 - p)`, where `w` is the layer's weight; one draw
  gives no infection with probability `exp(-H)`, and otherwise an infector
  with probability proportional to its hazard. Certain contacts (`p >= 1`)
  have an infinite hazard, and one of them is drawn uniformly.
  `roulette()` stays for competing state transitions, and for the custom
  samplers of `ModelDiffNet` and `ModelSIRLogit`. The measles models draw
  through `sample_virus()`, so they switch too. Analytic tests:
  - 34a: the star, now with two layers and a weight;
  - 47a: weights, `1 - (1 - p)^w`;
  - 46d: 3,000 exposures.

  49a's history is recorded again. The same PR fixes Phase 5's push loop: it
  is now one loop over a span of reached agents instead of a lambda that was
  no longer inlined (scenario_00 at 10,000: +6% instructions at 5, +0.4% from
  4d with the fix). It also rejects test names that Catch2 reads as test
  specs, which had made the suite run "0 tests" for 47a and for four files
  merged in #387.
- **6b, the docs.** `docs/impl/contact-layers.md` (the kinds of layers, one
  draw over all of them, who takes part, layers and runs, tracing, push and
  the queue by kind, and a layer of your own), the migration guide
  `docs/impl/migrating-to-1.0.md` (0.x code next to 1.0's), and links from
  the mixing, queueing and index pages. Writing the custom-layer example
  showed that a layer type of your own could not apply the `exclude` mask
  `sample()` receives (the agent's engine state is not public):
  `ContactLayer::is_source()` does it, and `tests/60a-custom-layer.cpp` runs
  the page's example end to end. The same PR caches the last hazard
  (`Model::exposure_hazard()`): the benchmark rerun at 6a found `log1p` per
  contact to be its new cost (scenario_04: 34M instructions, simulate ratio
  1.06 to 1.28), and contacts usually share their probability, so one
  `log1p` per distinct probability gives identical results at 39M fewer
  instructions. And the library gets `epiworld::math` (`math/functions.hpp`):
  `log1m()`, epiworld's own `log(1 - p)` (the atanh series with fdlibm's
  range reduction, relative error below 1e-15, about 1.7 times as fast as
  `std::log1p` for small p, and the same bits on every platform without FMA
  contraction), `logistic()`, `logit()` and `geometric_skip()`, which replace
  the copies in the random graphs, the mixing layer, the natural history,
  tools, global events, `ModelDiffNet` and `ModelSIRLogit`; the distributions
  (`dpois()`, `dgenint()`, `gen_int_mean()`, `log_factorial()`) move there
  too. `docs/impl/math-functions.md` derives `log1m()`; test 61a checks it.

### Phase 7 -- measles from building blocks (the final step before 1.0.0; settled 2026-11-16, split 2026-12-03)

With the natural history and several diseases, the measles disease is about
90 lines of declarations (`measles_build()`). What remains measles-specific
code is mostly engine work the core can do, plus what only measles has.
Phase 7 moves the first into the core, so that the measles library keeps only
its knowledge: the disease's declaration, PEP, and validated parameters.

**Decisions (2026-12-03).**

- **The models go; examples show how to rebuild them** (revised the same
  day: thin presets were considered and dropped). `ModelSEIRQuarantine` (7b)
  and `ModelMeaslesMixing`, `ModelMeaslesMixingRiskQuarantine` and
  `ModelMeaslesSchool` (7c) are removed. Each is rebuilt from the parts --
  the disease, the statuses, the layers and the contact-tracing
  intervention -- in an `examples/` program and in a docs page
  (`docs/impl/quarantine-models.md`, linked from the migration guide), and
  the wrappers turn them into defunct stubs naming that page and their own
  vignette. One way to build a model: the plain model plus parts, as the
  consolidation did for the mixing models.
- **The registry keeps the measles recipes, not the SEIR one.** The measles
  library registers builder functions (no classes) named as today
  (`MeaslesMixing`, `MeaslesMixingRiskQuarantine`, `MeaslesSchool`), the same
  code as the examples, so epiworldjs, the epiworldRShiny measles app and the
  measles R package's calibration share one copy instead of rebuilding it
  each. They take the same numeric arguments as today and return the same
  kind of model: the two mixing recipes without layers (the user adds the
  mixing layer, as with the classes), the school recipe with its one-group
  layer built from `n` and "Contact rate" (as the class builds it).
  `SEIRQuarantine` leaves the registry.
- **What the removal touches**, handled in 7b (SEIR) and 7c (measles):
  - About 45 test files build the removed classes (`tests/14*`, `17*`,
    `18*`, `19*`, `25*`, `27`, `31a`, `39b`, `48b`, `49c`, `54c`). Those that
    test something that stays (PEP, stage durations, hospitalizations, the
    group history, two diseases, Short Creek) build the model from the parts,
    through one shared test header with the same rebuild code as the
    examples (or through the recipes); those that only covered a removed
    loop are deleted or merged, listed in the PR with the reason (AGENTS.md).
    `51a-model-registry.cpp` drops `SEIRQuarantine` and checks the recipes.
  - The benchmark examples that build them (`examples/18-*`, `21-*`, `22-*`)
    build the rebuilds instead.
  - The docs that present the classes as current (`core-simulation-models.md`,
    `quarantine-isolation-and-contact-tracing.md`, `sampling-contacts.md`,
    `transmission-sampling.md`, `performance-optimization.md`, the model
    README, `mkdocs.yml`'s class pages, the classes' diagrams) point to the
    new docs page and the intervention; the migration guide gets a section
    on the removed models.
- **A plan PR first** (this section), then three phases, 7a to 7c, each with
  its wrapper ports and Codex review, in order.

**7a -- fractional contact weights.** A stage's contact weight
(`Virus::set_contact()`) is 0 or 1 today (`NaturalHistory::set_contact()`
refuses the rest). The measles "Rash reduction contact rate" needs a weight
between 0 and 1, read from a parameter at every step.

- `set_contact(stage, weight)` takes a number or a parameter name, for
  stages and statuses alike.
- **Meaning: the weight thins contacts.** Weight 0 keeps today's meaning:
  the agent is out of every layer, and a mixing layer does not count it among
  those present. An agent of weight `w > 0` is present, and a contact with it
  happens with `w` times the probability it would have at weight 1, as
  `SamplerMixing` does for rash today; between two agents the weights
  multiply (each agent's weight is its status's times its stage's, over its
  diseases). A thinned contact is not logged, so tracing sees only the
  contacts that happened. This is not the layer weight (`set_weight()`),
  which keeps the contact and scales its hazard.
- A weight given by a parameter is read at every step, and its agents stay
  in the layers whatever its value (a value of 0 thins every contact, with no
  draw). `SamplerMixing` differs at a reduction of 1: it also drops the rash
  agents from its contact rate's denominator; that is one of 7c's changes in
  results.
  `set_contact_reduction(stage, param)` takes 1 minus the parameter, for
  "Rash reduction contact rate" (7c).
- Every generic sampler applies it: mixing between groups and within groups,
  networks, pull and push. Weights 0 and 1 keep today's draws, so every
  registered model gives identical results (the test, with one end-to-end
  test of a fractional weight on a mixing layer and on a network: the number
  of contacts with the weighted stage scales by `w`).
- The samplers' hot path changes, so 7a gets a benchmark rerun (stage `7a`);
  no regression above 10% is expected, since weight 1 is a branch skipped.

**7b -- one contact-tracing intervention in the core.** The quarantine
process is written four times (`ModelSEIRQuarantine`, `ModelMeaslesMixing`,
`ModelMeaslesMixingRiskQuarantine`, `ModelMeaslesSchool`). It becomes one
global event, provisionally `InterventionContactTracing` (`ContactTracing`
is the layers' log), in `include/epiworld/globalevents/`. Its options, each
a number or a model parameter's name (so each example keeps its parameter
names), cover the four loops:

| Step | Options | Who uses what today |
|---|---|---|
| Detection (Appendix A, 3) | the disease and the stage that is detected (Infected, Rash); a daily probability (1 / "Detection delay", 1 / "Days undetected"; a delay of 0 detects without a draw); from the onset day (the school) or the day after (the others); whether detection needs isolation on (measles mixing and risk: their "Detected" rate is off when "Isolation period" is negative; SEIR detects either way, and the school unless both its quarantine and isolation periods are negative); extra triggers: entering a stage (the school's Severe), onset in quarantine, and a probability at onset once tracing has started (the risk model's "Detection rate quarantine") | all four |
| Isolation of the detected | on or off ("Isolation period" negative: off); willingness, drawn once per run | all four |
| Who is traced | one pass per day: every case of the day is traced first, then each agent found is acted on once (the risk model's order); scopes, each with a quarantine period: the case's contacts in the logs of chosen layers (default: every traced layer), within a window anchored at detection (SEIR) or onset (measles), each found with a probability; the case's group on a mixing layer; everyone | contacts: SEIR, mixing, risk (medium); group: risk (high), school (one group); everyone: risk (low) |
| What happens to them | free agents in chosen stages are quarantined, those in the symptomatic stage isolated (if willing); exempt by tool name, or by any tool for the disease (SEIR); willingness drawn once per run or at each event (the school) | all four |
| Quarantine period | per scope; an agent found by several scopes, or by several cases, gets the period of the highest scope in a fixed priority (the risk levels: group over contacts over everyone); a negative period means no quarantine (the risk model's rebuild maps its "negative: released the next day" to a one-day period) | the risk model's three periods; one elsewhere |

- **One order of draws** for the contacts scope: the success draw, then the
  window, then the agent's filters (SEIR's order, so 7b keeps its results).
  Acting on the agents found takes no draws, so tracing every case before
  acting consumes the same stream as SEIR's case-by-case loop.
  The measles loops use other orders (measles mixing: the window first; the
  risk model: eligibility, success, window); their rebuilt versions take
  the one order in 7c, where their results change anyway.
- The cases of each day -- every detection, whether or not isolation is on,
  and the extra triggers (the school's Severe), in the order they happened,
  with the date each is considered infectious -- are the intervention's
  output: `InterventionMeaslesPEP` reads them instead of `QuarantineTrigger`,
  which goes (7c, with the school model). PEP is added after the tracing
  intervention, so it runs after it in the step (the order of interventions,
  Phase 4).
- **Who is out.** The examples keep Quarantined and Isolated at contact
  weight 0, so they leave every layer, as now. Quarantine from one layer only
  (Appendix A: from school, households keep running) is set on the statuses
  and layers, not the intervention: Quarantined at weight 1, and
  `exclude_status("Quarantined")` on the school layer (Phase 4).
- **Statuses as a building block.** A public function returns the
  public-health statuses (Free, Quarantined, Isolated, Hospitalized) with
  their rules (quarantine ends, isolation ends a period after the onset of a
  given stage of a given disease, onset in quarantine, admission and
  discharge), for `set_statuses()`; `ModelMeasles` and the examples use it,
  so rebuilding a quarantine model takes a few lines. The intervention fires "Quarantined" and "Isolated", and the
  "Quarantine ends" rule reads the period the intervention set for the agent.
- **`ModelSEIRQuarantine` goes, and its rebuild gives identical results**:
  the intervention keeps its order of draws (success before the window,
  detection before tracing). That identity is 7b's test: the rebuild (the
  SEIR disease with its Severe stage, the statuses and the intervention, as
  in the example) against histories recorded from `ModelSEIRQuarantine`
  before its removal, with the same seeds and layers. A second end-to-end test uses the intervention
  on its own, on a plain SEIR disease with the statuses and a household and a
  school layer, quarantining from school only.
- The measles models keep their loops until 7c.

**What 7b built** (where it differs from or settles the text above):

- `InterventionContactTracing` (`globalevents/contacttracing-*.hpp`): a
  global event, added with `Model::add_globalevent()`; its options are
  chainable setters, each number a `Value` (a number, a parameter's name read
  when used, or a function), the stages by name or id (`StageRef`, never
  guessed). The cases of the day are `get_cases()` (agent and the day it is
  considered infectious: `infectious_since()`, default the onset); `7c`'s PEP
  reads them. Every found agent is acted on once, in the order it was first
  found, so tracing every case first draws the same stream as SEIR's loop
  (identity test `63a`).
- The extra triggers are read when the event runs, after the day's
  transitions: entering a stage is `get_stage_entered() == today`; onset in
  quarantine uses the status at the start of the day
  (`Model::get_status_start_of_day()`); the free onset after tracing started
  draws once per onset and isolates like a detection (if isolation is on and
  the agent is willing, which the risk model did not check).
- A negative period turns its scope off (no tracing, no draws). The
  intervention sets the period of each quarantined agent;
  `InterventionContactTracing::quarantine_duration()` is the `Duration` of
  "Quarantine ends" that reads it from the model's own intervention (by its
  name), so copies of a model and the threads of `run_multiple()` own theirs.
- Two general hooks on `GlobalEvent`: `prepare()`, called first in
  `Model::reset()` (the intervention turns the layers' tracing on there, as
  `ModelSEIRQuarantine` did, so a within-group layer keeps its history from
  the first run), and the existing `reset()` (willingness is drawn there, in
  id order: quarantine, then isolation). Both do nothing by default, so no
  other model's results change.
- The statuses: `PublicHealth` (disease, onset stage, isolation period, and
  optionally the severe stage, the quarantine `Duration` and the statuses'
  contact weights), `public_health_statuses()` (the `Statuses`, to add to),
  `public_health_links()` and `set_public_health()` (both). Leaving the
  severe stage discharges through each transition that leaves it.
- The rebuild is `examples/26-seir-quarantine/seir_quarantine.hpp`
  (`SEIRQuarantine::build(model, ...)`, into a `Model(n)`, with the class's
  parameter names); the tests and examples 18 and 22 use that header. Its
  histories are the class's (`63a`, against
  `tests/resources/seirquarantine-histories.txt`: per run, a checksum of the
  full history recorded at `2d34b4db` by
  `tests/tools/gen-seirquarantine-histories.cpp`, and four totals). `63b`: quarantine from
  school only; `63c`: the other options on small fixed models. Deleted:
  `31a` and `49c`, which only covered the removed loop on a network and on
  two layers (now `63a`, `63c`).

**7c -- one `ModelMeasles` on any layers.**

- **The generic sampler replaces `SamplerMixing`** (the consolidation settled
  on 2026-10-28): "Rash reduction contact rate" becomes Rash's contact
  weight (1 minus the parameter, 7a), and the quarantined and isolated get
  none, as now. `samplermixing.hpp` (about 400 lines) and
  `measles_mixing_layer()`'s one-layer restriction (and its refusal of
  excluded statuses and layer targets, Phase 4) go.
- **`ModelMeasles` becomes a public model**: the disease, its statuses and
  their links, on any layers -- a mixing layer, a network, both. The three
  measles models go; the examples, the docs page and the registry recipes
  rebuild them from `ModelMeasles` and the 7b intervention: the mixing model
  (contacts scope), the risk-quarantine model (group, contacts, everyone,
  with the three periods), the school (group scope on its one-group layer,
  willingness at each event, Severe as a trigger, PEP reading the cases).
- The measles disease stays a function any model can call (so measles can be
  added to a model with other diseases), with `InterventionMeaslesPEP`, the
  registry recipes, and, in the R package, the parameter table with
  sources, the Short Creek data, calibration and the vignettes.
- **Results change** (contacts are distinct, D9, and drawn by the generic
  sampler; Phase 6 changed the combination rule), and the measles expected
  values are updated once for both. The PR measures the old models and
  their rebuilds side by side (final size, R0, stage durations, the quarantined and isolated
  by day, over many replicates) and reports it; the 2026-10-20 comparison
  found the measles final size unchanged by the infection rule.
- Tests (end-to-end): `ModelMeasles` on a mixing layer, a network and both
  runs, with the final size, R0 and the stage durations against recorded
  values; each rebuild's tracing (who is quarantined, by day) on a small
  layer with draws that fix it; measles plus a second disease in one model,
  with PEP.

**When.** Last, and in 1.0.0: it needs Phase 4's participation, and it
changes the measles results, so it follows the combination rule (Phase 6).
The release waits for 7c and its ports. The migration guide covers the new
pieces (the intervention, the statuses function, `ModelMeasles` on layers),
links the docs page that rebuilds each removed model, and the measles
results.

### Release 1.0.0 -- after Phase 7

- Merge `v1-layers` into `master`; release 1.0.0.
- Each wrapper's `v1-layers` merges into its `main` and is released after
  epiworld 1.0.0 (measles after epiworldR is on CRAN, then epiworldRShiny
  after measles).
- **measles needs the released epiworldR 1.0.0, with NH-4.** Its
  `DESCRIPTION` requires `epiworldR (>= 1.0.0)`, which the development
  version `1.0.0-0` on `v1-layers` does not satisfy, and is not bumped on
  `v1-layers` (measles#72). Do not publish measles until epiworldR 1.0.0,
  with the NH-4 port (epiworldR#231), is on CRAN.

---

## 7. Testing conventions (from AGENTS.md)

- One `EPIWORLD_TEST_CASE` per file; letter suffixes for related cases; list
  new files in `tests/Makefile`.
- End-to-end: build a model, run it, assert on histories, transition matrices,
  transmissions, edgelists. Refactor phases are tested by unchanged results.
- `model.run()` for deterministic tests, `run_multiple()` for statistical ones.
- Run in the devcontainer; also build with `-DEPI_DEBUG`, since `make test`
  skips those checks.

## 8. Benchmarks

- Phase 0: rule overhead on real models.
- Phase 2: no regression for pull/push on network models; `reset()` cost per
  replicate with the dirty flag vs the full agent backup.
- Any change to how a network layer is built: build time and peak memory at
  1,000,000 agents, from an edge list and from a generator (Phase 2 measured
  the steps but not the build, which #339 found 5-9 times slower than 0.x).
  Measured for 3d-1b (2026-10-29, devcontainer, g++ -O2, CPU time, medians
  of 5 interleaved runs; mean degree 10): from an edge list, 1.65 s and
  823 MiB peak before, 0.16 s and 198 MiB after, at 1,000,000 agents (0.18
  vs 0.009 s at 100,000); `graph::smallworld()`, which runs at every reset,
  0.96 vs 0.044 s at 100,000 agents and 75.8 vs 0.46 s at 1,000,000.
- Phase 3: overhead of a single-layer model through the multi-layer path vs the
  Phase 2 path (to decide whether a fast path must stay).
- Phase 3b: cost per step of a within-group layer of 100k households
  (`q = 1`), vs a network of the same households as cliques. Measured
  (2026-10-23, devcontainer, g++ -O2, CPU time, 8 interleaved runs of 60 days;
  households of 1-6, 349,602 agents, SIR with transmission 0.3): storage
  349,602 group ids vs 1,164,448 adjacency entries; per run 12 vs 9 ms at
  0.1% initial prevalence, 145 vs 170 ms at 5%, 488 vs 515 ms at 20%; the same
  final sizes. The within-group layer is the one way to give households.
- Phase 4: cost per step of a within-group layer as `q` falls (membership
  churn and queue notifications), at transit-like sizes (groups of 50-200,
  two transit layers per commuter).
- Phase 5: push vs pull for mixing layers early in an outbreak.
- Use CPU time and interleave variants; wall-clock on the macOS host is
  unreliable.

### Tracking the refactor in epiworld-benchmark

Added 2026-10-28. The benchmark's `v1-layers` branch (Section 6) answers one
question at every stage: did this phase change the time, memory, or results of
the models the benchmark already runs? Its scenarios are network models (an
SEIRH on a fixed small-world or GeoPops network; plus a day-0 vaccine; plus a
transmission tree and transition counts; at up to 1,000,000 agents), so they
exercise the network layer, the queue, and the single-layer path that every
0.x network model now takes.

- **Engine.** `epiworld-v1`, with a runner per scenario
  (`scenario_NN/runners/epiworld-v1/main.cpp`) that builds the model of the
  `epiworld` runner through the 1.0.0 API (`Model(n)`, `layer::network()`,
  `set_infectious_states()`), with the same flags and output record. Its pin
  is `EPIWORLD_V1_REF` in the benchmark's Makefile, a merge commit of epiworld
  `v1-layers`; records carry the version with that commit (`1.0.0+g<sha>`),
  so a new pin never reuses old runs.
- **A rerun.** Both C++ engines, `epiworld` (0.x) and `epiworld-v1`, at the
  full design of every scenario, in one invocation in the benchmark's
  container, one replicate at a time, the two engines' replicates
  interleaved. The 0.x engine is rerun too, so a comparison never spans
  machines or loads. A script appends the medians per scenario and size
  (simulation time, build time, peak memory, attack rate; both engines and
  their ratio) to `results/epiworld-v1-history.csv` under the stage's name,
  and refreshes the table in `docs/epiworld-v1.md`; the run's environment
  record is kept as `results/epiworld-v1-environments/<stage>.json`. The ratio, not the
  absolute time, is what is compared from one stage to the next.
- **Baseline.** The 0.x engine is the one the benchmark's `main` pins. A change
  in the ratio from one stage to the next is that stage's; the ratio itself
  also holds whatever `master` changed between that pin and its last merge
  into `v1-layers` (on 2026-10-28, the benchmark pins 0.17.1 and `master` is
  at 0.19.0), so move `main`'s pin first if the level matters.
- **What counts.** Until Phase 6, the attack rates of the two engines agree
  within noise (single runs need not match: the network is loaded through
  another path). A ratio of median simulation time or of peak memory that
  grows by more than 10% from the previous stage, in any scenario and size,
  is profiled before the next C++ phase merges, and the finding goes in the
  stage's note in `docs/epiworld-v1.md`.

| Stage | Rerun at | Runner change | What to look for |
|---|---|---|---|
| Catch-up | Phase 3d-1 (through #336) | the `epiworld-v1` runners, written once | a network layer against the in-`Agent` network: build time, memory of the ties, time per step |
| 3d-1b (#339) | its merge | none | build time and peak memory back to the 0.x level; the 1,000,000-agent simulation times rechecked |
| 3d-2, 3d-3 | each merge | none expected | no change: the scenarios use no entities, so a change is a cost on the shared path |
| Registry (#312) | its merge | none, unless building a model by hand changes (the runners add their own states) | build time |
| NH-1, NH-2 (#363); V-1, V-2 | NH-3 (the runners are rewritten then) | the runners declare the SEIRH as a natural history and use the plain classes (`Model`, not `Model<>`) | time per step of the cell table and the calendar; V-2 should change nothing |
| Phase 4 | each merge | if participation replaces `set_infectious_states()` | cost per step of the participation checks |
| Phase 5 | its merge | none | no change (push for mixing layers; the scenarios have none) |
| Phase 6 | its merge | none | the combination rule changes the draws: attack rates are checked against the other engines, and `epiworld-v1` gets calibration factors only if it leaves the agreement the others meet; time per step of independent exposures (Phase 0: about 4 ns per contact) |
| Phase 7 | 7a's merge (7b and 7c only if they touch the shared path) | none (the scenarios have no measles model or tracing) | 7a: the cost of the contact weights on the samplers' hot path (weight 1 should cost a skipped branch); measles has its own statistical checks |
| `master` -> `v1-layers` | a merge that touches the run loop, the queue, or networks | none | as the merged PR describes |
| 1.0.0 | after epiworld, epiworldR and epiworldpy 1.0.0 are tagged | the swap (below) | the published comparison with the other engines |

**The swap at 1.0.0.** A last PR into the benchmark's `v1-layers` makes the
`epiworld-v1` runners the `epiworld` runners (the engine is `epiworld` again),
ports the epiworldR and epiworldpy runners to 1.0.0, moves the three pins to
the releases, and reruns the family at the full design. The history stays in
`docs/epiworld-v1.md`; `epiworld-v1` leaves the engines and the results.
Then `v1-layers` merges into the benchmark's `main`.

## 9. Risks

- **Random stream changes.** Any change of draw order changes results. Phases
  1-2 must be draw-for-draw identical; the rule switch is isolated in Phase 6.
  The one exception: 3b's distinct-contact sampler (D9) changed the results of
  matrix mixing layers, and so of the mixing models.
- **Cloning and reset.** Layers behind `shared_ptr` must be deep-copied in
  `Model`'s copy constructor/assignment and `clone_ptr()` of every model, or
  `run_multiple()` shares state across threads. Every mutator must set the
  dirty flag; a path that edits a layer without it would leak state between
  replicates (cf. #311). Test it directly.
- **Hidden single-network assumptions** in models and global events (Phase 2).
- **Entities removal** (end of Phase 3) touches the measles models, Bubbles,
  and the entity-level tools and events; it makes Phase 3 the second-largest
  phase.
- **Integration branch drift.** `v1-layers` must merge `master` regularly, or
  the final merge is painful.
- **Binding churn** across four packages, spread over the phases by the
  per-phase wrapper ports; the `layer` column and moved accessors break positional
  readers.
- **Callables across the language boundary.** Generators, rewirers and
  user-defined layers written in R, Python or JS (calls back into the
  interpreter from inside a run, and from `run_multiple()` threads). The
  wrappers expose only the built-in generators until a phase needs more.
- **Layers a model ignores.** Models that keep their own sampler accept any
  layer but read only some: the connected models (`*CONN`) draw from the list
  of infected agents and ignore every layer (they go in the model
  consolidation); SIRLogit, SURV and the SEIR network-quarantine model read
  network layers only; the measles mixing models
  read their own mixing layer until 3d. An added layer then silently carries
  no transmission. By the end of Phase 3 each such model either moves to the
  generic path or rejects, in `add_layer()`, the layers it does not read; the
  wrappers document the gap until then.
- **Membership churn.** With low `q`, many memberships change every step; the
  queue notifications and group member lists must stay O(changes), not
  O(population).
- **Mixing push (D4).** Until Phase 5, a public mixing layer is pulled for
  every susceptible each step.
- **CRAN reverse dependencies.** epiworldR 1.0.0 breaks the CRAN releases of
  measles and epiworldRShiny (defunct models and arguments), and CRAN checks
  reverse dependencies on submission. Have both ported and ready before
  epiworldR is submitted, and submit them right after it is accepted (same
  maintainers); epiworldRShiny also waits for measles.

## 10. References

- Starsim source: `starsim/networks.py` (`Route`, `MixingPool`) and
  `starsim/diseases.py` (`Infection.infect`, `infect_route`,
  `finalize_infections`) -- <https://github.com/starsimhub/starsim>
- Starsim networks tutorial --
  <https://docs.idmod.org/projects/starsim/en/latest/tutorials/tut_networks.html>
- OpenABM-Covid19 documentation --
  <https://github.com/BDI-pathogens/OpenABM-Covid19/blob/master/documentation/covid19.md>
- Hinch et al. (2021), OpenABM-Covid19, PLOS Computational Biology --
  <https://doi.org/10.1371/journal.pcbi.1009146>
- EpiModel multilayer networks: `R/net.mod.infection.R` (`discord_edgelist`),
  `R/net.inputs.R` -- <https://github.com/EpiModel/EpiModel>
- JUNE commuting (checked in the source): `june/geography/station.py`
  (`get_commute_subgroup`), `june/geography/city.py`,
  `june/activity/activity_manager.py` -- <https://github.com/IDAS-Durham/JUNE>;
  JUNE-Germany -- <https://arxiv.org/abs/2303.05742>
- Sun, Axhausen, Lee, Huang (2013), Understanding metropolitan patterns of daily
  encounters, PNAS 110(34) -- <https://doi.org/10.1073/pnas.1306440110>
- Mueller (2025), From traffic to transmission: adapting an agent-based
  transport model to simulate the spreading of infectious diseases (MATSim-EpiSim),
  TU Berlin --
  <https://depositonce.tu-berlin.de/items/0ea18ef0-742d-4df0-b3fc-b4df4af97ada/full>
- Hiermann et al. (2025), EpiSim coupled with a capacity-constrained public
  transport flow model (Munich) -- <https://arxiv.org/abs/2511.06377>
- Covasim, FRED, FluTE, seirsplus, and the place-based summary of JUNE:
  described from memory; verify before relying on details.

---

## 11. Runbook: resuming the work

This section is for whoever picks the work up next, human or AI agent, in a
fresh session. With this plan, the open pull requests and the repositories,
it says what to do next. Read Sections 3 (settled decisions) and 6 (phases)
first; this section says how to carry them out.

### 11.1 Where the truth lives

- **This plan**: decisions and the order of work. It lives on epiworld's
  `v1-layers` branch as `contact-layers.md` (its review thread is PR #302).
- **GitHub**: what is done and what is in flight. The status table (11.6) is a
  summary; when it disagrees with GitHub, GitHub wins, and the next epiworld
  PR fixes the table.
- **Each wrapper's `VERSIONS` file** (11.3): the epiworld commit it vendors on
  its `v1-layers` branch.

### 11.2 Deciding the next step

Gather the state:

```sh
for r in epiworld epiworldR epiworldpy epiworldjs measles epiworld-benchmark; do
  echo "== $r"; gh pr list -R UofUEpiBio/$r --base v1-layers --state open
done
gh pr list -R UofUEpiBio/epiworld --base v1-layers --state merged --limit 10
git -C <epiworld checkout> log --oneline origin/v1-layers -10

# The epiworld commit each wrapper vendors, on its v1-layers branch
for f in epiworldR:inst/include/VERSIONS epiworldpy:epiworldpy/include/VERSIONS \
         epiworldjs:vendor/VERSIONS measles:inst/include/VERSIONS; do
  echo "-- ${f%%:*}"
  gh api "repos/UofUEpiBio/${f%%:*}/contents/${f#*:}?ref=v1-layers" \
    -q .content 2>/dev/null | base64 -d 2>/dev/null | grep '^epiworld' ||
    echo "no VERSIONS file: not caught up yet"
done

# The epiworld commit the benchmark's epiworld-v1 engine is built from
gh api "repos/UofUEpiBio/epiworld-benchmark/contents/Makefile?ref=v1-layers" \
  -q .content | base64 -d | grep '^EPIWORLD_V1_REF'
```

Then take the first of these that applies, do it, and stop:

1. **An open PR into `v1-layers`** (any repository) has unanswered review
   comments or failing CI: fix it, push, and reply to each comment with what
   changed. A review finding in vendored code is fixed in epiworld (its own
   PR into `v1-layers`), then re-vendored.
2. **The benchmark is behind.** Let M be the merge commit of the latest phase
   PR merged into epiworld `v1-layers`. The benchmark is behind when its
   `EPIWORLD_V1_REF` is not M and M is a stage of Section 8 (every phase
   merge is): rerun it (11.7). It goes before the wrappers so that a
   regression is fixed in C++ before they port the phase.
3. **A wrapper is behind.** A wrapper is behind when its vendored
   commit is not M or a descendant (`git merge-base --is-ancestor M <sha>`
   fails). Go through the wrappers in order -- epiworldR, epiworldpy,
   epiworldjs, measles -- and port the phase to the first one that is behind
   and has no open port PR (11.4). The next wrapper may start once the
   previous one's PR is open with no unanswered comments; measles waits until
   epiworldR's port has **merged**.
4. **Every wrapper is on M** (or has its port open with nothing to address)
   and the benchmark has been rerun on M with no regression left open:
   start the next C++ phase (the first row of 11.6 not yet merged), as
   Section 6 describes, within the one-phase lag rule.
5. **Everything waits on the user's merges**: report what is waiting and stop.

Rules for the agent:

- Never merge, close, or force-push a PR or a shared branch; the user merges.
  Never push to `master`/`main`.
- One PR at a time. After opening or updating one, report its link, what it
  does, and what comes next.
- When a step needs a design decision the plan does not settle, stop and ask.
- Follow each repository's `AGENTS.md`/`CLAUDE.md` (devcontainer builds, test
  conventions, amalgam regeneration in epiworld).

### 11.3 The repositories

Each one has a devcontainer (`.devcontainer/`); build and test in it.
Suggested checkouts are siblings of the epiworld checkout; use a worktree per
PR.

| Repository | Vendor epiworld | Records it in | Build and test (in the container) |
|---|---|---|---|
| epiworld | -- | -- | `make test WITH_OPENMP=0`; `make build/epiworld.hpp` (commit it) |
| epiworldR | `make update` (defaults to `v1-layers` on that branch) | `inst/include/VERSIONS` | `Rscript -e 'cpp11::cpp_register(); roxygen2::roxygenise()'`; `R CMD INSTALL .`; tinytest on `inst/tinytest`; `R CMD build` + `R CMD check --no-manual` |
| epiworldpy | `make update EPIWORLD_BRANCH=v1-layers` | `epiworldpy/include/VERSIONS` | `uv pip install .`; `pytest` |
| epiworldjs | `make update-vendors EPIWORLD_REF=v1-layers` (measles from epiworld's `include/measles`) | `vendor/VERSIONS` | `make check-version test`; `npx playwright test` before a release |
| measles | `make update EPIWORLD_BRANCH=v1-layers` (`include/measles`) | `inst/include/VERSIONS` | install epiworldR from its `v1-layers` first; tinytest; `R CMD check --no-manual` |
| epiworldRShiny | -- (no headers; `Remotes:` epiworldR and measles at their `v1-layers`) | -- | install epiworldR and measles from their `v1-layers` first; `R CMD check --no-manual`; start each app once |
| epiworld-benchmark | `EPIWORLD_V1_REF` in the Makefile (the `epiworld-v1` engine only) | the Makefile; each record's `engine_version` | `make container-image`; `make container-check`; `make container-smoke`; the rerun is `STAGE=<stage> make container-v1-stage` (11.7) |

**The pre-merge check** (Section 6, step 1) is `.github/workflows/downstream.yml`:
on every PR into `v1-layers`, one job per wrapper checks out the wrapper's
`v1-layers`, replaces its vendored headers with the PR's, and builds and
tests it (non-blocking). Read its results before the C++ PR merges and report
what breaks in the PR; a failure that a port can fix is expected, one that
needs a different C++ API is not. No wrapper code is written at this stage.
To reproduce a job locally, vendor the PR's branch
(`EPIWORLD_BRANCH=<pr branch>`), build, test, and discard the changes.

**A wrapper's first PR (catch-up)** also sets it up: on its `v1-layers`, the
Makefile defaults to epiworld `v1-layers`; the version is `1.0.0-0` (measles:
`0.5.0-0`, `epiworldR (>= 1.0.0)`, `Remotes: UofUEpiBio/epiworldR@v1-layers`);
CI runs on `v1-layers` (and `please-bump` does not fire there); the
`VERSIONS` file is written by the vendor target; and its `AGENTS.md` says
that on `v1-layers` this plan is the source of truth.

### 11.4 A wrapper port PR

- **Branch** `port-<epiworld branch>` off the wrapper's `v1-layers` (e.g.,
  `port-phase3b-within-group-mixing`); the catch-up is `v1-catchup`.
- **Title** `Port epiworld <phase> (UofUEpiBio/epiworld#N)`; the body starts
  with `Ports UofUEpiBio/epiworld#N; vendors <sha>.` so the state can be read
  from GitHub.
- **Content**: vendor M; bind what the phase adds, mirroring the C++ API
  (rule 18; no sugar the core lacks); turn what it removes into defunct stubs
  (R: the table in `R/epiworldR-defunct.R`; Python: `epiworldpy/_defunct.py`;
  JS: throw); rewrite the affected tests (few, end-to-end), examples and the
  vignettes the checks build; a NEWS entry under the `1.0.0-0` development
  version. Names and messages follow the epiworldR port of the same phase.
- **Done when** the wrapper's full test suite and check pass in its
  container; then open the PR into the wrapper's `v1-layers`.

### 11.5 What each phase means for the wrappers

| Phase | Wrapper work |
|---|---|
| 1-2 (catch-up) | Population in the constructors (`n`); layer objects (`layer_network(name, graph_*())`, `add_layer()`, `get_layer()`); network edits and edge lists on the network layer; contact matrix on the mixing layer; `Bubbles` names its layer; `agents_smallworld()` & co. defunct. |
| 3a | `layer` column in the transmissions; `get_layer()` by id; `set_weight(layer, param)`; `add_virus_target(layer, virus)`. |
| 3b | Bind `layer::Mixing` for user-added layers: one constructor with the groups and exactly one of a contact matrix and contact probabilities (vector or one number, `1` for cliques); `set_contact_prob()` / `get_contact_prob()`; `members_of()`, `get_group()`. The queue is internal. Expected values of the mixing models' tests change (distinct contacts, D9). |
| 3c | Per-layer `enable_tracing()` / `is_tracing()` / `get_tracing()` and its logs (3c-1); `groupmates_of()` on within-group layers (3c-2); whatever the wrapper binds of the model-level tracer (e.g., the quarantine models' parameters) follows the core, and removed accessors become defunct. |
| Consolidation | The removed models (`ModelSIRMixing`, `ModelSEIRMixing`, the four `*CONN`, the two SEIR quarantine models) become defunct stubs naming the replacement (the plain model + `add_layer()`; `ModelSEIRQuarantine`); the parameter that sets a mixing layer's contact level; tests and the vignettes that use them (epiworldR: getting-started, advanced-modeling, mixing, run-multiple, implementation) rewritten. epiworldjs: registry entries. measles: unaffected. |
| 3d-1 | `grouping::random()` and the generator form of `set_groups()` (epiworldR `grouping_random()`, epiworldpy `grouping.random()`). |
| 3d-2 | The measles mixing models lose `contact_matrix`: the user adds the mixing layer (`add_layer(model, layer_mixing("mixing", groups, contact_matrix = cm))`); bind `distribute_tool_to_groups()` / `distribute_virus_to_groups()` (vaccination by school, the measles vignettes); measles R package: constructors, tests and vignettes rewritten for the layer; epiworldjs: the measles presets add the layer instead of entities. |
| 3d-3b | `Bubbles`: bind `make_layer(q_household)` and the bubble contact probability (`set_ties()` / the constructor) (epiworldR, as built in #229: `bubbles(ties = "complete", layer, household_contact_prob, bubble_contact_prob)` builds the layer with `make_layer()` and adds it itself; the docs say which flavor and ties match which policy); `ties = "complete"` names the household layer, not a network layer; `get_created_ties()` / `restore_network()` (if bound) become defunct. |
| 3d | Membership builders (replacing the entity distribution functions). Entities removed: R `src/entities.cpp`, the entity R functions and their tests (`test-entity_tools.R`, `test-distribute-to-set.R`); Python `entity.cpp`; JS registry entries -- all defunct stubs pointing to the layer-membership builders. Mixing layers take memberships instead of entities. measles package: its models move to layers, so its constructors, tests and vignettes are rewritten. |
| Registry (#312) | Per-model bindings replaced by `make_model()` / `list_models()` (plus `get_model_info()`), with the named constructors kept as thin shims taking `ParamInfo::arg` names; `add_virus()` adds a strain of the model's virus (epiworldR's `add_virus.*` methods go; see NH-4); epiworldjs builds from the core registry and keeps only its population presets and slider steps; measles calls `measles::register_models()`. |
| Variants, no `TSeq` (V-1, V-2; with NH-4) | Ported together with the natural history (NH-4): the sequence bindings go (defunct stubs), variants are reported by id and parent, and `Model<>` becomes `Model` in the bindings. |
| 4 | Exclusion / `isolate(agent, keep)`, layer-targeted tools, schedules, persistence. |
| 5 | Re-vendor only, unless a push/pull setting becomes public. |
| epiworldRShiny (once, after the registry) | Its apps (`inst/models/shiny_*.R`) build every model through the registry and layers: networks from `agents_smallworld()` become a `layer_network()`, the `*CONN` apps a base model with a random-mixing layer (or dropped, since the base apps then cover them), renamed arguments (`transmission_prob`, `latent_period`); the measles app follows the measles port. |
| 6 | Expected values for the new combination rule; vignettes and migration guide. |
| 7 | 7a: `set_contact()` with a fractional weight or a parameter name, where the wrapper binds the natural history. 7b: bind the contact-tracing intervention and the statuses function; `ModelSEIRQuarantine` becomes a defunct stub naming the vignette that rebuilds it (epiworldR, epiworldpy: a vignette / docs page; epiworldjs: its registry entry goes). 7c: bind `ModelMeasles` on layers; the three measles model functions become defunct stubs naming the vignette; measles R package: vignettes rebuild the models from parts (or through the registry recipes), calibration uses the recipes, expected values statistical; epiworldjs (its population presets) and epiworldRShiny (its measles app) build the measles models from the registry recipes. |
| Release 1.0.0 (after 7) | Release in order: epiworld 1.0.0, then epiworldR, epiworldpy, epiworldjs, then measles after epiworldR is on CRAN, then epiworldRShiny. |

### 11.6 Status

Updated by every epiworld PR into `v1-layers` (last: 2026-12-10).

| Step | epiworld | epiworldR | epiworldpy | epiworldjs | measles |
|---|---|---|---|---|---|
| Phase 0 (benchmark) | #315 merged | -- | -- | -- | -- |
| Phases 1-2 | #316, #317 merged | #216 merged (catch-up through 3a) | #33 merged (catch-up through 3a) | #18 merged (catch-up through 3a) | #65 merged (catch-up through 3a) |
| Phase 3a (+ fixes) | #318, #319 merged | #216 | #33 | #18 | #65 |
| `downstream.yml` | #321 merged | | | | |
| Phase 3b | #323 merged (plan: #322; checked accessors: #324 merged) | #218 merged | #35 merged | #19 merged (re-vendor only: no layer objects in JS) | #66 merged (re-vendor only) |
| Phase 3c-1 (layer logs) | #325 merged (+ #329 merged: `ContactTracing::get_n_agents()`) | #220 merged | #36 merged | #20 merged (re-vendor only) | #67 (re-vendor only, with the consolidation) |
| `master` -> `v1-layers` | #328 merged (#327, the `ModelSEIR` recovery fix) | | | | |
| `rgraph_bernoulli()` with `p = 0` (fix applied to both branches: #342 on `master`) | #343 merged | re-vendor only | re-vendor only | re-vendor only | re-vendor only |
| Model consolidation | #331 merged (plan: #326; wording: #332) | #222 merged | #37 merged | #21 merged | #67 (re-vendor only) |
| Phase 3c-2 (group history) | #333 merged | #223 merged | #38 merged | #22 merged (re-vendor only) | #67 (re-vendor only) |
| Phase 3d-1 (groupings) | #335 merged (+ #336 merged: whole-number counts) | #224, #225 merged | #39, #40 merged | #23 merged, #24 (superseded by #25: close) | #67 merged (re-vendor only) |
| 3d-1b (networks without maps, #339) | #341 merged | #227 merged | #42 merged | #27 merged | #70 merged |
| Phase 3d-2 (measles on layers) | #340 merged (+ `master`: the queue fix, #338; #345 merged: log capacity, group counts) | #226 merged | #41 merged (re-vendor only) | #25 merged | #68 merged |
| Phase 3d-3a (entities and the model tracer removed) | #349 merged | #228 merged (with #351) | with 3d-3b (#43 merged) | with 3d-3b (#29 merged) | with 3d-3b (#71 merged) |
| `master` -> `v1-layers` (measles stage durations, #348; seeding resets the distributions, #350) | #351 merged (squashed: the merge base is still c340f876) | re-vendor (`main` -> `v1-layers`), #228 merged | #43 merged (`main` -> `v1-layers`: epiworldpy#34) | #29 merged (`main` -> `v1-layers`: epiworldjs#26, #28) | #71 merged (`main` -> `v1-layers`: measles#69) |
| Phase 3d-3b (Bubbles on a layer, example model) | #353 merged (+ #354: which flavor and ties match which policy) | #229 merged (+ #230: the peer row is an approximation) | #43 merged (with 3d-3a, #351; first `Bubbles` binding: `epiworldpy.Bubbles`, `make_layer()`, `add_globalevent()`) | #29 merged (with 3d-3a, #351; re-vendor only) | #71 merged (with 3d-3a, #351 and measles#69; re-vendor only) |
| Registry (#312) | #356 merged (its `InfectionStates` removed by #363: a user's virus is a strain of the model's) | with NH-4 (#231 merged) | with NH-4 (#44 merged) | with NH-4 (#30 merged) | with NH-4 (#72 merged) |
| Natural history (status × stage; `natural-history.md`, before Phase 4) | plan: #361 merged (replaces #358-#360, closed); NH-1 and NH-2: #363 merged; NH-3 (branch `nh-3-docs`: docs and diagrams drawn from the declarations): #366 merged; the benchmark runners and rerun: UofUEpiBio/epiworld-benchmark#35 (simulation time regressed in three rows, profiled to the reset); the reset fix (branch `reset-no-realloc`: placements in reused buffers, natural-history records made as agents move): #367 merged; its rerun (UofUEpiBio/epiworld-benchmark#36) fixed 1,000,000 agents, and left scenario_00 at 100,000 and GeoPops about 15% above 3d-3b, in the daily step; the step's cost (branch `nh-step-cost`: `par_at()` inlined, the stage of a cell without a division, the status part apart): #368 merged; its rerun (UofUEpiBio/epiworld-benchmark#37): no ratio grew by more than 10% (scenario_00 at 100,000 stays at 1.13; on denser and layered synthetic networks the remaining cost is per infected agent, not per contact or layer); found by the epiworldR port: an agent given a tool or virus the model does not hold crashed (since V-1 only the model's copy has an id), now an error: #369 merged; the benchmark reruns UofUEpiBio/epiworld-benchmark#35, #36 and #37 merged; the decisions that close the plan (16-21: `rule()` and the calendar deferred, the measles quarantine exemption by tool name, diagrams without transition labels): NH-close (this PR); next, NH-5 (several diseases per model, one infection per agent; the database per disease; accessors by margin), plan first | #231 merged (NH-4: natural history, placement, variants by id, plain classes, the registry; vendors fe2385a0) | #44 merged (NH-4; vendors fe2385a0) | #30 merged (NH-4; vendors fe2385a0) | #72 merged (NH-4; vendors fe2385a0; keeps `epiworldR (>= 1.0.0)`: see the release item in Phase 6) |
| Variants by id (V-1) and no `TSeq` template (V-2) (after #363, before NH-3) | V-1: #364 merged; V-2: #365 merged | with NH-4 (#231 merged) | with NH-4 (#44 merged) | with NH-4 (#30 merged) | with NH-4 (#72 merged) |
| NH-close (decisions 16-21, the measles quarantine exemption by tool name, diagrams without labels) | #370 merged | #232 merged | #45 merged | #31 merged (re-vendor only) | #73 merged (binds `set_quarantine_exempt_tools()`) |
| NH-5: several diseases per model, one infection per agent (`several-diseases.md`, before Phase 4) | plan: #371 merged; NH-5a (one track per disease, still one disease; identical histories, about +2% instructions): #372; the database in parts (`DataRegistry`, `DiseaseRecord`) and its implementation in four files, identical results: #373 merged (it renamed the `tool_info` column to `reg.tool_name` by mistake; fixed, with the columns of every output table now tested: #374 merged); NH-5b-1 (the outputs by disease: a `disease` argument and column everywhere, the accessors by margin; identical numbers): #375 merged; benchmark rerun at #373: UofUEpiBio/epiworld-benchmark#38 merged (no regression); rerun at #376 (with #375): stage `nh-5b-1`, branch `port-nh-5b1-outputs`, to be rerun on a quiet machine (the first run shared it with other work; callgrind: +45 instructions in 1.12 billion, SEIR at 100,000 agents); NH-5b-2 (several diseases in the engine: one engine state per agent, a record per disease, `strain()`, targets by disease, `.of()`, "Removed (other disease)"; identical with one disease): #377 merged; benchmark rerun at #376: UofUEpiBio/epiworld-benchmark#39 (no regression); NH-5b-3 (transitions by strain, `get_hist_virus_transitions()`; the SEIR quarantine exemption by disease; the natural-history docs page): #378 merged; benchmark rerun at #377: UofUEpiBio/epiworld-benchmark#40 (scenario_04, GeoPops, 0.97 to 1.08: the one-disease stage update no longer inlined); its fix (`nh_step_stage<One>()`, the reaction check inline) with `DataBase::get_virus_name(id)` and `get_virus_disease(id)` (the wrappers label variant ids with them; mutations are not among the model's viruses): #379 merged; benchmark rerun at #379 (stage `nh-5b-3`): UofUEpiBio/epiworld-benchmark#41 merged (scenario_04 back to 0.96; no ratio grew by more than 10%) | re-vendored to #376 by #234 (merged); NH-5c (the ports of NH-5b-1 to 5b-3, vendoring #379): #235 merged | re-vendored to #376 with #46 (merged); NH-5c: #47 merged | NH-5c (the `disease` column; no targets bound): #32 merged | NH-5c (the `disease` column): #74 merged |
| C++ extensions in the wrappers (user-written C++ on a model built in R or Python: `as_model()`, checked by the epiworld major version) | -- | #233 merged (`cpp_source_epiworld()`, `<epiworldR/extension.h>`) | #46 merged (`cpp_source()`, `get_include()`, `<epiworldpy/extension.hpp>`) | -- | -- |
| MSVC: `M_PI` (not standard) in the lognormal draw broke the Windows wheels since #363 | #376 merged | #234 merged (re-vendor) | with #46 (merged) | with NH-5c | with NH-5c |
| Phase 4 (split into 4a-4d, Section 6) | 4a (exclusion by status per layer, closing a layer, the order of interventions; identical results for every registered model): #380 merged; benchmark rerun at #380 (stage `4a`): UofUEpiBio/epiworld-benchmark#42 merged; 4b (tools that target layers, `add_layer_target()`; identical results): #381 merged; benchmark rerun at #381 (stage `4b`; two ratios grew by more than 10%, profiled: +0.1% instructions, noise): UofUEpiBio/epiworld-benchmark#43; 4c (schedules, persistence, parameter cycles, the transit example; identical results): #383 merged; benchmark rerun at #383 (stage `4c`, reports re-rendered): UofUEpiBio/epiworld-benchmark#44 merged; 4d (the STERGM rewirer example; the `is_running()` fix): #384 merged; benchmark rerun at #384 (stage `4d`): UofUEpiBio/epiworld-benchmark#45 | 4a, 4b: #236; 4c: #237 | 4a, 4b: #48; 4c: #49 | 4a, 4b: #33 (re-vendor only); 4c: #34 (re-vendor only) | 4a, 4b: #75 (re-vendor; the measles models refuse exclusions and layer targets until Phase 7); 4c: #76 (a schedule test on the measles mixing layer) |
| Phase 5 (push for mixing layers; one push/pull choice per step) | #386 merged; benchmark rerun at #386 (stage `5`, reports re-rendered; scenario_00 at 10,000 +6% instructions: the push loop's lambda no longer inlined, fixed in 6a): UofUEpiBio/epiworld-benchmark#46 | #238 merged (with 4d) | #50 merged (with 4d) | #35 merged (with 4d) | #76 (with 4c and 4d; the measles models keep pulling) |
| Phase 6 (split: 6a the combination rule, 6b the layer docs and the migration guide) | 6a (independent exposures for transmission, pull and push; the push loop over a span instead of a lambda; test names that Catch2 reads as test specs, which made the suite skip 47a and four tests merged by #387, are now rejected at compile time): #388 merged; benchmark rerun at #388 (stage `6a`; attack rates within the other engines', no calibration factor; `log1p` per contact profiled, fixed in 6b): UofUEpiBio/epiworld-benchmark#47; 6b (`docs/impl/contact-layers.md`, the migration guide `docs/impl/migrating-to-1.0.md`, links from the mixing, queueing and index pages; `ContactLayer::is_source()`, so a layer type of your own can apply the mask `sample()` receives, with a test of such a layer; `epiworld::math` with its own `log1m()`, the cached hazard): #389 merged; benchmark rerun at #389 (stage `6b`; no regression): UofUEpiBio/epiworld-benchmark#48 merged | #239 (6a), #240 (6b) merged | #51 (6a), #52 (6b) merged | #36 (6a), #37 (6b; re-vendor only) merged | #77 (6a), #78 (6b; re-vendor only) merged |
| Phase 7 (measles from building blocks: the generic sampler, one contact-tracing intervention; the final step before 1.0.0) | plan (the 7a-7c split; the quarantine models removed, rebuilt in examples and a docs page; the measles recipes stay in the registry): #392 merged; 7a (fractional contact weights: `set_contact(stage, w)` with a number in [0, 1] or a parameter's name, `set_contact_reduction()` for 1 minus a parameter, for stages and statuses; the weight thins the contacts in every sampler, a thinned contact is not logged; weights 0 and 1 take no draw, so every registered model, on networks and mixing layers, pulled and pushed, gives identical results; tests `62a`-`62c`): #393 merged; benchmark rerun at #393 (stage `7a`): UofUEpiBio/epiworld-benchmark#49 merged; 7b (`InterventionContactTracing`, the public-health statuses function, `ModelSEIRQuarantine` removed and rebuilt in `examples/26-seir-quarantine` with identical results, the docs page `quarantine-models.md`; tests `63a`-`63c`): this PR (branch `phase-7b-contact-tracing`); 7c (`ModelMeasles` on any layers; the three measles models removed): not started | 7a: UofUEpiBio/epiworldR#241 merged | 7a: UofUEpiBio/epiworldpy#53 merged | 7a: UofUEpiBio/epiworldjs#38 merged | 7a: UofUEpiBio/measles#79 open |

epiworldRShiny (Section 6): the one port (to epiworldR and measles 1.0.0:
layers, the registry, several diseases) is epiworldRShiny#60, merged into its
new `v1-layers` branch (created 2026-11-17 from `main`), with #59 (the
measles parameter table) included. The `*CONN` apps stay, as the base model
plus a random-mixing layer. Later phases update it with the measles port
(Phase 7).

epiworld-benchmark (Section 8, 11.7): `v1-layers` branch; the catch-up (the
`epiworld-v1` engine, stage 3d-1) is UofUEpiBio/epiworld-benchmark#31. Stage
3d-1 found the same attack rates and simulation as fast or faster up to
165,865 agents, but building a network layer from an `AdjList` takes 5-9
times the 0.x build time and up to 2.6 times the peak memory (the freed
`std::map`s stay resident); 1,000,000 agents is noisy and rechecked next
stage. Under the 10% rule, this was to be fixed before 3d-2 merged; 3d-2
merged first, and 3d-1b (#341) builds networks without maps. Stage 3d-1b
(UofUEpiBio/epiworld-benchmark#32, merged) has the build at 0.71-0.90 times
0.x's and peak memory at 0.78-0.99; the simulation ratio rose above 10% up to
165,865 agents, profiled as page faults moved from the build into the run
(the 3d-1 build left freed memory the run reused), not a cost per step.
Stages 3d-3a (#33) and 3d-3b (#34, pin 07ed7a0d) are merged with no
regression; at 3d-3b the 1,000,000-agent simulation ratio rose from 0.81 to
0.91 because the 0.x run happened to be faster (the 1.0 run was faster too).

**Next** (as of the date above): Phases 4, 5 and 6 are merged, with their
benchmark reruns and wrapper ports (6b: no regression; the wrappers
re-vendored `7d731a63`). #392 split Phase 7 into 7a (fractional contact
weights; merged, #393, with its benchmark rerun and wrapper ports open), 7b
(one contact-tracing intervention in the core, `ModelSEIRQuarantine` removed,
its rebuild identical; this PR, branch `phase-7b-contact-tracing`) and 7c (`ModelMeasles` on any layers, the three measles
models removed and rebuilt in examples, their recipes kept in the registry;
the measles results change once). Each goes through the usual cycle
(benchmark rerun for 7a, wrapper ports, Codex review); then the 1.0.0
release. The
diagrams' pictures (`docs/assets/img`) are rendered with `make -C
include/measles all` and `make -C include/epiworld/models all` (mermaid.ink);
they still show the labeled diagrams from before #370.

### 11.7 A benchmark rerun

- **Branch** `port-<epiworld branch>` off the benchmark's `v1-layers` (the
  first one is `v1-catchup`). **Title** `Rerun epiworld-v1 at <stage>
  (UofUEpiBio/epiworld#N)`; the body starts with `Pins <sha>
  (UofUEpiBio/epiworld#N).`
- **Content**: move `EPIWORLD_V1_REF` to M; change the `epiworld-v1` runners
  only if the stage changed the API they use (Section 8); `make
  container-check` and `make container-smoke`; then, with nothing else
  running, `STAGE=<stage> make container-v1-stage`, which reruns both C++
  engines and appends the stage to the history. Then re-render the reports
  (`make container-report`: the README, `docs/` and the scenario reports,
  whose figures compare epiworld-v1 with the other engines) and fix whatever
  stops them (e.g., `code_regions.yml` anchors after a runner change). Commit
  the records, the history, the table and the reports. The PR body quotes the
  stage's rows and says whether any ratio grew by more than 10% from the
  previous stage, and how the ratios compare with the last stage at parity
  with 0.x (3d-3b), so that slow drift shows too (added 2026-11-19: the
  reports had not been rendered since 3d-3a, and the small scenarios had
  drifted from about 1.00 to 1.10-1.17 without any single stage passing 10%).
- **A regression** is profiled in epiworld; its fix is an epiworld PR into
  `v1-layers`, followed by another rerun, before the next C++ phase merges.
- **`main` -> `v1-layers`** merges, as in the wrappers. A conflict under
  `results/` takes `main`'s side, then `make collect`; the next rerun
  replaces the two C++ engines' records.

---

## Appendix A. Quarantine and isolation as layer-targeted interventions (reconciled with Phase 7, 2026-11-17)

Raised on 2026-10-30, while 3d-1b (#341) was open. **Phase 7 (settled
2026-11-16) adopted the idea**: one `ModelMeasles` on any layers, one
contact-tracing intervention in the core instead of four copies of the loop,
and the quarantine models removed, rebuilt in examples from the disease, the
statuses, the layers and that intervention (2026-12-03). This appendix keeps the idea's motivation and says how each of its questions was
answered (the last three on 2026-11-17).

### The idea

With layers, a model only needs to describe the disease. The contact
structure is the layers the user adds, and the public-health response is a
set of interventions that target layers by name. For measles: isolation of
detected cases; contact quarantine traced and applied on chosen layers (with
`layers = "school"`, school contacts are traced and the quarantined stay out
of school only, while households and community mixing keep running); and
PEP, which already works this way (`InterventionMeaslesPEP`). A model with
schools, households and a community contact matrix, with quarantine only at
school, then needs no new model class.

### The questions, answered

1. **Quarantine as states or as a flag: neither, a status.** Since NH-4 and
   NH-close, quarantine and isolation are statuses (Free, Quarantined,
   Isolated, Hospitalized), orthogonal to the disease's stages: they no longer
   multiply the disease's states, and the status history counts them, so an
   intervention needs no history of its own. What the 2026-10-30 note called
   a per-layer flag is Phase 4's exclusion keyed by status, per layer (added
   to Phase 4's list).
2. **Order of interventions: the order in which they were added**, at one
   fixed point of the step (after the transmission and stage updates, before
   the records), so results do not depend on anything else (settled
   2026-11-17; implemented in Phase 4, which adds layer-targeted tools and
   isolation and so first runs several actions in one step).
3. **Detection lives in the tracing intervention** (settled 2026-11-17):
   detection probability and delay are its options, so a model without
   interventions has no detection parameters and the parameter belongs to the
   policy that uses it. The cost, paid in Phase 7: `ModelMeasles` has no
   detection parameters; the examples and the registry recipes pass theirs
   (same names, so the measles parameter table keeps them) to the
   intervention.
4. **Results change: answered.** Phase 7 changes the measles results with
   the combination rule (Phase 6), and the expected values are updated once
   for both. The checks are statistical, with realistic parameters (the
   measles package is used for policy work).
5. **Timing: answered.** Phase 7 is last, after Phases 4 and 6, and in
   1.0.0. The models are removed and rebuilt in examples from
   `ModelMeasles` (or the SEIR disease) plus the intervention; the wrappers
   turn them into defunct stubs naming the vignette (2026-12-03).
6. **Names** (settled 2026-11-17): `ModelMeasles` for the disease; the
   intervention named by what it does (contact tracing, with quarantine and
   isolation as its actions), taking the layers it traces and the layers it
   excludes from. The exact spelling in each wrapper follows Section 6's
   naming when Phase 7 binds it.
