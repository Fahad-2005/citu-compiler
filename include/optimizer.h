#ifndef OPTIMIZER_H
#define OPTIMIZER_H

#include "ir.h"
#include <string>
#include <vector>

using namespace std;

class IROptimizer {
private:
    static bool isIntLiteral(const string& op, int& val);
    static void foldConstantsAndAlgebra(vector<TACInstr>& instrs);

public:
    IRModule optimize1(const IRModule& input) const;
    IRModule optimize2(const IRModule& opt1Input) const;
    IRModule optimize(const IRModule& input) const;
};

#endif // OPTIMIZER_H