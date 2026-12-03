#include "cpu_common.h"

/* 每个阶段通过 CPU 结构体中的暂存值传递数据。 */

void fetch(CPU *cpu)
{
    uint64_t byte0 = read_mem(cpu, cpu->pc, 1);
    if (cpu->stat != AOK) return;
    cpu->icode = (int)(byte0 >> 4);
    cpu->ifun = (int)(byte0 & 15);
    cpu->rA = RNONE;
    cpu->rB = RNONE;
    cpu->valC = 0;

    switch (cpu->icode) {
    case I_HALT:
        /* halt 不需要后续阶段，PC 停在 halt 指令上。 */
        cpu->valP = cpu->pc + 1;
        cpu->stat = HLT;
        return;
    case I_NOP:
    case I_RET:
        cpu->valP = cpu->pc + 1;
        return;
    case I_RRMOVQ:
        if (cpu->ifun > 6) {
            cpu->stat = INS;
            return;
        }
        break;
    case I_ALU:
        if (cpu->ifun > 3) {
            cpu->stat = INS;
            return;
        }
        break;
    case I_PUSHQ:
    case I_POPQ:
        break;
    case I_IRMOVQ:
    case I_RMMOVQ:
    case I_MRMOVQ:
        if (cpu->ifun != 0) {
            cpu->stat = INS;
            return;
        }
        break;
    case I_JMP:
        if (cpu->ifun > 6) {
            cpu->stat = INS;
            return;
        }
        break;
    case I_CALL:
        if (cpu->ifun != 0) {
            cpu->stat = INS;
            return;
        }
        break;
    default:
        /* 非法操作码（例如 0xFF）。 */
        cpu->stat = INS;
        return;
    }

    if (cpu->icode == I_IRMOVQ || cpu->icode == I_RMMOVQ ||
        cpu->icode == I_MRMOVQ) {
        uint64_t regbyte = read_mem(cpu, cpu->pc + 1, 1);
        if (cpu->stat != AOK) return;
        cpu->rA = (int)(regbyte >> 4);
        cpu->rB = (int)(regbyte & 15);
        cpu->valC = read_mem(cpu, cpu->pc + 2, 8);
        if (cpu->stat != AOK) return;
        cpu->valP = cpu->pc + 10;
        return;
    }

    if (cpu->icode == I_JMP || cpu->icode == I_CALL) {
        cpu->valC = read_mem(cpu, cpu->pc + 1, 8);
        if (cpu->stat != AOK) return;
        cpu->valP = cpu->pc + 9;
        return;
    }

    {
        uint64_t regbyte = read_mem(cpu, cpu->pc + 1, 1);
        if (cpu->stat != AOK) return;
        cpu->rA = (int)(regbyte >> 4);
        cpu->rB = (int)(regbyte & 15);
        cpu->valP = cpu->pc + 2;
    }
}

void decode(CPU *cpu)
{
    int srcA = RNONE, srcB = RNONE;

    switch (cpu->icode) {
    case I_RRMOVQ:
        srcA = cpu->rA;
        break;
    case I_IRMOVQ:
        break;
    case I_RMMOVQ:
        srcA = cpu->rA;
        srcB = cpu->rB;
        break;
    case I_MRMOVQ:
        srcB = cpu->rB;
        break;
    case I_ALU:
        srcA = cpu->rA;
        srcB = cpu->rB;
        break;
    case I_PUSHQ:
        srcA = cpu->rA;
        srcB = RSP;
        break;
    case I_POPQ:
        srcA = RSP;
        srcB = RSP;
        break;
    case I_RET:
        srcA = RSP;
        srcB = RSP;
        break;
    case I_CALL:
        srcB = RSP;
        break;
    default:
        break;
    }

    cpu->valA = (srcA == RNONE) ? 0 : cpu->reg[srcA];
    cpu->valB = (srcB == RNONE) ? 0 : cpu->reg[srcB];
}

