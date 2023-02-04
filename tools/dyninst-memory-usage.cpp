/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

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

using namespace std;

static void usage(const char *prog)
{
    fprintf(stderr, "Usage: %s HOW PATH [ARGS...]\n", prog);
    exit(EXIT_FAILURE);
}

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

#define MAX_DUMMY 32768

static std::vector<BPatch_point*> get_points(BPatch_image *image)
{
    std::vector<BPatch_function*> functions;
    std::vector<BPatch_point*> points;

    for (size_t i=0; i<MAX_DUMMY; ++i) {

        char func[80];

        snprintf(func, sizeof(func), "dummy_%d", i);

        image->findFunction(func, functions);
    }

    for (auto fn : functions) {
        auto tmp = fn->findPoint(BPatch_locEntry);
        points.push_back((*tmp)[0]);
    }

    return points;
}

static void do_main(size_t min, size_t max, char *path, const char **argv)
{
    BPatch bpatch;

    auto process = bpatch.processCreate(path, argv);
    auto points  = get_points(process->getImage());
    auto snippet = make_snippet(process, "empty_probe");
    auto image   = process->getImage();

    std::vector<BPatchSnippetHandle*> snippets;
    size_t i;
    char buf;

    process->continueExecution();

    read(STDIN_FILENO, &buf, sizeof(buf));
    for (i=0; i<min; ++i) {
	auto point = points[i];
	snippets.push_back(process->insertSnippet(snippet,
						  *point,
						  BPatch_callBefore));
    }
    write(STDOUT_FILENO, &buf, sizeof(buf));

    while (i < max) {
        size_t from, to;

        from = i;
        to   = 2 * i;

        read(STDIN_FILENO, &buf, sizeof(buf));

        process->beginInsertionSet();
        for (size_t k=from; k<to; ++k) {
            auto point = points[k];
            snippets.push_back(process->insertSnippet(snippet,
						      *point,
						      BPatch_callBefore));
        }
        process->finalizeInsertionSet(true);

        write(STDOUT_FILENO, &buf, sizeof(buf));

        i = to;
    }

    read(STDIN_FILENO, &buf, sizeof(buf));
    write(STDOUT_FILENO, &buf, sizeof(buf));

    process->beginInsertionSet();
    for ( auto h : snippets) {
        process->deleteSnippet(h);
    }
    process->finalizeInsertionSet(true);

    kill(process->getPid(), SIGTERM);
}

int main(int argc, char *argv[])
{
    char *guix_env;
    char *path;
    char ld_library[PATH_MAX];

    size_t min, max;
    char buf;

    if (argc < 4) {
        die("Usage: dyninst-memory-usage MIN MAX PROG [ARGS] ...\n");
    }

    min = (size_t)atoll(argv[1]);
    max = (size_t)atoll(argv[2]);

    assert(max <= MAX_DUMMY);

    /* Dyninst cries for /sbin/ldconfig */
    guix_env = getenv("GUIX_ENVIRONMENT");

    if (guix_env) {
        snprintf(ld_library, sizeof(ld_library), "%s/lib", guix_env);
        setenv("LD_LIBRARY_PATH", ld_library, 1);
    }

    path = argv[3];
    argv = &argv[3];

    do_main(min, max, path, (const char**)argv);

    return EXIT_SUCCESS;
}
