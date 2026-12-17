#include "mz.h"

typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned char u8;

#define MZ_MEMORY_SIZE 0x100000u
#define MZ_CONVENTIONAL_END 0xa0000u
#define MZ_PSP_SEGMENT 0x1000u
#define MZ_LOAD_SEGMENT (MZ_PSP_SEGMENT + 0x10u)
#define MZ_MAX_STEPS 1000000u

#define FLAG_CF 0x0001u
#define FLAG_PF 0x0004u
#define FLAG_AF 0x0010u
#define FLAG_ZF 0x0040u
#define FLAG_SF 0x0080u
#define FLAG_TF 0x0100u
#define FLAG_IF 0x0200u
#define FLAG_DF 0x0400u
#define FLAG_OF 0x0800u

enum { AX, CX, DX, BX, SP, BP, SI, DI };
enum { ES, CS, SS, DS };

struct cpu {
    u16 r[8];
    u16 s[4];
    u16 ip;
    u16 flags;
    u8 halted;
    u8 failed;
    int exit_code;
};

static u8 memory[MZ_MEMORY_SIZE];
static u16 read16(const u8 *image, u32 offset)
{
    return (u16)(image[offset] | ((u16)image[offset + 1] << 8));
}

static u32 physical(u16 segment, u16 offset)
{
    return ((((u32)segment << 4) + offset) & 0xfffffu);
}

static u8 fetch8(struct cpu *cpu)
{
    u8 result = memory[physical(cpu->s[CS], cpu->ip)];
    ++cpu->ip;
    return result;
}

static u16 fetch16(struct cpu *cpu)
{
    u16 low = fetch8(cpu);
    return (u16)(low | ((u16)fetch8(cpu) << 8));
}

static u16 mem_read16(u16 segment, u16 offset)
{
    u32 address = physical(segment, offset);
    return (u16)(memory[address] | ((u16)memory[(address + 1) & 0xfffffu] << 8));
}

static void mem_write16(u16 segment, u16 offset, u16 value)
{
    u32 address = physical(segment, offset);
    memory[address] = (u8)value;
    memory[(address + 1) & 0xfffffu] = (u8)(value >> 8);
}

static u16 default_segment(const struct cpu *cpu, u8 mod, u8 rm)
{
    if (rm == 2 || rm == 3 || (rm == 6 && mod != 0)) return cpu->s[SS];
    return cpu->s[DS];
}

struct operand {
    u8 is_register;
    u8 reg;
    u16 segment;
    u16 offset;
};

static struct operand decode_operand(struct cpu *cpu, u8 modrm, int override_segment)
{
    u8 mod = modrm >> 6;
    u8 rm = modrm & 7;
    struct operand operand;
    u16 base = 0;
    operand.is_register = mod == 3;
    operand.reg = rm;
    operand.offset = 0;
    operand.segment = cpu->s[DS];
    if (operand.is_register) return operand;
    switch (rm) {
        case 0: base = (u16)(cpu->r[BX] + cpu->r[SI]); break;
        case 1: base = (u16)(cpu->r[BX] + cpu->r[DI]); break;
        case 2: base = (u16)(cpu->r[BP] + cpu->r[SI]); break;
        case 3: base = (u16)(cpu->r[BP] + cpu->r[DI]); break;
        case 4: base = cpu->r[SI]; break;
        case 5: base = cpu->r[DI]; break;
        case 6: base = mod == 0 ? fetch16(cpu) : cpu->r[BP]; break;
        case 7: base = cpu->r[BX]; break;
    }
    if (mod == 1) base = (u16)(base + (signed char)fetch8(cpu));
    else if (mod == 2) base = (u16)(base + (short)fetch16(cpu));
    operand.offset = base;
    operand.segment = cpu->s[default_segment(cpu, mod, rm)];
    if (override_segment >= 0) operand.segment = cpu->s[override_segment];
    return operand;
}

static u16 operand_read16(const struct cpu *cpu, const struct operand *operand)
{
    return operand->is_register ? cpu->r[operand->reg] : mem_read16(operand->segment, operand->offset);
}

static void operand_write16(struct cpu *cpu, const struct operand *operand, u16 value)
{
    if (operand->is_register) cpu->r[operand->reg] = value;
    else mem_write16(operand->segment, operand->offset, value);
}

static u8 operand_read8(const struct cpu *cpu, const struct operand *operand)
{
    if (!operand->is_register) return memory[physical(operand->segment, operand->offset)];
    return (u8)(cpu->r[operand->reg & 3] >> ((operand->reg & 4) ? 8 : 0));
}

