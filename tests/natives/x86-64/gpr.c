/* SPDX-License-Identifier: MIT */
#include <libpatch/patch.h>

#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <unistd.h>

#define CHECK(expr) do {							\
	if (!(expr)) {								\
		fprintf(stderr, "gpr.c:%d: failed: %s\n", __LINE__, #expr);	\
		exit(EXIT_FAILURE);						\
	}									\
} while (0)

/* Keep every lane live, including registers above the argument registers.
 * The three two-byte moves form one jump region with two possible children.
 */
struct image {
	unsigned char v[32][64];
	uint16_t mask[8];
	uint32_t mxcsr;
	int x87;
};

#define LOW "0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15"
#define HIGH "16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31"
#define LOAD(reg, off) off "(%rdi),%" reg "\\i\n"
#define STORE(reg, off) "%" reg "\\i," off "(%rsi)\n"
#define TRANSFER(op)							\
	"cmp $64,%edx\n jne 1f\n"					\
	".irp i," LOW "," HIGH "\n vmovdqu64 " op("zmm", "64*\\i") ".endr\n" \
	".irp i,0,1,2,3,4,5,6,7\n kmovw " op("k", "2048+2*\\i") ".endr\n" \
	"jmp 3f\n 1: cmp $32,%edx\n jne 2f\n"				\
	".irp i," LOW "\n vmovdqu " op("ymm", "64*\\i") ".endr\n"	\
	"jmp 3f\n 2:\n"							\
	".irp i," LOW "\n movdqu " op("xmm", "64*\\i") ".endr\n 3:\n"

__asm__(".pushsection .text\n"
	".global exercise,site,indirect,integer,edit\n"
	".type exercise,@function\n"
	"exercise:\n"
	"stmxcsr -8(%rsp)\n ldmxcsr 2064(%rdi)\n fildl 2068(%rdi)\n"
	TRANSFER(LOAD)
	"movl $123,-128(%rsp)\n mov $10,%eax\n test %r8d,%r8d\n stc\n jnz site+2\n"
	"site: mov %eax,%eax\n mov %eax,%eax\n mov %eax,%eax\n"
	"jnc 4f\n cmpl $123,-128(%rsp)\n je 5f\n 4: mov $-1,%eax\n 5:\n"
	TRANSFER(STORE)
	"fistpl 2068(%rsi)\n stmxcsr 2064(%rsi)\n ldmxcsr -8(%rsp)\n ret\n"
	".size exercise,.-exercise\n"
	".type indirect,@function\n"
	"indirect: .byte 0x40,0x40,0x40,0xff,0xe7\n" /* jmp *%rdi */
	".size indirect,.-indirect\n"
	".type integer,@function\n"
	"integer: mov $42,%eax\n ret\n"
	".size integer,.-integer\n"
	".type edit,@function\n"
	"edit: sub $8,%rsp\n mov $17,%eax\n movd %eax,%xmm0\n call integer\n add $8,%rsp\n"
	"movd %xmm0,%eax\n ret\n"
	".size edit,.-edit\n.popsection");

extern int exercise(const struct image *, struct image *, int, int *, int);
extern volatile unsigned char site[];
extern int indirect(int (*)(void)), integer(void), edit(void);

static struct image input;
static int width, bypass;
static volatile sig_atomic_t deliver, nested, failed;
static int pid, tid;

struct counts {
	uintptr_t pc;
	volatile sig_atomic_t pre, post;
};

/* Compiled with -mgeneral-regs-only. No PLT, dynamic TLS or library calls.
 * tgkill interrupts the callback itself and re-enters the same patched site.
 */
static void fast(struct patch_exec_context *ctx, uint8_t post)
{
	struct counts *hits = ctx->user_data;

	if (ctx->extended_states || ctx->program_counter != hits->pc + (post ? 2 : 0) ||
	    !(ctx->status_register & 1)) {
		failed = 1;
	}
	*cast(int *, ctx->general_purpose_registers[PATCH_X86_64_RCX]) = EDOM;
	ctx->general_purpose_registers[PATCH_X86_64_RAX]++;
	if (post) {
		hits->post++;
	} else {
		hits->pre++;
		if (deliver) {
			long ret;

			deliver = 0;
			asm volatile ("syscall" : "=a"(ret)
				      : "a"(SYS_tgkill), "D"(pid), "S"(tid), "d"(SIGUSR1)
				      : "rcx", "r11", "memory", "cc");
			if (ret) {
				failed = 1;
			}
		}
	}
}

