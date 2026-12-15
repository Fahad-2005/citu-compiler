#include "../include/codegen.h"
#include "../include/irgen.h"
#include "../include/lexer.h"
#include "../include/linker.h"
#include "../include/optimizer.h"
#include "../include/parser.h"
#include "../include/semantic.h"

#include <algorithm>
#include <chrono>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

// Prevent Windows SDK's internal TokenType enum from colliding with include/token.h
#define TokenType Win32_TokenType
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <conio.h>
#undef TokenType

namespace fs = std::filesystem;

// ANSI Color Helpers
const std::string COL_RESET  = "\x1b[0m";
const std::string COL_CYAN   = "\x1b[96m";
const std::string COL_GREEN  = "\x1b[92m";
const std::string COL_YELLOW = "\x1b[93m";
const std::string COL_RED    = "\x1b[91m";
const std::string COL_DIM    = "\x1b[90m";
const std::string COL_INV    = "\x1b[7m";

// ============================================================================
// 1. YOUR 6-STAGE CITU COMPILER PIPELINE
// ============================================================================
std::string extractBaseName(const std::string& filePath) {
    size_t lastSlash = filePath.find_last_of("/\\");
    std::string fileName = (lastSlash == std::string::npos)
        ? filePath
        : filePath.substr(lastSlash + 1);

    size_t lastDot = fileName.find_last_of('.');
    if (lastDot != std::string::npos) {
        return fileName.substr(0, lastDot);
    }
    return fileName;
}

bool compileSource(const std::string& sourceCode, const std::string& baseName, bool runAfterBuild) {
    fs::create_directories("build");

    std::string tokPath   = "build/" + baseName + ".tok";
    std::string astPath   = "build/" + baseName + ".ast";
    std::string symPath   = "build/" + baseName + ".sym";
    std::string irPath    = "build/" + baseName + ".ir";
    std::string optIrPath = "build/" + baseName + ".opt.ir";
    std::string asmPath   = "build/" + baseName + ".asm";
    std::string objPath   = "build/" + baseName + ".obj";
    std::string exePath   = "build/" + baseName + ".exe";

    ASTNode* astRoot = nullptr;

    try {
        // Stage 1: Lexical Analysis
        Lexer lexer(sourceCode);
        std::vector<Token> tokens = lexer.tokenize();
        if (!Lexer::writeTokensToFile(tokens, tokPath)) {
            std::cerr << COL_RED << "Error: Failed to write '" << tokPath << "'\n" << COL_RESET;
            return false;
        }
        std::cout << "[Lexer]    Tokenized " << tokens.size() << " tokens -> " << tokPath << "\n";

        // Stage 2: Syntax Analysis (Parsing)
        Parser parser(tokens);
        astRoot = parser.parseProgram();
        if (!Parser::writeASTToFile(astRoot, astPath)) {
            delete astRoot;
            std::cerr << COL_RED << "Error: Failed to write '" << astPath << "'\n" << COL_RESET;
            return false;
        }
        std::cout << "[Parser]   Generated AST -> " << astPath << "\n";

        // Stage 3: Semantic Analysis & Type Checking
        SemanticAnalyzer semantic;
        semantic.analyzeProgram(astRoot);
        if (!semantic.writeSymbolTable(symPath)) {
            delete astRoot;
            std::cerr << COL_RED << "Error: Failed to write '" << symPath << "'\n" << COL_RESET;
            return false;
        }
        std::cout << "[Semantic] Verified types & wrote symbol table -> " << symPath << "\n";

        // Stage 4: Code Gen 1 (1-to-1 TAC)
        IRGenerator irGen;
        IRModule irModule = irGen.generateProgram(astRoot);
        if (!irModule.writeIRToFile(irPath)) {
            delete astRoot;
            std::cerr << COL_RED << "Error: Failed to write '" << irPath << "'\n" << COL_RESET;
            return false;
        }
        std::cout << "[CodeGen1] Generated " << irModule.size() << " TAC instructions -> " << irPath << "\n";

        // Stage 5: Optimizer + Code Gen 2 (64-bit Assembly)
        IROptimizer optimizer;
        IRModule optModule = optimizer.optimize(irModule);
        if (!optModule.writeIRToFile(optIrPath)) {
            delete astRoot;
            std::cerr << COL_RED << "Error: Failed to write '" << optIrPath << "'\n" << COL_RESET;
            return false;
        }

        CodeGenerator codeGen;
        codeGen.generate(astRoot, optModule);
        if (!codeGen.writeAsmToFile(asmPath)) {
            delete astRoot;
            std::cerr << COL_RED << "Error: Failed to write '" << asmPath << "'\n" << COL_RESET;
            return false;
        }
        std::cout << "[CodeGen2] Optimized to " << optModule.size()
                  << " TAC instructions -> " << optIrPath
                  << " & emitted asm -> " << asmPath << "\n";

        delete astRoot;
        astRoot = nullptr;

        // Stage 6: Exe Gen (Assembler) & Linker
        if (!Linker::buildExecutable(asmPath, objPath, exePath)) {
            return false;
        }
        std::cout << "[Linker]   Assembled -> " << objPath << " & linked -> " << exePath << "\n";

        if (runAfterBuild) {
            std::cout << "[Run]      Executing " << exePath << "...\n";
            int exitCode = Linker::runExecutable(exePath);
            std::cout << COL_GREEN << "[Output]   Program exited with return value: " << exitCode << COL_RESET << "\n";
        }

        return true;
    } catch (const std::exception& ex) {
        delete astRoot;
        std::cerr << COL_RED << ex.what() << COL_RESET << "\n";
        return false;
    }
}

