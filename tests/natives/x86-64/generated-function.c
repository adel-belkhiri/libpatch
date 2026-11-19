/* SPDX-License-Identifier: MIT */
#include <libpatch/patch.h>
#include <libpatch/tools.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void check(int success, const char *expression)
{
	if (!success) {
		fprintf(stderr, "failed: %s\n", expression);
		exit(EXIT_FAILURE);
	}
}
#define CHECK(expr) check((expr), #expr)

static unsigned int hits;
static void probe(struct patch_exec_context *ctx, uint8_t post)
{
	(void)ctx;
	(void)post;
	++hits;
}

static void exercise(int wxe)
{
	size_t page_size = sysconf(_SC_PAGESIZE);
	unsigned char *code = mmap(NULL, page_size, PROT_READ | PROT_WRITE,
				  MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	/* mov rax,rsi; add rax,[rdi+disp32(0)]; ret */
	const unsigned char bytes[] = {
		0x48, 0x89, 0xf0, 0x48, 0x03, 0x87, 0, 0, 0, 0, 0xc3,
	};
	struct patch_option option = { .type = PATCH_OPT_ENABLE_WXE, .enable_wxe = wxe };
	struct patch_location location = {
		.type = PATCH_LOCATION_ADDRESS, .address = (uintptr_t)code + 3,
	};
	struct patch_exec_model model = {
		.type = PATCH_EXEC_MODEL_PROBE,
		.probe.procedure = probe,
		.probe.clobber_registers = PATCH_REGS_ALL,
	};
	patch_attr attr;
	patch_t patch;
	uintptr_t resolved;
	size_t size;
	long value = 23;
	long (*function)(long *, long) = (void *)code;

	CHECK(code != MAP_FAILED);
	memcpy(code, bytes, sizeof(bytes));
	CHECK(PATCH_OK == patch_init(&option, 1));
	if (wxe) {
		CHECK(PATCH_ERR_INVAL == patch_register_function("generated", (uintptr_t)code, sizeof(bytes)));
		CHECK(PATCH_OK == patch_fini());
		CHECK(0 == munmap(code, page_size));
		return;
	}
	CHECK(PATCH_ERR_INVAL == patch_register_function(NULL, (uintptr_t)code, sizeof(bytes)));
	CHECK(PATCH_ERR_INVAL == patch_register_function("bad", UINTPTR_MAX - 1, 3));
	CHECK(PATCH_ERR_LOCATION == patch_register_function("unmapped", 1, 7));
	CHECK(PATCH_ERR_LOCATION == patch_register_function("rw", (uintptr_t)code, sizeof(bytes)));
	CHECK(0 == mprotect(code, page_size, PROT_READ | PROT_EXEC));

	CHECK(PATCH_OK == patch_register_function("generated", (uintptr_t)code, sizeof(bytes)));
	CHECK(PATCH_OK == patch_register_function("generated", (uintptr_t)code, sizeof(bytes)));
	CHECK(PATCH_ERR_LOCATION == patch_register_function("overlap", (uintptr_t)code + 3, 7));
	CHECK(PATCH_OK == patch_resolve("generated", "generated", &resolved, &size));
	CHECK(resolved == (uintptr_t)code && size == sizeof(bytes));
	CHECK(PATCH_OK == patch_attr_init(&attr, sizeof(attr)));
	CHECK(PATCH_OK == patch_attr_set_initial_state(&attr, PATCH_ENABLED));
	CHECK(PATCH_OK == patch_attr_set_trap_policy(&attr, PATCH_TRAP_POLICY_FORBID));
	CHECK(PATCH_OK == patch_make(&location, &model, &attr, &patch, NULL));
	CHECK(PATCH_OK == patch_commit());
	hits = 0;
	CHECK(function(&value, 19) == 42);
	CHECK(hits == 1);
	CHECK(PATCH_OK == patch_drop(patch));
	CHECK(PATCH_OK == patch_commit());
	CHECK(PATCH_OK == patch_gc(PATCH_GC_ALL, PATCH_GC_PATCH_SYNC));
	CHECK(PATCH_OK == patch_attr_fini(&attr));
	CHECK(PATCH_OK == patch_fini());
	CHECK(function(&value, -25) == -2);
	CHECK(0 == memcmp(code, bytes, sizeof(bytes)));
	CHECK(0 == munmap(code, page_size));
}

int main(void)
{
	CHECK(PATCH_ERR_INIT == patch_register_function("early", 1, 7));
	for (int wxe = 0; wxe < 2; ++wxe) {
		pid_t child = fork();
		int status;
		CHECK(child >= 0);
		if (!child) {
			exercise(wxe);
			_exit(0);
		}
		CHECK(waitpid(child, &status, 0) == child);
		CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
	}
	return 0;
}