static void operand_write8(struct cpu *cpu, const struct operand *operand, u8 value)
{
    if (!operand->is_register) {
        memory[physical(operand->segment, operand->offset)] = value;
    } else {
        u16 *reg = &cpu->r[operand->reg & 3];
        if (operand->reg & 4) *reg = (u16)((*reg & 0x00ffu) | ((u16)value << 8));
        else *reg = (u16)((*reg & 0xff00u) | value);
    }
}

static void push(struct cpu *cpu, u16 value)
{
    cpu->r[SP] = (u16)(cpu->r[SP] - 2);
    mem_write16(cpu->s[SS], cpu->r[SP], value);
}

static u16 pop(struct cpu *cpu)
{
    u16 value = mem_read16(cpu->s[SS], cpu->r[SP]);
    cpu->r[SP] = (u16)(cpu->r[SP] + 2);
    return value;
}

static void set_szp(struct cpu *cpu, u16 value, int byte_operation)
{
    u16 mask = byte_operation ? 0x00ffu : 0xffffu;
    u16 sign = byte_operation ? 0x0080u : 0x8000u;
    u8 low = (u8)value;
    u8 parity = low;
    parity ^= (u8)(parity >> 4);
    parity ^= (u8)(parity >> 2);
    parity ^= (u8)(parity >> 1);
    cpu->flags &= (u16)~(FLAG_ZF | FLAG_SF | FLAG_PF);
    if ((value & mask) == 0) cpu->flags |= FLAG_ZF;
    if (value & sign) cpu->flags |= FLAG_SF;
    if ((parity & 1u) == 0) cpu->flags |= FLAG_PF;
}

static u16 arithmetic(struct cpu *cpu, u16 left, u16 right, u8 operation, int byte_operation)
{
    u32 mask = byte_operation ? 0xffu : 0xffffu;
    u32 sign = byte_operation ? 0x80u : 0x8000u;
    u32 result;
    u16 flags = (u16)(cpu->flags & ~(FLAG_CF | FLAG_OF | FLAG_AF));
    if (operation == 0 || operation == 2) {
        result = (u32)left + right + (operation == 2 && (cpu->flags & FLAG_CF) ? 1u : 0u);
        if (result > mask) flags |= FLAG_CF;
        if ((~(left ^ right) & (left ^ result) & sign) != 0) flags |= FLAG_OF;
        if ((left ^ right ^ result) & 0x10u) flags |= FLAG_AF;
    } else if (operation == 5 || operation == 3 || operation == 7) {
        u32 borrow = operation == 3 && (cpu->flags & FLAG_CF) ? 1u : 0u;
        result = (u32)left - right - borrow;
        if ((u32)left < (u32)right + borrow) flags |= FLAG_CF;
        if (((left ^ right) & (left ^ result) & sign) != 0) flags |= FLAG_OF;
        if ((left ^ right ^ result) & 0x10u) flags |= FLAG_AF;
    } else if (operation == 4) result = left & right;
    else if (operation == 1) result = left | right;
    else if (operation == 6) result = left ^ right;
    else {
        cpu->failed = 1;
        return 0;
    }
    cpu->flags = flags;
    set_szp(cpu, (u16)result, byte_operation);
    return (u16)(result & mask);
}

static int condition(const struct cpu *cpu, u8 code)
{
    int cf = (cpu->flags & FLAG_CF) != 0;
    int pf = (cpu->flags & FLAG_PF) != 0;
    int zf = (cpu->flags & FLAG_ZF) != 0;
    int sf = (cpu->flags & FLAG_SF) != 0;
    int of = (cpu->flags & FLAG_OF) != 0;
    switch (code & 15) {
        case 0: return of;
        case 1: return !of;
        case 2: return cf;
        case 3: return !cf;
        case 4: return zf;
        case 5: return !zf;
        case 6: return cf || zf;
        case 7: return !cf && !zf;
        case 8: return sf;
        case 9: return !sf;
        case 10: return pf;
        case 11: return !pf;
        case 12: return sf != of;
        case 13: return sf == of;
        case 14: return zf || sf != of;
        default: return !zf && sf == of;
    }
}