// ============================================================================
// 2. CONSOLE & RENDERING HELPERS
// ============================================================================
void enableAnsiColors() {
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    if (hOut == INVALID_HANDLE_VALUE) return;
    DWORD dwMode = 0;
    if (!GetConsoleMode(hOut, &dwMode)) return;
    dwMode |= ENABLE_VIRTUAL_TERMINAL_PROCESSING;
    SetConsoleMode(hOut, dwMode);
}

void setCursorVisible(bool visible) {
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    CONSOLE_CURSOR_INFO cursorInfo;
    GetConsoleCursorInfo(hOut, &cursorInfo);
    cursorInfo.bVisible = visible ? TRUE : FALSE;
    SetConsoleCursorInfo(hOut, &cursorInfo);
}

void moveCursor(int x, int y) {
    COORD pos = {static_cast<SHORT>(std::max(0, x)), static_cast<SHORT>(std::max(0, y))};
    SetConsoleCursorPosition(GetStdHandle(STD_OUTPUT_HANDLE), pos);
}

void clearFullScreen() {
    HANDLE hConsole = GetStdHandle(STD_OUTPUT_HANDLE);
    CONSOLE_SCREEN_BUFFER_INFO csbi;
    DWORD count, cellCount;
    COORD homeCoords = {0, 0};
    if (!GetConsoleScreenBufferInfo(hConsole, &csbi)) return;
    cellCount = csbi.dwSize.X * csbi.dwSize.Y;
    FillConsoleOutputCharacterA(hConsole, ' ', cellCount, homeCoords, &count);
    FillConsoleOutputAttribute(hConsole, csbi.wAttributes, cellCount, homeCoords, &count);
    SetConsoleCursorPosition(hConsole, homeCoords);
}

bool endsWithKeyword(const std::string& line, const std::string& kw) {
    size_t end = line.find_last_not_of(" \t\r\n");
    if (end == std::string::npos || end + 1 < kw.size()) return false;
    return line.substr(end + 1 - kw.size(), kw.size()) == kw;
}

std::string getLeadingSpaces(const std::string& line) {
    size_t first = line.find_first_not_of(' ');
    return (first == std::string::npos) ? line : line.substr(0, first);
}

