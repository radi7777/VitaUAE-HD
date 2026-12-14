#include "sysconfig.h"
#include "sysdeps.h"
#include "options.h"
#include "memory.h"
#include "newcpu.h"
#include "jit_memory.h"

JitMap jit_map;
static uae_u8 scratch[0x10000 + 4096] __attribute__((aligned(16)));

void jit_map_bank(unsigned n) {
    addrbank *bank = mem_banks[n];
    const uaecptr addr = n << 16;
    uae_u32 offset = 0;
    if (bank && (bank->flags & (ABFLAG_RAM | ABFLAG_ROM)) && bank->baseaddr && !bank->sub_banks &&
        bank->check(addr, 0x10000))
        offset = (uae_u32)bank->xlateaddr(addr) - addr;
    jit_map.read[n] = offset && !bank->jit_read_flag ? offset : 0;
    jit_map.write[n] = offset && !bank->jit_write_flag && !(bank->flags & ABFLAG_ROM) ? offset : 0;
    if (offset)
        jit_map.address[n] = offset;
    else if (n < 0x100 || currprefs.address_space_24)
        jit_map.address[n] = (uae_u32)regs.natmem_offset - (addr & 0xff000000);
    else
        jit_map.address[n] = (uae_u32)scratch - addr;
}

void jit_map_all(void) {
    for (unsigned n = 0; n < 65536; n++) jit_map_bank(n);
}

extern "C" {
__attribute__((used)) uae_u32 vita_bank_read_b(uaecptr a) { return get_byte(a); }
__attribute__((used)) uae_u32 vita_bank_read_w(uaecptr a) { return get_word(a); }
__attribute__((used)) uae_u32 vita_bank_read_l(uaecptr a) { return get_long(a); }
__attribute__((used)) void vita_bank_write_b(uaecptr a, uae_u32 v) { put_byte(a, v); }
__attribute__((used)) void vita_bank_write_w(uaecptr a, uae_u32 v) { put_word(a, v); }
__attribute__((used)) void vita_bank_write_l(uaecptr a, uae_u32 v) { put_long(a, v); }
void vita_help_read_b(void);
void vita_help_read_w(void);
void vita_help_read_l(void);
void vita_help_write_b(void);
void vita_help_write_w(void);
void vita_help_write_l(void);
}

// Called from JIT code with the address in r2 and, for writes, the value in
// r3. Keeps all registers the JIT may have allocated (r0, r1, d6, d7 are the
// ones a C function would destroy), returns a read value in r2 and Z set.
#define HELPER(name, func)                     \
    asm(".text\n.arm\n.align 2\n"              \
        ".global " name "\n"                   \
        ".type " name ", %function\n" name ":\n" \
        "push {r0, r1, r4, lr}\n"              \
        "vpush {d6, d7}\n"                     \
        "mov r0, r2\n"                         \
        "mov r1, r3\n"                         \
        "bl " func "\n"                        \
        "mov r2, r0\n"                         \
        "vpop {d6, d7}\n"                      \
        "pop {r0, r1, r4, lr}\n"               \
        "cmp r2, r2\n"                         \
        "bx lr\n");

HELPER("vita_help_read_b", "vita_bank_read_b")
HELPER("vita_help_read_w", "vita_bank_read_w")
HELPER("vita_help_read_l", "vita_bank_read_l")
HELPER("vita_help_write_b", "vita_bank_write_b")
HELPER("vita_help_write_w", "vita_bank_write_w")
HELPER("vita_help_write_l", "vita_bank_write_l")

void (*const vita_mem_helper[VITA_MEM_HELPERS])(void) = {
    vita_help_read_b, vita_help_read_w, vita_help_read_l,
    vita_help_write_b, vita_help_write_w, vita_help_write_l,
};

uint8_t *vita_amiga_memory() { return regs.natmem_offset; }
