#ifndef CODEGEN_H
#define CODEGEN_H

#include "ast.h"
#include "ir.h"
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

using namespace std;

class CodeGenerator {
private:
    vector<string> asmLines;
    unordered_map<string, int> varOffsets;      // var/temp -> EBP offset (+8, -4, ...)
    unordered_set<string> pointerParams;        // array params passed by address
    vector<string> pendingParams;               // buffered args for right-to-left push
    int localBytes;
    string currentFunc;

    static bool isIntLiteral(const string& op, int& val);
    static int getTypeBytes(const string& typeStr);

    void collectLocals(const ASTNode* node);
    void setupFunctionFrame(const ASTNode* funcNode, const vector<TACInstr>& instrs, size_t startIdx);
    string formatOperand(const string& op) const;
    void loadArrayAddress(const string& baseName, const string& byteOffsetOp);
    void emitFusedBranch(TACOp cmpOp, const string& lhs, const string& rhs, const string& falseLabel);

public:
    CodeGenerator();

    void generate(const ASTNode* astRoot, const IRModule& optIR);
    bool writeAsmToFile(const string& outputPath) const;
};

#endif 