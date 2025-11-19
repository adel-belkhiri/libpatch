#include <time.h>
#include <inttypes.h>

#include <dlfcn.h>

#include <libpatch/patch.h>

#define die(FMT, ARGS...)				\
	({						\
		fprintf(stderr, FMT "\n", ##ARGS);	\
		exit(EXIT_FAILURE);			\
	})

#define ensure_patch(FN, ARGS...)			\
	({						\
		patch_status status = FN(ARGS);		\
		if (PATCH_OK != status) {		\
			die(#FN "(): %d", status);	\
		}					\
	})

#define NSEC_PER_SEC  1000000000UL
static uint64_t gettime(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);

	return (uint64_t)ts.tv_sec * NSEC_PER_SEC + ts.tv_nsec;
}

static void empty_probe(struct patch_exec_context *ctx, uint8_t ret)
{
	(void) ctx;
	(void) ret;
}

int main(int argc, char *argv[])
{
	u64 then, now;
	long long count;
	size_t patch_count;
	void (**dummies)(void);
	patch_attr attr;
	struct patch_option options[] = {
		{
			.type = PATCH_OPT_HASHMAP_POW2,
			.hashmap_pow2 = 15,
		},
	};

	if (argc < 2) {
		fprintf(stderr, "Usage: %s COUNT\n", argv[0]);
		exit(EXIT_FAILURE);
	}

	count = atoll(argv[1]);

	patch_count = (size_t)count;

	dummies = calloc(patch_count, sizeof(void (*)(void)));

	for (size_t k=0; k<patch_count; ++k) {
		char sym[80];
		snprintf(sym, sizeof(sym), "dummy_%zu", k);
		dummies[k] = dlsym(RTLD_DEFAULT, sym);
		assert(dummies[k]);
	}

	ensure_patch(patch_init, options, array_size(options));
	ensure_patch(patch_attr_init, &attr, sizeof(attr));
	ensure_patch(patch_attr_set_initial_state, &attr, PATCH_ENABLED);

	then = gettime();
	for (size_t k=0; k<patch_count; ++k) {

		struct patch_location location = {
			.type        = PATCH_LOCATION_RANGE,
			.direction   = PATCH_LOCATION_FORWARD,
			.algorithm   = PATCH_LOCATION_FIRST,
			.range.lower = (uintptr_t)dummies[k],
			.range.upper = 0,
		};

		struct patch_exec_model exec_model = {
			.type                    = PATCH_EXEC_MODEL_PROBE_AROUND,
			.probe.read_registers    = 0,
			.probe.write_registers   = 0,
			.probe.clobber_registers = PATCH_REGS_ALL,
			.probe.procedure         = &empty_probe,
		};

		patch_t patch;

		ensure_patch(patch_make,
			     &location,
			     &exec_model,
			     &attr,
			     &patch,
			     NULL);

	}
	ensure_patch(patch_commit);
	now = gettime();

	ensure_patch(patch_attr_fini, &attr);
	ensure_patch(patch_fini);

	printf("%" PRIu64 "\n", now - then);

	return EXIT_SUCCESS;
}
