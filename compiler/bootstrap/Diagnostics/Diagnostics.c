#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <unistd.h>

#include "Diagnostics.h"

#define COLOR_RESET "\x1b[0m"
#define COLOR_BOLD "\x1b[1m"
#define COLOR_ERROR "\x1b[1;31m"
#define COLOR_WARNING "\x1b[1;95m"
#define COLOR_NOTE "\x1b[1;34m"
#define COLOR_HINT "\x1b[1;36m"
#define COLOR_GUTTER "\x1b[1;34m"

static const char *Paint(DiagnosticEngine *Engine, const char *Sequence) {
    return Engine -> UseColor ? Sequence : "";
}

static const char *LevelName(DiagnosticLevel Level) {
    switch (Level) {
        case DIAG_ERROR: return "error";
        case DIAG_WARNING: return "warning";
        case DIAG_NOTE: return "note";
        case DIAG_HINT: return "hint";

        default: return "diagnostic";
    }
}

static const char *LevelColor(DiagnosticLevel Level) {
    switch (Level) {
        case DIAG_ERROR: return COLOR_ERROR;
        case DIAG_WARNING: return COLOR_WARNING;
        case DIAG_NOTE: return COLOR_NOTE;
        case DIAG_HINT: return COLOR_HINT;

        default: return COLOR_RESET;
    }
}

static char *FormatMessage(const char *Format, va_list Arguments) {
    va_list Copy;

    va_copy(Copy, Arguments);

    int Length = vsnprintf(NULL, 0, Format, Copy);
    if (Length < 0)
        return NULL;

    va_end(Copy);

    char *Buffer = malloc((size_t) Length + 1);
    if (!Buffer)
        return NULL;

    vsnprintf(Buffer, (size_t) Length + 1, Format, Arguments);

    return Buffer;
}

DiagnosticSpan DiagnosticSpanMake(uint32_t Line, uint32_t Column, uint32_t Length) {
    DiagnosticSpan Span = { Line, Column, Length };

    return Span;
}

static void BuildLineIndex(DiagnosticEngine *Engine) {
    if (!Engine -> Source)
        return;

    size_t Lines = 1;

    for (size_t i = 0; i < Engine -> SourceLength; i++) {
        if (Engine -> Source[i] == '\n')
            Lines++;
    }

    Engine -> LineStarts = malloc(sizeof(size_t) * Lines);
    if (!Engine -> LineStarts)
        return;

    Engine -> LineStarts[0] = 0;

    size_t Index = 1;

    for (size_t i = 0; i < Engine -> SourceLength && Index < Lines; i++) {
        if (Engine -> Source[i] == '\n')
            Engine -> LineStarts[Index++] = i + 1;
    }

    Engine -> LineCount = Lines;
}

DiagnosticEngine *DiagnosticsCreate(const char *FileName, const char *Source, size_t SourceLength) {
    DiagnosticEngine *Engine = calloc(1, sizeof(DiagnosticEngine));
    if (!Engine)
        return NULL;

    Engine -> FileName = FileName ? FileName : "<input>";
    Engine -> Source = Source;
    Engine -> SourceLength = Source ? SourceLength : 0;

    Engine -> Stream = stderr;
    Engine -> ErrorLimit = 64;
    Engine -> UseColor = isatty(fileno(stderr)) && !getenv("NO_COLOR");

    BuildLineIndex(Engine);

    return Engine;
}

void DiagnosticsDestroy(DiagnosticEngine *Engine) {
    if (!Engine)
        return;

    for (size_t i = 0; i < Engine -> Count; i++) {
        Diagnostic *Entry = &Engine -> Items[i];

        for (size_t j = 0; j < Entry -> NoteCount; j++)
            free(Entry -> Notes[j].Message);

        free(Entry -> Notes);
        free(Entry -> Message);
    }

    free(Engine -> Items);
    free(Engine -> LineStarts);
    free(Engine);
}

void DiagnosticsSetColor(DiagnosticEngine *Engine, int Enabled) {
    if (Engine)
        Engine -> UseColor = Enabled;
}

void DiagnosticsSetErrorLimit(DiagnosticEngine *Engine, uint32_t Limit) {
    if (Engine)
        Engine -> ErrorLimit = Limit;
}

void DiagnosticsSetWarningsAsErrors(DiagnosticEngine *Engine, int Enabled) {
    if (Engine)
        Engine -> WarningsAsErrors = Enabled;
}

