#ifndef LINKER_H
#define LINKER_H

#include <string>

using namespace std;

class Linker {
public:
    static bool assemble(const string& asmPath, const string& objPath);
    static bool link(const string& objPath, const string& exePath);
    static bool buildExecutable(const string& asmPath, const string& objPath, const string& exePath);
    static int runExecutable(const string& exePath);
};

#endif // LINKER_H