static void dos_interrupt(struct cpu *cpu, u8 vector)
{
    u8 ah = (u8)(cpu->r[AX] >> 8);
    if (vector == 0x20 || (vector == 0x21 && ah == 0x4c)) {
        cpu->exit_code = vector == 0x20 ? 0 : (u8)cpu->r[AX];
        cpu->halted = 1;
        return;
    }
    if (vector == 0x21 && ah == 0x09) {
        u16 offset = cpu->r[DX];
        u16 segment = cpu->s[DS];
        u32 count;
        for (count = 0; count < 0x10000u; ++count, ++offset) {
            u8 character = memory[physical(segment, offset)];
            if (character == '$') break;
            extern void console_write_n(const char *, u32, unsigned char);
            console_write_n((const char *)&memory[physical(segment, offset)], 1, 0x07);
        }
        cpu->r[AX] = (u16)((cpu->r[AX] & 0xff00u) | 0x24u);
        return;
    }
    if (vector == 0x21 && ah == 0x02) {
        u8 character = (u8)cpu->r[DX];
        extern void console_write_n(const char *, u32, unsigned char);
        console_write_n((const char *)&character, 1, 0x07);
        cpu->r[AX] = (u16)((cpu->r[AX] & 0xff00u) | character);
        return;
    }
    if (vector == 0x21 && ah == 0x30) {
        cpu->r[AX] = 0x0005;
        cpu->r[BX] = 0;
        return;
    }
    if (vector == 0x10 && ah == 0x0e) {
        u8 character = (u8)cpu->r[AX];
        extern void console_write_n(const char *, u32, unsigned char);
        console_write_n((const char *)&character, 1, 0x0b);
        return;
    }
    cpu->failed = 1;
}

