/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2024 Olivier Dion <odion@efficios.com>
 */

#include <fnmatch.h>
#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <thread>
#include <sys/wait.h>
#include <atomic>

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


static std::vector<BPatch_point*> get_points(BPatch_image *image)
{
    std::vector<BPatch_point*> points;
    BPatch_Vector<BPatch_function*> functions;

    for (auto mod : *image->getModules()) {
        if (mod->isSharedLib()) {
            continue;
        }
        for (auto fn : *mod->getProcedures()) {
            auto tmp = fn->findPoint(BPatch_locEntry);
            points.push_back((*tmp)[0]);
        }
    }

    return points;
}

static int child_pid;
static std::atomic<bool> child_timeout = false;

static void wait_for_tracee(BPatch &bpatch, BPatch_process *process)
{
    child_pid = process->getPid();

    if (not process->detach(true)) {
        fprintf(stderr, "Could not detach from process\n");
        exit(EXIT_FAILURE);
    }

    signal(SIGALRM,
           [](int){
               child_timeout.store(true);
               kill(child_pid, SIGUSR1);
           });

    alarm(20);

    int wstatus;

    waitpid(child_pid, &wstatus, 0);

    alarm(0);

    if (child_timeout.load()) {
        exit(124);
    }

    if (WIFEXITED(wstatus) && (WEXITSTATUS(wstatus) == EXIT_SUCCESS)) {
        exit(EXIT_SUCCESS);
    }

    exit(EXIT_FAILURE);
}

static void do_main(char *path, const char **argv)
{
    BPatch bpatch;

    auto process = bpatch.processCreate(path, argv);
    auto image   = process->getImage();
    auto points  = get_points(image);
    auto snippet = BPatch_nullExpr();

    process->beginInsertionSet();
    for (auto &point : points) {
        process->insertSnippet(snippet,
                               *point,
                               BPatch_callBefore);
    }
    process->finalizeInsertionSet(true);

    wait_for_tracee(bpatch, process);
}

int main(int argc, char **argv)
{
    char *guix_env;
    char *path;
    char ld_library[PATH_MAX];

    if (argc < 2) {
        die("Usage: %s PROG [ARGS] ...\n", argv[0]);
    }

    /* Dyninst cries for /sbin/ldconfig */
    guix_env = getenv("GUIX_ENVIRONMENT");

    if (guix_env) {
        snprintf(ld_library, sizeof(ld_library), "%s/lib", guix_env);
        setenv("LD_LIBRARY_PATH", ld_library, 1);
    }

    path = argv[1];
    argv = &argv[1];

    do_main(path, (const char**)argv);

    return EXIT_SUCCESS;
}