static void full(struct patch_exec_context *ctx, uint8_t post)
{
	struct counts *hits = ctx->user_data;
	uint32_t mxcsr = 0x1f80;

	CHECK(ctx->extended_states && !(cast(uintptr_t, ctx->extended_states) & 63));
	CHECK(ctx->program_counter == hits->pc + (post ? 2 : 0));
	if (post) {
		hits->post++;
	} else {
		hits->pre++;
	}
	asm volatile ("fninit\n ldmxcsr %0\n pxor %%xmm0,%%xmm0\n pxor %%xmm15,%%xmm15"
		      : : "m"(mxcsr));
	if (width >= 32) {
		asm volatile ("vzeroall");
	}
	if (width == 64) {
		asm volatile ("vpxord %zmm31,%zmm31,%zmm31\n kxorw %k7,%k7,%k7");
	}
}

static void write_sse(struct patch_exec_context *ctx, uint8_t post)
{
	struct patch_x86_64_legacy *state;

	CHECK(PATCH_OK == patch_x86_sse_state(ctx->extended_states, &state));
	CHECK(17 == state->xmm0[0]);
	state->xmm0[0] = 31;
}

static void branch(struct patch_exec_context *ctx, uint8_t post)
{
	struct counts *hits = ctx->user_data;

	if (post) {
		hits->post++;
		if (!ctx->extended_states || ctx->program_counter != cast(uintptr_t, integer)) {
			failed = 1;
		}
	} else {
		hits->pre++;
		if (ctx->extended_states || ctx->program_counter != hits->pc) {
			failed = 1;
		}
	}
}

static int run(void)
{
	struct image out;
	int result;

	errno = EINTR;
	result = exercise(&input, &out, width, &errno, bypass);
	if (errno != EINTR || input.mxcsr != out.mxcsr || input.x87 != out.x87) {
		return -1;
	}
	for (int i = 0; i < (width == 64 ? 32 : 16); i++) {
		if (memcmp(input.v[i], out.v[i], width)) {
			return -1;
		}
	}
	if (width == 64 && memcmp(input.mask, out.mask, sizeof(input.mask))) {
		return -1;
	}
	return result;
}

static void on_signal(int sig)
{
	int saved = errno;

	nested = run();
	errno = saved;
}

static void *worker(void *unused)
{
	CHECK(12 == run());
	return NULL;
}

static patch_t install(struct counts *hits, void (*fn)(struct patch_exec_context *, uint8_t),
		       enum patch_exec_model_type type, enum patch_trap_policy policy)
{
	struct patch_location loc = { .type = PATCH_LOCATION_ADDRESS, .address = hits->pc };
	struct patch_exec_model model = {
		.type = type,
		.probe.procedure = fn,
		.probe.user_data = hits,
		.probe.clobber_registers = PATCH_REGS_X86_64_GPRS,
	};
	patch_attr attr;
	patch_t patch;

	CHECK(PATCH_OK == patch_attr_init(&attr, sizeof(attr)));
	CHECK(PATCH_OK == patch_attr_set_trap_policy(&attr, policy));
	CHECK(PATCH_OK == patch_attr_set_initial_state(&attr, PATCH_ENABLED));
	if (fn == full || fn == write_sse) {
		if (fn == full) {
			model.probe.clobber_registers = PATCH_REGS_ALL;
		} else {
			model.probe.read_registers = PATCH_REGS_X86_64_EXTENDED;
			model.probe.write_registers = PATCH_REGS_X86_64_EXTENDED;
		}
		CHECK(PATCH_OK == patch_make(&loc, &model, &attr, &patch, NULL));
	} else {
		model.probe.read_registers = PATCH_REGS_X86_64_RAX | PATCH_REGS_X86_64_RCX;
		model.probe.write_registers = PATCH_REGS_X86_64_RAX;
		CHECK(PATCH_OK == patch_make_gpr(&loc, &model, &attr, &patch, NULL));
	}
	CHECK(PATCH_OK == patch_attr_fini(&attr));
	CHECK(PATCH_OK == patch_commit());
	return patch;
}

