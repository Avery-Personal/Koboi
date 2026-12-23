#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <errno.h>

//#define LEXER_DEBUG
//#define SS_DEBUG
#include "KoboiC.h"

// This is probably not an effecient way to do this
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

int main(int argc, char **argv) {
    if (argc <= 1) {
        printf("Usage: %s <FILE>", argv[0]);

        return 1;
    }

    char *FileName = argv[1];

    char *Source = ReadFile(FileName);
    if (!Source) {
        printf("Failed to read file: %s\n", FileName);
        
        return 1;
    }
    
    DiagnosticEngine *__DIAGNOSTICS__ = DiagnosticsCreate(FileName, Source, strlen(Source));

    Lexer __LEXER__ = LexerCreate(Source);

    __LEXER__.Diagnostics = __DIAGNOSTICS__;
    __LEXER__.CurrentFile = FileName;

    TokenStream __TOKENS__ = Tokenize(&__LEXER__);

    if (FlushCheck(__DIAGNOSTICS__, 2, __TOKENS__.Data, Source))
        return 1;

    SSProgram *__SYNTAX_TAPES__ = LowerSS(&__TOKENS__);

    if (FlushCheck(__DIAGNOSTICS__, 1, Source))
        return 1;

    if (!__SYNTAX_TAPES__) {
        free(Source);

        return 1;
    }

    SSSSContext *__SYNTAX_TAPES_SEMANTICS_SYSTEM__ = CreateContext();
    if (!__SYNTAX_TAPES_SEMANTICS_SYSTEM__) {
        SSDestroy(__SYNTAX_TAPES__);

        free(__SYNTAX_TAPES__);
        free(Source);

        return 1;
    }

    __SYNTAX_TAPES_SEMANTICS_SYSTEM__ -> Diagnostics = __DIAGNOSTICS__;

    int __SSSS_ERROR__ = AnalyzeProgram(__SYNTAX_TAPES_SEMANTICS_SYSTEM__, __SYNTAX_TAPES__);

    if (FlushCheck(__DIAGNOSTICS__, 1, Source))
        return 1;

    if (!__SSSS_ERROR__) {
        DestroyContext(__SYNTAX_TAPES_SEMANTICS_SYSTEM__);
        SSDestroy(__SYNTAX_TAPES__);

        free(__SYNTAX_TAPES__);
        free(Source);

        return 1;
    }

    const char *__OUTPUT_FILE__ = argc >= 3 ? argv[2] : "koboi_generated.c";

    FILE *__OUTPUT_STREAM__ = fopen(__OUTPUT_FILE__, "w");
    if (!__OUTPUT_STREAM__) {
        DiagnosticError(__DIAGNOSTICS__, DIAG_STAGE_CODEGEN, DIAGNOSTIC_CODEGEN_OUTPUT, DIAGNOSTIC_NO_SPAN, "failed to open output file '%s': %s", __OUTPUT_FILE__, strerror(errno));

        DiagnosticsFlush(__DIAGNOSTICS__);
        DiagnosticsPrintSummary(__DIAGNOSTICS__);
        DiagnosticsDestroy(__DIAGNOSTICS__);

        DestroyContext(__SYNTAX_TAPES_SEMANTICS_SYSTEM__);
        SSDestroy(__SYNTAX_TAPES__);

        free(__SYNTAX_TAPES__);
        free(__TOKENS__.Data);
        free(Source);

        return 1;
    }

    CodegenConfiguration __CODEGEN_CONFIGURATION__ = {
        .Debug = 0,
        .EmitLineDirectives = 1,
        .EmitComments = 1,
        .EmitRuntime = 1
    };

    CodegenContext *__CODEGEN__ = CodegenCreate(__CODEGEN_CONFIGURATION__, __OUTPUT_STREAM__);

    if (!__CODEGEN__) {
        DiagnosticError(__DIAGNOSTICS__, DIAG_STAGE_CODEGEN, DIAGNOSTIC_CODEGEN_FAILURE, DIAGNOSTIC_NO_SPAN, "failed to initialize C code generator");
    } else {
        CodegenSetDiagnostics(__CODEGEN__, __DIAGNOSTICS__);
        CodegenGenerate(__CODEGEN__, __SYNTAX_TAPES__);
        CodegenDestroy(__CODEGEN__);
    }

    fclose(__OUTPUT_STREAM__);

    DiagnosticsFlush(__DIAGNOSTICS__);

    int __CODEGEN_FAILED__ = DiagnosticsHasErrors(__DIAGNOSTICS__);
    if (__CODEGEN_FAILED__)
        DiagnosticsPrintSummary(__DIAGNOSTICS__);

    DiagnosticsDestroy(__DIAGNOSTICS__);
    DestroyContext(__SYNTAX_TAPES_SEMANTICS_SYSTEM__);
    SSDestroy(__SYNTAX_TAPES__);

    free(__SYNTAX_TAPES__);
    free(__TOKENS__.Data);
    free(Source);

    if (__CODEGEN_FAILED__)
        return 1;

    printf("Generated C source: %s\n", __OUTPUT_FILE__);

    return 0;
}
