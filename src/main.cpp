#include "../include/codegen.h"
#include "../include/irgen.h"
#include "../include/lexer.h"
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

int main(int argc, char* argv[]) {
    if (argc < 2) {
        cerr << "Usage: citu <source_file.citu>\n";
        return 1;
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

    MAKE_DIR("build");
    string baseName    = extractBaseName(inputPath);
    string tokPath     = "build/" + baseName + ".tok";
    string astPath     = "build/" + baseName + ".ast";
    string symPath     = "build/" + baseName + ".sym";
    string irPath      = "build/" + baseName + ".ir";
    string optIrPath   = "build/" + baseName + ".opt.ir";
    string asmPath     = "build/" + baseName + ".asm";

    ASTNode* astRoot = nullptr;

    try {
        // Stage 1: Lexical Analysis
        Lexer lexer(sourceCode);
        vector<Token> tokens = lexer.tokenize();
        if (!Lexer::writeTokensToFile(tokens, tokPath)) {
            cerr << "Error: Failed to write '" << tokPath << "'\n";
            return 1;
        }
        cout << "[Lexer]    Tokenized " << tokens.size() << " tokens -> " << tokPath << "\n";

        // Stage 2: Syntax Analysis (Parsing)
        Parser parser(tokens);
        astRoot = parser.parseProgram();
        if (!Parser::writeASTToFile(astRoot, astPath)) {
            delete astRoot;
            cerr << "Error: Failed to write '" << astPath << "'\n";
            return 1;
        }
        cout << "[Parser]   Generated AST -> " << astPath << "\n";

        // Stage 3: Semantic Analysis & Type Checking
        SemanticAnalyzer semantic;
        semantic.analyzeProgram(astRoot);
        if (!semantic.writeSymbolTable(symPath)) {
            delete astRoot;
            cerr << "Error: Failed to write '" << symPath << "'\n";
            return 1;
        }
        cout << "[Semantic] Verified types & wrote symbol table -> " << symPath << "\n";

        // Stage 4: Code Gen 1 (1-to-1 TAC)
        IRGenerator irGen;
        IRModule irModule = irGen.generateProgram(astRoot);
        if (!irModule.writeIRToFile(irPath)) {
            delete astRoot;
            cerr << "Error: Failed to write '" << irPath << "'\n";
            return 1;
        }
        cout << "[CodeGen1] Generated " << irModule.size() << " TAC instructions -> " << irPath << "\n";

        // Stage 5: Code Gen 2 (Slightly Optimized TAC + x86 Assembly)
        IROptimizer optimizer;
        IRModule optModule = optimizer.optimize(irModule);
        if (!optModule.writeIRToFile(optIrPath)) {
            delete astRoot;
            cerr << "Error: Failed to write '" << optIrPath << "'\n";
            return 1;
        }

        CodeGenerator codeGen;
        codeGen.generate(astRoot, optModule);
        if (!codeGen.writeAsmToFile(asmPath)) {
            delete astRoot;
            cerr << "Error: Failed to write '" << asmPath << "'\n";
            return 1;
        }
        cout << "[CodeGen2] Optimized to " << optModule.size() << " TAC instructions -> " << optIrPath
             << " & emitted x86 -> " << asmPath << "\n";

        delete astRoot;
    } catch (const exception& ex) {
        delete astRoot;
        cerr << ex.what() << "\n";
        return 1;
    }

    return 0;
}