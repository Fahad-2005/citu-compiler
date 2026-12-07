#include "../include/optimizer.h"
#include <algorithm>
#include <cctype>

using namespace std;

bool IROptimizer::isTemp(const string& op) {
    return op.size() >= 2 && op[0] == 't' && isdigit(static_cast<unsigned char>(op[1]));
}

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

bool IROptimizer::isBlockBoundary(const TACInstr& ins) {
    return ins.op == IR_LABEL || ins.op == IR_GOTO || ins.op == IR_IF_FALSE ||
           ins.op == IR_FUNC_BEGIN || ins.op == IR_FUNC_END || ins.op == IR_RETURN;
}

unordered_map<string, int> IROptimizer::countTempUses(const vector<TACInstr>& instrs) {
    unordered_map<string, int> uses;
    for (const TACInstr& ins : instrs) {
        if (isTemp(ins.arg1)) uses[ins.arg1]++;
        if (isTemp(ins.arg2)) uses[ins.arg2]++;
        if (ins.op == IR_ARRAY_STORE && isTemp(ins.result)) uses[ins.result]++;
    }
    return uses;
}

// Pass 1: Constant Folding, Algebraic Identities & Strength Reduction
void IROptimizer::foldConstantsAndAlgebra(vector<TACInstr>& instrs) {
    for (TACInstr& ins : instrs) {
        int a = 0, b = 0;
        bool aConst = isIntLiteral(ins.arg1, a);
        bool bConst = isIntLiteral(ins.arg2, b);

        if (ins.op == IR_NEG && aConst) {
            ins = TACInstr(IR_ASSIGN, ins.result, to_string(-a));
            continue;
        }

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

        // Algebraic identities (+0, -0, *1, *0, /1)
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

        // Strength reduction: x * 2 -> x + x
        if (ins.op == IR_MUL && bConst && b == 2) {
            ins = TACInstr(IR_ADD, ins.result, ins.arg1, ins.arg1);
        } else if (ins.op == IR_MUL && aConst && a == 2) {
            ins = TACInstr(IR_ADD, ins.result, ins.arg2, ins.arg2);
        }
    }
}

// Pass 2: Local Copy Propagation & Common Subexpression Elimination (CSE)
void IROptimizer::propagateCopiesAndCSE(vector<TACInstr>& instrs) {
    unordered_map<string, string> copies;
    vector<AvailExpr> exprs;

    auto invalidateVar = [&](const string& var) {
        if (var.empty()) return;
        copies.erase(var);
        for (auto it = copies.begin(); it != copies.end(); ) {
            if (it->second == var) it = copies.erase(it);
            else ++it;
        }
        exprs.erase(
            remove_if(exprs.begin(), exprs.end(), [&](const AvailExpr& e) {
                return e.holder == var || e.arg1 == var || e.arg2 == var;
            }),
            exprs.end()
        );
    };

    for (TACInstr& ins : instrs) {
        if (isBlockBoundary(ins)) {
            copies.clear();
            exprs.clear();
            continue;
        }

        // Substitute copied operands
        if (copies.count(ins.arg1)) ins.arg1 = copies[ins.arg1];
        if (copies.count(ins.arg2)) ins.arg2 = copies[ins.arg2];

        // Check for Common Subexpression (binary arithmetic/relational ops)
        bool isBinaryExpr = (ins.op >= IR_ADD && ins.op <= IR_NEQ);
        string a1 = ins.arg1, a2 = ins.arg2;
        if (ins.op == IR_ADD || ins.op == IR_MUL || ins.op == IR_EQ || ins.op == IR_NEQ) {
            if (a1 > a2) swap(a1, a2); // Commutative normalization (a + b == b + a)
        }

        bool reusedCSE = false;
        if (isBinaryExpr) {
            for (const AvailExpr& e : exprs) {
                if (e.op == ins.op && e.arg1 == a1 && e.arg2 == a2) {
                    ins = TACInstr(IR_ASSIGN, ins.result, e.holder);
                    reusedCSE = true;
                    break;
                }
            }
        }

        // Invalidate stale mappings when a destination variable is written
        if (!ins.result.empty() && ins.op != IR_ARRAY_STORE && ins.op != IR_PARAM) {
            invalidateVar(ins.result);
        }

        // Record new copy or available expression
        if (ins.op == IR_ASSIGN && ins.result != ins.arg1) {
            copies[ins.result] = ins.arg1;
        } else if (isBinaryExpr && !reusedCSE && ins.result != a1 && ins.result != a2) {
            exprs.push_back({ins.op, a1, a2, ins.result});
        }
    }
}

// Pass 3: Merge "t1 = a + b; x = t1" -> "x = a + b" and drop "x = x"
void IROptimizer::foldSingleUseTemps(vector<TACInstr>& instrs) {
    unordered_map<string, int> uses = countTempUses(instrs);
    vector<TACInstr> out;

    for (size_t i = 0; i < instrs.size(); i++) {
        if (instrs[i].op == IR_ASSIGN && instrs[i].result == instrs[i].arg1) {
            continue;
        }

        if (i + 1 < instrs.size() &&
            isTemp(instrs[i].result) &&
            uses[instrs[i].result] == 1 &&
            instrs[i + 1].op == IR_ASSIGN &&
            instrs[i + 1].arg1 == instrs[i].result &&
            instrs[i].op != IR_ARRAY_STORE) {

            TACInstr merged = instrs[i];
            merged.result = instrs[i + 1].result;
            out.push_back(merged);
            i++;
            continue;
        }

        out.push_back(instrs[i]);
    }

    instrs = out;
}

// Optimizer 1: Local basic-block optimizations
IRModule IROptimizer::optimize1(const IRModule& input) const {
    vector<TACInstr> instrs = input.getInstructions();

    foldConstantsAndAlgebra(instrs);
    propagateCopiesAndCSE(instrs);
    foldSingleUseTemps(instrs);
    foldConstantsAndAlgebra(instrs); // Fold any constants exposed by copy propagation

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