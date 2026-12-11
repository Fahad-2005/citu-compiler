#ifndef CODEGEN_H
#define CODEGEN_H

#include "ast.h"
#include "ir.h"
#include <string>
#include <vector>

using namespace std;

class CodeGenerator {
private:
    vector<string> asmLines;

    static bool isIntLiteral(const string& op, int& val);
    static bool isPowerOfTwo(int val, int& shift);
    void emit(const string& line);
    void generateFunction(const vector<TACInstr>& funcInstrs);

public:
    void generate(ASTNode* root, const IRModule& ir);
    bool writeAsmToFile(const string& outputPath) const;
};

#endif // CODEGEN_H