static int step(struct cpu *cpu)
{
    u8 opcode;
    int segment_override = -1;
    struct operand rm;
    u8 modrm;
    u16 source;
    u16 destination;
    u8 operation;
    for (;;) {
        opcode = fetch8(cpu);
        if (opcode == 0x26) segment_override = ES;
        else if (opcode == 0x2e) segment_override = CS;
        else if (opcode == 0x36) segment_override = SS;
        else if (opcode == 0x3e) segment_override = DS;
        else break;
    }
    if (opcode == 0x90) return 1;
    if (opcode >= 0xb8 && opcode <= 0xbf) {
        cpu->r[opcode - 0xb8] = fetch16(cpu);
        return 1;
    }
    if (opcode >= 0xb0 && opcode <= 0xb7) {
        rm.is_register = 1;
        rm.reg = opcode - 0xb0;
        operand_write8(cpu, &rm, fetch8(cpu));
        return 1;
    }
    if (opcode >= 0x50 && opcode <= 0x57) {
        push(cpu, cpu->r[opcode - 0x50]);
        return 1;
    }
    if (opcode >= 0x58 && opcode <= 0x5f) {
        cpu->r[opcode - 0x58] = pop(cpu);
        return 1;
    }
    if (opcode >= 0x40 && opcode <= 0x47) {
        u16 carry = (u16)(cpu->flags & FLAG_CF);
        cpu->r[opcode - 0x40] = arithmetic(cpu, cpu->r[opcode - 0x40], 1, 0, 0);
        cpu->flags = (u16)((cpu->flags & ~FLAG_CF) | carry);
        return 1;
    }
    if (opcode >= 0x48 && opcode <= 0x4f) {
        u16 carry = (u16)(cpu->flags & FLAG_CF);
        cpu->r[opcode - 0x48] = arithmetic(cpu, cpu->r[opcode - 0x48], 1, 5, 0);
        cpu->flags = (u16)((cpu->flags & ~FLAG_CF) | carry);
        return 1;
    }
    if (opcode >= 0x70 && opcode <= 0x7f) {
        signed char displacement = (signed char)fetch8(cpu);
        if (condition(cpu, opcode & 15)) cpu->ip = (u16)(cpu->ip + displacement);
        return 1;
    }
    if (opcode == 0xe8) {
        u16 displacement = fetch16(cpu);
        push(cpu, cpu->ip);
        cpu->ip = (u16)(cpu->ip + (short)displacement);
        return 1;
    }
    if (opcode == 0xe9) {
        cpu->ip = (u16)(cpu->ip + (short)fetch16(cpu));
        return 1;
    }
    if (opcode == 0xeb) {
        cpu->ip = (u16)(cpu->ip + (signed char)fetch8(cpu));
        return 1;
    }
    if (opcode == 0xc3 || opcode == 0xc2) {
        cpu->ip = pop(cpu);
        if (opcode == 0xc2) cpu->r[SP] = (u16)(cpu->r[SP] + fetch16(cpu));
        return 1;
    }
    if (opcode == 0xcb || opcode == 0xca) {
        cpu->ip = pop(cpu);
        cpu->s[CS] = pop(cpu);
        if (opcode == 0xca) cpu->r[SP] = (u16)(cpu->r[SP] + fetch16(cpu));
        return 1;
    }
    if (opcode == 0xcd) {
        dos_interrupt(cpu, fetch8(cpu));
        return !cpu->failed;
    }
    if (opcode == 0x9c) { push(cpu, cpu->flags); return 1; }
    if (opcode == 0x9d) { cpu->flags = pop(cpu); return 1; }
    if (opcode >= 0x91 && opcode <= 0x97) {
        u16 value = cpu->r[AX];
        cpu->r[AX] = cpu->r[opcode - 0x90];
        cpu->r[opcode - 0x90] = value;
        return 1;
    }
    if (opcode == 0x8c || opcode == 0x8e) {
        modrm = fetch8(cpu);
        rm = decode_operand(cpu, modrm, segment_override);
        operation = (modrm >> 3) & 7;
        if (operation > 3) return 0;
        if (opcode == 0x8c) operand_write16(cpu, &rm, cpu->s[operation]);
        else if (operation != CS) cpu->s[operation] = operand_read16(cpu, &rm);
        return 1;
    }
    if (opcode == 0x8b || opcode == 0x89 || opcode == 0x8a || opcode == 0x88 ||
        opcode == 0x01 || opcode == 0x03 || opcode == 0x29 || opcode == 0x2b ||
        opcode == 0x31 || opcode == 0x33 || opcode == 0x39 || opcode == 0x3b ||
        opcode == 0x85) {
        modrm = fetch8(cpu);
        rm = decode_operand(cpu, modrm, segment_override);
        operation = (modrm >> 3) & 7;
        if (opcode == 0x8a || opcode == 0x88) {
            struct operand regop = { 1, operation, 0, 0 };
            if (opcode == 0x8a) operand_write8(cpu, &regop, operand_read8(cpu, &rm));
            else operand_write8(cpu, &rm, operand_read8(cpu, &regop));
            return 1;
        }
        source = cpu->r[operation];
        destination = operand_read16(cpu, &rm);
        if (opcode == 0x8b) cpu->r[operation] = destination;
        else if (opcode == 0x89) operand_write16(cpu, &rm, source);
        else if (opcode == 0x01 || opcode == 0x03) {
            u16 result = arithmetic(cpu, destination, source, 0, 0);
            if (opcode == 0x01) operand_write16(cpu, &rm, result);
            else cpu->r[operation] = arithmetic(cpu, source, destination, 0, 0);
        } else if (opcode == 0x29 || opcode == 0x2b) {
            u16 result = arithmetic(cpu, destination, source, 5, 0);
            if (opcode == 0x29) operand_write16(cpu, &rm, result);
            else cpu->r[operation] = arithmetic(cpu, source, destination, 5, 0);
        } else if (opcode == 0x31 || opcode == 0x33) {
            u16 result = arithmetic(cpu, destination, source, 6, 0);
            if (opcode == 0x31) operand_write16(cpu, &rm, result);
            else cpu->r[operation] = result;
        } else if (opcode == 0x39 || opcode == 0x3b) {
            (void)arithmetic(cpu, opcode == 0x39 ? destination : source,
                             opcode == 0x39 ? source : destination, 7, 0);
        } else (void)arithmetic(cpu, destination, source, 4, 0);
        return !cpu->failed;
    }
    if (opcode == 0xc6 || opcode == 0xc7) {
        modrm = fetch8(cpu);
        if (((modrm >> 3) & 7) != 0) return 0;
        rm = decode_operand(cpu, modrm, segment_override);
        if (opcode == 0xc6) operand_write8(cpu, &rm, fetch8(cpu));
        else operand_write16(cpu, &rm, fetch16(cpu));
        return 1;
    }
    if (opcode >= 0xa0 && opcode <= 0xa3) {
        u16 offset = fetch16(cpu);
        u16 segment = segment_override < 0 ? cpu->s[DS] : cpu->s[segment_override];
        rm.is_register = 0;
        rm.segment = segment;
        rm.offset = offset;
        if (opcode == 0xa0) { rm.is_register = 1; rm.reg = AX; operand_write8(cpu, &rm, memory[physical(segment, offset)]); }
        else if (opcode == 0xa1) cpu->r[AX] = mem_read16(segment, offset);
        else if (opcode == 0xa2) { rm.is_register = 1; rm.reg = AX; memory[physical(segment, offset)] = (u8)cpu->r[AX]; }
        else mem_write16(segment, offset, cpu->r[AX]);
        return 1;
    }
    if (opcode == 0x05 || opcode == 0x0d || opcode == 0x25 || opcode == 0x2d ||
        opcode == 0x35 || opcode == 0x3d) {
        u16 immediate = fetch16(cpu);
        operation = opcode == 0x05 ? 0 : opcode == 0x0d ? 1 :
                    opcode == 0x25 ? 4 : opcode == 0x2d ? 5 :
                    opcode == 0x35 ? 6 : 7;
        source = arithmetic(cpu, cpu->r[AX], immediate, operation, 0);
        if (operation != 7) cpu->r[AX] = source;
        return 1;
    }
    return 0;
}

