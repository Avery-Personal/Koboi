#ifndef DIAGNOSTICS_H
#define DIAGNOSTICS_H

    #include <stdio.h>
    #include <stdint.h>
    #include <stddef.h>

    #if defined(__GNUC__) || defined(__clang__)
        #define DIAGNOSTIC_PRINTF(Format, First) __attribute__((format(printf, Format, First)))
    #else
        #define DIAGNOSTIC_PRINTF(Format, First)
    #endif

    #define DIAGNOSTIC_LEXER_INVALID_CHARACTER "L0001"
    #define DIAGNOSTIC_LEXER_UNTERMINATED_STRING "L0002"
    #define DIAGNOSTIC_LEXER_NEWLINE_IN_STRING "L0003"
    #define DIAGNOSTIC_LEXER_INVALID_ESCAPE "L0004"
    #define DIAGNOSTIC_LEXER_INVALID_CHAR_LITERAL "L0005"
    #define DIAGNOSTIC_LEXER_INVALID_NUMBER "L0006"
    #define DIAGNOSTIC_LEXER_REPEATED_EQUALS "L0007"
    #define DIAGNOSTIC_LEXER_DUPLICATE_KEYWORD "L0008"
    #define DIAGNOSTIC_LEXER_UNCLOSED_BRACE "L0009"

    #define DIAGNOSTIC_SS_SYNTAX "S0001"

    #define DIAGNOSTIC_SSSS_ANALYSIS "A0001"
    #define DIAGNOSTIC_SSSS_NAMING "A0002"

    #define DIAGNOSTIC_CODEGEN_FAILURE "C0001"
    #define DIAGNOSTIC_CODEGEN_UNSUPPORTED "C0002"
    #define DIAGNOSTIC_CODEGEN_INVALID_PROGRAM  "C0003"
    #define DIAGNOSTIC_CODEGEN_OUTPUT "C0004"

    typedef enum {
        DIAG_ERROR,
        DIAG_WARNING,
        DIAG_NOTE,
        DIAG_HINT,
    } DiagnosticLevel;

    typedef enum {
        DIAG_STAGE_LEXER,
        DIAG_STAGE_SS,
        DIAG_STAGE_SSSS,
        DIAG_STAGE_CODEGEN,

        DIAG_STAGE_COUNT
    } DiagnosticStage;

    typedef struct {
        uint32_t FileID;

        uint32_t Line;
        uint32_t Column;
        uint32_t Length;
    } DiagnosticSpan;

    typedef struct {
        DiagnosticLevel Level;

        char *Message;

        DiagnosticSpan Span;
    } DiagnosticNote;

    typedef struct {
        DiagnosticLevel Level;
        DiagnosticStage Stage;

        const char *Code;

        DiagnosticSpan Span;

        char *Message;

        DiagnosticNote *Notes;

        size_t NoteCount;
        size_t NoteCapacity;
    } Diagnostic;

    typedef struct {
        uint32_t FileID;

        const char *FileName;

        const char *Source;
        size_t SourceLength;

        size_t *LineStarts;
        size_t LineCount;
    } DiagnosticSource;

    typedef struct {
        DiagnosticSource *Sources;

        size_t SourceCount;
        size_t SourceCapacity;

        Diagnostic *Items;

        size_t Count;
        size_t Capacity;
        size_t Printed;

        uint32_t ErrorCount;
        uint32_t WarningCount;
        uint32_t SuppressedCount;

        uint32_t ErrorLimit;

        int UseColor;
        int WarningsAsErrors;

        FILE *Stream;
    } DiagnosticEngine;

    #define DIAGNOSTIC_NO_SPAN DiagnosticSpanMake(0, 0, 0)

    DiagnosticSpan DiagnosticSpanMake(uint32_t Line, uint32_t Column, uint32_t Length);
    DiagnosticSpan DiagnosticSpanMakeForFile(uint32_t FileID, uint32_t Line, uint32_t Column, uint32_t Length);

    DiagnosticEngine *DiagnosticsCreate(const char *FileName, const char *Source, size_t SourceLength);
    void DiagnosticsDestroy(DiagnosticEngine *Engine);

    int DiagnosticsRegisterSource(DiagnosticEngine *Engine, uint32_t FileID, const char *FileName, const char *Source, size_t SourceLength);

    void DiagnosticsSetColor(DiagnosticEngine *Engine, int Enabled);
    void DiagnosticsSetErrorLimit(DiagnosticEngine *Engine, uint32_t Limit);
    void DiagnosticsSetWarningsAsErrors(DiagnosticEngine *Engine, int Enabled);

    Diagnostic *DiagnosticReport(DiagnosticEngine *Engine, DiagnosticLevel Level, DiagnosticStage Stage, const char *Code, DiagnosticSpan Span, const char *Format, ...) DIAGNOSTIC_PRINTF(6, 7);

    void DiagnosticsNote(Diagnostic *Entry, DiagnosticSpan Span, const char *Format, ...) DIAGNOSTIC_PRINTF(3, 4);
    void DiagnosticHint(Diagnostic *Entry, const char *Format, ...) DIAGNOSTIC_PRINTF(2, 3);

    #define DiagnosticError(Engine, Stage, Code, Span, ...) DiagnosticReport((Engine), DIAG_ERROR, (Stage), (Code), (Span), __VA_ARGS__)
    #define DiagnosticWarning(Engine, Stage, Code, Span, ...) DiagnosticReport((Engine), DIAG_WARNING, (Stage), (Code), (Span), __VA_ARGS__)

    int DiagnosticsHasErrors(const DiagnosticEngine *Engine);

    uint32_t DiagnosticsErrorCount(const DiagnosticEngine *Engine);
    uint32_t DiagnosticsWarningCount(const DiagnosticEngine *Engine);

    void DiagnosticsFlush(DiagnosticEngine *Engine);
    void DiagnosticsPrintSummary(DiagnosticEngine *Engine);

#endif