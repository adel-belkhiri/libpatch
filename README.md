# libpatch

Lightweight dynamic binary probe inserter.  Can be used for dynamic binary
instrumentation and other usages.

## Quick usage

The following program does not check for all errors.

```c
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include <libpatch/patch.h>

static void probe(struct patch_probe_context *ctx, bool ret);
extern int func(int x);

#define die(FMT, ARGS...)                               \
        ({                                              \
                fprintf(stderr, FMT "\n", ##ARGS);      \
                exit(EXIT_FAILURE);                     \
        })

#define ensure_patch(FN, ARGS...)               \
        ({                                      \
                patch_err err = FN(ARGS);       \
                if (PATCH_OK != err) {          \
                        die(#FN "(): %d", err); \
                }                               \
        })

#define array_size(ARR) ((sizeof(ARR)) / (sizeof(ARR[0])))

static int exit_value = 0;

static void install_probe(void)
{
        patch_result *results;
        size_t results_count;
        patch_err err;
        patch_op op = {
                .type           = PATCH_OP_INSTALL,
                .addr.func_sym = "func",
                .probe          = probe,
                .user_data      = &exit_value,
        };
        const patch_opt opts[] = {
        };

        ensure_patch(patch_init, opts, array_size(opts));

        ensure_patch(patch_queue, PATCH_FENTRY, &op);

        patch_commit(&results, &results_count);

        if (results_count > 0) {
                exit(EXIT_FAILURE);
        }

        ensure_patch(patch_drop_results, results, results_count);
}

static void probe(struct patch_probe_context *ctx, bool ret)
{
        (void)ret;

        int *e;

        printf("probe:\tx=%d\n",
               (int)ctx->gregs[PATCH_X86_64_RDI]);

        e = ctx->user_data;

        (*e)++;
}

int func(int x)
{
        printf("func:\tx=%d\n", x);
        return x;
}

int main(void)
{
        int x;

        x = random();

        install_probe();

        printf("main:\tx=%d\n", x);

        assert(x == func(x));

        assert(PATCH_OK == patch_fini());

        assert(x == func(x));

        return exit_value == 2 ? EXIT_SUCCESS : EXIT_FAILURE;
}
```

For compiling:

```sh
gcc -g test.c -lpatch
```

then

```sh
$ ./a.out
main:	x=1804289383
probe:	x=1804289383
func:	x=1804289383
probe:	x=-855861856
func:	x=1804289383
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
- libdw (elfutils)
- libunwind

### Compilation

- GCC >= 8
- Guile 3.0.8 (for testing and Scheme's bindings)
- GNU Make
- pkg-config

### Developments

- gdb
- git
- guix
- lcov
- perf

## Workflow

### Build system

Keep it simple by using a single Makefile.  Architecture dependent sources
should be set under `arch/ARCH` and `include/libpatch/ARCH`.

Here's the list of commands you can use with the Makefile:

```sh
# Compile
make

# Test
make check
make check-nocolor
make check-fuzz

# Reproducible build with Guix
make guix-build

# Coverage
make coverage-html
make coverage-summary.txt

# Clean whole project
make clean

# Installation
make install

# Documentation
make pdf
make html
make info
```

You can customize the build using `.local.mk`. `.config.mk` is reserved for
distributions.

### Emacs

The project can be compiled and tested from Emacs.  If you're using the package
projectile, then you're good to go.  If not, look at what `.dir-locals.el` does
and tweak it to your needs.

### Other

If you're not using Emacs, then you can still use the scripts under `tools/`.
Some of these scripts assume that you're using Guix.  Others don't.  However,
they all require Guile 3.0.8.

