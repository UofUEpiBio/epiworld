# Compilation failures (#116):
# 	08-queuing \

PACKAGES := \
	00-hello-world \
	01-seir 01-sir 01-sis \
	02-sir_multiple_runs 02b-sir_multiple_runs \
	03-simple-sir \
	05-user-data \
	07-surveillance \
	10-likelihood-free-mcmc \
	13-genint \
	14-community-hosp \
	15-seird-transitions \
	16-sbm \
	17-sbm-scalability \
	18-seir-network-quarantine-benchmark \
	19-poisson-approximation-binomial \
	20-transmission-benchmark \
	21-parameter-lookup-benchmark \
	22-post-sampling-benchmark \
	23-layers \
	24-transit \
	25-ergm-rewirer \
	26-seir-quarantine
	
# Only with OpenMP
ifneq ($(filter 1 yes true,$(WITH_OPENMP)),)
    PACKAGES += 06-sir-omp 06b-sir-omp
endif
