/*
 * SPDX-License-Identifier: GPL-2.0
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#include <dirent.h>
#include <errno.h>
#include <signal.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <unistd.h>
#include <linux/membarrier.h>
#include <linux/version.h>

#include "core/internal.h"
#include "mem/alloc.h"
#include "utils/page.h"

#define CALL_INSN_SIZE 5
#define JMP_INSN_SIZE  5
#define ABS_JMP_SIZE (6 + 8)

int membarrier(int cmd, unsigned int flags, int cpu_id)
{
	return syscall(SYS_membarrier, cmd, flags, cpu_id);
}

int tgkill(pid_t tgid, pid_t tid, int sig)
{
	return syscall(SYS_tgkill, tgid, tid, sig);
}

LIST_HEAD(patches_list);

static void store_byte(uptr at, u8 byte)
{
	memcpy(cast(void*, at), &byte, sizeof(u8));
}

static void store_int3(struct patch_struct *patch)
{
	store_byte(patch->orig_insns[0].address, 0xcc);
}

static void store_jmp(struct patch_struct *patch)
{
	store_byte(patch->orig_insns[0].address, 0xe8);
}

static void store_abs_jump(uptr from, uptr to)
{
	u8 jmp[] = { 0xff, 0x25, 0x00, 0x00, 0x00, 0x00 };

	memcpy(cast(void*, from), &jmp, sizeof(jmp));

	from += sizeof(jmp);

	memcpy(cast(void*, from), &to, sizeof(to));

}

static bool can_reach(struct patch_struct *patch, void *target)
{
	uptr origin = patch->orig_insns[0].address;
	void *next  = cast(void*, origin + CALL_INSN_SIZE);

	ptrdiff_t jmp_tgt = target - next;

	return !(jmp_tgt < -65536 || jmp_tgt > 65535);
}

static void replace_body(struct patch_struct *patch)
{
	uptr origin = patch->orig_insns[0].address;
	void *next  = cast(void*, origin + CALL_INSN_SIZE);
	void* tgt   = cast(void*,
			   patch->trampoline_region +
			   patch->trampoline_entry_offset);

	s32 jmp_tgt = tgt - next;

	assert(can_reach(patch, tgt));

	memcpy(cast(void*, origin + 1),
	       &jmp_tgt,
	       sizeof(jmp_tgt));
}

static void restore_body(struct patch_struct *patch)
{
	memcpy(cast(void*, patch->orig_insns[0].address + 1),
	       &patch->orig_insns[0].bytes[1],
	       patch->orig_insns[0].size - 1);

	for (size_t i=1; i<patch->orig_insns_count; ++i) {
		memcpy(cast(void*, patch->orig_insns[i].address),
		       &patch->orig_insns[i].bytes,
		       patch->orig_insns[i].size);
	}
}

static void restore_head(struct patch_struct *patch)
{
	memcpy(cast(void*, patch->orig_insns[0].address),
	       &patch->orig_insns[0].bytes[0], 1);
}

static bool configure_sigrt_handler(int *sigrt,
				    void (*h)(int, siginfo_t *, void *))
{
	struct sigaction newact;
	struct sigaction oldact;
	bool ret;

	newact.sa_sigaction = h;
	newact.sa_flags     = SA_SIGINFO | SA_RESTART;

	ret = true;

	for (int n = SIGRTMIN; n <= SIGRTMAX; ++n) {

		void *old_h;

		sigaction(n, &newact, &oldact);

		old_h = (oldact.sa_flags & SA_SIGINFO ?
			 cast(void*, oldact.sa_sigaction) :
			 cast(void*, oldact.sa_handler));

		if (old_h) {
			sigaction(n, &oldact, NULL);
		} else {
			*sigrt = n;
			goto found_sigrt;
		}
	}

	ret = false;

found_sigrt:
	return ret;
}

static int remove_sigrt_handler(int sigrt)
{
	struct sigaction act = {
		.sa_handler = SIG_DFL
	};

	return sigaction(sigrt, &act, NULL);
}

static int send_sigrt_to_all_threads(int sigrt)
{
	char path[PATH_MAX + 1];
	DIR* directory;
	struct dirent* directory_entry;
	long tid;
	pid_t pid;

	pid = getpid();

	snprintf(path, sizeof(path), "/proc/%u/task", pid);

	directory = opendir(path);
	if (directory == NULL) {
		panic("failed to open directory `%s`", path);
		goto fail_open_directory;
	}

	errno = 0;
	while (1) {
		directory_entry = readdir(directory);
		if (directory_entry == NULL) {
			if (errno != 0) {
				panic("failed to read directory entry");
				goto fail_read_directory;
			}

			break;
		}

		/* skip "." and ".." directories */
		if (directory_entry->d_name[0] == '.') {
			continue;
		}

		tid = strtol(directory_entry->d_name, NULL, 10);
		if (errno != 0 || tid < 0) {
			assert(!"failed to parse TID\n");
			goto fail_parse_tid;
		}

		/* ignore our TID */
		if (tid == getpid()) {
			continue;
		}

		/*
		 * By reading /proc/<pid>/task directory, there is the possibility of
		 * a race condition where a thread exits before we send the signal.
		 * Therefore, we do not check for errors on this call.
		 */
		tgkill(pid, tid, sigrt);
	}

	if (closedir(directory) < 0) {
		assert(!"failed to close directory\n");
	}

	return 0;

