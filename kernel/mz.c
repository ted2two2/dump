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

static void set_register8(struct cpu *cpu, u8 index, u8 value)
{
    struct operand reg = { 1, index, 0, 0 };
    operand_write8(cpu, &reg, value);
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

static u16 shift_value(struct cpu *cpu, u16 value, u8 operation, u8 count, int byte_operation)
{
    u32 mask = byte_operation ? 0xffu : 0xffffu;
    u32 sign = byte_operation ? 0x80u : 0x8000u;
    u8 i;
    u8 carry = (u8)(cpu->flags & FLAG_CF);
    count &= 0x1fu;
    if (!count) return value;
    for (i = 0; i < count; ++i) {
        switch (operation) {
            case 0:
                carry = (u8)((value & sign) != 0);
                value = (u16)(((value << 1) | carry) & mask);
                break;
            case 1:
                carry = (u8)(value & 1);
                value = (u16)((value >> 1) | (carry ? sign : 0));
                break;
            case 2: {
                u8 next = (u8)((value & sign) != 0);
                value = (u16)(((value << 1) | carry) & mask);
                carry = next;
                break;
            }
            case 3: {
                u8 next = (u8)(value & 1);
                value = (u16)((value >> 1) | (carry ? sign : 0));
                carry = next;
                break;
            }
            case 4:
            case 6:
                carry = (u8)((value & sign) != 0);
                value = (u16)((value << 1) & mask);
                break;
            case 5:
                carry = (u8)(value & 1);
                value >>= 1;
                break;
            case 7:
                carry = (u8)(value & 1);
                value = (u16)((value >> 1) | (value & sign));
                break;
            default:
                cpu->failed = 1;
                return 0;
        }
    }
    cpu->flags = (u16)((cpu->flags & ~FLAG_CF) | (carry ? FLAG_CF : 0));
    if (operation >= 4) set_szp(cpu, value, byte_operation);
    if (count == 1) {
        cpu->flags &= (u16)~FLAG_OF;
        if (operation == 0 || operation == 2 || operation == 4 || operation == 6) {
            if (((value & sign) != 0) != (carry != 0)) cpu->flags |= FLAG_OF;
        } else if (operation == 1) {
            if (((value & sign) != 0) != (carry != 0)) cpu->flags |= FLAG_OF;
        } else if (operation == 5) {
            if (value & sign) cpu->flags |= FLAG_OF;
        }
    }
    return value;
}

static void string_instruction(struct cpu *cpu, u8 opcode, int segment_override, u8 repeat)
{
    u32 iterations = repeat ? cpu->r[CX] : 1;
    u16 width = (opcode & 1) ? 2 : 1;
    u16 source_segment = segment_override < 0 ? cpu->s[DS] : cpu->s[segment_override];
    u16 delta = (cpu->flags & FLAG_DF) ? (u16)(0u - width) : width;
    u32 i;
    for (i = 0; i < iterations; ++i) {
        u16 source_offset = cpu->r[SI];
        u16 destination_offset = cpu->r[DI];
        u16 source = width == 1 ? memory[physical(source_segment, source_offset)] :
                     mem_read16(source_segment, source_offset);
        u16 destination = width == 1 ? memory[physical(cpu->s[ES], destination_offset)] :
                          mem_read16(cpu->s[ES], destination_offset);
        switch (opcode & 0xfe) {
            case 0xa4:
                if (width == 1) memory[physical(cpu->s[ES], destination_offset)] = (u8)source;
                else mem_write16(cpu->s[ES], destination_offset, source);
                cpu->r[SI] = (u16)(cpu->r[SI] + delta);
                cpu->r[DI] = (u16)(cpu->r[DI] + delta);
                break;
            case 0xa6:
                (void)arithmetic(cpu, source, destination, 7, width == 1);
                cpu->r[SI] = (u16)(cpu->r[SI] + delta);
                cpu->r[DI] = (u16)(cpu->r[DI] + delta);
                break;
            case 0xaa:
                if (width == 1) memory[physical(cpu->s[ES], destination_offset)] = (u8)cpu->r[AX];
                else mem_write16(cpu->s[ES], destination_offset, cpu->r[AX]);
                cpu->r[DI] = (u16)(cpu->r[DI] + delta);
                break;
            case 0xac:
                if (width == 1) {
                    struct operand accumulator = { 1, 0, 0, 0 };
                    operand_write8(cpu, &accumulator, (u8)source);
                } else cpu->r[AX] = source;
                cpu->r[SI] = (u16)(cpu->r[SI] + delta);
                break;
            case 0xae:
                (void)arithmetic(cpu, width == 1 ? (u8)cpu->r[AX] : cpu->r[AX],
                                 destination, 7, width == 1);
                cpu->r[DI] = (u16)(cpu->r[DI] + delta);
                break;
        }
        if (repeat) {
            --cpu->r[CX];
            if ((opcode & 0xfe) == 0xa6 || (opcode & 0xfe) == 0xae) {
                if ((repeat == 0xf3 && !(cpu->flags & FLAG_ZF)) ||
                    (repeat == 0xf2 && (cpu->flags & FLAG_ZF))) break;
            }
        }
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
    u8 repeat = 0;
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
        else if (opcode == 0xf2 || opcode == 0xf3) repeat = opcode;
        else if (opcode == 0xf0) { }
        else break;
    }
    if (opcode >= 0xa4 && opcode <= 0xaf && opcode != 0xa8 && opcode != 0xa9) {
        string_instruction(cpu, opcode, segment_override, repeat);
        return 1;
    }
    if (opcode == 0x90) return 1;
    if (opcode == 0xf4) {
        cpu->halted = 1;
        return 1;
    }
    if (opcode == 0xfa) { cpu->flags &= (u16)~FLAG_IF; return 1; }
    if (opcode == 0xfb) { cpu->flags |= FLAG_IF; return 1; }
    if (opcode == 0xf8) { cpu->flags &= (u16)~FLAG_CF; return 1; }
    if (opcode == 0xf9) { cpu->flags |= FLAG_CF; return 1; }
    if (opcode == 0xf5) { cpu->flags ^= FLAG_CF; return 1; }
    if (opcode == 0xfc) { cpu->flags &= (u16)~FLAG_DF; return 1; }
    if (opcode == 0xfd) { cpu->flags |= FLAG_DF; return 1; }
    if (opcode == 0x9c) { push(cpu, cpu->flags); return 1; }
    if (opcode == 0x9d) { cpu->flags = (u16)((pop(cpu) | 2u) & 0x0fd7u); return 1; }
    if (opcode == 0x9e) {
        cpu->flags = (u16)((cpu->flags & 0xff00u) | (cpu->r[AX] & 0x00d5u) | 2u);
        return 1;
    }
    if (opcode == 0x9f) {
        cpu->r[AX] = (u16)((cpu->r[AX] & 0x00ffu) | (cpu->flags & 0x00d5u) << 8);
        return 1;
    }
    if (opcode == 0x60) {
        u16 original_sp = cpu->r[SP];
        push(cpu, cpu->r[AX]); push(cpu, cpu->r[CX]); push(cpu, cpu->r[DX]); push(cpu, cpu->r[BX]);
        push(cpu, original_sp); push(cpu, cpu->r[BP]); push(cpu, cpu->r[SI]); push(cpu, cpu->r[DI]);
        return 1;
    }
    if (opcode == 0x61) {
        cpu->r[DI] = pop(cpu); cpu->r[SI] = pop(cpu); cpu->r[BP] = pop(cpu); (void)pop(cpu);
        cpu->r[BX] = pop(cpu); cpu->r[DX] = pop(cpu); cpu->r[CX] = pop(cpu); cpu->r[AX] = pop(cpu);
        return 1;
    }
    if (opcode == 0xc9) { cpu->r[SP] = cpu->r[BP]; cpu->r[BP] = pop(cpu); return 1; }
    if (opcode == 0xc8) {
        u16 allocation = fetch16(cpu);
        u8 nesting = (u8)(fetch8(cpu) & 0x1f);
        u8 level;
        u16 frame;
        push(cpu, cpu->r[BP]);
        frame = cpu->r[SP];
        for (level = 1; level < nesting; ++level) {
            cpu->r[BP] = (u16)(cpu->r[BP] - 2);
            push(cpu, mem_read16(cpu->s[SS], cpu->r[BP]));
        }
        if (nesting) push(cpu, frame);
        cpu->r[BP] = frame;
        cpu->r[SP] = (u16)(cpu->r[SP] - allocation);
        return 1;
    }
    if (opcode == 0x9b) return 1;
    if (opcode == 0xd7) {
        cpu->r[AX] = (u16)((cpu->r[AX] & 0xff00u) |
                    memory[physical(cpu->s[DS], (u16)(cpu->r[BX] + (u8)cpu->r[AX]))]);
        return 1;
    }
    if (opcode >= 0xe4 && opcode <= 0xe7) {
        (void)fetch8(cpu);
        if (opcode == 0xe4) set_register8(cpu, 0, 0);
        else if (opcode == 0xe5) cpu->r[AX] = 0;
        return 1;
    }
    if (opcode >= 0xec && opcode <= 0xef) {
        if (opcode == 0xec) set_register8(cpu, 0, 0);
        else if (opcode == 0xed) cpu->r[AX] = 0;
        return 1;
    }
    if (opcode == 0x27 || opcode == 0x2f || opcode == 0x37 || opcode == 0x3f) {
        u8 al = (u8)cpu->r[AX];
        u8 old_al = al;
        u8 low_adjust = (u8)(((al & 0x0f) > 9) || (cpu->flags & FLAG_AF));
        u8 high_adjust = (opcode == 0x27 || opcode == 0x2f) ?
                         (u8)((old_al > 0x99) || (cpu->flags & FLAG_CF)) : low_adjust;
        if (opcode == 0x27 || opcode == 0x2f) {
            if (low_adjust) al = (u8)(opcode == 0x27 ? al + 6 : al - 6);
            if (high_adjust) al = (u8)(opcode == 0x27 ? al + 0x60 : al - 0x60);
            cpu->flags = (u16)((cpu->flags & ~(FLAG_CF | FLAG_AF)) |
                        (high_adjust ? FLAG_CF : 0) |
                        (low_adjust ? FLAG_AF : 0));
        } else {
            u8 ah = (u8)(cpu->r[AX] >> 8);
            if (low_adjust) {
                ah = (u8)(opcode == 0x37 ? ah + 1 : ah - 1);
                al = (u8)(opcode == 0x37 ? al - 6 : al + 6);
            }
            if (high_adjust) {
                ah = (u8)(opcode == 0x37 ? ah + 0x10 : ah - 0x10);
                al = (u8)(opcode == 0x37 ? al - 0x60 : al + 0x60);
            }
            cpu->r[AX] = (u16)(((u16)ah << 8) | al);
            cpu->flags = (u16)((cpu->flags & ~(FLAG_CF | FLAG_AF)) |
                        (high_adjust ? FLAG_CF : 0) |
                        (low_adjust ? FLAG_AF : 0));
            cpu->r[AX] = (u16)((cpu->r[AX] & 0xff00u) | (al & 0x0fu));
            return 1;
        }
        cpu->r[AX] = (u16)((cpu->r[AX] & 0xff00u) | al);
        set_szp(cpu, al, 1);
        return 1;
    }
    if (opcode == 0x06) { push(cpu, cpu->s[ES]); return 1; }
    if (opcode == 0x07) { cpu->s[ES] = pop(cpu); return 1; }
    if (opcode == 0x0e) { push(cpu, cpu->s[CS]); return 1; }
    if (opcode == 0x16) { push(cpu, cpu->s[SS]); return 1; }
    if (opcode == 0x17) { cpu->s[SS] = pop(cpu); return 1; }
    if (opcode == 0x1e) { push(cpu, cpu->s[DS]); return 1; }
    if (opcode == 0x1f) { cpu->s[DS] = pop(cpu); return 1; }
    if (opcode == 0x68) { push(cpu, fetch16(cpu)); return 1; }
    if (opcode == 0x6a) { push(cpu, (u16)(short)(signed char)fetch8(cpu)); return 1; }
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
    if (opcode >= 0x91 && opcode <= 0x97) {
        u16 value = cpu->r[AX];
        cpu->r[AX] = cpu->r[opcode - 0x90];
        cpu->r[opcode - 0x90] = value;
        return 1;
    }
    if (opcode >= 0x70 && opcode <= 0x7f) {
        signed char displacement = (signed char)fetch8(cpu);
        if (condition(cpu, opcode & 15)) cpu->ip = (u16)(cpu->ip + displacement);
        return 1;
    }
    if (opcode >= 0xe0 && opcode <= 0xe3) {
        signed char displacement = (signed char)fetch8(cpu);
        int take;
        if (opcode == 0xe3) take = cpu->r[CX] == 0;
        else {
            --cpu->r[CX];
            take = cpu->r[CX] != 0;
            if (opcode == 0xe0) take = take && !(cpu->flags & FLAG_ZF);
            else if (opcode == 0xe1) take = take && (cpu->flags & FLAG_ZF);
        }
        if (take) cpu->ip = (u16)(cpu->ip + displacement);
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
        u16 adjustment = opcode == 0xc2 ? fetch16(cpu) : 0;
        cpu->ip = pop(cpu);
        cpu->r[SP] = (u16)(cpu->r[SP] + adjustment);
        return 1;
    }
    if (opcode == 0x9a) {
        u16 offset = fetch16(cpu);
        u16 segment = fetch16(cpu);
        push(cpu, cpu->s[CS]);
        push(cpu, cpu->ip);
        cpu->s[CS] = segment;
        cpu->ip = offset;
        return 1;
    }
    if (opcode == 0xea) {
        cpu->ip = fetch16(cpu);
        cpu->s[CS] = fetch16(cpu);
        return 1;
    }
    if (opcode == 0xcb || opcode == 0xca) {
        u16 adjustment = opcode == 0xca ? fetch16(cpu) : 0;
        cpu->ip = pop(cpu);
        cpu->s[CS] = pop(cpu);
        cpu->r[SP] = (u16)(cpu->r[SP] + adjustment);
        return 1;
    }
    if (opcode == 0xcd) {
        dos_interrupt(cpu, fetch8(cpu));
        return !cpu->failed;
    }
    if (opcode == 0x8c || opcode == 0x8e || opcode == 0x8d || opcode == 0xc4 || opcode == 0xc5) {
        modrm = fetch8(cpu);
        rm = decode_operand(cpu, modrm, segment_override);
        operation = (modrm >> 3) & 7;
        if (opcode == 0x8d) {
            if (rm.is_register) return 0;
            cpu->r[operation] = rm.offset;
            return 1;
        }
        if (opcode == 0xc4 || opcode == 0xc5) {
            if (rm.is_register) return 0;
            cpu->r[operation] = mem_read16(rm.segment, rm.offset);
            cpu->s[opcode == 0xc4 ? ES : DS] = mem_read16(rm.segment, (u16)(rm.offset + 2));
            return 1;
        }
        if (operation > 3 || (opcode == 0x8e && operation == CS)) return 0;
        if (opcode == 0x8c) operand_write16(cpu, &rm, cpu->s[operation]);
        else if (operation != CS) cpu->s[operation] = operand_read16(cpu, &rm);
        return 1;
    }
    if ((opcode <= 0x3b && (opcode & 4) == 0 && (opcode & 7) <= 3) ||
        (opcode >= 0x88 && opcode <= 0x8b) ||
        opcode == 0x84 || opcode == 0x85 || opcode == 0x86 || opcode == 0x87) {
        modrm = fetch8(cpu);
        rm = decode_operand(cpu, modrm, segment_override);
        operation = (modrm >> 3) & 7;
        if (opcode >= 0x88 && opcode <= 0x8b) {
            struct operand regop = { 1, operation, 0, 0 };
            if (opcode == 0x88) operand_write8(cpu, &rm, operand_read8(cpu, &regop));
            else if (opcode == 0x8a) operand_write8(cpu, &regop, operand_read8(cpu, &rm));
            else if (opcode == 0x89) operand_write16(cpu, &rm, cpu->r[operation]);
            else cpu->r[operation] = operand_read16(cpu, &rm);
            return 1;
        }
        if (opcode == 0x84 || opcode == 0x85) {
            if (opcode & 1) (void)arithmetic(cpu, operand_read16(cpu, &rm), cpu->r[operation], 4, 0);
            else {
                struct operand regop = { 1, operation, 0, 0 };
                (void)arithmetic(cpu, operand_read8(cpu, &rm), operand_read8(cpu, &regop), 4, 1);
            }
            return 1;
        }
        if (opcode == 0x86 || opcode == 0x87) {
            if (opcode & 1) {
                source = cpu->r[operation];
                destination = operand_read16(cpu, &rm);
                operand_write16(cpu, &rm, source);
                cpu->r[operation] = destination;
            } else {
                struct operand regop = { 1, operation, 0, 0 };
                u8 byte = operand_read8(cpu, &regop);
                operand_write8(cpu, &regop, operand_read8(cpu, &rm));
                operand_write8(cpu, &rm, byte);
            }
            return 1;
        }
        if ((opcode & 2) != 0 && opcode <= 0x3b) {
            struct operand regop = { 1, operation, 0, 0 };
            int byte_operation = (opcode & 1) == 0;
            u8 alu_operation = (opcode >> 3) & 7;
            source = byte_operation ? operand_read8(cpu, &regop) : cpu->r[operation];
            destination = byte_operation ? operand_read8(cpu, &rm) : operand_read16(cpu, &rm);
            if (alu_operation == 7) {
                (void)arithmetic(cpu, source, destination, 7, byte_operation);
            } else if (opcode & 2) {
                u16 result = arithmetic(cpu, source, destination, alu_operation, byte_operation);
                if (byte_operation) operand_write8(cpu, &regop, (u8)result);
                else cpu->r[operation] = result;
            }
            return 1;
        }
        if (opcode <= 0x3b) {
            int byte_operation = (opcode & 1) == 0;
            u8 alu_operation = (opcode >> 3) & 7;
            source = byte_operation ? operand_read8(cpu, &(struct operand){ 1, operation, 0, 0 }) : cpu->r[operation];
            destination = byte_operation ? operand_read8(cpu, &rm) : operand_read16(cpu, &rm);
            if (alu_operation == 7) {
                (void)arithmetic(cpu, destination, source, 7, byte_operation);
            } else {
                u16 result = arithmetic(cpu, destination, source, alu_operation, byte_operation);
                if (byte_operation) operand_write8(cpu, &rm, (u8)result);
                else operand_write16(cpu, &rm, result);
            }
        } else {
            cpu->failed = 1;
            return 0;
        }
        return !cpu->failed;
    }
    if (opcode == 0x80 || opcode == 0x81 || opcode == 0x82 || opcode == 0x83) {
        modrm = fetch8(cpu);
        operation = (modrm >> 3) & 7;
        rm = decode_operand(cpu, modrm, segment_override);
        if (opcode == 0x80 || opcode == 0x82) {
            u8 immediate = fetch8(cpu);
            u8 value = operand_read8(cpu, &rm);
            u8 result = (u8)arithmetic(cpu, value, immediate, operation, 1);
            if (operation != 7) operand_write8(cpu, &rm, result);
        } else {
            u16 immediate = opcode == 0x83 ? (u16)(short)(signed char)fetch8(cpu) : fetch16(cpu);
            u16 result = arithmetic(cpu, operand_read16(cpu, &rm), immediate, operation, 0);
            if (operation != 7) operand_write16(cpu, &rm, result);
        }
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
    if (opcode == 0x80 || opcode == 0x81 || opcode == 0x82 || opcode == 0x83) return 0;
    if (opcode == 0xc0 || opcode == 0xc1 || opcode == 0xd0 || opcode == 0xd1 ||
        opcode == 0xd2 || opcode == 0xd3) {
        modrm = fetch8(cpu);
        operation = (modrm >> 3) & 7;
        rm = decode_operand(cpu, modrm, segment_override);
        if (opcode == 0xc0 || opcode == 0xd0 || opcode == 0xd2) {
            u8 count = opcode == 0xd0 ? 1 : opcode == 0xd2 ? (u8)cpu->r[CX] : fetch8(cpu);
            u8 value = operand_read8(cpu, &rm);
            operand_write8(cpu, &rm, (u8)shift_value(cpu, value, operation, count, 1));
        } else {
            u8 count = opcode == 0xd1 ? 1 : opcode == 0xd3 ? (u8)cpu->r[CX] : fetch8(cpu);
            u16 value = operand_read16(cpu, &rm);
            operand_write16(cpu, &rm, shift_value(cpu, value, operation, count, 0));
        }
        return !cpu->failed;
    }
    if (opcode == 0xfe || opcode == 0xff) {
        modrm = fetch8(cpu);
        operation = (modrm >> 3) & 7;
        rm = decode_operand(cpu, modrm, segment_override);
        if (opcode == 0xfe && operation <= 1) {
            u16 carry = (u16)(cpu->flags & FLAG_CF);
            u8 value = operand_read8(cpu, &rm);
            value = (u8)arithmetic(cpu, value, 1, operation == 0 ? 0 : 5, 1);
            cpu->flags = (u16)((cpu->flags & ~FLAG_CF) | carry);
            operand_write8(cpu, &rm, value);
            return 1;
        }
        if (opcode == 0xff && operation <= 1) {
            u16 carry = (u16)(cpu->flags & FLAG_CF);
            u16 value = operand_read16(cpu, &rm);
            value = arithmetic(cpu, value, 1, operation == 0 ? 0 : 5, 0);
            cpu->flags = (u16)((cpu->flags & ~FLAG_CF) | carry);
            operand_write16(cpu, &rm, value);
            return 1;
        }
        if (opcode == 0xff && operation == 2) {
            u16 target = operand_read16(cpu, &rm);
            push(cpu, cpu->ip);
            cpu->ip = target;
            return 1;
        }
        if (opcode == 0xff && operation == 4) {
            cpu->ip = operand_read16(cpu, &rm);
            return 1;
        }
        if (opcode == 0xff && operation == 6) {
            push(cpu, operand_read16(cpu, &rm));
            return 1;
        }
        return 0;
    }
    if (opcode == 0xf6 || opcode == 0xf7) {
        int byte_operation = opcode == 0xf6;
        u32 product;
        modrm = fetch8(cpu);
        operation = (modrm >> 3) & 7;
        rm = decode_operand(cpu, modrm, segment_override);
        source = byte_operation ? operand_read8(cpu, &rm) : operand_read16(cpu, &rm);
        if (operation == 0) {
            destination = byte_operation ? fetch8(cpu) : fetch16(cpu);
            (void)arithmetic(cpu, source, destination, 4, byte_operation);
        } else if (operation == 2) {
            if (byte_operation) operand_write8(cpu, &rm, (u8)~source);
            else operand_write16(cpu, &rm, (u16)~source);
        } else if (operation == 3) {
            u16 result = arithmetic(cpu, 0, source, 5, byte_operation);
            if (byte_operation) operand_write8(cpu, &rm, (u8)result);
            else operand_write16(cpu, &rm, result);
        } else if (operation == 4 && byte_operation) {
            product = (u8)cpu->r[AX] * (u8)source;
            cpu->r[AX] = (u16)product;
            cpu->flags = (u16)((cpu->flags & ~(FLAG_CF | FLAG_OF)) |
                        ((product & 0xff00u) ? FLAG_CF | FLAG_OF : 0));
        } else if (operation == 4) {
            product = (u32)cpu->r[AX] * source;
            cpu->r[AX] = (u16)product;
            cpu->r[DX] = (u16)(product >> 16);
            cpu->flags = (u16)((cpu->flags & ~(FLAG_CF | FLAG_OF)) |
                        (cpu->r[DX] ? FLAG_CF | FLAG_OF : 0));
        } else if (operation == 5 && byte_operation) {
            int signed_product = (signed char)cpu->r[AX] * (signed char)source;
            cpu->r[AX] = (u16)signed_product;
            cpu->flags = (u16)((cpu->flags & ~(FLAG_CF | FLAG_OF)) |
                        ((signed_product < -128 || signed_product > 127) ? FLAG_CF | FLAG_OF : 0));
        } else if (operation == 5) {
            int signed_product = (short)cpu->r[AX] * (short)source;
            cpu->r[AX] = (u16)signed_product;
            cpu->r[DX] = (u16)((u32)signed_product >> 16);
            cpu->flags = (u16)((cpu->flags & ~(FLAG_CF | FLAG_OF)) |
                        ((signed_product < -32768 || signed_product > 32767) ? FLAG_CF | FLAG_OF : 0));
        } else if (operation == 6 && byte_operation) {
            u16 dividend = cpu->r[AX];
            if (!source || dividend / source > 0xffu) cpu->failed = 1;
            else {
                cpu->r[AX] = (u16)((dividend / source) | ((dividend % source) << 8));
            }
        } else if (operation == 6) {
            u32 dividend = ((u32)cpu->r[DX] << 16) | cpu->r[AX];
            if (!source || dividend / source > 0xffffu) cpu->failed = 1;
            else {
                cpu->r[AX] = (u16)(dividend / source);
                cpu->r[DX] = (u16)(dividend % source);
            }
        } else if (operation == 7 && byte_operation) {
            int dividend = (short)cpu->r[AX];
            int divisor = (signed char)source;
            int quotient;
            if (!divisor) { cpu->failed = 1; return 0; }
            quotient = dividend / divisor;
            if (quotient < -128 || quotient > 127) cpu->failed = 1;
            else cpu->r[AX] = (u16)(((dividend % divisor) & 0xff) << 8 | (quotient & 0xff));
        } else if (operation == 7) {
            int dividend = (int)(((u32)cpu->r[DX] << 16) | cpu->r[AX]);
            int divisor = (short)source;
            int quotient;
            if (!divisor) { cpu->failed = 1; return 0; }
            if (dividend == (-2147483647 - 1) && divisor == -1) {
                cpu->failed = 1;
                return 0;
            }
            quotient = dividend / divisor;
            if (quotient < -32768 || quotient > 32767) cpu->failed = 1;
            else {
                cpu->r[AX] = (u16)quotient;
                cpu->r[DX] = (u16)(dividend % divisor);
            }
        } else return 0;
        return !cpu->failed;
    }
    if (opcode == 0xa8 || opcode == 0xa9) {
        if (opcode == 0xa8) {
            struct operand accumulator = { 1, 0, 0, 0 };
            (void)arithmetic(cpu, operand_read8(cpu, &accumulator), fetch8(cpu), 4, 1);
        } else (void)arithmetic(cpu, cpu->r[AX], fetch16(cpu), 4, 0);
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
    if (opcode == 0x98) {
        cpu->r[AX] = (u16)(short)(signed char)cpu->r[AX];
        return 1;
    }
    if (opcode == 0x99) {
        cpu->r[DX] = (cpu->r[AX] & 0x8000u) ? 0xffffu : 0;
        return 1;
    }
    if (opcode == 0xd4 || opcode == 0xd5) {
        u8 base = fetch8(cpu);
        if (!base) return 0;
        if (opcode == 0xd4) {
            u8 quotient = (u8)cpu->r[AX] / base;
            u8 remainder = (u8)cpu->r[AX] % base;
            cpu->r[AX] = (u16)(((u16)quotient << 8) | remainder);
        } else {
            u8 al = (u8)cpu->r[AX];
            u8 ah = (u8)(cpu->r[AX] >> 8);
            cpu->r[AX] = (u16)((u16)(al + ah * base) & 0xffu);
        }
        set_szp(cpu, (u8)cpu->r[AX], 1);
        return 1;
    }
    if (opcode <= 0x3d && ((opcode & 7) == 4 || (opcode & 7) == 5)) {
        int byte_operation = (opcode & 1) == 0;
        u16 immediate = byte_operation ? fetch8(cpu) : fetch16(cpu);
        struct operand accumulator = { 1, 0, 0, 0 };
        operation = (opcode >> 3) & 7;
        source = arithmetic(cpu, byte_operation ? operand_read8(cpu, &accumulator) : cpu->r[AX],
                            immediate, operation, byte_operation);
        if (operation != 7) {
            if (byte_operation) operand_write8(cpu, &accumulator, (u8)source);
            else cpu->r[AX] = source;
        }
        return !cpu->failed;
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
