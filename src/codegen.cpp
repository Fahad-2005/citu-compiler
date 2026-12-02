#include "../include/codegen.h"
#include "../include/symtable.h"
#include <cctype>
#include <fstream>

using namespace std;

CodeGenerator::CodeGenerator() : localBytes(0) {}

bool CodeGenerator::isIntLiteral(const string& op, int& val) {
    if (op.empty()) return false;
    size_t i = (op[0] == '-' || op[0] == '+') ? 1 : 0;
    if (i == op.size()) return false;
    for (; i < op.size(); i++) {
        if (!isdigit(static_cast<unsigned char>(op[i]))) return false;
    }
    val = stoi(op);
    return true;
}

int CodeGenerator::getTypeBytes(const string& typeStr) {
    int elemSize = 4;
    string base = TypeUtils::getBaseType(typeStr);
    if (base == "char") elemSize = 1;
    else if (base == "int16" || base == "uint16") elemSize = 2;

    if (TypeUtils::isArrayType(typeStr)) {
        int len = TypeUtils::getArrayLength(typeStr);
        int total = (len > 0) ? (elemSize * len) : 4;
        return (total + 3) & ~3; // 4-byte stack alignment
    }
    return 4;
}

void CodeGenerator::collectLocals(const ASTNode* node) {
    if (!node) return;
    if (node->kind == NODE_VAR_DECL) {
        int bytes = getTypeBytes(node->dataType);
        localBytes += bytes;
        varOffsets[node->value] = -localBytes;
    }
    for (const ASTNode* child : node->children) {
        collectLocals(child);
    }
}

void CodeGenerator::setupFunctionFrame(const ASTNode* funcNode, const vector<TACInstr>& instrs, size_t startIdx) {
    varOffsets.clear();
    pointerParams.clear();
    pendingParams.clear();
    localBytes = 0;

    // 1. Parameters live at [ebp+8], [ebp+12], ...
    int paramOffset = 8;
    if (funcNode) {
        for (const ASTNode* child : funcNode->children) {
            if (child->kind == NODE_PARAM) {
                varOffsets[child->value] = paramOffset;
                if (TypeUtils::isArrayType(child->dataType)) {
                    pointerParams.insert(child->value);
                }
                paramOffset += 4;
            } else if (child->kind == NODE_BLOCK) {
                collectLocals(child);
            }
        }
    }

    // 2. Reserve 4-byte stack slots for any remaining temporaries (t0, t1, ...)
    for (size_t i = startIdx; i < instrs.size() && instrs[i].op != IR_FUNC_END; i++) {
        const string ops[3] = {instrs[i].result, instrs[i].arg1, instrs[i].arg2};
        for (const string& op : ops) {
            if (op.size() >= 2 && op[0] == 't' && isdigit(static_cast<unsigned char>(op[1]))) {
                if (!varOffsets.count(op)) {
                    localBytes += 4;
                    varOffsets[op] = -localBytes;
                }
            }
        }
    }
}

string CodeGenerator::formatOperand(const string& op) const {
    int val = 0;
    if (isIntLiteral(op, val)) return to_string(val);

    auto it = varOffsets.find(op);
    if (it != varOffsets.end()) {
        int off = it->second;
        if (off >= 0) return "[ebp+" + to_string(off) + "]";
        return "[ebp" + to_string(off) + "]"; // off already includes '-'
    }
    return "[" + op + "]"; // Global variable
}

void CodeGenerator::loadArrayAddress(const string& baseName, const string& byteOffsetOp) {
    if (pointerParams.count(baseName)) {
        asmLines.push_back("    mov esi, " + formatOperand(baseName));
    } else if (varOffsets.count(baseName)) {
        asmLines.push_back("    lea esi, " + formatOperand(baseName));
    } else {
        asmLines.push_back("    mov esi, OFFSET " + baseName);
    }

    int constOff = 0;
    if (isIntLiteral(byteOffsetOp, constOff)) {
        if (constOff != 0) asmLines.push_back("    add esi, " + to_string(constOff));
    } else {
        asmLines.push_back("    add esi, " + formatOperand(byteOffsetOp));
    }
}