fail_parse_tid:
fail_read_directory:
	closedir(directory);
fail_open_directory:
	return -1;
}

static int threads_sync_sigrt = -1;

static void threads_sync_sigrt_handler(int sig, siginfo_t *info, void *ucontext)
{
	(void)sig;
	(void)info;
	(void)ucontext;

	/*
	 * TODO - Finish this function.
	 *
	 * I'm also not sure if this signal fence is necessary.
	 */
	__atomic_signal_fence(__ATOMIC_SEQ_CST);
}

static bool init_threads_synchronization(void)
{
	return configure_sigrt_handler(&threads_sync_sigrt,
				       threads_sync_sigrt_handler);
}

static void fini_threads_synchronization(void)
{
	remove_sigrt_handler(threads_sync_sigrt);
}

static void sync_all_threads(void)
{
	__atomic_signal_fence(__ATOMIC_SEQ_CST);
	send_sigrt_to_all_threads(threads_sync_sigrt);
}

#if LINUX_VERSION_CODE < KERNEL_VERSION(4, 16, 0)
static int cores_sync_sigrt = -1;

static void cores_sync_sigrt_handler(int sig, siginfo_t *info, void *ucontext)
{
	(void)sig;
	(void)info;
	(void)ucontext;

	asm volatile("CPUID"::: "eax","ebx","ecx","edx", "memory");
}

static bool init_cores_synchronization(void)
{
	return configure_sigrt_handler(&cores_sync_sigrt,
				       cores_sync_sigrt_handler);
}

static void fini_cores_synchronization(void)
{
	remove_sigrt_handler(cores_sync_sigrt);
}

static void sync_cores(void)
{
	send_sigrt_to_all_threads(cores_sync_sigrt);
}
#else
static bool init_cores_synchronization(void)
{
	return (0 ==
		membarrier(MEMBARRIER_CMD_REGISTER_PRIVATE_EXPEDITED_SYNC_CORE, 0, 0));
}

static void fini_cores_synchronization(void)
{
	/* Can't unregister membarrier expedited */
}

static void sync_cores(void)
{
	if (unlikely(membarrier(MEMBARRIER_CMD_PRIVATE_EXPEDITED_SYNC_CORE, 0, 0) < 0)) {
		panic("membarrier() - %m");
	}
}
#endif

static ulong state = 0;

void patch_begin_arch(void)
{
	state = 0;
}

void patch_arch(struct patch_struct *patch)
{
	state |= patch->arch.flags;

	switch (patch->arch.algo) {
	case ARCH_ALGO_FIT:
		store_int3(patch);
		break;
	}

	list_add(&patch->node, &patches_list);
}

