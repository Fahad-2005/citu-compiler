#ifndef OPTIMIZER_H
#define OPTIMIZER_H

#include "ir.h"
#include <string>
#include <unordered_map>
#include <vector>

using namespace std;

class IROptimizer {
private:
    static bool isTemp(const string& op);
    static bool isIntLiteral(const string& op, int& val);
    static unordered_map<string, int> countTempUses(const vector<TACInstr>& instrs);

    static void foldConstants(vector<TACInstr>& instrs);
    static void propagateCopies(vector<TACInstr>& instrs);
    static void foldAdjacentTemps(vector<TACInstr>& instrs);

public:
    IRModule optimize(const IRModule& input) const;
};

#endif 