/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <memory>
#include <thread>
#include <vector>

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
        return EXIT_FAILURE;
    }

    while (not process->isTerminated()) {
        bpatch.waitForStatusChange();
    }

    return EXIT_SUCCESS;
}

static void instrument_simple(BPatch &bpatch, BPatch_process *process)
{
    std::vector<BPatch_function*> probes;
    std::vector<BPatch_function*> targets;
    std::vector<BPatch_point*>* points;
    std::vector<BPatch_snippet*> args;
    BPatch_Vector<BPatch_snippet*> registers;

    auto image = process->getImage();

    image->findFunction("powmod", targets);
    image->findFunction("empty_probe", probes);

    points = targets[0]->findPoint(BPatch_locEntry);

    for (auto it=process->getRegisters_begin();
         it!=process->getRegisters_end(); ++it) {
        registers.push_back(new BPatch_registerExpr(*it));
    }

    args.push_back(new BPatch_sequence(registers));
    args.push_back(new BPatch_constExpr(false));

    BPatch_funcCallExpr snippet(probes[0][0], args);

    process->insertSnippet(snippet, *points, BPatch_callBefore);
}

static void instrument_ret(BPatch &bpatch, BPatch_process *process)
{
    std::vector<BPatch_function*> probes;
    std::vector<BPatch_function*> targets;
    BPatch_Vector<BPatch_snippet*> registers;

    auto image = process->getImage();

    image->findFunction("powmod", targets);
    image->findFunction("mcount", probes);

    for (auto it=process->getRegisters_begin();
         it!=process->getRegisters_end(); ++it) {
        registers.push_back(new BPatch_registerExpr(*it));
    }


    /* Entry */
    {
        std::vector<BPatch_snippet*> args;

        auto points = targets[0]->findPoint(BPatch_locEntry);

        args.push_back(new BPatch_sequence(registers));
        args.push_back(new BPatch_constExpr(false));

        BPatch_funcCallExpr snippet(probes[0][0], args);

        process->insertSnippet(snippet, *points, BPatch_callBefore);
    }

    /* Exit */
    {
        std::vector<BPatch_snippet*> args;

        auto points = targets[0]->findPoint(BPatch_locExit);

        args.push_back(new BPatch_sequence(registers));
        args.push_back(new BPatch_constExpr(true));

        BPatch_funcCallExpr snippet(probes[0][0], args);

        process->insertSnippet(snippet, *points, BPatch_callAfter);
    }
}

static void instrument_toggle(BPatch &bpatch, BPatch_process *process)
{
    std::vector<BPatch_function*> probes;
    std::vector<BPatch_function*> targets;
    std::vector<BPatch_point*>* points;
    std::vector<BPatch_snippet*> args;
    BPatch_Vector<BPatch_snippet*> registers;

    auto image = process->getImage();

    image->findFunction("main", targets);
    image->findFunction("empty_probe", probes);

    points = targets[0]->findPoint(BPatch_locEntry);

    for (auto it=process->getRegisters_begin();
         it!=process->getRegisters_end(); ++it) {
        registers.push_back(new BPatch_registerExpr(*it));
    }

    args.push_back(new BPatch_sequence(registers));
    args.push_back(new BPatch_constExpr(false));

    BPatch_funcCallExpr snippet(probes[0][0], args);

    auto handle = process->insertSnippet(snippet, *points, BPatch_callBefore);

    usleep(10000);

    process->deleteSnippet(handle);
}

static int instrument(const char *how, const char *path, char **argv)
{
    BPatch bpatch;
    int status;
    pid_t pid;
    std::vector<BPatch_function*> functions;
    std::vector<BPatch_function*> probes;
    std::vector<BPatch_point*>* points;
    std::vector<BPatch_snippet*> args;
    std::thread th;

    auto process = bpatch.processCreate(path, (const char **)argv);

    if (not process) {
        fprintf(stderr, "Could not create process\n");
        return EXIT_FAILURE;
    }

    if (0 == strcmp(how, "dyninst")) {
        instrument_simple(bpatch, process);
    } else if (0 == strcmp(how, "dyninst-ret")) {
        instrument_ret(bpatch, process);
    } else if (0 == strcmp(how, "dyninst-toggle")) {
        th = std::thread([&]{
            process->continueExecution();
            while (not process->isTerminated()) {
                instrument_toggle(bpatch, process);
            }
        });

    } else {
        fprintf(stderr, "Unknown instrumentation type: %s\n", how);
        return EXIT_FAILURE;
    }

    if (th.joinable()) {
        th.join();
    } else {
        wait_for_tracee(bpatch, process);
    }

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

    /* Make dyninst quiet abou ldconfig */
    close(STDERR_FILENO);

    /* Dyninst cries for /sbin/ldconfig */
    guix_env = getenv("GUIX_ENVIRONMENT");

    if (guix_env) {
        snprintf(ld_library, sizeof(ld_library), "%s/lib", guix_env);
        setenv("LD_LIBRARY_PATH", ld_library, 1);
    }

    return instrument(how, path, argv);
}
