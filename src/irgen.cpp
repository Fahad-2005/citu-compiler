#include "../include/irgen.h"
#include "../include/symtable.h"
#include <stdexcept>

using namespace std;

IRGenerator::IRGenerator() {
    pushScope(); // Global scope
}

void IRGenerator::pushScope() {
    varScopes.emplace_back();
}

void IRGenerator::popScope() {
    if (varScopes.size() > 1) {
        varScopes.pop_back();
    }
}

void IRGenerator::registerVar(const string& name, const string& type) {
    varScopes.back()[name] = type;
}

string IRGenerator::lookupVarType(const string& name) const {
    for (int i = static_cast<int>(varScopes.size()) - 1; i >= 0; i--) {
        auto it = varScopes[i].find(name);
        if (it != varScopes[i].end()) {
            return it->second;
        }
    }
    return "int32";
}

int IRGenerator::alignTo4(int bytes) {
    if (bytes <= 0) return 4;
    return (bytes + 3) & ~3;
}

int IRGenerator::getTypeSize(const string& typeStr) const {
    if (TypeUtils::isArrayType(typeStr)) {
        int len = TypeUtils::getArrayLength(typeStr);
        if (len <= 0) return 4; // Pointer decay for unsized array param
        return getTypeSize(TypeUtils::getBaseType(typeStr)) * len;
    }
    if (typeStr == "char") return 1;
    if (typeStr == "int16" || typeStr == "uint16") return 2;
    if (typeStr == "int32" || typeStr == "uint32" || typeStr == "float") return 4;

    if (TypeUtils::isStructType(typeStr)) {
        string sName = TypeUtils::getStructName(typeStr);
        auto it = structSizes.find(sName);
        if (it != structSizes.end()) {
            return it->second;
        }
    }
    return 4;
}

IRModule IRGenerator::generateProgram(const ASTNode* root) {
    if (root == nullptr) {
        return module;
    }

    for (const ASTNode* child : root->children) {
        if (child->kind == NODE_STRUCT_DECL) {
            genStructDecl(child);
        } else if (child->kind == NODE_VAR_DECL) {
            registerVar(child->value, child->dataType);
        } else if (child->kind == NODE_FUNC_DECL) {
            genFuncDecl(child);
        }
    }

    return module;
}

void IRGenerator::genStructDecl(const ASTNode* node) {
    string structName = node->value;
    int offset = 0;

    for (const ASTNode* field : node->children) {
        if (field->kind == NODE_VAR_DECL) {
            int fSize = getTypeSize(field->dataType);
            structFields[structName][field->value] = {field->dataType, offset};
            offset += alignTo4(fSize);
        }
    }

    structSizes[structName] = (offset > 0) ? offset : 4;
}

void IRGenerator::genFuncDecl(const ASTNode* node) {
    string funcName = node->value;
    module.emit(IR_FUNC_BEGIN, funcName);

    pushScope();

    const ASTNode* bodyBlock = nullptr;
    for (const ASTNode* child : node->children) {
        if (child->kind == NODE_PARAM) {
            registerVar(child->value, child->dataType);
        } else if (child->kind == NODE_BLOCK) {
            bodyBlock = child;
        }
    }

    if (bodyBlock != nullptr) {
        genBlock(bodyBlock, false);
    }

    popScope();
    module.emit(IR_FUNC_END, funcName);
}

void IRGenerator::genBlock(const ASTNode* blockNode, bool newScope) {
    if (newScope) {
        pushScope();
    }

    for (const ASTNode* child : blockNode->children) {
        genStmt(child);
    }

    if (newScope) {
        popScope();
    }
}

void IRGenerator::genStmt(const ASTNode* stmt) {
    switch (stmt->kind) {
        case NODE_VAR_DECL:
            registerVar(stmt->value, stmt->dataType);
            break;
        case NODE_BLOCK:
            genBlock(stmt, true);
            break;
        case NODE_ASSIGN:
            genAssignStmt(stmt);
            break;
        case NODE_IF:
            genIfStmt(stmt);
            break;
        case NODE_WHILE:
            genWhileStmt(stmt);
            break;
        case NODE_BREAK:
            genBreakStmt(stmt);
            break;
        case NODE_RETURN:
            genReturnStmt(stmt);
            break;
        case NODE_FUNC_CALL:
            genFuncCall(stmt);
            break;
        default:
            break;
    }
}

void IRGenerator::genAssignStmt(const ASTNode* node) {
    const ASTNode* lhsNode = node->children[0];
    const ASTNode* rhsNode = node->children[1];

    string rhsOperand = genExpr(rhsNode);
    genLValueWrite(lhsNode, rhsOperand);
}

void IRGenerator::genIfStmt(const ASTNode* node) {
    string condOperand = genExpr(node->children[0]);
    bool hasElse = (node->children.size() > 2);

    string elseLabel = module.newLabel();
    string endLabel = hasElse ? module.newLabel() : elseLabel;

    module.emit(IR_IF_FALSE, elseLabel, condOperand);
    genBlock(node->children[1], true);

    if (hasElse) {
        module.emit(IR_GOTO, endLabel);
        module.emit(IR_LABEL, elseLabel);
        genBlock(node->children[2], true);
    }

    module.emit(IR_LABEL, endLabel);
}