static void reject(void)
{
	struct patch_x86_64_legacy *legacy;
	struct patch_x86_64_avx *avx;
	struct patch_location loc = { .address = cast(uintptr_t, site) };
	struct patch_exec_model m = { .probe.procedure = fast };
	patch_t p;

	CHECK(PATCH_ERR_INVAL == patch_x86_64_x87_state(NULL, &legacy));
	CHECK(PATCH_ERR_INVAL == patch_x86_sse_state(NULL, &legacy));
	CHECK(PATCH_ERR_INVAL == patch_x86_avx_state(NULL, &avx));
	m.probe.read_registers = PATCH_REGS_X86_64_X87;
	CHECK(PATCH_ERR_INVAL == patch_make_gpr(&loc, &m, NULL, &p, NULL));
	m.probe.read_registers = 0;
	m.probe.write_registers = PATCH_REGS_X86_64_AVX512_OPMASK;
	CHECK(PATCH_ERR_INVAL == patch_make_gpr(&loc, &m, NULL, &p, NULL));
	m.probe.write_registers = 0;
	m.probe.clobber_registers = PATCH_REGS_X86_64_SSE;
	CHECK(PATCH_ERR_INVAL == patch_make_gpr(&loc, &m, NULL, &p, NULL));
	m.probe.clobber_registers = PATCH_REGS_ALL;
	CHECK(PATCH_ERR_INVAL == patch_make_gpr(&loc, &m, NULL, &p, NULL));
	m.probe.clobber_registers = 0;
	m.type = PATCH_EXEC_MODEL_PROBE_RETURN;
	CHECK(PATCH_ERR_NOT_SUP == patch_make_gpr(&loc, &m, NULL, &p, NULL));
}

int main(void)
{
	const enum patch_exec_model_type around = PATCH_EXEC_MODEL_PROBE_AROUND;
	const enum patch_trap_policy jump = PATCH_TRAP_POLICY_ALLOW;
	struct counts head = { .pc = cast(uintptr_t, site) };
	struct counts child = { .pc = head.pc + 2 };
	struct counts dynamic = { .pc = cast(uintptr_t, indirect) };
	struct counts writer = { .pc = cast(uintptr_t, integer) };
	pthread_t thread;
	patch_t p;

	width = __builtin_cpu_supports("avx512f") ? 64 :
		__builtin_cpu_supports("avx") ? 32 : 16;
	for (size_t i = 0; i < sizeof(input); i++) {
		cast(unsigned char *, &input)[i] = 1 + i % 251;
	}
	input.mxcsr = 0x3f80;
	input.x87 = 731;
	CHECK(PATCH_OK == patch_init(NULL, 0));
	reject();
	CHECK(10 == run());
	p = install(&head, fast, around, jump);
	CHECK(site[0] == 0xe9 || (site[0] == 0x90 && site[1] == 0xe9));
	CHECK(12 == run());
	CHECK(0 == pthread_create(&thread, NULL, worker, NULL));
	CHECK(0 == pthread_join(thread, NULL));
	pid = getpid();
	tid = syscall(SYS_gettid);
	CHECK(SIG_ERR != signal(SIGUSR1, on_signal));
	deliver = 1;
	CHECK(12 == run() && nested == 12);
	CHECK(head.pre == 4 && head.post == 4);

	CHECK(p == install(&child, full, around, jump));
	CHECK(12 == run());
	CHECK(head.pre == 5 && head.post == 5 && child.pre == 1 && child.post == 1);
	CHECK(PATCH_OK == patch_drop(p));
	CHECK(PATCH_OK == patch_commit());

	p = install(&head, full, around, jump);
	CHECK(p == install(&child, fast, around, jump));
	CHECK(12 == run());
	CHECK(head.pre == 6 && head.post == 6 && child.pre == 2 && child.post == 2);
	/* When punning replaced the child with a trap, enter it directly. */
	if (site[2] != 0x89) {
		bypass = 1;
		CHECK(12 == run());
		CHECK(head.pre == 6 && child.pre == 3 && child.post == 3);
		bypass = 0;
	}
	CHECK(PATCH_OK == patch_drop(p));
	CHECK(PATCH_OK == patch_commit());

	install(&head, fast, PATCH_EXEC_MODEL_PROBE, PATCH_TRAP_POLICY_FORCE);
	CHECK(11 == run() && head.pre == 7 && head.post == 6);
	install(&dynamic, branch, around, jump);
	CHECK(42 == indirect(integer) && dynamic.pre == 1 && dynamic.post == 1);
	install(&writer, write_sse, PATCH_EXEC_MODEL_PROBE, jump);
	CHECK(31 == edit());
	CHECK(!failed);
	CHECK(PATCH_OK == patch_fini());
	printf("GPR probes passed (%d-bit vectors)\n", width * 8);
	return 0;
}
