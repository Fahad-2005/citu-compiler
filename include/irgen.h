#ifndef IRGEN_H
#define IRGEN_H

#include "ast.h"
#include "ir.h"
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

using namespace std;

class IRGenerator {
private:
    IRModule module;
    vector<string> breakLabels;

    // Lightweight type & struct layout trackers for byte-offset calculation
    vector<unordered_map<string, string>> varScopes;
    unordered_map<string, unordered_map<string, pair<string, int>>> structFields; // struct -> field -> {type, offset}
    unordered_map<string, int> structSizes;

    // Scope & type size helpers
    void pushScope();
    void popScope();
    void registerVar(const string& name, const string& type);
    string lookupVarType(const string& name) const;
    int getTypeSize(const string& typeStr) const;
    static int alignTo4(int bytes);

    // Top-level & statement lowering
    void genStructDecl(const ASTNode* node);
    void genFuncDecl(const ASTNode* node);
    void genBlock(const ASTNode* blockNode, bool newScope = true);
    void genStmt(const ASTNode* stmt);
    void genAssignStmt(const ASTNode* node);
    void genIfStmt(const ASTNode* node);
    void genWhileStmt(const ASTNode* node);
    void genBreakStmt(const ASTNode* node);
    void genReturnStmt(const ASTNode* node);

    // Expression & LValue lowering (returns operand/temp holding result)
    string genExpr(const ASTNode* expr);
    string genBinaryExpr(const ASTNode* node);
    string genUnaryExpr(const ASTNode* node);
    string genFuncCall(const ASTNode* callNode);
    string genLValueRead(const ASTNode* lvalNode);
    void genLValueWrite(const ASTNode* lvalNode, const string& rhsOperand);
    string computeLValueByteOffset(const ASTNode* lvalNode);

public:
    IRGenerator();

    IRModule generateProgram(const ASTNode* root);
};

#endif // IRGEN_H