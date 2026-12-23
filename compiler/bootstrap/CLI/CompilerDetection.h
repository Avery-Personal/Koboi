#ifndef COMPILER_DETECTION_H
#define COMPILER_DETECTION_H

    #include "KoboiC.h"

    typedef enum {
        C_COMPILER_NONE,
        C_COMPILER_CLANG,
        C_COMPILER_GCC,
        C_COMPILER_CC,
        C_COMPILER_MSVC
    } CCompiler;

    const char *CompilerName(CCompiler Compiler);
    int CompilerAvailable(const char *Compiler);

    CCompiler DetectCompiler(void);

    char *QuoteArgument(const char *Argument);
    char *CreateExecutableName(const char *SourceFile);
    int CompileCSource(const char *SourceFile, const char *OutputFile, const char *RequestedCompiler, int Debug);

    int FlushCheck(DiagnosticEngine *Diagnostics, int DataCount, ...);

#endif
