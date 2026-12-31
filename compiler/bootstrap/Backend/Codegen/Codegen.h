#ifndef CODEGEN_H
#define CODEGEN_H

    #include "../../Middleend/SyntaxTapeS/SS.h"
    #include "../../Diagnostics/Diagnostics.h"

    typedef struct {
        int Debug;
        int EmitLineDirectives;
        int EmitComments;
        int EmitRuntime;
    } CodegenConfiguration;

    typedef struct {
        CodegenConfiguration Configuration;

        FILE *Output;

        uint32_t ErrorCount;
        uint32_t WarningCount;

        DiagnosticEngine *Diagnostics;
        DiagnosticSpan CurrentSpan;

        int Failed;

        char LastError[256];

        DiagnosticEngine *const *FileDiagnostics;
        const char *const *FileNames;

        size_t FileCount;
        uint32_t CurrentFile;
    } CodegenContext;

    CodegenContext *CodegenCreate(CodegenConfiguration Configuration, FILE *Output);
    void CodegenDestroy(CodegenContext *Context);

    const char *CodegenRuntimeHeaderPath();

    int CodegenGenerate(CodegenContext *Context, SSProgram *Program);

    void CodegenSetFiles(CodegenContext *Context, DiagnosticEngine *const *Diagnostics, const char *const *Names, size_t Count);

    void CodegenSetDiagnostics(CodegenContext *Context, DiagnosticEngine *Diagnostics);
    const char *CodegenGetLastError(const CodegenContext *Context);

#endif