Diagnostic *DiagnosticReport(DiagnosticEngine *Engine, DiagnosticLevel Level, DiagnosticStage Stage, const char *Code, DiagnosticSpan Span, const char *Format, ...) {
    if (!Engine)
        return NULL;

    va_list Arguments;

    va_start(Arguments, Format);

    char *Message = FormatMessage(Format, Arguments);
    if (!Message)
        return NULL;

    va_end(Arguments);

    if (Level == DIAG_WARNING && Engine -> WarningsAsErrors)
        Level = DIAG_ERROR;

    if (Engine -> Count > 0) {
        Diagnostic *Last = &Engine -> Items[Engine -> Count - 1];

        if (Last -> Level == Level && Last -> Stage == Stage && Last -> Span.Line == Span.Line && Last -> Span.Column == Span.Column && Last -> Message && strcmp(Last -> Message, Message) == 0) {
            free(Message);

            return NULL;
        }
    }

    if (Level == DIAG_ERROR) {
        Engine -> ErrorCount++;

        if (Engine -> ErrorLimit && Engine -> ErrorCount > Engine -> ErrorLimit) {
            Engine -> SuppressedCount++;

            free(Message);

            return NULL;
        }
    } else if (Level == DIAG_WARNING) {
        Engine -> WarningCount++;
    }

    if (Engine -> Count >= Engine -> Capacity) {
        size_t NewCapacity = Engine -> Capacity ? Engine -> Capacity * 2 : 16;

        Diagnostic *Grown = realloc(Engine -> Items, sizeof(Diagnostic) * NewCapacity);
        if (!Grown) {
            free(Message);

            return NULL;
        }

        Engine -> Items = Grown;
        Engine -> Capacity = NewCapacity;
    }

    Diagnostic *Entry = &Engine -> Items[Engine -> Count++];

    memset(Entry, 0, sizeof(*Entry));

    Entry -> Level = Level;
    Entry -> Stage = Stage;
    Entry -> Code = Code;
    Entry -> Span = Span;
    Entry -> Message = Message;

    return Entry;
}

static void AddNote(Diagnostic *Entry, DiagnosticLevel Level, DiagnosticSpan Span, const char *Format, va_list Arguments) {
    if (!Entry)
        return;

    char *Message = FormatMessage(Format, Arguments);
    if (!Message)
        return;

    if (Entry -> NoteCount >= Entry -> NoteCapacity) {
        size_t NewCapacity = Entry -> NoteCapacity ? Entry -> NoteCapacity * 2 : 2;

        DiagnosticNote *Grown = realloc(Entry -> Notes, sizeof(DiagnosticNote) * NewCapacity);
        if (!Grown) {
            free(Message);

            return;
        }

        Entry -> Notes = Grown;
        Entry -> NoteCapacity = NewCapacity;
    }

    DiagnosticNote *Note = &Entry -> Notes[Entry -> NoteCount++];

    Note -> Level = Level;
    Note -> Message = Message;
    Note -> Span = Span;
}

void DiagnosticsNote(Diagnostic *Entry, DiagnosticSpan Span, const char *Format, ...) {
    va_list Arguments;

    va_start(Arguments, Format);

    AddNote(Entry, DIAG_NOTE, Span, Format, Arguments);

    va_end(Arguments);
}

void DiagnosticHint(Diagnostic *Entry, const char *Format, ...) {
    va_list Arguments;

    va_start(Arguments, Format);

    AddNote(Entry, DIAG_HINT, DIAGNOSTIC_NO_SPAN, Format, Arguments);

    va_end(Arguments);
}

int DiagnosticsHasErrors(const DiagnosticEngine *Engine) {
    return Engine && Engine -> ErrorCount > 0;
}

uint32_t DiagnosticsErrorCount(const DiagnosticEngine *Engine) {
    return Engine ? Engine -> ErrorCount : 0;
}

uint32_t DiagnosticsWarningCount(const DiagnosticEngine *Engine) {
    return Engine ? Engine -> WarningCount : 0;
}

static int DigitCount(uint32_t Value) {
    int Digits = 1;

    while (Value >= 10) {
        Value /= 10;

        Digits++;
    }

    return Digits;
}

static int GetLine(DiagnosticEngine *Engine, uint32_t Line, const char **Text, size_t *Length) {
    if (Line == 0 || Line > Engine -> LineCount)
        return 0;

    size_t Start = Engine -> LineStarts[Line - 1];
    size_t End = Line < Engine -> LineCount ? Engine -> LineStarts[Line] - 1 : Engine -> SourceLength;
    if (End > Start && Engine -> Source[End - 1] == '\r')
        End--;

    *Text = Engine -> Source + Start;
    *Length = End - Start;

    return 1;
}

