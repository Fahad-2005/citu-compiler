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

// ============================================================================
// OPTIMIZER 1: Local Basic-Block Passes
// ============================================================================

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

        if (copies.count(ins.arg1)) ins.arg1 = copies[ins.arg1];
        if (copies.count(ins.arg2)) ins.arg2 = copies[ins.arg2];

        bool isBinaryExpr = (ins.op >= IR_ADD && ins.op <= IR_NEQ);
        string a1 = ins.arg1, a2 = ins.arg2;
        if (ins.op == IR_ADD || ins.op == IR_MUL || ins.op == IR_EQ || ins.op == IR_NEQ) {
            if (a1 > a2) swap(a1, a2);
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

        if (!ins.result.empty() && ins.op != IR_ARRAY_STORE && ins.op != IR_PARAM) {
            invalidateVar(ins.result);
        }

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

// ============================================================================
// OPTIMIZER 2: Control-Flow & Dead-Code Elimination Passes
// ============================================================================

// Pass 4: Constant Branch Folding, Fallthrough Jump Removal & Unused Label Cleanup
void IROptimizer::foldConstantBranchesAndJumps(vector<TACInstr>& instrs) {
    // Step 1: Fold constant conditions in ifFalse
    vector<TACInstr> folded;
    for (const TACInstr& ins : instrs) {
        int cond = 0;
        if (ins.op == IR_IF_FALSE && isIntLiteral(ins.arg1, cond)) {
            if (cond != 0) {
                continue; // Condition always true -> never jump
            } else {
                folded.emplace_back(IR_GOTO, ins.result); // Condition always false -> always jump
                continue;
            }
        }
        folded.push_back(ins);
    }

    // Step 2: Remove jumps targeting the very next instruction (goto L0; L0:)
    vector<TACInstr> noFallthrough;
    for (size_t i = 0; i < folded.size(); i++) {
        if ((folded[i].op == IR_GOTO || folded[i].op == IR_IF_FALSE) &&
            i + 1 < folded.size() &&
            folded[i + 1].op == IR_LABEL &&
            folded[i + 1].result == folded[i].result) {
            continue;
        }
        noFallthrough.push_back(folded[i]);
    }

    // Step 3: Remove labels that are no longer referenced by any jump
    unordered_set<string> usedLabels;
    for (const TACInstr& ins : noFallthrough) {
        if (ins.op == IR_GOTO || ins.op == IR_IF_FALSE) {
            usedLabels.insert(ins.result);
        }
    }

    vector<TACInstr> cleaned;
    for (const TACInstr& ins : noFallthrough) {
        if (ins.op == IR_LABEL && !usedLabels.count(ins.result)) {
            continue;
        }
        cleaned.push_back(ins);
    }

    instrs = cleaned;
}

// Pass 5: Delete unreachable instructions after 'goto' or 'return' until next label
void IROptimizer::removeUnreachableCode(vector<TACInstr>& instrs) {
    vector<TACInstr> out;
    bool unreachable = false;

    for (const TACInstr& ins : instrs) {
        if (ins.op == IR_LABEL || ins.op == IR_FUNC_BEGIN || ins.op == IR_FUNC_END) {
            unreachable = false;
        }
        if (!unreachable) {
            out.push_back(ins);
        }
        if (ins.op == IR_GOTO || ins.op == IR_RETURN) {
            unreachable = true;
        }
    }

    instrs = out;
}

unordered_set<string> IROptimizer::findCrossBlockTemps(const vector<vector<TACInstr>>& blocks) {
    unordered_map<string, int> defBlock;
    unordered_set<string> crossBlock;

    for (size_t b = 0; b < blocks.size(); b++) {
        int bi = static_cast<int>(b);
        for (const TACInstr& ins : blocks[b]) {
            if (isTemp(ins.result) && ins.op != IR_ARRAY_STORE) {
                if (defBlock.count(ins.result) && defBlock[ins.result] != bi) {
                    crossBlock.insert(ins.result);
                }
                defBlock[ins.result] = bi;
            }
        }
    }

    for (size_t b = 0; b < blocks.size(); b++) {
        int bi = static_cast<int>(b);
        for (const TACInstr& ins : blocks[b]) {
            if (isTemp(ins.arg1) && defBlock.count(ins.arg1) && defBlock[ins.arg1] != bi) {
                crossBlock.insert(ins.arg1);
            }
            if (isTemp(ins.arg2) && defBlock.count(ins.arg2) && defBlock[ins.arg2] != bi) {
                crossBlock.insert(ins.arg2);
            }
        }
    }

    return crossBlock;
}

// Pass 6: Backward Liveness Dead-Code Elimination (removes unused temp writes)
void IROptimizer::eliminateDeadTemps(vector<TACInstr>& instrs) {
    vector<vector<TACInstr>> blocks;
    vector<TACInstr> cur;

    for (const TACInstr& ins : instrs) {
        if ((ins.op == IR_LABEL || ins.op == IR_FUNC_BEGIN || ins.op == IR_FUNC_END) && !cur.empty()) {
            blocks.push_back(cur);
            cur.clear();
        }
        cur.push_back(ins);
        if (ins.op == IR_GOTO || ins.op == IR_IF_FALSE || ins.op == IR_RETURN || ins.op == IR_FUNC_END) {
            blocks.push_back(cur);
            cur.clear();
        }
    }
    if (!cur.empty()) blocks.push_back(cur);

    unordered_set<string> crossBlock = findCrossBlockTemps(blocks);
    vector<TACInstr> out;

    for (const vector<TACInstr>& blk : blocks) {
        unordered_set<string> live;
        vector<TACInstr> kept;

        for (int i = static_cast<int>(blk.size()) - 1; i >= 0; i--) {
            const TACInstr& ins = blk[i];
            bool writesTemp = isTemp(ins.result) && ins.op != IR_ARRAY_STORE && ins.op != IR_CALL;

            if (writesTemp && !live.count(ins.result) && !crossBlock.count(ins.result)) {
                continue;
            }

            if (writesTemp) live.erase(ins.result);
            if (isTemp(ins.arg1)) live.insert(ins.arg1);
            if (isTemp(ins.arg2)) live.insert(ins.arg2);
            if (ins.op == IR_ARRAY_STORE && isTemp(ins.result)) live.insert(ins.result);

            kept.push_back(ins);
        }

        for (int i = static_cast<int>(kept.size()) - 1; i >= 0; i--) {
            out.push_back(kept[i]);
        }
    }

    instrs = out;
}

// ============================================================================
// PUBLIC PIPELINE ENTRY POINTS
// ============================================================================

IRModule IROptimizer::optimize1(const IRModule& input) const {
    vector<TACInstr> instrs = input.getInstructions();

    foldConstantsAndAlgebra(instrs);
    propagateCopiesAndCSE(instrs);
    foldSingleUseTemps(instrs);
    foldConstantsAndAlgebra(instrs);

    IRModule out;
    for (const TACInstr& ins : instrs) out.emit(ins);
    return out;
}

IRModule IROptimizer::optimize2(const IRModule& opt1Input) const {
    vector<TACInstr> instrs = opt1Input.getInstructions();

    removeUnreachableCode(instrs);
    foldConstantBranchesAndJumps(instrs);
    removeUnreachableCode(instrs);
    eliminateDeadTemps(instrs);
    foldConstantBranchesAndJumps(instrs);

    IRModule out;
    for (const TACInstr& ins : instrs) out.emit(ins);
    return out;
}

IRModule IROptimizer::optimize(const IRModule& input) const {
    IRModule afterOpt1 = optimize1(input);
    return optimize2(afterOpt1);
}
