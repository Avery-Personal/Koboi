#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <stdbool.h>
#include <string.h>
#include <limits.h>
#include <errno.h>

#include "CompilerDetection.h"
#include "Directory.h"
#include "CLI.h"

//#define LEXER_DEBUG
//#define SS_DEBUG
#include "KoboiC.h"

#ifndef KOBOI_VERSION
    #define KOBOI_VERSION "0.x"
#endif

typedef struct {
    const char *Path;

    uint32_t FileID;

    char *Source;
    size_t SourceLength;

    Lexer Lexer;
    TokenStream Tokens;

    SSProgram *Program;
} SourceFile;

char *ReadFile(const char *Path) {
    FILE *File = fopen(Path, "rb");
    if (!File)
        return NULL;

    fseek(File, 0, SEEK_END);

    long _Size = ftell(File);

    rewind(File);

    char *Buffer = malloc(_Size + 1);

    fread(Buffer, 1, _Size, File);

    Buffer[_Size] = '\0';

    fclose(File);

    return Buffer;
}


char *CreateGeneratedFileName(const char *OutputPath) {
    char *Stem = PathStem(OutputPath);
    if (!Stem)
        return NULL;

    if (Stem[0] == '\0') {
        free(Stem);

        Stem = strdup("koboi_generated");
        if (!Stem)
            return NULL;
    }

    size_t Length = strlen(Stem);

    char *Name = realloc(Stem, Length + 3);
    if (!Name) {
        free(Stem);

        return NULL;
    }

    memcpy(Name + Length, ".c", 3);

    return Name;
}