void execute(CPU *cpu)
{
    uint64_t aluA = 0, aluB = 0, result;
    int is_alu = 0;

    cpu->valE = 0;
    cpu->cnd = 0;

    switch (cpu->icode) {
    case I_RRMOVQ:
        if (cpu->ifun != 0)
            cpu->cnd = check_cond(cpu, cpu->ifun);
        cpu->valE = cpu->valA;
        return;
    case I_IRMOVQ:
        cpu->valE = cpu->valC;
        return;
    case I_RMMOVQ:
    case I_MRMOVQ:
        aluA = cpu->valC;
        aluB = cpu->valB;
        break;
    case I_ALU:
        aluA = cpu->valA;
        aluB = cpu->valB;
        is_alu = 1;
        break;
    case I_JMP:
        cpu->cnd = check_cond(cpu, cpu->ifun);
        return;
    case I_CALL:
    case I_PUSHQ:
        aluA = (uint64_t)-8;
        aluB = cpu->valB;
        break;
    case I_RET:
    case I_POPQ:
        aluA = 8;
        aluB = cpu->valB;
        break;
    default:
        return;
    }

    if (is_alu) {
        switch (cpu->ifun) {
        case 0: /* addq */
            result = aluB + aluA;
            cpu->of = (int)(((aluB ^ result) & (aluA ^ result)) >> 63);
            break;
        case 1: /* subq */
            result = aluB - aluA;
            cpu->of = (int)(((aluB ^ aluA) & (aluB ^ result)) >> 63);
            break;
        case 2: /* andq */
            result = aluB & aluA;
            cpu->of = 0;
            break;
        default: /* xorq */
            result = aluB ^ aluA;
            cpu->of = 0;
            break;
        }
        cpu->valE = result;
        cpu->zf = (result == 0);
        cpu->sf = (int)(result >> 63);
        return;
    }

    cpu->valE = aluB + aluA;
}

void memory_stage(CPU *cpu)
{
    cpu->valM = 0;

    switch (cpu->icode) {
    case I_RMMOVQ:
        write_mem(cpu, cpu->valE, 8, cpu->valA);
        break;
    case I_MRMOVQ:
        cpu->valM = read_mem(cpu, cpu->valE, 8);
        break;
    case I_PUSHQ:
        write_mem(cpu, cpu->valE, 8, cpu->valA);
        break;
    case I_CALL:
        write_mem(cpu, cpu->valE, 8, cpu->valP);
        break;
    case I_POPQ:
    case I_RET:
        cpu->valM = read_mem(cpu, cpu->valA, 8);
        break;
    default:
        break;
    }
}

void write_back(CPU *cpu)
{
    int dstE = RNONE, dstM = RNONE;

    switch (cpu->icode) {
    case I_RRMOVQ:
        if (cpu->ifun == 0 || cpu->cnd)
            dstE = cpu->rB;
        break;
    case I_IRMOVQ:
    case I_ALU:
        dstE = cpu->rB;
        break;
    case I_MRMOVQ:
        dstM = cpu->rA;
        break;
    case I_PUSHQ:
    case I_CALL:
    case I_RET:
        dstE = RSP;
        break;
    case I_POPQ:
        dstE = RSP;
        dstM = cpu->rA;
        break;
    default:
        break;
    }

    if (dstE != RNONE)
        cpu->reg[dstE] = cpu->valE;
    if (dstM != RNONE)
        cpu->reg[dstM] = cpu->valM;
}

void update_pc(CPU *cpu)
{
    switch (cpu->icode) {
    case I_CALL:
        cpu->pc = cpu->valC;
        break;
    case I_JMP:
        cpu->pc = cpu->cnd ? cpu->valC : cpu->valP;
        break;
    case I_RET:
        cpu->pc = cpu->valM;
        break;
    default:
        cpu->pc = cpu->valP;
        break;
    }
}
