# libpatch

Lightweight dynamic binary probe inserter.  Can be used for dynamic binary
instrumentation and other usages.

## Quick usage

The following program does not check for all errors.  It also might not work
on your system depending on your toolchain.

```c
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <libpatch/patch.h>

static void probe(struct patch_probe_context *ctx)
{
	printf("probe:\tx=%d\n",
	       (int)ctx->gregs[PATCH_X86_64_RDI]);
}

static void dummy_for_generic_trampoline(void)
{
	for (int i=0; i<random(); ++i) {
		printf("%d\n", i);
	}
}

void foo(int x)
{
	printf("foo:\tx=%d\n", x);
}

int main(int argc, char *argv[])
{
	struct patch_conf conf;
	size_t gsize;
	uintptr_t gtrampoline;
	uint64_t cookie;
	patch_result_t *results;
	size_t results_count;
	size_t insn_offset;
	int x;

	if (argc < 2) {
		printf("Usage: %s INSN-OFFSET\n", argv[0]);
		return EXIT_FAILURE;
	}

	insn_offset = atol(argv[1]);

	/* Always initialize the entire structure. */
	memset(&conf, '\0', sizeof(conf));

	assert(PATCH_OK ==
	       patch_init(&conf));

	assert(PATCH_OK ==
	       patch_generic_trampoline_size(&gsize));

	/*
	 * Hopefully gsize is smaller than our dummy function.
	 *
	 * Usually, an user of libpatch would find space at the end of text
	 * segments of the binary for inserting generic trampolines.  But this
	 * is a quick hack to do the same.
	 */
	gtrampoline = (uintptr_t)&dummy_for_generic_trampoline;
	assert(PATCH_OK ==
	       patch_add_generic_trampoline(gtrampoline));

	assert(PATCH_OK ==
	       patch_queue(0, "foo", insn_offset, PATCH_OP_INSTALL, probe, NULL, &cookie));

	if (PATCH_OK !=
	    patch_commit(&results, &results_count)) {
		for (size_t i=0; i<results_count; ++i) {
			if (results[i].cookie == cookie) {
				printf("Error while installing patch %d\n",
				       results[i].reason);
			}
		}

		/* Do not free if PATCH_OK! */
		free(results);

		return EXIT_FAILURE;
	}

	x = random();

	printf("main:\tx=%d\n", x);

	foo(x);

	patch_fini();

	return EXIT_SUCCESS;
}
```

For compiling:

```sh
gcc -Wextra -Wall -rdynamic -Wl,-rpath=. -L . -I include/ test.c -lpatch
```

Then try to find an instruction in `foo()` that is at least 5 bytes and is
not relative.

For example on my system:

```sh
$ objdump -d a.out | grep -A 12 '<foo>:'
0000000000401230 <foo>:
401230:       55                      push   %rbp
401231:       48 89 e5                mov    %rsp,%rbp
401234:       48 83 ec 10             sub    $0x10,%rsp
401238:       89 7d fc                mov    %edi,-0x4(%rbp)
40123b:       8b 45 fc                mov    -0x4(%rbp),%eax
40123e:       89 c6                   mov    %eax,%esi
401240:       bf 19 20 40 00          mov    $0x402019,%edi
401245:       b8 00 00 00 00          mov    $0x0,%eax
40124a:       e8 11 fe ff ff          call   401060 <printf@plt>
40124f:       90                      nop
401250:       c9                      leave
401251:       c3                      ret
```

so I would invoke:

```sh
$ ./a.out 6
main:   x=1804289383
probe:  x=1804289383
foo:    x=1804289383
```

## Dependencies

If you're not using Guix, then here's the list of dependencies depending on your
usage.  However, if you are using Guix, simply do:

```sh
./dev-env
```

to have a shell setup for development.

### Runtime

- capstone
- liburcu

### Compilation

- GCC v11
- Guile 3.0.8 (testing)
- pkg-config

### Developments

- GDB
- lcov

## Workflow

### Build system

Keep it simple by using a single Makefile.  Architecture dependent sources
should be set under `arch/ARCH= and =include/libpatch/ARCH`.

Here's the list of command you can use with the Makefile:

```sh
# Compile
make

# Test
make check

# Coverage
make cov

# Documentation
make doc-html
make doc-info

# Clean whole project
make clean
```

You can customize the build using `.local.mk=.  =.config.mk` is reserved for
distribution.

Currently, tests could fail on your system (see `tests/test-commit.scm`).

### Emacs

The project can be compiled and tested from Emacs.  If you're using the package
projectile, then you're good to go.  If not, look at what `.dir-locals.el` does
and tweak it for your needs.

### Other

If you're not using Emacs, then you can still use the scripts under `tools/`.
Some of these scripts assume that you're using Guix.  Others don't.  However,
they all require Guile 3.0.8.

