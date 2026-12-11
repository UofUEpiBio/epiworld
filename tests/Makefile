$(NAME)_SOURCES := \
	main.cpp \
   	00-cloning-model.cpp \
	00-lfmcmc.cpp \
	01-model-methods.cpp \
	01-sample.cpp \
	01-sir.cpp \
	01-sirconnected.cpp \
	01b-sir.cpp \
	01c-sir.cpp \
	02-reproducible-sir.cpp \
	03-sis.cpp \
	04-initial-dist.cpp \
	05-mixing.cpp \
	05b-mixing.cpp \
	05c-mixing.cpp \
	05d-mixing.cpp \
	06-mixing.cpp \
	06b-mixing.cpp \
	09-distribute-tools-and-viruses.cpp \
	09b-assign.cpp \
	10-generation-interval.cpp \
	11-random-numbers.cpp \
	12-diagrams.cpp \
	13-rt.cpp \
	14a-measles.cpp \
	14b-measles.cpp \
	14c-measles.cpp \
	14d-measles.cpp \
	14e-measles.cpp \
	14f-measles-pep.cpp \
	14g-measles-pep.cpp \
	14i-measles-pep-timeline.cpp \
	14j-measles-pep-groups.cpp \
	14k-measles-stages.cpp \
	14l-measles-stages-laws.cpp \
	15-edgelist-after-run-multiple.cpp \
	17a-mixing-quarantine.cpp \
	17b-mixing-quarantine.cpp \
	17c-mixing-quarantine.cpp \
	17f-mixing-quarantine.cpp \
	18a-measles-mixing.cpp \
	18b-measles-mixing.cpp \
	18c-measles-mixing.cpp \
	18d-measles-mixing.cpp \
	18e-measles-mixing-queue.cpp \
	18f-measles-mixing-r0s.cpp \
	18g-measles-mixing-isolated.cpp \
	18h-measles-mixing-layer.cpp \
	18i-measles-mixing-small-log.cpp \
	18j-measles-mixing-contact-cap.cpp \
	18k-measles-mixing-quarantine-exempt.cpp \
	19a-measles-mixing-risk-quarantine-basic.cpp \
	19b-measles-mixing-risk-quarantine-transitions.cpp \
	19c-measles-mixing-risk-quarantine-durations.cpp \
	19d-measles-mixing-risk-quarantine-process.cpp \
	19e-measles-mixing-risk-quarantine-hetero.cpp \
	20a-rewire-degseq.cpp \
	22a-globalevents.cpp \
	24a-virus-hist.cpp \
	25a-hospitalizationstracker.cpp \
	25b-hospitalizationstracker-validation.cpp \
	27-shortcreek.cpp \
	28a-epiassert.cpp \
	29a-sbm.cpp \
	29a-state-update-transition.cpp \
	30b-contact-tracing.cpp \
	30c-layer-tracing.cpp \
	32a-bubbles.cpp \
	33a-edges.cpp \
	34a-transmission-push-pull.cpp \
	34b-transmission-models.cpp \
	34c-agents-in-state.cpp \
	34d-transmission-heterogeneous.cpp \
	34e-transmission-auto-choice.cpp \
	35a-directed-network.cpp \
	35b-directed-transmission.cpp \
	35c-bernoulli-extreme-p.cpp \
	36a-edgelist.cpp \
	37a-parameters.cpp \
	38a-mixing-sampler.cpp \
	39a-post-sampling-pull.cpp \
	39b-post-sampling-mixing.cpp \
	39c-post-sampling-clone.cpp \
	39d-post-sampling-push.cpp \
	40a-saver-memory.cpp \
	41-agent-mutate-virus.cpp \
	42a-tool-target.cpp \
	42b-tool-target-mutation.cpp \
	42c-tool-target-reuse.cpp \
	43-run-multiple-team-size.cpp \
	44-seir-exposed-not-infectious.cpp \
	45-seir-recovery-tools.cpp \
	45a-layer-mixing-groups.cpp \
	45b-layer-dirty-reset.cpp \
	46a-layer-network-several.cpp \
	46b-layer-network-reset.cpp \
	46c-layer-ownership.cpp \
	46d-layer-network-many-exposures.cpp \
	47a-layer-weights-targets.cpp \
	48a-layer-mixing-within-groups.cpp \
	48b-mixing-group-history.cpp \
	49a-mixing-models.cpp \
	49b-contact-rate-param.cpp \
	50a-rng-seed-reset.cpp \
	51a-model-registry.cpp \
	52a-natural-history.cpp \
	52b-natural-history-queue.cpp \
	52c-natural-history-models.cpp \
	53a-outputs-by-disease.cpp \
	54a-two-diseases.cpp \
	54b-second-disease-unseeded.cpp \
	54c-two-diseases-rules.cpp \
	55a-layer-exclude-status.cpp \
	55b-layer-close.cpp \
	55c-layer-exclude-rate.cpp \
	56a-tool-layer-targets.cpp \
	57a-layer-schedule.cpp \
	57b-layer-persistence.cpp \
	58a-run-after-error.cpp \
	59a-push-mixing.cpp \
	60a-custom-layer.cpp \
	61a-math-functions.cpp \
	62a-contact-weights-mixing.cpp \
	62b-contact-weights-network.cpp \
	62c-contact-weights-param.cpp \
	63a-contact-tracing-seir-identity.cpp \
	63b-contact-tracing-school-only.cpp \
	63c-contact-tracing-options.cpp

# Coverage of the library only: the test sources themselves are always ~100%
# covered and would inflate the figure.
$(NAME)_COV_DIRS := \
	$(ROOT_SOURCE_DIR)/include/epiworld
	
$(NAME)_TEST_HOOKS := \
	make-all-$(NAME)-dirs \
	relocate-all-$(NAME)-resources

include share/mk/epw.test.mk
	
# HOOK: Make all saver dirs needed for tests.
.PHONY: make-all-$(NAME)-dirs
make-all-$(NAME)-dirs: override NAME := $(NAME)
make-all-$(NAME)-dirs:
	$(SAY) "HOOK" $@
	$(V) mkdir -p $($(NAME)_TEST_DIR)
	$(V)for f in "$($(NAME)_SOURCE_DIR)"/*.cpp; do \
	    mkdir -p "$($(NAME)_TEST_DIR)/$$(basename "$$f" .cpp)-saves"; \
	done
	
# HOOK: Relocate all resource files to the test directory.
.PHONY: relocate-all-$(NAME)-resources
relocate-all-$(NAME)-resources: override NAME := $(NAME)
relocate-all-$(NAME)-resources:
	$(SAY) "HOOK" $@
	$(V) mkdir -p $($(NAME)_TEST_DIR)
	$(V) cp $($(NAME)_SOURCE_DIR)/resources/*  $($(NAME)_TEST_DIR)/
