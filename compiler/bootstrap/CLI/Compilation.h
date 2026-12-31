#ifndef COMPILATION_H
#define COMPILATION_H

    #include <stddef.h>
    #include <stdint.h>

    #include "KoboiC.h"

    typedef struct {
        const char *Path;
        char *Source;

        TokenStream Tokens;

        DiagnosticEngine Diagnostics;

        SSProgram *Program;
    } CompilationFile;

    typedef struct {
        CompilationFile *Files;
        size_t FileCount;

        SSProgram *MergedProgram;
    } Compilation;

#endif