/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <cassert>
#include <ctime>
#include <csignal>
#include <memory>
#include <thread>
#include <vector>
#include <thread>
#include <sys/wait.h>

#include <BPatch.h>
#include <BPatch_addressSpace.h>
#include <BPatch_process.h>
#include <BPatch_binaryEdit.h>
#include <BPatch_function.h>
#include <BPatch_flowGraph.h>
#include <BPatch_statement.h>

using namespace std;

static void usage(const char *prog)
{
    fprintf(stderr, "Usage: %s HOW PATH [ARGS...]\n", prog);
    exit(EXIT_FAILURE);
}

static int wait_for_tracee(BPatch &bpatch, BPatch_process *process)
{
    if (not process->continueExecution()) {
        fprintf(stderr, "Could not continue execution\n");
        return EXIT_FAILURE;
    }

    while (not process->isTerminated()) {
        bpatch.waitForStatusChange();
    }

    return EXIT_SUCCESS;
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

static void instrument_simple(BPatch_process *process)
{
    std::vector<BPatch_function*> targets;

    auto image = process->getImage();
    auto snippet = make_snippet(process, "empty_probe");

    image->findFunction("powmod", targets);

    auto points = targets[0]->findPoint(BPatch_locEntry);

    process->insertSnippet(snippet, *points, BPatch_callBefore);
}

static void instrument_ret(BPatch_process *process)
{
    std::vector<BPatch_function*> targets;

    auto image = process->getImage();
    auto snippet = make_snippet(process, "benchmark_mcount");

    image->findFunction("powmod", targets);

    /* Entry */
    {
        auto points = targets[0]->findPoint(BPatch_locEntry);
        process->insertSnippet(snippet, *points, BPatch_callBefore);
    }

    /* Exit */
    {
        auto points = targets[0]->findPoint(BPatch_locExit);
        process->insertSnippet(snippet, *points, BPatch_callAfter);
    }
}

static pid_t inferior_pid = -1;

static void on_term(int sig, siginfo_t *info, void *ucontext)
{
    (void)sig;
    (void)info;
    (void)ucontext;

    if (inferior_pid > 1) {
        kill(inferior_pid, SIGTERM);
    }
}

#define CLOCK    CLOCK_MONOTONIC
#define MAX_NSEC 1000000000L

static void sleep_for(time_t sec, long nsec)
{
    struct timespec spec;
    int err;

    assert(0 <= sec);
    assert(0 <= nsec && nsec < MAX_NSEC);

    assert(clock_gettime(CLOCK, &spec) >= 0);

    spec.tv_sec  += sec;
    spec.tv_nsec += nsec;

    if (spec.tv_nsec >= MAX_NSEC) {
        spec.tv_sec  += spec.tv_nsec / MAX_NSEC;
        spec.tv_nsec %= MAX_NSEC;
    }

    while (0 != (err = clock_nanosleep(CLOCK, TIMER_ABSTIME, &spec, NULL))) {
        assert(EINTR == err);
    }
}

static int instrument(const char *how, const char *path, char **argv)
{
    BPatch bpatch;

    auto process = bpatch.processCreate(path, (const char **)argv);

    if (not process) {
        fprintf(stderr, "Could not create process\n");
        return EXIT_FAILURE;
    }

    if (0 == strcmp(how, "dyninst")) {
        instrument_simple(process);
    } else if (0 == strcmp(how, "dyninst-ret")) {
        instrument_ret(process);
    } else {
        fprintf(stderr, "Unknown instrumentation type: %s\n", how);
        return EXIT_FAILURE;
    }

    wait_for_tracee(bpatch, process);

    return EXIT_SUCCESS;
}

int main(int argc, char *argv[])
{
    char *path;
    char *how;
    char *guix_env;
    char ld_library[PATH_MAX];

    if (argc < 3) {
        usage(argv[0]);
    }

    how  = argv[1];
    path = argv[2];

    argv[2] = path;
    argv    = &argv[2];

    /* Dyninst cries for /sbin/ldconfig */
    guix_env = getenv("GUIX_ENVIRONMENT");

    if (guix_env) {
        snprintf(ld_library, sizeof(ld_library), "%s/lib", guix_env);
        setenv("LD_LIBRARY_PATH", ld_library, 1);
    }

    return instrument(how, path, argv);
}