// ============================================================================
// 3. INTERACTIVE 2D CURSOR EDITOR (STARTS EMPTY)
// ============================================================================
void runInteractiveEditor() {
    fs::create_directories("build");
    const std::string tempFile = "build/interactive.citu";

    std::vector<std::string> lines = {""};
    std::vector<std::vector<std::string>> undoStack;
    std::string statusMsg = "Ready";

    auto pushUndo = [&]() {
        if (undoStack.size() >= 50) undoStack.erase(undoStack.begin());
        undoStack.push_back(lines);
    };

    auto getBufferText = [&]() {
        std::stringstream ss;
        for (const auto& l : lines) ss << l << "\n";
        return ss.str();
    };

    auto saveBuffer = [&]() {
        std::ofstream out(tempFile);
        out << getBufferText();
    };

    auto executeCurrentBuffer = [&]() {
        std::string sourceCode = getBufferText();
        saveBuffer();
        clearFullScreen();
        std::cout << COL_CYAN << "======================================================\n";
        std::cout << " Compiling & Running: " << tempFile << "\n";
        std::cout << "======================================================" << COL_RESET << "\n";
        compileSource(sourceCode, "interactive", true);
        std::cout << COL_YELLOW << "\n[Press any key to return to editor...]" << COL_RESET;
        _getch();
        clearFullScreen();
    };

    int row = 0, col = 0, topLine = 0;
    const int headerRows = 2;
    const int lineNumWidth = 6; // "  1 | "
    bool lastWasCR = false;

    clearFullScreen();

    while (true) {
        HANDLE hConsole = GetStdHandle(STD_OUTPUT_HANDLE);
        CONSOLE_SCREEN_BUFFER_INFO csbi;
        GetConsoleScreenBufferInfo(hConsole, &csbi);
        int termWidth = std::max(40, static_cast<int>(csbi.dwSize.X));
        int termHeight = std::max(12, static_cast<int>(csbi.srWindow.Bottom - csbi.srWindow.Top + 1));
        int visibleRows = termHeight - headerRows - 2;

        if (lines.empty()) lines.push_back("");
        row = std::clamp(row, 0, static_cast<int>(lines.size()) - 1);
        col = std::clamp(col, 0, static_cast<int>(lines[row].size()));

        if (row < topLine) topLine = row;
        if (row >= topLine + visibleRows) topLine = row - visibleRows + 1;

        setCursorVisible(false);

        // Header Bar
        moveCursor(0, 0);
        std::string header = " CITU LIVE EDITOR  |  Ctrl+R: Compile & Run  |  Ctrl+S: Save  |  Esc: Exit";
        if (static_cast<int>(header.size()) < termWidth) header.append(termWidth - header.size(), ' ');
        std::cout << COL_INV << header.substr(0, termWidth) << COL_RESET;

        moveCursor(0, 1);
        std::cout << COL_DIM << std::string(termWidth, '-') << COL_RESET;

        // Code Buffer Lines
        for (int i = 0; i < visibleRows; ++i) {
            moveCursor(0, headerRows + i);
            int lineIdx = topLine + i;
            if (lineIdx < static_cast<int>(lines.size())) {
                std::string numStr = std::to_string(lineIdx + 1);
                while (numStr.size() < 3) numStr = " " + numStr;

                std::string content = lines[lineIdx];
                int maxContent = termWidth - lineNumWidth - 1;
                if (maxContent > 0 && static_cast<int>(content.size()) > maxContent) {
                    content = content.substr(0, maxContent);
                }
                int pad = std::max(0, termWidth - lineNumWidth - static_cast<int>(content.size()));

                if (lineIdx == row) {
                    std::cout << COL_CYAN << numStr << " | " << COL_RESET << content << std::string(pad, ' ');
                } else {
                    std::cout << COL_DIM << numStr << " | " << COL_RESET << content << std::string(pad, ' ');
                }
            } else {
                std::cout << COL_DIM << "  ~ | " << COL_RESET << std::string(std::max(0, termWidth - lineNumWidth), ' ');
            }
        }

        // Bottom Status Bar
        moveCursor(0, headerRows + visibleRows);
        std::cout << COL_DIM << std::string(termWidth, '-') << COL_RESET;

        moveCursor(0, headerRows + visibleRows + 1);
        std::string status = " Ln " + std::to_string(row + 1) + ", Col " + std::to_string(col + 1)
                           + "  |  Ctrl+Z: Undo  |  " + statusMsg;
        if (static_cast<int>(status.size()) < termWidth) status.append(termWidth - status.size(), ' ');
        std::cout << COL_INV << status.substr(0, termWidth) << COL_RESET;

        moveCursor(lineNumWidth + col, headerRows + (row - topLine));
        setCursorVisible(true);

        int ch = _getch();

        // Skip LF immediately following CR when pasting Windows CRLF text
        if (ch == 10 && lastWasCR) {
            lastWasCR = false;
            continue;
        }
        lastWasCR = (ch == 13);

        if (ch == 0 || ch == 224) {
            int ext = _getch();
            if (ext == 72 && row > 0) { // Up
                row--;
                col = std::min(col, static_cast<int>(lines[row].size()));
            } else if (ext == 80 && row + 1 < static_cast<int>(lines.size())) { // Down
                row++;
                col = std::min(col, static_cast<int>(lines[row].size()));
            } else if (ext == 75) { // Left
                if (col > 0) col--;
                else if (row > 0) { row--; col = static_cast<int>(lines[row].size()); }
            } else if (ext == 77) { // Right
                if (col < static_cast<int>(lines[row].size())) col++;
                else if (row + 1 < static_cast<int>(lines.size())) { row++; col = 0; }
            } else if (ext == 71) { // Home
                col = 0;
            } else if (ext == 79) { // End
                col = static_cast<int>(lines[row].size());
            } else if (ext == 83) { // Delete
                pushUndo();
                if (col < static_cast<int>(lines[row].size())) {
                    lines[row].erase(col, 1);
                } else if (row + 1 < static_cast<int>(lines.size())) {
                    lines[row] += lines[row + 1];
                    lines.erase(lines.begin() + row + 1);
                }
            } else if (ext == 63) { // F5 -> Compile & Run
                executeCurrentBuffer();
            }
        } else if (ch == 18) { // Ctrl+R -> Compile & Run
            executeCurrentBuffer();
        } else if (ch == 19) { // Ctrl+S -> Save
            saveBuffer();
            statusMsg = "Saved to " + tempFile;
        } else if (ch == 26) { // Ctrl+Z -> Undo
            if (!undoStack.empty()) {
                lines = undoStack.back();
                undoStack.pop_back();
                statusMsg = "Undid last edit";
            }
        } else if (ch == 27) { // Esc -> Exit
            clearFullScreen();
            std::cout << "Exited Citu Editor.\n";
            break;
        } else if (ch == 13 || ch == 10) { // Enter (or pasted newline)
            pushUndo();
            std::string before = lines[row].substr(0, col);
            std::string after = lines[row].substr(col);
            std::string indent = _kbhit() ? "" : getLeadingSpaces(before);
            if (!_kbhit() && endsWithKeyword(before, "shro")) indent += "    ";
            lines[row] = before;
            lines.insert(lines.begin() + row + 1, indent + after);
            row++;
            col = static_cast<int>(indent.size());
        } else if (ch == 8) { // Backspace
            if (col > 0 || row > 0) pushUndo();
            if (col > 0) {
                lines[row].erase(col - 1, 1);
                col--;
            } else if (row > 0) {
                int prevLen = static_cast<int>(lines[row - 1].size());
                lines[row - 1] += lines[row];
                lines.erase(lines.begin() + row);
                row--;
                col = prevLen;
            }
        } else if (ch == 9) { // Tab -> 4 spaces
            pushUndo();
            lines[row].insert(col, "    ");
            col += 4;
        } else if (ch >= 32 && ch <= 126) { // Printable characters
            pushUndo();
            lines[row].insert(col, 1, static_cast<char>(ch));
            col++;
        }
    }
}