void CodeGenerator::emitFusedBranch(TACOp cmpOp, const string& lhs, const string& rhs, const string& falseLabel) {
    asmLines.push_back("    mov eax, " + formatOperand(lhs));
    asmLines.push_back("    cmp eax, " + formatOperand(rhs));

    // Jump to falseLabel when condition is FALSE
    switch (cmpOp) {
        case IR_LT:  asmLines.push_back("    jge " + falseLabel); break;
        case IR_LTE: asmLines.push_back("    jg " + falseLabel);  break;
        case IR_GT:  asmLines.push_back("    jle " + falseLabel); break;
        case IR_GTE: asmLines.push_back("    jl " + falseLabel);  break;
        case IR_EQ:  asmLines.push_back("    jne " + falseLabel); break;
        case IR_NEQ: asmLines.push_back("    je " + falseLabel);  break;
        default: break;
    }
}

void CodeGenerator::generate(const ASTNode* astRoot, const IRModule& optIR) {
    asmLines.clear();
    asmLines.push_back("; Citu Slightly Optimized 32-bit x86 Assembly");
    asmLines.push_back(".386");
    asmLines.push_back(".model flat, c\n");

    // Map function names to their AST nodes for frame layout
    unordered_map<string, const ASTNode*> funcMap;
    if (astRoot) {
        for (const ASTNode* child : astRoot->children) {
            if (child->kind == NODE_FUNC_DECL) {
                funcMap[child->value] = child;
            }
        }
    }

    const vector<TACInstr>& instrs = optIR.getInstructions();

    for (size_t i = 0; i < instrs.size(); i++) {
        const TACInstr& ins = instrs[i];

        // Peephole Optimization: Fuse "t0 = a < b" + "ifFalse t0 goto L0"
        if (ins.op >= IR_LT && ins.op <= IR_NEQ &&
            i + 1 < instrs.size() &&
            instrs[i + 1].op == IR_IF_FALSE &&
            instrs[i + 1].arg1 == ins.result) {
            emitFusedBranch(ins.op, ins.arg1, ins.arg2, instrs[i + 1].result);
            i++; // Skip fused branch instruction
            continue;
        }

        switch (ins.op) {
            case IR_FUNC_BEGIN: {
                currentFunc = ins.result;
                setupFunctionFrame(funcMap[currentFunc], instrs, i + 1);
                asmLines.push_back(currentFunc + " PROC");
                asmLines.push_back("    push ebp");
                asmLines.push_back("    mov ebp, esp");
                if (localBytes > 0) {
                    asmLines.push_back("    sub esp, " + to_string(localBytes));
                }
                break;
            }
            case IR_FUNC_END: {
                asmLines.push_back(".L_ret_" + currentFunc + ":");
                asmLines.push_back("    mov esp, ebp");
                asmLines.push_back("    pop ebp");
                asmLines.push_back("    ret");
                asmLines.push_back(currentFunc + " ENDP\n");
                break;
            }
            case IR_ASSIGN: {
                string dst = formatOperand(ins.result);
                string src = formatOperand(ins.arg1);
                if (dst != src) {
                    int val = 0;
                    if (isIntLiteral(ins.arg1, val)) {
                        asmLines.push_back("    mov dword ptr " + dst + ", " + src);
                    } else {
                        asmLines.push_back("    mov eax, " + src);
                        asmLines.push_back("    mov " + dst + ", eax");
                    }
                }
                break;
            }
            case IR_ADD:
            case IR_SUB: {
                string opName = (ins.op == IR_ADD) ? "add" : "sub";
                asmLines.push_back("    mov eax, " + formatOperand(ins.arg1));
                asmLines.push_back("    " + opName + " eax, " + formatOperand(ins.arg2));
                asmLines.push_back("    mov " + formatOperand(ins.result) + ", eax");
                break;
            }
            case IR_MUL: {
                asmLines.push_back("    mov eax, " + formatOperand(ins.arg1));
                int rhs = 0;
                // Strength reduction for powers of 2 (2, 4, 8)
                if (isIntLiteral(ins.arg2, rhs) && (rhs == 2 || rhs == 4 || rhs == 8)) {
                    int shift = (rhs == 2) ? 1 : (rhs == 4 ? 2 : 3);
                    asmLines.push_back("    shl eax, " + to_string(shift));
                } else {
                    asmLines.push_back("    imul eax, " + formatOperand(ins.arg2));
                }
                asmLines.push_back("    mov " + formatOperand(ins.result) + ", eax");
                break;
            }
            case IR_DIV: {
                asmLines.push_back("    mov eax, " + formatOperand(ins.arg1));
                asmLines.push_back("    cdq");
                asmLines.push_back("    mov ecx, " + formatOperand(ins.arg2));
                asmLines.push_back("    idiv ecx");
                asmLines.push_back("    mov " + formatOperand(ins.result) + ", eax");
                break;
            }
            case IR_NEG: {
                asmLines.push_back("    mov eax, " + formatOperand(ins.arg1));
                asmLines.push_back("    neg eax");
                asmLines.push_back("    mov " + formatOperand(ins.result) + ", eax");
                break;
            }
            case IR_LT:
            case IR_LTE:
            case IR_GT:
            case IR_GTE:
            case IR_EQ:
            case IR_NEQ: {
                asmLines.push_back("    mov eax, " + formatOperand(ins.arg1));
                asmLines.push_back("    cmp eax, " + formatOperand(ins.arg2));
                string setcc = "sete";
                if (ins.op == IR_LT)  setcc = "setl";
                if (ins.op == IR_LTE) setcc = "setle";
                if (ins.op == IR_GT)  setcc = "setg";
                if (ins.op == IR_GTE) setcc = "setge";
                if (ins.op == IR_NEQ) setcc = "setne";
                asmLines.push_back("    " + setcc + " al");
                asmLines.push_back("    movzx eax, al");
                asmLines.push_back("    mov " + formatOperand(ins.result) + ", eax");
                break;
            }
            case IR_LABEL:
                asmLines.push_back(ins.result + ":");
                break;
            case IR_GOTO:
                asmLines.push_back("    jmp " + ins.result);
                break;
            case IR_IF_FALSE:
                asmLines.push_back("    cmp dword ptr " + formatOperand(ins.arg1) + ", 0");
                asmLines.push_back("    je " + ins.result);
                break;
            case IR_ARRAY_LOAD:
                loadArrayAddress(ins.arg1, ins.arg2);
                asmLines.push_back("    mov eax, [esi]");
                asmLines.push_back("    mov " + formatOperand(ins.result) + ", eax");
                break;
            case IR_ARRAY_STORE: {
                loadArrayAddress(ins.result, ins.arg1);
                int val = 0;
                if (isIntLiteral(ins.arg2, val)) {
                    asmLines.push_back("    mov dword ptr [esi], " + to_string(val));
                } else {
                    asmLines.push_back("    mov eax, " + formatOperand(ins.arg2));
                    asmLines.push_back("    mov [esi], eax");
                }
                break;
            }
            case IR_PARAM:
                pendingParams.push_back(ins.arg1);
                break;
            case IR_CALL: {
                // Push arguments right-to-left for cdecl ABI
                for (int p = static_cast<int>(pendingParams.size()) - 1; p >= 0; p--) {
                    int val = 0;
                    if (isIntLiteral(pendingParams[p], val)) {
                        asmLines.push_back("    push " + to_string(val));
                    } else {
                        asmLines.push_back("    push dword ptr " + formatOperand(pendingParams[p]));
                    }
                }
                int argCount = static_cast<int>(pendingParams.size());
                pendingParams.clear();

                asmLines.push_back("    call " + ins.arg1);
                if (argCount > 0) {
                    asmLines.push_back("    add esp, " + to_string(argCount * 4));
                }
                if (!ins.result.empty()) {
                    asmLines.push_back("    mov " + formatOperand(ins.result) + ", eax");
                }
                break;
            }
            case IR_RETURN:
                if (!ins.arg1.empty()) {
                    asmLines.push_back("    mov eax, " + formatOperand(ins.arg1));
                }
                asmLines.push_back("    jmp .L_ret_" + currentFunc);
                break;
        }
    }
    asmLines.push_back("END");
}

bool CodeGenerator::writeAsmToFile(const string& outputPath) const {
    ofstream out(outputPath);
    if (!out.is_open()) return false;

    for (const string& line : asmLines) {
        out << line << "\n";
    }
    return true;
}