#include "../include/linker.h"
#include <algorithm>
#include <cstdlib>
#include <iostream>

using namespace std;

bool Linker::assemble(const string& asmPath, const string& objPath) {
    string cmd = "gcc -x assembler -c \"" + asmPath + "\" -o \"" + objPath + "\"";
    int status = system(cmd.c_str());
    if (status != 0) {
        cerr << "[Assembler Error] Failed to assemble '" << asmPath << "'\n";
        return false;
    }
    return true;
}

bool Linker::link(const string& objPath, const string& exePath) {
    string cmd = "gcc \"" + objPath + "\" -o \"" + exePath + "\"";
    int status = system(cmd.c_str());
    if (status != 0) {
        cerr << "[Linker Error] Failed to link '" << objPath << "' into '" << exePath << "'\n";
        return false;
    }
    return true;
}

bool Linker::buildExecutable(const string& asmPath, const string& objPath, const string& exePath) {
    if (!assemble(asmPath, objPath)) return false;
    if (!link(objPath, exePath)) return false;
    return true;
}

int Linker::runExecutable(const string& exePath) {
#ifdef _WIN32
    string winPath = exePath;
    replace(winPath.begin(), winPath.end(), '/', '\\');
    string cmd = ".\\" + winPath;
    return system(cmd.c_str());
#else
    string cmd = "./\"" + exePath + "\"";
    int status = system(cmd.c_str());
    return status >> 8;
#endif
}
