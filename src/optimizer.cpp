#include "../include/optimizer.h"
#include <cctype>

using namespace std;

bool IROptimizer::isIntLiteral(const string& op, int& val) {
    if (op.empty()) return false;
    size_t i = (op[0] == '-' || op[0] == '+') ? 1 : 0;
    if (i == op.size()) return false;
    for (; i < op.size(); i++) {
        if (!isdigit(static_cast<unsigned char>(op[i]))) return false;
    }
    try {
        val = stoi(op);
        return true;
    } catch (...) {
        return false;
    }
}

// Optimizer 1 (Day 1): Constant Folding, Algebraic Identities & Strength Reduction
void IROptimizer::foldConstantsAndAlgebra(vector<TACInstr>& instrs) {
    for (TACInstr& ins : instrs) {
        int a = 0, b = 0;
        bool aConst = isIntLiteral(ins.arg1, a);
        bool bConst = isIntLiteral(ins.arg2, b);

        // 1. Unary constant folding: t0 = -5
        if (ins.op == IR_NEG && aConst) {
            ins = TACInstr(IR_ASSIGN, ins.result, to_string(-a));
            continue;
        }

        // 2. Binary constant folding: t0 = 2 + 3 -> t0 = 5
        if (aConst && bConst) {
            if (ins.op == IR_ADD)           { ins = TACInstr(IR_ASSIGN, ins.result, to_string(a + b)); continue; }
            if (ins.op == IR_SUB)           { ins = TACInstr(IR_ASSIGN, ins.result, to_string(a - b)); continue; }
            if (ins.op == IR_MUL)           { ins = TACInstr(IR_ASSIGN, ins.result, to_string(a * b)); continue; }
            if (ins.op == IR_DIV && b != 0) { ins = TACInstr(IR_ASSIGN, ins.result, to_string(a / b)); continue; }
            if (ins.op == IR_LT)            { ins = TACInstr(IR_ASSIGN, ins.result, a < b  ? "1" : "0"); continue; }
            if (ins.op == IR_LTE)           { ins = TACInstr(IR_ASSIGN, ins.result, a <= b ? "1" : "0"); continue; }
            if (ins.op == IR_GT)            { ins = TACInstr(IR_ASSIGN, ins.result, a > b  ? "1" : "0"); continue; }
            if (ins.op == IR_GTE)           { ins = TACInstr(IR_ASSIGN, ins.result, a >= b ? "1" : "0"); continue; }
            if (ins.op == IR_EQ)            { ins = TACInstr(IR_ASSIGN, ins.result, a == b ? "1" : "0"); continue; }
            if (ins.op == IR_NEQ)           { ins = TACInstr(IR_ASSIGN, ins.result, a != b ? "1" : "0"); continue; }
        }

        // 3. Algebraic simplification (+0, -0, *1, *0, /1)
        if (ins.op == IR_ADD && bConst && b == 0) { ins = TACInstr(IR_ASSIGN, ins.result, ins.arg1); continue; }
        if (ins.op == IR_ADD && aConst && a == 0) { ins = TACInstr(IR_ASSIGN, ins.result, ins.arg2); continue; }
        if (ins.op == IR_SUB && bConst && b == 0) { ins = TACInstr(IR_ASSIGN, ins.result, ins.arg1); continue; }
        if (ins.op == IR_MUL && ((aConst && a == 0) || (bConst && b == 0))) {
            ins = TACInstr(IR_ASSIGN, ins.result, "0");
            continue;
        }
        if (ins.op == IR_MUL && bConst && b == 1) { ins = TACInstr(IR_ASSIGN, ins.result, ins.arg1); continue; }
        if (ins.op == IR_MUL && aConst && a == 1) { ins = TACInstr(IR_ASSIGN, ins.result, ins.arg2); continue; }
        if (ins.op == IR_DIV && bConst && b == 1) { ins = TACInstr(IR_ASSIGN, ins.result, ins.arg1); continue; }

        // 4. Strength reduction: x * 2 -> x + x
        if (ins.op == IR_MUL && bConst && b == 2) {
            ins = TACInstr(IR_ADD, ins.result, ins.arg1, ins.arg1);
        } else if (ins.op == IR_MUL && aConst && a == 2) {
            ins = TACInstr(IR_ADD, ins.result, ins.arg2, ins.arg2);
        }
    }
}

// Optimizer 1: Local basic-block optimizations
IRModule IROptimizer::optimize1(const IRModule& input) const {
    vector<TACInstr> instrs = input.getInstructions();
    foldConstantsAndAlgebra(instrs);

    IRModule out;
    for (const TACInstr& ins : instrs) out.emit(ins);
    return out;
}

// Optimizer 2: Control-flow & dead-code optimizations (added on Days 3-4)
IRModule IROptimizer::optimize2(const IRModule& opt1Input) const {
    return opt1Input;
}

// Combined pipeline helper
IRModule IROptimizer::optimize(const IRModule& input) const {
    IRModule afterOpt1 = optimize1(input);
    return optimize2(afterOpt1);
}