int main(int argc, char **argv) {
    CLIOptions __CLI__;
    CLIResult __CLI_RESULT__ = CLIParseArguments(argc, argv, &__CLI__);
    if (__CLI_RESULT__ == CLI_RESULT_HELP) {
        CLIPrintHelp(argv[0]);

        return 0;
    }

    if (__CLI_RESULT__ == CLI_RESULT_VERSION) {
        printf("Koboi %s\n", KOBOI_VERSION);

        return 0;
    }

    if (__CLI_RESULT__ != CLI_RESULT_SUCCESS)
        return 1;

    char *FileName = (char *) __CLI__.InputFile;

    char *__EXECUTABLE_FILE__ = NULL;
    char *__C_OUTPUT_FILE__ = NULL;

    if (__CLI__.EmitC) {
        __C_OUTPUT_FILE__ = __CLI__.OutputFile ? strdup(__CLI__.OutputFile) : strdup("koboi_generated.c");
    } else {
        __EXECUTABLE_FILE__ = __CLI__.OutputFile ? strdup(__CLI__.OutputFile) : CreateExecutableName(FileName);
    }

    if (!__C_OUTPUT_FILE__ && !__EXECUTABLE_FILE__) {
        fprintf(stderr, "Koboi: failed to allocate output paths\n");

        return 1;
    }

    int __FAILED__ = 0;

    SourceFile *__FILES__ = calloc((size_t) __CLI__.InputCount, sizeof(SourceFile));
    SSProgram **__SS_PROGRAMS__ = calloc((size_t) __CLI__.InputCount, sizeof(SSProgram *));

    DiagnosticEngine *__DIAGNOSTICS__ = NULL;

    SSProgram *__SYNTAX_TAPES__ = NULL;
    SSSSContext *__SYNTAX_TAPES_SEMANTICS_SYSTEM__ = NULL;

    char *__GENERATED_C_FILE__ = NULL;
    char *__GENERATED_C_DIRECTORY__ = NULL;

    FILE *__OUTPUT_STREAM__ = NULL;

    int __WROTE_C__ = 0;

    Directory __BUILD__ = {0};

    __BUILD__.Keep = __CLI__.KeepTemp;

    if (!__FILES__ || !__SS_PROGRAMS__) {
        fprintf(stderr, "Koboi: failed to allocate source file table");

        __FAILED__ = 1;

        goto Cleanup;
    }

    for (int i = 0; i < __CLI__.InputCount; i++) {
        SourceFile *File = &__FILES__[i];

        File -> Path = __CLI__.InputFiles[i];
        File -> FileID = (uint32_t) i;

        File -> Source = ReadFile(File -> Path);
        if (!File -> Source) {
            fprintf(stderr, "Koboi: failed to read file '%s': %s\n", File -> Path, strerror(errno));

            __FAILED__ = 1;

            goto Cleanup;
        }

        File -> SourceLength = strlen(File -> Source);
    }

    __DIAGNOSTICS__ = DiagnosticsCreate(__FILES__[0].Path, __FILES__[0].Source, __FILES__[0].SourceLength);
    if (!__DIAGNOSTICS__) {
        fprintf(stderr, "Koboi: failed to initialize diagnostics");

        __FAILED__ = 1;

        goto Cleanup;
    }

    for (int i = 1; i < __CLI__.InputCount; i++) {
        SourceFile *File = &__FILES__[i];

        if (!DiagnosticsRegisterSource(__DIAGNOSTICS__, File -> FileID, File -> Path, File -> Source, File -> SourceLength)) {
            fprintf(stderr, "Koboi: failed to register source file '%s'\n", File -> Path);

            __FAILED__ = 1;

            goto Cleanup;
        }
    }

    for (int i = 0; i < __CLI__.InputCount; i++) {
        SourceFile *File = &__FILES__[i];

        File -> Lexer = LexerCreate(File -> Source);
        File -> Lexer.Diagnostics = __DIAGNOSTICS__;
        File -> Lexer.CurrentFile = (char *) File -> Path;
        File -> Tokens = Tokenize(&File -> Lexer);

        if (FlushCheck(__DIAGNOSTICS__, 2, File -> Tokens.Data, File -> Source)) {
            __FAILED__ = 1;

            goto Cleanup;
        }

        File -> Program = LowerSS(&File -> Tokens, File -> FileID);

        if (FlushCheck(__DIAGNOSTICS__, 1, File -> Source)) {
            __FAILED__ = 1;

            goto Cleanup;
        }

        if (!File -> Program) {
            __FAILED__ = 1;

            goto Cleanup;
        }

        __SS_PROGRAMS__[i] = File -> Program;
    }

    __SYNTAX_TAPES__ = SSMerge(__SS_PROGRAMS__, (size_t) __CLI__.InputCount);
    if (!__SYNTAX_TAPES__) {
        __FAILED__ = 1;

        goto Cleanup;
    }

    if (__CLI__.InputCount > 1) {
        for (int i = 0; i < __CLI__.InputCount; i++)
            __FILES__[i].Program = NULL;
    }

    if (__CLI__.InputCount == 1)
        __FILES__[0].Program = NULL;

    for (int i = 0; i < __CLI__.InputCount; i++) {
        __FILES__[i].Program = NULL;
        __SS_PROGRAMS__[i] = NULL;
    }
    
    __SYNTAX_TAPES_SEMANTICS_SYSTEM__ = CreateContext();
    if (!__SYNTAX_TAPES_SEMANTICS_SYSTEM__) {
        __FAILED__ = 1;

        goto Cleanup;
    }

    __SYNTAX_TAPES_SEMANTICS_SYSTEM__ -> Diagnostics = __DIAGNOSTICS__;

    int __SSSS_ERROR__ = AnalyzeProgram(__SYNTAX_TAPES_SEMANTICS_SYSTEM__, __SYNTAX_TAPES__);

    if (FlushCheck(__DIAGNOSTICS__, 1, __FILES__[0].Source)) {
        __FAILED__ = 1;
        goto Cleanup;
    }

    if (!__SSSS_ERROR__) {
        __FAILED__ = 1;

        goto Cleanup;
    }

    if (__CLI__.EmitC) {
        __GENERATED_C_FILE__ = strdup(__C_OUTPUT_FILE__);
        __GENERATED_C_DIRECTORY__ = __GENERATED_C_FILE__ ? PathDirectory(__GENERATED_C_FILE__) : NULL;
    } else if (DirectoryCreate(&__BUILD__)) {
        char *GeneratedName = CreateGeneratedFileName(__EXECUTABLE_FILE__);

        __GENERATED_C_FILE__ = GeneratedName ? DirectoryFile(&__BUILD__, GeneratedName) : NULL;
        __GENERATED_C_DIRECTORY__ = strdup(__BUILD__.Path);

        free(GeneratedName);

        if (__CLI__.Verbose)
            printf("Created build directory: %s\n", __BUILD__.Path);
    } else {
        DiagnosticError(__DIAGNOSTICS__, DIAG_STAGE_CODEGEN, DIAGNOSTIC_CODEGEN_OUTPUT, DIAGNOSTIC_NO_SPAN, "%s", LastError());

        __FAILED__ = 1;
    }

    if (!__FAILED__ && (!__GENERATED_C_FILE__ || !__GENERATED_C_DIRECTORY__)) {
        DiagnosticError(__DIAGNOSTICS__, DIAG_STAGE_CODEGEN, DIAGNOSTIC_CODEGEN_OUTPUT, DIAGNOSTIC_NO_SPAN, "failed to allocate output paths");

        __FAILED__ = 1;
    }

    if (!__FAILED__ && !InstallRuntime(argv[0], CodegenRuntimeHeaderPath(), __GENERATED_C_DIRECTORY__)) {
        DiagnosticError(__DIAGNOSTICS__, DIAG_STAGE_CODEGEN, DIAGNOSTIC_CODEGEN_OUTPUT, DIAGNOSTIC_NO_SPAN, "failed to install the runtime header: %s", LastError());

        __FAILED__ = 1;
    }

     if (!__FAILED__) {
        __OUTPUT_STREAM__ = fopen(__GENERATED_C_FILE__, "w");

        if (!__OUTPUT_STREAM__) {
            DiagnosticError(__DIAGNOSTICS__, DIAG_STAGE_CODEGEN, DIAGNOSTIC_CODEGEN_OUTPUT, DIAGNOSTIC_NO_SPAN, "failed to open output file '%s': %s", __GENERATED_C_FILE__, strerror(errno));

            __FAILED__ = 1;
        } else {
            __WROTE_C__ = 1;
        }
    }

    if (!__FAILED__) {
        CodegenConfiguration __CODEGEN_CONFIGURATION__ = {
            .Debug = 0,
            .EmitLineDirectives = 1,
            .EmitComments = 1,
            .EmitRuntime = 1
        };

        CodegenContext *__CODEGEN__ = CodegenCreate(__CODEGEN_CONFIGURATION__, __OUTPUT_STREAM__);
        if (!__CODEGEN__) {
            DiagnosticError(__DIAGNOSTICS__, DIAG_STAGE_CODEGEN, DIAGNOSTIC_CODEGEN_FAILURE, DIAGNOSTIC_NO_SPAN, "failed to initialize C code generator");

            __FAILED__ = 1;
        } else {
            CodegenSetDiagnostics(__CODEGEN__, __DIAGNOSTICS__);

            if (!CodegenGenerate(__CODEGEN__, __SYNTAX_TAPES__))
                __FAILED__ = 1;

            CodegenDestroy(__CODEGEN__);
        }
    }

    if (__OUTPUT_STREAM__) {
        fclose(__OUTPUT_STREAM__);

        __OUTPUT_STREAM__ = NULL;
    }

    DiagnosticsFlush(__DIAGNOSTICS__);

    if (DiagnosticsHasErrors(__DIAGNOSTICS__))
        __FAILED__ = 1;

    if (__FAILED__)
        DiagnosticsPrintSummary(__DIAGNOSTICS__);

    Cleanup:
        if (__OUTPUT_STREAM__)
            fclose(__OUTPUT_STREAM__);

        if (__SYNTAX_TAPES_SEMANTICS_SYSTEM__)
            DestroyContext(__SYNTAX_TAPES_SEMANTICS_SYSTEM__);

        if (__SYNTAX_TAPES__) {
            SSDestroy(__SYNTAX_TAPES__);

            free(__SYNTAX_TAPES__);
        }

        if (__FILES__) {
            for (int i = 0; i < __CLI__.InputCount; i++) {
                if (__FILES__[i].Program) {
                    SSDestroy(__FILES__[i].Program);

                    free(__FILES__[i].Program);
                }

                free(__FILES__[i].Tokens.Data);
                free(__FILES__[i].Source);
            }
        }

        free(__SS_PROGRAMS__);
        free(__FILES__);

        if (__DIAGNOSTICS__)
            DiagnosticsDestroy(__DIAGNOSTICS__);

        int __RESULT__ = __FAILED__ ? 1 : 0;

        if (!__FAILED__) {
            if (__CLI__.EmitC)
                printf("Generated C source: %s\n", __GENERATED_C_FILE__);
            else
                __RESULT__ = CompileCSource(__GENERATED_C_FILE__, __EXECUTABLE_FILE__, __CLI__.CompilerName, __CLI__.Debug);
        }

        if (__BUILD__.Path) {
            if (__BUILD__.Keep)
                printf("Kept build directory: %s\n", __BUILD__.Path);
            else if (__RESULT__ != 0 && __WROTE_C__)
                fprintf(stderr, "Koboi: the build directory is removed after a failed build; pass --keep-temp to inspect the generated C\n");

            int __KEPT__ = __BUILD__.Keep;

            if (!DirectoryDestroy(&__BUILD__))
                fprintf(stderr, "Koboi: warning: %s\n", LastError());
            else if (__CLI__.Verbose && !__KEPT__)
                printf("Removed build directory\n");
        }

        free(__GENERATED_C_FILE__);
        free(__GENERATED_C_DIRECTORY__);
        free(__C_OUTPUT_FILE__);
        free(__EXECUTABLE_FILE__);

    return __RESULT__;
}