int mz_is_executable(const mz_u8 *image, mz_u32 size)
{
    return image && size >= 2 && image[0] == 'M' && image[1] == 'Z';
}

int mz_run(const mz_u8 *image, mz_u32 size, int *exit_code)
{
    struct cpu cpu;
    u32 pages;
    u32 last_page_bytes;
    u32 declared_size;
    u32 header_size;
    u32 image_size;
    u32 relocation_offset;
    u32 relocation_count;
    u32 i;
    u32 load_address = (u32)MZ_LOAD_SEGMENT << 4;
    u32 total_memory;
    u16 minalloc;
    if (!mz_is_executable(image, size) || size < 28) return MZ_ERR_FORMAT;
    last_page_bytes = read16(image, 2);
    pages = read16(image, 4);
    relocation_count = read16(image, 6);
    header_size = (u32)read16(image, 8) * 16;
    minalloc = read16(image, 10);
    relocation_offset = read16(image, 24);
    if (!pages || last_page_bytes > 511 || (pages == 1 && last_page_bytes == 0))
        return MZ_ERR_FORMAT;
    declared_size = pages * 512u;
    if (last_page_bytes) declared_size -= 512u - last_page_bytes;
    if (declared_size > size || header_size < 28 || header_size > declared_size ||
        relocation_offset < 28 || relocation_offset > header_size ||
        relocation_count > (header_size - relocation_offset) / 4u)
        return MZ_ERR_FORMAT;
    image_size = declared_size - header_size;
    total_memory = load_address + image_size + (u32)minalloc * 16u;
    if (total_memory > MZ_CONVENTIONAL_END || image_size == 0) return MZ_ERR_MEMORY;
    if ((u32)read16(image, 22) * 16u + read16(image, 20) >= image_size ||
        ((u32)MZ_LOAD_SEGMENT + read16(image, 14)) * 16u + read16(image, 16) < load_address ||
        ((u32)MZ_LOAD_SEGMENT + read16(image, 14)) * 16u + read16(image, 16) > total_memory)
        return MZ_ERR_FORMAT;

    for (i = 0; i < MZ_MEMORY_SIZE; ++i) memory[i] = 0;
    memory[(u32)MZ_PSP_SEGMENT << 4] = 0xcd;
    memory[((u32)MZ_PSP_SEGMENT << 4) + 1] = 0x20;
    for (i = 0; i < image_size; ++i) memory[load_address + i] = image[header_size + i];
    for (i = 0; i < relocation_count; ++i) {
        u32 entry = relocation_offset + i * 4u;
        u16 offset = read16(image, entry);
        u16 segment = read16(image, entry + 2);
        u32 target = load_address + (u32)segment * 16u + offset;
        if (target + 1 >= load_address + image_size) return MZ_ERR_FORMAT;
        mem_write16((u16)(MZ_LOAD_SEGMENT + segment), offset,
                    (u16)(mem_read16((u16)(MZ_LOAD_SEGMENT + segment), offset) + MZ_LOAD_SEGMENT));
    }
    cpu.r[AX] = 0;
    cpu.r[CX] = 0;
    cpu.r[DX] = 0;
    cpu.r[BX] = 0;
    cpu.r[SP] = read16(image, 16);
    cpu.r[BP] = 0;
    cpu.r[SI] = 0;
    cpu.r[DI] = 0;
    cpu.s[ES] = MZ_PSP_SEGMENT;
    cpu.s[CS] = (u16)(MZ_LOAD_SEGMENT + read16(image, 22));
    cpu.s[SS] = (u16)(MZ_LOAD_SEGMENT + read16(image, 14));
    cpu.s[DS] = MZ_PSP_SEGMENT;
    cpu.ip = read16(image, 20);
    cpu.flags = 0x0202;
    cpu.halted = 0;
    cpu.failed = 0;
    cpu.exit_code = 0;
    for (i = 0; i < MZ_MAX_STEPS && !cpu.halted && !cpu.failed; ++i)
        if (!step(&cpu)) cpu.failed = 1;
    if (exit_code) *exit_code = cpu.exit_code;
    if (cpu.failed) return MZ_ERR_INSTRUCTION;
    if (!cpu.halted) return MZ_ERR_LIMIT;
    return MZ_OK;
}
