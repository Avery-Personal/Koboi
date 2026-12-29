#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <limits.h>

#include "CompilerDetection.h"

const char *CompilerName(CCompiler Compiler) {
    switch (Compiler) {
        case C_COMPILER_CLANG: return "Clang";
        case C_COMPILER_GCC: return "GCC";
        case C_COMPILER_CC: return "CC";
        case C_COMPILER_MSVC:  return "MSVC";
        
        default: return "None";
    }
}

int CompilerAvailable(const char *Compiler) {
    char Command[256];

    #ifdef _WIN32
        snprintf(Command, sizeof(Command), "where %s >NUL 2>&1", Compiler);
    #else
        snprintf(Command, sizeof(Command), "command -v %s >/dev/null 2>&1", Compiler);
    #endif

    return system(Command) == 0;
}

CCompiler DetectCompiler(void) {
    if (CompilerAvailable("clang"))
        return C_COMPILER_CLANG;

    if (CompilerAvailable("gcc"))
        return C_COMPILER_GCC;

    if (CompilerAvailable("cc"))
        return C_COMPILER_CC;

    #ifdef _WIN32
        if (CompilerAvailable("cl"))
            return C_COMPILER_MSVC;
    #endif

    return C_COMPILER_NONE;
}

char *QuoteArgument(const char *Argument) {
    #ifdef _WIN32
        size_t Length = strlen(Argument);
        char *Result = malloc(Length * 2 + 3);
        if (!Result)
            return NULL;

        size_t Position = 0;
        size_t Backslashes = 0;

        Result[Position++] = '"';

        for (size_t i = 0; i < Length; i++) {
            if (Argument[i] == '\\') {
                Backslashes++;

                continue;
            }

            if (Argument[i] == '"') {
                for (size_t j = 0; j < Backslashes * 2 + 1; j++)
                    Result[Position++] = '\\';

                Result[Position++] = '"';
                Backslashes = 0;

                continue;
            }

            for (size_t j = 0; j < Backslashes; j++)
                Result[Position++] = '\\';

            Backslashes = 0;
            Result[Position++] = Argument[i];
        }

        for (size_t j = 0; j < Backslashes * 2; j++)
            Result[Position++] = '\\';

        Result[Position++] = '"';
        Result[Position] = '\0';

        return Result;
    #else
        size_t Length = strlen(Argument);
        char *Result = malloc(Length * 4 + 3);
        if (!Result)
            return NULL;

        size_t Position = 0;

        Result[Position++] = '\'';

        for (size_t i = 0; i < Length; i++) {
            if (Argument[i] == '\'') {
                memcpy(Result + Position, "'\\''", 4);

                Position += 4;
            } else {
                Result[Position++] = Argument[i];
            }
        }

        Result[Position++] = '\'';
        Result[Position] = '\0';

        return Result;
    #endif
}

char *CreateExecutableName(const char *SourceFile) {
    size_t Length = strlen(SourceFile);

    char *Output = malloc(Length + 5);
    if (!Output)
        return NULL;

    memcpy(Output, SourceFile, Length + 1);

    char *Extension = strrchr(Output, '.');
    if (Extension && (!strrchr(Output, '/') || Extension > strrchr(Output, '/'))) {
        *Extension = '\0';
    }

    #ifdef _WIN32
        strcat(Output, ".exe");
    #endif

    return Output;
}

int CompileCSource(const char *SourceFile, const char *OutputFile, const char *RequestedCompiler, int Debug) {
    CCompiler Compiler = C_COMPILER_NONE;

    if (RequestedCompiler) {
        if (strcmp(RequestedCompiler, "clang") == 0)
            Compiler = C_COMPILER_CLANG;
        else if (strcmp(RequestedCompiler, "gcc") == 0)
            Compiler = C_COMPILER_GCC;
        else if (strcmp(RequestedCompiler, "cc") == 0)
            Compiler = C_COMPILER_CC;
    #ifdef _WIN32
        else if (strcmp(RequestedCompiler, "msvc") == 0)
            Compiler = C_COMPILER_MSVC;
    #endif
        else {
            fprintf(stderr,
                    "koboi: unsupported C compiler '%s'\n",
                    RequestedCompiler);
            return 1;
        }

        const char *Executable =
            Compiler == C_COMPILER_CLANG ? "clang" :
            Compiler == C_COMPILER_GCC ? "gcc" :
            Compiler == C_COMPILER_CC ? "cc" : "cl";

        if (!CompilerAvailable(Executable)) {
            fprintf(stderr,
                    "koboi: requested compiler '%s' was not found\n",
                    RequestedCompiler);
            return 1;
        }
    } else {
        Compiler = DetectCompiler();
    }
    if (Compiler == C_COMPILER_NONE) {
        fprintf(stderr, "No C compiler detected. Please download a known C compiler to use this version of Koboi.");

        return 1;
    }

    char *QuotedSource = QuoteArgument(SourceFile);
    char *QuotedOutput = QuoteArgument(OutputFile);

    if (!QuotedSource || !QuotedOutput) {
        free(QuotedSource);
        free(QuotedOutput);

        fprintf(stderr, "Failed to allocate compiler arguments.\n");
        
        return 1;
    }

    printf("Detected C compiler: %s\n", CompilerName(Compiler));

    char *Command = NULL;
    size_t CommandSize = strlen(QuotedSource) + strlen(QuotedOutput) + 256;

    Command = malloc(CommandSize);
    if (!Command) {
        free(QuotedSource);
        free(QuotedOutput);

        return 1;
    }

    #ifdef _WIN32
        if (Compiler == C_COMPILER_MSVC) {
            snprintf(Command, CommandSize, "cl /nologo /std:c11 /w /W4 %s %s bcrypt.lib /Fe:%s", Debug ? "/Zi" : "", QuotedSource, QuotedOutput);
        } else {
            const char *CompilerExecutable = Compiler == C_COMPILER_CLANG ? "clang" : Compiler == C_COMPILER_GCC ? "gcc" : "cc";

            snprintf(Command, CommandSize, "%s -std=c11 -w -Wall -Wextra %s %s -o %s -lbcrypt", CompilerExecutable, Debug ? "-g" : "",QuotedSource, QuotedOutput);
        }
    #else
        const char *CompilerExecutable = Compiler == C_COMPILER_CLANG ? "clang" : Compiler == C_COMPILER_GCC ? "gcc" : "cc";

        snprintf(Command, CommandSize, "%s -std=c11 -w -Wall -Wextra %s %s -o %s", CompilerExecutable, Debug ? "-g" : "", QuotedSource, QuotedOutput);
    #endif

    int Result = system(Command);

    free(Command);
    free(QuotedSource);
    free(QuotedOutput);

    if (Result != 0) {
        fprintf(stderr, "C compilation failed.");
        
        return 1;
    }

    return 0;
}

int FlushCheck(DiagnosticEngine *Diagnostics, int DataCount, ...) {
    DiagnosticsFlush(Diagnostics);

    va_list Arguments;
    va_start(Arguments, DataCount);

    if (DiagnosticsHasErrors(Diagnostics)) {
        DiagnosticsPrintSummary(Diagnostics);
        DiagnosticsDestroy(Diagnostics);

        for (int i = 0; i < DataCount; i++) {
            free(va_arg(Arguments, void *));
        }

        va_end(Arguments);

        return 1;
    }

    va_end(Arguments);

    return 0;
}
