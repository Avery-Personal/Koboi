#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>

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

    //KVMConfiguration __KOBOI_VIRTUAL_MACHINE_CONFIGURATION__ = {0};

    //__KOBOI_VIRTUAL_MACHINE_CONFIGURATION__.DEBUG = 0;
    //__KOBOI_VIRTUAL_MACHINE_CONFIGURATION__.RegisterCount = 0;

    //KoboiVM *__KOBOI_VIRTUAL_MACHINE__ = KVMCreate(__KOBOI_VIRTUAL_MACHINE_CONFIGURATION__);
    //KVMBytecode *__KOBOI_VIRTUAL_MACHINE_BYTECODE__;

    //KVMInitialize(__KOBOI_VIRTUAL_MACHINE__);
    //KVMRun(__KOBOI_VIRTUAL_MACHINE__, __KOBOI_VIRTUAL_MACHINE_BYTECODE__);

    free(Source);

    return 0;
}