// ============================================================================
// 4. WATCH MODE (AUTO-COMPILE ON FILE SAVE)
// ============================================================================
void runWatchMode(const std::string& filepath) {
    if (!fs::exists(filepath)) {
        std::cerr << COL_RED << "Error: File not found: " << filepath << COL_RESET << "\n";
        return;
    }

    auto compileWatchedFile = [&]() {
        std::ifstream inFile(filepath);
        if (!inFile.is_open()) return;
        std::stringstream buffer;
        buffer << inFile.rdbuf();
        compileSource(buffer.str(), extractBaseName(filepath), true);
    };

    std::cout << COL_GREEN << "Watching '" << filepath << "' (Press Ctrl+C to stop)...\n" << COL_RESET;
    auto lastWrite = fs::last_write_time(filepath);
    compileWatchedFile();

    while (true) {
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
        if (!fs::exists(filepath)) continue;
        auto currentWrite = fs::last_write_time(filepath);
        if (currentWrite != lastWrite) {
            lastWrite = currentWrite;
            clearFullScreen();
            std::cout << COL_GREEN << "[Saved] Recompiling '" << filepath << "'...\n" << COL_RESET;
            compileWatchedFile();
        }
    }
}

// ============================================================================
// 5. MAIN ENTRY POINT
// ============================================================================
int main(int argc, char* argv[]) {
    enableAnsiColors();

    if (argc < 2) {
        runInteractiveEditor();
        return 0;
    }

    if (argc == 3 && std::string(argv[1]) == "--watch") {
        runWatchMode(argv[2]);
        return 0;
    }

    bool runAfter = false;
    std::string inputPath = argv[1];
    if (argc == 3 && std::string(argv[1]) == "--run") {
        runAfter = true;
        inputPath = argv[2];
    }

    std::ifstream inFile(inputPath);
    if (!inFile.is_open()) {
        std::cerr << COL_RED << "Error: Could not open source file '" << inputPath << "'\n" << COL_RESET;
        return 1;
    }

    std::stringstream buffer;
    buffer << inFile.rdbuf();
    inFile.close();

    std::string baseName = extractBaseName(inputPath);
    return compileSource(buffer.str(), baseName, runAfter) ? 0 : 1;
}
