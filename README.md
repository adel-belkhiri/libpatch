# libpatch

Lightweight dynamic binary probe inserter.  Can be used for dynamic binary
instrumentation and other usages.

## Quick usage

The following program does not check for all errors.  It also might not work
on your system depending on your toolchain.

```c
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include <libpatch/patch.h>

static void probe(struct patch_probe_context *ctx);
static void dummy(void);
extern void func(int x);

#define die()                                           \
        ({                                              \
                fputs(patch_error_string(), stderr);    \
                exit(EXIT_FAILURE);                     \
        })

#define ensure_patch(FN, ARGS...)               \
        ({                                      \
                if (PATCH_OK != FN(ARGS)) {     \
                        die();                  \
                }                               \
        })

static void install_probe(void)
{
        patch_result *results;
        size_t results_count;
        patch_err err;
        patch_op op = {
                .type           = PATCH_OP_INSTALL,
                .addr.func_sym = "func",
                .probe          = probe,
        };

        /*
         * Configure nothing.
         */
        ensure_patch(patch_init, NULL, 0);

        /*
         * We hope that 'dummy()' is of the good size.
         * Normally, we would check the returned value of
         * 'patch_generic_trampoline_size()' to see if its
         * supported on the current architecture.  We would
         * then try to find 'gsize' space for it.
         */
        patch_add_generic_trampoline((uintptr_t)&dummy);

        ensure_patch(patch_queue, PATCH_FENTRY, &op);

        patch_commit(&results, &results_count);

        if (results_count > 0) {
                puts(results[0].details);
                exit(EXIT_FAILURE);
        }

        ensure_patch(patch_drop_results, results);
}

static int exit_value = EXIT_FAILURE;

static void probe(struct patch_probe_context *ctx)
{
        printf("probe:\tx=%d\n",
               (int)ctx->gregs[PATCH_X86_64_RDI]);

        exit_value ^= EXIT_FAILURE;
}

static void dummy(void)
{
        for (int i=0; i<random(); ++i) {
                printf("I am useless!\n");
        }

        /* This should never be called. */
        exit(EXIT_FAILURE);
}

void func(int x)
{
        printf("func:\tx=%d\n", x);
}

int main(void)
{
        int x;

        x = random();

        install_probe();

        printf("main:\tx=%d\n", x);

        func(x);

        ensure_patch(patch_fini);

        func(x);

        return exit_value;
}
```

For compiling:

```sh
gcc -g test.c -lpatch
```

then

```sh
$ ./a.out 6
main:   x=1804289383
probe:  x=1804289383
func:   x=1804289383
func:   x=1804289383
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
- libdwarf (elfutils)

### Compilation

- GCC v11
- Guile 3.0.8 (for testing and Scheme's bindings)
- Make
- pkg-config

### Developments

- GDB
- lcov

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

# Coverage
make coverage-html
make coverage-summary.txt

# Clean whole project
make clean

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

