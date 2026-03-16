#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>

#include <dlfcn.h>

#include <liteinst.hpp>

#define NSEC_PER_SEC  1000000000UL
static uint64_t gettime(void)
{
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);

    return (uint64_t)ts.tv_sec * NSEC_PER_SEC + ts.tv_nsec;
}

static void mcount_entry(void)
{

}

static void mcount_exit(void)
{

}

int main(int argc, char *argv[])
{
    uint64_t then;
    long long count;

    if (argc < 2) {
        fprintf(stderr, "Usage: %s COUNT\n", argv[0]);
        exit(EXIT_FAILURE);
    }

    count = atoll(argv[1]);

    assert(count >= 0);

    auto p = liteinst::ProbeProvider::initializeGlobalProbeProvider(liteinst::ProviderType::LITEPROBES,
                                                                    nullptr, nullptr);

    liteinst::InstrumentationProvider i_provider("IProvider",
                                                 mcount_entry,
                                                 mcount_exit);

    p->registerInstrumentationProvider(i_provider);

    std::vector<liteinst::Coordinates> coords(count);

    for (size_t k=0; k<coords.size(); ++k) {
        char sym[80];
        char address[80];
        void *addr;
        snprintf(sym, sizeof(sym), "dummy_%zu", k);
        addr = dlsym(RTLD_DEFAULT, sym);
        assert(addr);
        snprintf(address, sizeof(address), "%p", addr);
        auto &c = coords[k];
        c.setAddress(liteinst::VMAddress(address));
        c.setProbePlacement(liteinst::ProbePlacement::ENTRY);
    }

    then = gettime();

    for (auto &c : coords) {
        p->registerProbes(c, "IProvider");
    }

    printf("%" PRIu64 "\n", gettime() - then);

    return EXIT_SUCCESS;
}
