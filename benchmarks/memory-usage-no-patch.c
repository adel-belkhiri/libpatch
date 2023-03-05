#include <stdlib.h>
#include <unistd.h>

struct patch_probe_context;

void empty_probe(struct patch_probe_context *ctx, bool ret_or_probe)
{
	(void)ctx;
	(void)ret_or_probe;
}

int main(int argc, char *argv[])
{
	(void)argc;
	(void)argv;

	pause();

	return EXIT_SUCCESS;
}

#include "dummy.h"
