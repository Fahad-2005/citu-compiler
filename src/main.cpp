#include "../include/codegen.h"
#include "../include/irgen.h"
#include "../include/lexer.h"
#include "../include/linker.h"
#include "../include/optimizer.h"
#include "../include/parser.h"
#include "../include/semantic.h"
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

using namespace std;

#ifdef _WIN32
#include <direct.h>
#define MAKE_DIR(dir) _mkdir(dir)
#else
#include <sys/stat.h>
#define MAKE_DIR(dir) mkdir(dir, 0755)
#endif

string extractBaseName(const string& filePath) {
    size_t lastSlash = filePath.find_last_of("/\\");
    string fileName = (lastSlash == string::npos)
        ? filePath
        : filePath.substr(lastSlash + 1);

    size_t lastDot = fileName.find_last_of('.');
    if (lastDot != string::npos) {
        return fileName.substr(0, lastDot);
    }
    return fileName;
}

bool compileSource(const string& sourceCode, const string& baseName, bool runAfterBuild) {
    MAKE_DIR("build");
    string tokPath   = "build/" + baseName + ".tok";
    string astPath   = "build/" + baseName + ".ast";
    string symPath   = "build/" + baseName + ".sym";
    string irPath    = "build/" + baseName + ".ir";
    string optIrPath = "build/" + baseName + ".opt.ir";
    string asmPath   = "build/" + baseName + ".asm";
    string objPath   = "build/" + baseName + ".obj";
    string exePath   = "build/" + baseName + ".exe";

    ASTNode* astRoot = nullptr;

    try {
        // Stage 1: Lexical Analysis
        Lexer lexer(sourceCode);
        vector<Token> tokens = lexer.tokenize();
        if (!Lexer::writeTokensToFile(tokens, tokPath)) {
            cerr << "Error: Failed to write '" << tokPath << "'\n";
            return false;
        }
        cout << "[Lexer]    Tokenized " << tokens.size() << " tokens -> " << tokPath << "\n";

        // Stage 2: Syntax Analysis (Parsing)
        Parser parser(tokens);
        astRoot = parser.parseProgram();
        if (!Parser::writeASTToFile(astRoot, astPath)) {
            delete astRoot;
            cerr << "Error: Failed to write '" << astPath << "'\n";
            return false;
        }
        cout << "[Parser]   Generated AST -> " << astPath << "\n";

        // Stage 3: Semantic Analysis & Type Checking
        SemanticAnalyzer semantic;
        semantic.analyzeProgram(astRoot);
        if (!semantic.writeSymbolTable(symPath)) {
            delete astRoot;
            cerr << "Error: Failed to write '" << symPath << "'\n";
            return false;
        }
        cout << "[Semantic] Verified types & wrote symbol table -> " << symPath << "\n";

        // Stage 4: Code Gen 1 (1-to-1 TAC)
        IRGenerator irGen;
        IRModule irModule = irGen.generateProgram(astRoot);
        if (!irModule.writeIRToFile(irPath)) {
            delete astRoot;
            cerr << "Error: Failed to write '" << irPath << "'\n";
            return false;
        }
        cout << "[CodeGen1] Generated " << irModule.size() << " TAC instructions -> " << irPath << "\n";

        // Stage 5: Optimizer + Code Gen 2 (64-bit Assembly)
        IROptimizer optimizer;
        IRModule optModule = optimizer.optimize(irModule);
        if (!optModule.writeIRToFile(optIrPath)) {
            delete astRoot;
            cerr << "Error: Failed to write '" << optIrPath << "'\n";
            return false;
        }

        CodeGenerator codeGen;
        codeGen.generate(astRoot, optModule);
        if (!codeGen.writeAsmToFile(asmPath)) {
            delete astRoot;
            cerr << "Error: Failed to write '" << asmPath << "'\n";
            return false;
        }
        cout << "[CodeGen2] Optimized to " << optModule.size()
             << " TAC instructions -> " << optIrPath
             << " & emitted asm -> " << asmPath << "\n";

        delete astRoot;
        astRoot = nullptr;

        // Stage 6: Exe Gen (Assembler) & Linker
        if (!Linker::buildExecutable(asmPath, objPath, exePath)) {
            return false;
        }
        cout << "[Linker]   Assembled -> " << objPath << " & linked -> " << exePath << "\n";

        if (runAfterBuild) {
            cout << "[Run]      Executing " << exePath << "...\n";
            int exitCode = Linker::runExecutable(exePath);
            cout << "[Output]   Program exited with return value: " << exitCode << "\n";
        }

        return true;
    } catch (const exception& ex) {
        delete astRoot;
        cerr << ex.what() << "\n";
        return false;
    }
}

void runInteractiveConsole() {
    cout << "==========================================\n";
    cout << "  Citu Compiler & Interactive Runner\n";
    cout << "==========================================\n";
    cout << "Write/paste Citu code below.\n";
    cout << "Type RUN on a new line to compile & execute, or EXIT to quit.\n\n";

    while (true) {
        stringstream codeBuf;
        string line;
        cout << "citu> ";
        while (getline(cin, line)) {
            if (line == "EXIT" || line == "exit") return;
            if (line == "RUN" || line == "run") break;
            codeBuf << line << "\n";
        }
        if (!cin) break;

        string sourceCode = codeBuf.str();
        if (sourceCode.empty()) continue;

        cout << "\n";
        compileSource(sourceCode, "interactive", true);
        cout << "\n";
    }
}

int main(int argc, char* argv[]) {
    if (argc < 2) {
        runInteractiveConsole();
        return 0;
    }

    string inputPath = argv[1];
    ifstream inFile(inputPath);
    if (!inFile.is_open()) {
        cerr << "Error: Could not open source file '" << inputPath << "'\n";
        return 1;
    }

    stringstream buffer;
    buffer << inFile.rdbuf();
    string sourceCode = buffer.str();
    inFile.close();

    string baseName = extractBaseName(inputPath);
    return compileSource(sourceCode, baseName, false) ? 0 : 1;
}