void patch_end_arch(void)
{
	struct patch_struct *patch, *n;

	if (state & ARCH_THREADS_SYNC) {
		sync_all_threads();
	}

	list_for_each_entry(patch, &patches_list, node){

		switch (patch->arch.algo) {
		case ARCH_ALGO_FIT:
			replace_body(patch);
			break;
		}
	}

	if (state & ARCH_CORES_SYNC) {
		sync_cores();
	}

	list_for_each_entry_safe(patch, n, &patches_list, node){

		switch (patch->arch.algo) {
		case ARCH_ALGO_FIT:
			store_jmp(patch);
			break;
		}

		list_del(&patch->node);
	}
}

void unpatch_begin_arch(void)
{
	state = 0;
}

void unpatch_arch(struct patch_struct *patch)
{
	state |= patch->arch.flags;

	switch (patch->arch.algo) {
	case ARCH_ALGO_FIT:
		store_int3(patch);
		restore_body(patch);
		break;
	}

	list_add(&patch->node, &patches_list);
}

void unpatch_end_arch(void)
{
	struct patch_struct *patch, *n;

	if (state & ARCH_CORES_SYNC) {
		sync_cores();
	}

	list_for_each_entry_safe(patch, n, &patches_list, node) {

		switch (patch->arch.algo) {
		case ARCH_ALGO_FIT:
			restore_head(patch);
			break;
		}

		list_del(&patch->node);
	}

	if (state & ARCH_THREADS_SYNC) {
		sync_all_threads();
	}
}

static patch_err_t patch_fit_insn(const struct patch_tp *tp, struct patch_struct *patch)
{
	size_t olx_size;
	struct patch_insn *insn;
	uptr start, end;

	insn = &patch->orig_insns[0];

	copy_patch_insn(insn, &tp->insns[tp->func_off]);

	patch->orig_insns_count = 1;

	insn->olx_offset = 0;

	olx_size = insn->size + ABS_JMP_SIZE;

	patch->olx_entry = cast(uptr, xmalloc(olx_size));

	memcpy(cast(void*, patch->olx_entry), insn->bytes, insn->size);
	store_abs_jump(patch->olx_entry + insn->size, insn->address + insn->size);

	make_region_rwx(patch->olx_entry, olx_size);

	patch->arch.algo = ARCH_ALGO_FIT;

	start = patch->orig_insns[0].address;
	end   = start + patch->orig_insns[0].size;

	if (align_to_cache_line(start) != align_to_cache_line(end)){
		patch->arch.flags = ARCH_CORES_SYNC;
	} else {
		patch->arch.flags = 0;
	}

	return PATCH_OK;
}

static uptr generic_trampoline = 0;

patch_err_t make_patch_arch(const struct patch_tp *tp, struct patch_struct *patch)
{
	patch_err_t ret;

	INIT_ERR(ret);

	if (tp->insns[tp->func_off].size >= CALL_INSN_SIZE) {
		ret = patch_fit_insn(tp, patch);
	} else {
		ret = PATCH_EFAIL;
	}

	if (PATCH_OK == ret) {

		if (can_reach(patch, cast(void*, generic_trampoline))) {
			patch->trampoline_region       = generic_trampoline;
			patch->trampoline_entry_offset = 0;
		} else {
			ret = PATCH_EFAIL;
		}
	}

	RETURN_ERR(ret);
}

int drop_patch_arch( struct patch_struct *patch)
{
	if (patch->olx_entry) {
		xfree(cast(void*, patch->olx_entry));
	}

	return 0;
}

patch_err_t patch_init_arch(void)
{
	patch_err_t err;

	if (init_cores_synchronization() &&
	    init_threads_synchronization()) {
		err = PATCH_OK;
	} else {
		err = PATCH_ESYS;
	}

	return err;
}

void patch_fini_arch(void)
{
	fini_threads_synchronization();
	fini_cores_synchronization();
}

void add_generic_trampoline_arch(uptr at)
{
	store_abs_jump(at, cast(uptr, libpatch_generic_trampoline));

	generic_trampoline = at;
}
