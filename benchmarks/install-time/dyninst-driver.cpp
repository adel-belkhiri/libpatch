/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2024 Olivier Dion <odion@efficios.com>
 */

#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>

#include <BPatch.h>
#include <BPatch_addressSpace.h>
#include <BPatch_process.h>
#include <BPatch_binaryEdit.h>
#include <BPatch_function.h>
#include <BPatch_flowGraph.h>
#include <BPatch_statement.h>

#define die(FMT, ARGS...)			\
    ({						\
	fprintf(stderr, FMT "\n", ##ARGS);	\
	exit(EXIT_FAILURE);			\
    })

#define NSEC_PER_SEC  1000000000UL
static uint64_t gettime(void)
{
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);

    return (uint64_t)ts.tv_sec * NSEC_PER_SEC + ts.tv_nsec;
}

using namespace std;

static BPatch_funcCallExpr make_snippet(BPatch_process *process,
                                        const char *probe)
{
    BPatch_Vector<BPatch_snippet*> registers;
    std::vector<BPatch_snippet*> args;
    std::vector<BPatch_function*> probes;

    process->getImage()->findFunction(probe, probes);

    for (auto it=process->getRegisters_begin();
         it!=process->getRegisters_end(); ++it) {
        registers.push_back(new BPatch_registerExpr(*it));
    }

    args.push_back(new BPatch_sequence(registers));
    args.push_back(new BPatch_constExpr(false));

    return BPatch_funcCallExpr(probes[0][0], args);
}

static std::vector<BPatch_point*> get_points(BPatch_image *image, unsigned count)
{
    std::vector<BPatch_function*> functions;
    std::vector<BPatch_point*> points {};

    for (size_t i=0; i<count; ++i) {

        char func[80];

        snprintf(func, sizeof(func), "dummy_%d", static_cast<int>(i));

        image->findFunction(func, functions);
    }

    for (auto fn : functions) {
        auto tmp = fn->findPoint(BPatch_locEntry);
        points.push_back((*tmp)[0]);
    }

    return points;
}

static void do_main(unsigned count, char *path, const char **argv)
{
    BPatch bpatch;
    uint64_t then, now;

    then = gettime();

    auto process = bpatch.processCreate(path, argv);
    auto image   = process->getImage();
    auto points  = get_points(image, count);
    auto snippet = make_snippet(process, "empty_probe");

    std::vector<BPatchSnippetHandle*> snippets;
    process->beginInsertionSet();
    for (auto &point : points) {
	snippets.push_back(process->insertSnippet(snippet,
						  *point,
						  BPatch_callBefore));
    }
    process->finalizeInsertionSet(true);
    now = gettime();

    printf("%" PRIu64 "\n", now - then);

    kill(process->getPid(), SIGTERM);
}

int main(int argc, char **argv)
{
    char *guix_env;
    char *path;
    char ld_library[PATH_MAX];
    long long count;

    if (argc < 3) {
        die("Usage: %s COUNT PROG [ARGS] ...\n", argv[0]);
    }

    count = atoll(argv[1]);

    assert(count >= 0);

    /* Dyninst cries for /sbin/ldconfig */
    guix_env = getenv("GUIX_ENVIRONMENT");

    if (guix_env) {
        snprintf(ld_library, sizeof(ld_library), "%s/lib", guix_env);
        setenv("LD_LIBRARY_PATH", ld_library, 1);
    }

    path = argv[2];
    argv = &argv[2];

    do_main(count, path, (const char**)argv);

    return EXIT_SUCCESS;
}
