#include "../include/codegen.h"
#include <cctype>
#include <fstream>
#include <unordered_map>
#include <unordered_set>

using namespace std;

bool CodeGenerator::isIntLiteral(const string& op, int& val) {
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

bool CodeGenerator::isPowerOfTwo(int val, int& shift) {
    if (val <= 1 || (val & (val - 1)) != 0) return false;
    shift = 0;
    while ((1 << shift) < val) shift++;
    return true;
}

void CodeGenerator::emit(const string& line) {
    asmLines.push_back(line);
}

void CodeGenerator::generateFunction(const vector<TACInstr>& funcInstrs) {
    if (funcInstrs.empty()) return;
    string funcName = funcInstrs[0].result;

    // 1. Identify parameters (variables read before first write), local arrays, and all slots
    unordered_set<string> written;
    vector<string> params;
    unordered_set<string> paramSet;
    unordered_set<string> arrayVars;
    vector<string> allVars;
    unordered_set<string> seenVars;

    auto registerVar = [&](const string& op) {
        int dummy = 0;
        if (op.empty() || isIntLiteral(op, dummy)) return;
        if (!seenVars.count(op)) {
            seenVars.insert(op);
            allVars.push_back(op);
        }
    };

    auto checkRead = [&](const string& op) {
        int dummy = 0;
        if (op.empty() || isIntLiteral(op, dummy)) return;
        registerVar(op);
        bool isTemp = (op.size() >= 2 && op[0] == 't' && isdigit(static_cast<unsigned char>(op[1])));
        if (!isTemp && !written.count(op) && !paramSet.count(op)) {
            paramSet.insert(op);
            params.push_back(op);
        }
    };

    for (const TACInstr& ins : funcInstrs) {
        if (ins.op == IR_FUNC_BEGIN || ins.op == IR_FUNC_END ||
            ins.op == IR_LABEL || ins.op == IR_GOTO) {
            continue;
        }

        if (ins.op == IR_ARRAY_LOAD) {
            arrayVars.insert(ins.arg1);
            checkRead(ins.arg1);
            checkRead(ins.arg2);
            registerVar(ins.result);
            written.insert(ins.result);
            continue;
        }

        if (ins.op == IR_ARRAY_STORE) {
            arrayVars.insert(ins.result);
            checkRead(ins.result);
            checkRead(ins.arg1);
            checkRead(ins.arg2);
            continue;
        }

        if (ins.op == IR_PARAM) {
            string arg = !ins.arg1.empty() ? ins.arg1 : ins.result;
            checkRead(arg);
            continue;
        }

        if (ins.op == IR_CALL) {
            if (!ins.result.empty()) {
                registerVar(ins.result);
                written.insert(ins.result);
            }
            continue;
        }

        if (ins.op == IR_IF_FALSE || ins.op == IR_RETURN) {
            checkRead(ins.arg1);
            continue;
        }

        checkRead(ins.arg1);
        checkRead(ins.arg2);
        if (!ins.result.empty()) {
            registerVar(ins.result);
            written.insert(ins.result);
        }
    }

    // 2. Assign 8-byte [rbp - offset] slots for every variable/temp + buffers for local arrays
    unordered_map<string, int> varOffset;
    unordered_map<string, int> localArrayBufferOffset;
    int currentOffset = 0;

    for (const string& v : allVars) {
        currentOffset += 8;
        varOffset[v] = currentOffset;
    }

    for (const string& arr : arrayVars) {
        if (!paramSet.count(arr)) {
            currentOffset += 1024; // Reserve space for local 1D array
            localArrayBufferOffset[arr] = currentOffset;
        }
    }

    // Reserve 32 bytes of Win64 shadow space + 32 bytes for extra call arguments, aligned to 16 bytes
    int frameSize = ((currentOffset + 64 + 15) / 16) * 16;

    // 3. Emit Function Prologue
    emit(".globl " + funcName);
    emit(funcName + ":");
    emit("    push rbp");
    emit("    mov rbp, rsp");
    emit("    sub rsp, " + to_string(frameSize));

    // Spill incoming Win64 parameters (rcx, rdx, r8, r9, then stack [rbp + 48]...)
    const string reg64[4] = {"rcx", "rdx", "r8", "r9"};
    const string reg32[4] = {"ecx", "edx", "r8d", "r9d"};
    for (size_t i = 0; i < params.size(); i++) {
        int off = varOffset[params[i]];
        if (i < 4) {
            if (arrayVars.count(params[i])) {
                emit("    mov qword ptr [rbp - " + to_string(off) + "], " + reg64[i]);
            } else {
                emit("    mov dword ptr [rbp - " + to_string(off) + "], " + reg32[i]);
            }
        } else {
            int callerStackOff = 48 + static_cast<int>(i - 4) * 8;
            emit("    mov rax, qword ptr [rbp + " + to_string(callerStackOff) + "]");
            emit("    mov qword ptr [rbp - " + to_string(off) + "], rax");
        }
    }

    // Initialize local array base pointers
    for (const auto& entry : localArrayBufferOffset) {
        int ptrOff = varOffset[entry.first];
        int bufOff = entry.second;
        emit("    lea rax, [rbp - " + to_string(bufOff) + "]");
        emit("    mov qword ptr [rbp - " + to_string(ptrOff) + "], rax");
    }

    auto loadInt32 = [&](const string& op, const string& reg) {
        int val = 0;
        if (isIntLiteral(op, val)) {
            emit("    mov " + reg + ", " + to_string(val));
        } else {
            emit("    mov " + reg + ", dword ptr [rbp - " + to_string(varOffset[op]) + "]");
        }
    };

    vector<string> pendingCallArgs;
    string endLabel = ".L_" + funcName + "_end";

    // 4. Translate TAC Instructions into x86-64 Assembly
    for (size_t i = 0; i < funcInstrs.size(); i++) {
        const TACInstr& ins = funcInstrs[i];

        if (ins.op == IR_FUNC_BEGIN || ins.op == IR_FUNC_END) continue;

        if (ins.op == IR_LABEL) {
            emit("." + ins.result + ":");
            continue;
        }

        if (ins.op == IR_GOTO) {
            emit("    jmp ." + ins.result);
            continue;
        }

        // Peephole: Fuse relational comparison directly with following ifFalse jump
        if ((ins.op >= IR_LT && ins.op <= IR_NEQ) &&
            i + 1 < funcInstrs.size() &&
            funcInstrs[i + 1].op == IR_IF_FALSE &&
            funcInstrs[i + 1].arg1 == ins.result) {

            loadInt32(ins.arg1, "eax");
            loadInt32(ins.arg2, "ecx");
            emit("    cmp eax, ecx");

            string target = "." + funcInstrs[i + 1].result;
            if (ins.op == IR_LT)  emit("    jge " + target);
            if (ins.op == IR_LTE) emit("    jg " + target);
            if (ins.op == IR_GT)  emit("    jle " + target);
            if (ins.op == IR_GTE) emit("    jl " + target);
            if (ins.op == IR_EQ)  emit("    jne " + target);
            if (ins.op == IR_NEQ) emit("    je " + target);
            i++;
            continue;
        }

        if (ins.op == IR_IF_FALSE) {
            loadInt32(ins.arg1, "eax");
            emit("    cmp eax, 0");
            emit("    je ." + ins.result);
            continue;
        }

        if (ins.op == IR_ASSIGN) {
            loadInt32(ins.arg1, "eax");
            emit("    mov dword ptr [rbp - " + to_string(varOffset[ins.result]) + "], eax");
            continue;
        }

        if (ins.op == IR_NEG) {
            loadInt32(ins.arg1, "eax");
            emit("    neg eax");
            emit("    mov dword ptr [rbp - " + to_string(varOffset[ins.result]) + "], eax");
            continue;
        }

        if (ins.op == IR_ADD || ins.op == IR_SUB || ins.op == IR_MUL || ins.op == IR_DIV) {
            int immB = 0, shift = 0;
            // Peephole strength reduction: power-of-2 multiply -> shl
            if (ins.op == IR_MUL && isIntLiteral(ins.arg2, immB) && isPowerOfTwo(immB, shift)) {
                loadInt32(ins.arg1, "eax");
                emit("    shl eax, " + to_string(shift));
                emit("    mov dword ptr [rbp - " + to_string(varOffset[ins.result]) + "], eax");
                continue;
            }

            loadInt32(ins.arg1, "eax");
            loadInt32(ins.arg2, "ecx");
            if (ins.op == IR_ADD) emit("    add eax, ecx");
            if (ins.op == IR_SUB) emit("    sub eax, ecx");
            if (ins.op == IR_MUL) emit("    imul eax, ecx");
            if (ins.op == IR_DIV) {
                emit("    cdq");
                emit("    idiv ecx");
            }
            emit("    mov dword ptr [rbp - " + to_string(varOffset[ins.result]) + "], eax");
            continue;
        }

        if (ins.op >= IR_LT && ins.op <= IR_NEQ) {
            loadInt32(ins.arg1, "eax");
            loadInt32(ins.arg2, "ecx");
            emit("    cmp eax, ecx");
            if (ins.op == IR_LT)  emit("    setl al");
            if (ins.op == IR_LTE) emit("    setle al");
            if (ins.op == IR_GT)  emit("    setg al");
            if (ins.op == IR_GTE) emit("    setge al");
            if (ins.op == IR_EQ)  emit("    sete al");
            if (ins.op == IR_NEQ) emit("    setne al");
            emit("    movzx eax, al");
            emit("    mov dword ptr [rbp - " + to_string(varOffset[ins.result]) + "], eax");
            continue;
        }

        if (ins.op == IR_ARRAY_LOAD) {
            emit("    mov rbx, qword ptr [rbp - " + to_string(varOffset[ins.arg1]) + "]");
            loadInt32(ins.arg2, "ecx");
            emit("    movsxd rcx, ecx");
            emit("    mov eax, dword ptr [rbx + rcx]");
            emit("    mov dword ptr [rbp - " + to_string(varOffset[ins.result]) + "], eax");
            continue;
        }

        if (ins.op == IR_ARRAY_STORE) {
            emit("    mov rbx, qword ptr [rbp - " + to_string(varOffset[ins.result]) + "]");
            loadInt32(ins.arg1, "ecx");
            emit("    movsxd rcx, ecx");
            loadInt32(ins.arg2, "eax");
            emit("    mov dword ptr [rbx + rcx], eax");
            continue;
        }

        if (ins.op == IR_PARAM) {
            string arg = !ins.arg1.empty() ? ins.arg1 : ins.result;
            pendingCallArgs.push_back(arg);
            continue;
        }

        if (ins.op == IR_CALL) {
            for (size_t a = 0; a < pendingCallArgs.size(); a++) {
                const string& arg = pendingCallArgs[a];
                if (a < 4) {
                    if (arrayVars.count(arg)) {
                        emit("    mov " + reg64[a] + ", qword ptr [rbp - " + to_string(varOffset[arg]) + "]");
                    } else {
                        loadInt32(arg, reg32[a]);
                    }
                } else {
                    int stackSlot = 32 + static_cast<int>(a - 4) * 8;
                    if (arrayVars.count(arg)) {
                        emit("    mov rax, qword ptr [rbp - " + to_string(varOffset[arg]) + "]");
                    } else {
                        loadInt32(arg, "eax");
                    }
                    emit("    mov qword ptr [rsp + " + to_string(stackSlot) + "], rax");
                }
            }
            pendingCallArgs.clear();
            emit("    call " + ins.arg1);
            if (!ins.result.empty()) {
                emit("    mov dword ptr [rbp - " + to_string(varOffset[ins.result]) + "], eax");
            }
            continue;
        }

        if (ins.op == IR_RETURN) {
            if (!ins.arg1.empty()) {
                loadInt32(ins.arg1, "eax");
            } else {
                emit("    xor eax, eax");
            }
            emit("    jmp " + endLabel);
            continue;
        }
    }

    // 5. Emit Function Epilogue
    emit(endLabel + ":");
    emit("    mov rsp, rbp");
    emit("    pop rbp");
    emit("    ret");
    emit("");
}

void CodeGenerator::generate(ASTNode* /*root*/, const IRModule& ir) {
    asmLines.clear();
    emit(".intel_syntax noprefix");
    emit(".text");
    emit("");

    const vector<TACInstr>& allInstrs = ir.getInstructions();
    vector<TACInstr> currentFunc;

    for (const TACInstr& ins : allInstrs) {
        if (ins.op == IR_FUNC_BEGIN) {
            currentFunc.clear();
            currentFunc.push_back(ins);
        } else if (ins.op == IR_FUNC_END) {
            currentFunc.push_back(ins);
            generateFunction(currentFunc);
            currentFunc.clear();
        } else if (!currentFunc.empty()) {
            currentFunc.push_back(ins);
        }
    }
}

bool CodeGenerator::writeAsmToFile(const string& outputPath) const {
    ofstream out(outputPath);
    if (!out.is_open()) return false;
    for (const string& line : asmLines) {
        out << line << "\n";
    }
    return true;
}