static void PrintSnippet(DiagnosticEngine *Engine, DiagnosticSpan Span, int Width, const char *Color) {
    const char *Text;
    size_t Length;

    if (!GetLine(Engine, Span.Line, &Text, &Length))
        return;

    FILE *Out = Engine -> Stream;

    fprintf(Out, "%s%*s |%s\n", Paint(Engine, COLOR_GUTTER), Width, "", Paint(Engine, COLOR_RESET));
    fprintf(Out, "%s%*u |%s ", Paint(Engine, COLOR_GUTTER), Width, Span.Line, Paint(Engine, COLOR_RESET));

    fwrite(Text, 1, Length, Out);
    fputc('\n', Out);

    size_t Column = Span.Column ? Span.Column : 1;

    if (Column > Length + 1)
        Column = Length + 1;

    fprintf(Out, "%s%*s |%s ", Paint(Engine, COLOR_GUTTER), Width, "", Paint(Engine, COLOR_RESET));

    for (size_t i = 0; i + 1 < Column; i++)
        fputc(i < Length && Text[i] == '\t' ? '\t' : ' ', Out);

    size_t Room = Length - (Column - 1);
    size_t Carets = Span.Length ? Span.Length : 1;

    if (Room == 0)
        Room = 1;

    if (Carets > Room)
        Carets = Room;

    fputs(Paint(Engine, Color), Out);

    for (size_t i = 0; i < Carets; i++)
        fputc('^', Out);

    fprintf(Out, "%s\n", Paint(Engine, COLOR_RESET));
}

static void RenderDiagnostic(DiagnosticEngine *Engine, const Diagnostic *Entry) {
    FILE *Out = Engine -> Stream;

    uint32_t MaxLine = Entry -> Span.Line;

    for (size_t i = 0; i < Entry -> NoteCount; i++) {
        if (Entry -> Notes[i].Span.Line > MaxLine)
            MaxLine = Entry -> Notes[i].Span.Line;
    }

    int Width = DigitCount(MaxLine);

    fprintf(Out, "%s%s", Paint(Engine, LevelColor(Entry -> Level)), LevelName(Entry -> Level));

    if (Entry -> Code)
        fprintf(Out, "[%s]", Entry -> Code);

    fprintf(Out, "%s%s: %s%s\n", Paint(Engine, COLOR_RESET), Paint(Engine, COLOR_BOLD), Entry -> Message ? Entry -> Message : "(no message)", Paint(Engine, COLOR_RESET));

    if (Entry -> Span.Line > 0)
        fprintf(Out, "%s%*s-->%s %s:%u:%u\n", Paint(Engine, COLOR_GUTTER), Width, "", Paint(Engine, COLOR_RESET), Engine -> FileName, Entry -> Span.Line, Entry -> Span.Column ? Entry -> Span.Column : 1);
    else
        fprintf(Out, "%s%*s-->%s %s\n", Paint(Engine, COLOR_GUTTER), Width, "", Paint(Engine, COLOR_RESET), Engine -> FileName);

    PrintSnippet(Engine, Entry -> Span, Width, LevelColor(Entry -> Level));

    for (size_t i = 0; i < Entry -> NoteCount; i++) {
        const DiagnosticNote *Note = &Entry -> Notes[i];

        fprintf(Out, "%*s %s=%s %s%s%s: %s\n", Width, "", Paint(Engine, COLOR_GUTTER), Paint(Engine, COLOR_RESET), Paint(Engine, LevelColor(Note -> Level)), LevelName(Note -> Level), Paint(Engine, COLOR_RESET), Note -> Message);

        if (Note -> Span.Line > 0)
            PrintSnippet(Engine, Note -> Span, Width, LevelColor(Note -> Level));
    }

    fputc('\n', Out);
}

void DiagnosticsFlush(DiagnosticEngine *Engine) {
    if (!Engine)
        return;

    for (size_t i = Engine -> Printed; i < Engine -> Count; i++)
        RenderDiagnostic(Engine, &Engine -> Items[i]);

    Engine -> Printed = Engine -> Count;

    fflush(Engine -> Stream);
}

void DiagnosticsPrintSummary(DiagnosticEngine *Engine) {
    if (!Engine || (Engine -> ErrorCount == 0 && Engine -> WarningCount == 0))
        return;

    FILE *Out = Engine -> Stream;

    if (Engine -> ErrorCount > 0) {
        fprintf(Out, "%serror%s: aborting due to %u error%s", Paint(Engine, COLOR_ERROR), Paint(Engine, COLOR_RESET), Engine -> ErrorCount, Engine -> ErrorCount == 1 ? "" : "s");

        if (Engine -> WarningCount > 0)
            fprintf(Out, "; %u warning%s emitted", Engine -> WarningCount, Engine -> WarningCount == 1 ? "" : "s");

        if (Engine -> SuppressedCount > 0)
            fprintf(Out, " (%u more not shown)", Engine -> SuppressedCount);

        fputc('\n', Out);
    } else {
        fprintf(Out, "%swarning%s: %u warning%s emitted\n", Paint(Engine, COLOR_WARNING), Paint(Engine, COLOR_RESET), Engine -> WarningCount, Engine -> WarningCount == 1 ? "" : "s");
    }

    fflush(Out);
}
