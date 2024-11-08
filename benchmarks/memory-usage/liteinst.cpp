#include <assert.h>
#include <inttypes.h>
#include <limits.h>
#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <dlfcn.h>

#include <liteinst.hpp>

#include "benchmark/io.h"

#define die(FMT, ARGS...)                       \
    ({						\
        fprintf(stderr, FMT "\n", ##ARGS);	\
        exit(EXIT_FAILURE);			\
    })

static void dummy_probe(void)
{

}

static void do_patching(size_t from, size_t to, liteinst::ProbeProvider *p)
{
    for (size_t i=from; i<to; ++i) {

        char fn[80];
        void *addr;
        char address[80];

        snprintf(fn, sizeof(fn), "dummy_%zu", i);

        addr = dlsym(RTLD_DEFAULT, fn);

        assert(addr);

        snprintf(address, sizeof(address), "%p", addr);

        liteinst::Coordinates coords;

        coords.setAddress(liteinst::VMAddress(address));
        coords.setProbePlacement(liteinst::ProbePlacement::ENTRY);

        auto pr = p->registerProbes(coords, "IProvider");
    }
}

#define MAX_DUMMY 32768

int main(int argc, char *argv[])
{
    (void) argc;
    (void) argv;
    size_t i;
    size_t min, max;
    char buf;

    if (argc < 3) {
        die("Usage: memory-usage MIN MAX\n");
    }

    auto p = liteinst::ProbeProvider::initializeGlobalProbeProvider(liteinst::ProviderType::LITEPROBES,
                                                                    nullptr, nullptr);

    liteinst::InstrumentationProvider i_provider("IProvider",
                                                 dummy_probe,
                                                 dummy_probe);

    p->registerInstrumentationProvider(i_provider);

    min = (size_t)atoll(argv[1]);
    max = (size_t)atoll(argv[2]);

    assert(max <= MAX_DUMMY);

    safe_read(STDIN_FILENO, &buf, sizeof(buf));
    do_patching(0, min, p);
    safe_write(STDOUT_FILENO, &buf, sizeof(buf));

    i = min;
    while (i < max) {
        safe_read(STDIN_FILENO, &buf, sizeof(buf));
        do_patching(i, 2 * i, p);
        safe_write(STDOUT_FILENO, &buf, sizeof(buf));
        i *= 2;
    }

    safe_read(STDIN_FILENO, &buf, sizeof(buf));
    safe_write(STDOUT_FILENO, &buf, sizeof(buf));

    return EXIT_SUCCESS;
}
