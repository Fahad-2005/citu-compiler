#ifndef OPTIMIZER_H
#define OPTIMIZER_H

#include "ir.h"
#include <string>
#include <unordered_map>
#include <vector>

using namespace std;

class IROptimizer {
private:
    struct AvailExpr {
        TACOp op;
        string arg1;
        string arg2;
        string holder;
    };

    static bool isTemp(const string& op);
    static bool isIntLiteral(const string& op, int& val);
    static bool isBlockBoundary(const TACInstr& ins);
    static unordered_map<string, int> countTempUses(const vector<TACInstr>& instrs);

    // Optimizer 1 passes
    static void foldConstantsAndAlgebra(vector<TACInstr>& instrs);
    static void propagateCopiesAndCSE(vector<TACInstr>& instrs);
    static void foldSingleUseTemps(vector<TACInstr>& instrs);

public:
    IRModule optimize1(const IRModule& input) const;
    IRModule optimize2(const IRModule& opt1Input) const;
    IRModule optimize(const IRModule& input) const;
};

#endif // OPTIMIZER_H