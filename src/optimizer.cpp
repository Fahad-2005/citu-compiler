#include "../include/optimizer.h"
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
    val = stoi(op);
    return true;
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

// Pass 1: Evaluate constant math & remove +0, -0, *1, *0, /1
void IROptimizer::foldConstants(vector<TACInstr>& instrs) {
    for (TACInstr& ins : instrs) {
        int a = 0, b = 0;
        bool aConst = isIntLiteral(ins.arg1, a);
        bool bConst = isIntLiteral(ins.arg2, b);

        if (ins.op == IR_NEG && aConst) {
            ins = TACInstr(IR_ASSIGN, ins.result, to_string(-a));
            continue;
        }

        if (aConst && bConst) {
            if (ins.op == IR_ADD)      { ins = TACInstr(IR_ASSIGN, ins.result, to_string(a + b)); continue; }
            if (ins.op == IR_SUB)      { ins = TACInstr(IR_ASSIGN, ins.result, to_string(a - b)); continue; }
            if (ins.op == IR_MUL)      { ins = TACInstr(IR_ASSIGN, ins.result, to_string(a * b)); continue; }
            if (ins.op == IR_DIV && b != 0) { ins = TACInstr(IR_ASSIGN, ins.result, to_string(a / b)); continue; }
            if (ins.op == IR_LT)       { ins = TACInstr(IR_ASSIGN, ins.result, a < b ? "1" : "0"); continue; }
            if (ins.op == IR_LTE)      { ins = TACInstr(IR_ASSIGN, ins.result, a <= b ? "1" : "0"); continue; }
            if (ins.op == IR_GT)       { ins = TACInstr(IR_ASSIGN, ins.result, a > b ? "1" : "0"); continue; }
            if (ins.op == IR_GTE)      { ins = TACInstr(IR_ASSIGN, ins.result, a >= b ? "1" : "0"); continue; }
            if (ins.op == IR_EQ)       { ins = TACInstr(IR_ASSIGN, ins.result, a == b ? "1" : "0"); continue; }
            if (ins.op == IR_NEQ)      { ins = TACInstr(IR_ASSIGN, ins.result, a != b ? "1" : "0"); continue; }
        }

        // Algebraic simplifications
        if (ins.op == IR_ADD && bConst && b == 0) ins = TACInstr(IR_ASSIGN, ins.result, ins.arg1);
        else if (ins.op == IR_ADD && aConst && a == 0) ins = TACInstr(IR_ASSIGN, ins.result, ins.arg2);
        else if (ins.op == IR_SUB && bConst && b == 0) ins = TACInstr(IR_ASSIGN, ins.result, ins.arg1);
        else if (ins.op == IR_MUL && ((aConst && a == 0) || (bConst && b == 0))) ins = TACInstr(IR_ASSIGN, ins.result, "0");
        else if (ins.op == IR_MUL && bConst && b == 1) ins = TACInstr(IR_ASSIGN, ins.result, ins.arg1);
        else if (ins.op == IR_MUL && aConst && a == 1) ins = TACInstr(IR_ASSIGN, ins.result, ins.arg2);
        else if (ins.op == IR_DIV && bConst && b == 1) ins = TACInstr(IR_ASSIGN, ins.result, ins.arg1);
    }
}

// Pass 2: Replace copied variables within straight-line blocks
void IROptimizer::propagateCopies(vector<TACInstr>& instrs) {
    unordered_map<string, string> copies;

    for (TACInstr& ins : instrs) {
        // Reset at labels or jumps so loop/branch values stay safe
        if (ins.op == IR_LABEL || ins.op == IR_GOTO || ins.op == IR_IF_FALSE ||
            ins.op == IR_FUNC_BEGIN || ins.op == IR_FUNC_END || ins.op == IR_RETURN) {
            copies.clear();
            continue;
        }

        if (copies.count(ins.arg1)) ins.arg1 = copies[ins.arg1];
        if (copies.count(ins.arg2)) ins.arg2 = copies[ins.arg2];

        // Remove stale entries when a variable is overwritten
        if (!ins.result.empty() && ins.op != IR_ARRAY_STORE) {
            copies.erase(ins.result);
            for (auto it = copies.begin(); it != copies.end(); ) {
                if (it->second == ins.result) it = copies.erase(it);
                else ++it;
            }
        }

        if (ins.op == IR_ASSIGN && ins.result != ins.arg1) {
            copies[ins.result] = ins.arg1;
        }
    }
}

// Pass 3: Merge "t1 = a + b; x = t1" into "x = a + b" & drop "x = x"
void IROptimizer::foldAdjacentTemps(vector<TACInstr>& instrs) {
    unordered_map<string, int> uses = countTempUses(instrs);
    vector<TACInstr> out;

    for (size_t i = 0; i < instrs.size(); i++) {
        // Skip redundant self-assignment (x = x)
        if (instrs[i].op == IR_ASSIGN && instrs[i].result == instrs[i].arg1) {
            continue;
        }

        // Merge single-use temp followed immediately by assignment
        if (i + 1 < instrs.size() &&
            isTemp(instrs[i].result) &&
            uses[instrs[i].result] == 1 &&
            instrs[i + 1].op == IR_ASSIGN &&
            instrs[i + 1].arg1 == instrs[i].result &&
            instrs[i].op != IR_ARRAY_STORE) {

            TACInstr merged = instrs[i];
            merged.result = instrs[i + 1].result;
            out.push_back(merged);
            i++; // Skip the second instruction
            continue;
        }

        out.push_back(instrs[i]);
    }

    instrs = out;
}

IRModule IROptimizer::optimize(const IRModule& input) const {
    vector<TACInstr> instrs = input.getInstructions();

    foldConstants(instrs);
    propagateCopies(instrs);
    foldAdjacentTemps(instrs);

    IRModule result;
    for (const TACInstr& ins : instrs) {
        result.emit(ins);
    }
    return result;
}