void IRGenerator::genWhileStmt(const ASTNode* node) {
    string startLabel = module.newLabel();
    string endLabel = module.newLabel();

    module.emit(IR_LABEL, startLabel);
    string condOperand = genExpr(node->children[0]);
    module.emit(IR_IF_FALSE, endLabel, condOperand);

    breakLabels.push_back(endLabel);
    genBlock(node->children[1], true);
    breakLabels.pop_back();

    module.emit(IR_GOTO, startLabel);
    module.emit(IR_LABEL, endLabel);
}

void IRGenerator::genBreakStmt(const ASTNode* node) {
    (void)node;
    if (!breakLabels.empty()) {
        module.emit(IR_GOTO, breakLabels.back());
    }
}

void IRGenerator::genReturnStmt(const ASTNode* node) {
    if (node->children.empty()) {
        module.emit(IR_RETURN);
    } else {
        string retVal = genExpr(node->children[0]);
        module.emit(IR_RETURN, "", retVal);
    }
}

string IRGenerator::genExpr(const ASTNode* expr) {
    switch (expr->kind) {
        case NODE_LITERAL:
            return expr->value;
        case NODE_LVALUE:
            return genLValueRead(expr);
        case NODE_FUNC_CALL:
            return genFuncCall(expr);
        case NODE_UNARY_EXPR:
            return genUnaryExpr(expr);
        case NODE_BINARY_EXPR:
            return genBinaryExpr(expr);
        default:
            return "0";
    }
}

string IRGenerator::genUnaryExpr(const ASTNode* node) {
    string operand = genExpr(node->children[0]);
    if (node->value == "+") {
        return operand;
    }
    string temp = module.newTemp();
    module.emit(IR_NEG, temp, operand);
    return temp;
}

string IRGenerator::genBinaryExpr(const ASTNode* node) {
    string left = genExpr(node->children[0]);
    string right = genExpr(node->children[1]);
    string temp = module.newTemp();
    string op = node->value;

    TACOp tacOp = IR_ADD;
    if (op == "+")       tacOp = IR_ADD;
    else if (op == "-")  tacOp = IR_SUB;
    else if (op == "*")  tacOp = IR_MUL;
    else if (op == "/")  tacOp = IR_DIV;
    else if (op == "<")  tacOp = IR_LT;
    else if (op == "<=") tacOp = IR_LTE;
    else if (op == ">")  tacOp = IR_GT;
    else if (op == ">=") tacOp = IR_GTE;
    else if (op == "==") tacOp = IR_EQ;
    else if (op == "!=") tacOp = IR_NEQ;

    module.emit(tacOp, temp, left, right);
    return temp;
}

string IRGenerator::genFuncCall(const ASTNode* callNode) {
    vector<string> evaluatedArgs;
    for (const ASTNode* argExpr : callNode->children) {
        evaluatedArgs.push_back(genExpr(argExpr));
    }

    for (const string& argVal : evaluatedArgs) {
        module.emit(IR_PARAM, "", argVal);
    }

    string retTemp = module.newTemp();
    module.emit(IR_CALL, retTemp, callNode->value, to_string(evaluatedArgs.size()));
    return retTemp;
}

string IRGenerator::computeLValueByteOffset(const ASTNode* lvalNode) {
    string currentType = lookupVarType(lvalNode->value);
    string totalOffset = "";

    for (const ASTNode* modifier : lvalNode->children) {
        string stepOffset = "";

        // Struct member access: .member
        if (modifier->kind == NODE_LVALUE && !modifier->value.empty() && modifier->value[0] == '.') {
            string memberName = modifier->value.substr(1);
            string structName = TypeUtils::getStructName(currentType);
            auto fieldInfo = structFields[structName][memberName];
            currentType = fieldInfo.first;
            stepOffset = to_string(fieldInfo.second);
        }
        // Array index access: [indexExpr]
        else {
            string idxOperand = genExpr(modifier);
            currentType = TypeUtils::getBaseType(currentType);
            int elemSize = getTypeSize(currentType);

            string scaledTemp = module.newTemp();
            module.emit(IR_MUL, scaledTemp, idxOperand, to_string(elemSize));
            stepOffset = scaledTemp;
        }

        if (totalOffset.empty()) {
            totalOffset = stepOffset;
        } else {
            string combinedTemp = module.newTemp();
            module.emit(IR_ADD, combinedTemp, totalOffset, stepOffset);
            totalOffset = combinedTemp;
        }
    }

    return totalOffset;
}

string IRGenerator::genLValueRead(const ASTNode* lvalNode) {
    // Simple scalar variable
    if (lvalNode->children.empty()) {
        return lvalNode->value;
    }

    // Indexed array or struct member load
    string byteOffset = computeLValueByteOffset(lvalNode);
    string destTemp = module.newTemp();
    module.emit(IR_ARRAY_LOAD, destTemp, lvalNode->value, byteOffset);
    return destTemp;
}

void IRGenerator::genLValueWrite(const ASTNode* lvalNode, const string& rhsOperand) {
    // Simple scalar variable assignment
    if (lvalNode->children.empty()) {
        module.emit(IR_ASSIGN, lvalNode->value, rhsOperand);
        return;
    }

    // Indexed array or struct member store
    string byteOffset = computeLValueByteOffset(lvalNode);
    module.emit(IR_ARRAY_STORE, lvalNode->value, byteOffset, rhsOperand);
}