#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#include "SSSS.h"

#define SS_DECL_STATIC 1
#define SS_DECL_CONST 2

static SSSSSymbol *FindSymbol(SSSSContext *Context, SSSlice Name);

static int IsPascalCase(SSSlice Name) {
    if (!Name.Start || Name.Length == 0)
        return 0;

    if (!isupper((unsigned char) Name.Start[0]))
        return 0;

    for (size_t i = 1; i < Name.Length; i++) {
        unsigned char Character = (unsigned char) Name.Start[i];

        if (!isalnum(Character))
            return 0;
    }
    
    return 1;
}

static int IsCamelCase(SSSlice Name) {
    if (!Name.Start || Name.Length == 0)
        return 0;

    if (!islower((unsigned char) Name.Start[0]))
        return 0;

    for (size_t i = 1; i < Name.Length; i++) {
        unsigned char Character = (unsigned char) Name.Start[i];

        if (!isalnum(Character))
            return 0;
    }
    
    return 1;
}

static int IsUpperSnakeCase(SSSlice Name) {
    if (!Name.Start || Name.Length == 0)
        return 0;

    int PreviousUnderscore = 1;
    int HasLetter = 0;

    for (size_t i = 0; i < Name.Length; i++) {
        unsigned char Character = (unsigned char) Name.Start[i];

        if (Character == '_') {
            if (PreviousUnderscore || i == Name.Length - 1)
                return 0;

            PreviousUnderscore = 1;
            continue;
        }

        if (!isupper(Character) && !isdigit(Character))
            return 0;

        if (isalpha(Character))
            HasLetter = 1;

        PreviousUnderscore = 0;
    }

    return HasLetter;
}

static char *BuildCaseSuggestion(SSSlice Name) {
    if (!Name.Start || Name.Length == 0)
        return NULL;

    char *Result = malloc(Name.Length + 1);
    if (!Result)
        return NULL;

    size_t Start = 0;

    while (Start < Name.Length && Name.Start[Start] == '_')
        Start++;

    if (Start >= Name.Length || !isalpha((unsigned char) Name.Start[Start])) {
        free(Result);

        return NULL;
    }

    int InitialUpper = isupper((unsigned char) Name.Start[Start]);
    int AtWordStart = 1;

    size_t OutputLength = 0;

    for (size_t i = Start; i < Name.Length; i++) {
        unsigned char Character = (unsigned char) Name.Start[i];
        if (Character == '_') {
            AtWordStart = 1;

            continue;
        }

        if (!isalnum(Character)) {
            free(Result);

            return NULL;
        }

        if (isalpha(Character)) {
            if (!AtWordStart && i > Start) {
                unsigned char Previous = (unsigned char) Name.Start[i - 1];
                unsigned char Next = i + 1 < Name.Length ? (unsigned char) Name.Start[i + 1] : 0;

                if ((islower(Previous) && isupper(Character)) || (isdigit(Previous) && isupper(Character)) || (isupper(Previous) && isupper(Character) && Next && islower(Next))) {
                    AtWordStart = 1;
                }
            }

            if (AtWordStart) {
                if (OutputLength == 0) {
                    Result[OutputLength++] = InitialUpper
                        ? (char) toupper(Character)
                        : (char) tolower(Character);
                } else {
                    Result[OutputLength++] = (char) toupper(Character);
                }
            } else {
                Result[OutputLength++] = (char) tolower(Character);
            }

            AtWordStart = 0;
        } else {
            Result[OutputLength++] = (char) Character;
        }
    }

    Result[OutputLength] = '\0';

    SSSlice Candidate = {
        Result,
        OutputLength
    };

    if (!IsPascalCase(Candidate) && !IsCamelCase(Candidate)) {
        free(Result);
        
        return NULL;
    }

    return Result;
}

static void CopySlice(SSSlice Name, char *Buffer, size_t Size) {
    size_t Length = Name.Length < Size - 1 ? Name.Length : Size - 1;

    memcpy(Buffer, Name.Start, Length);

    Buffer[Length] = '\0';
}

static void AddSymbol(SSSSContext *Context, SSSlice Name, uint32_t Traits, uint32_t Line, uint32_t Column) {
    if (Context -> SymbolCount >= Context -> SymbolCapacity) {
        size_t NewCapacity = Context -> SymbolCapacity == 0 ? 64 : Context -> SymbolCapacity * 2;

        SSSSSymbol *Grown = realloc(Context -> Symbols, NewCapacity * sizeof(SSSSSymbol));
        if (!Grown) {
            ReportError(Context, Line, Column, "out of memory", NULL);

            exit(1);
        }

        Context -> Symbols = Grown;
        Context -> SymbolCapacity = NewCapacity;
    }

    if (Context -> EnforceNamingConventions) {
        if (Traits & SSSS_TRAIT_CONST) {
            if (!IsUpperSnakeCase(Name)) {
                ReportWarning(Context, Line, Column, "Constants should be UPPER_SNAKE_CASE.", NULL);
            }
        } else if (!IsCamelCase(Name) && !IsPascalCase(Name)) {
            char *Suggestion = BuildCaseSuggestion(Name);

            const char *Hint = "User-defined identifiers must use PascalCase or camelCase. Other naming styles are reserved for Koboi standard-library identifiers.";

            char *GeneratedHint = NULL;

            if (Suggestion) {
                SSSlice Candidate = {
                    Suggestion,
                    strlen(Suggestion)
                };

                if (FindSymbol(Context, Candidate)) {
                    Hint = "The suggested name already exists in an accessible scope. Choose another PascalCase or camelCase name.";
                } else {
                    const char *Format = "Did you mean \"%s\"? Other naming styles are reserved for Koboi standard-library identifiers";

                    int Required = snprintf(NULL, 0, Format, Suggestion);
                    if (Required >= 0) {
                        GeneratedHint = malloc((size_t) Required + 1);
                        if (GeneratedHint) {
                            snprintf(GeneratedHint, (size_t) Required + 1, Format, Suggestion);

                            Hint = GeneratedHint;
                        }
                    }
                }
            }

            ReportWarning(Context, Line, Column, "Variables should be camelCase or PascalCase.", Hint);

            free(GeneratedHint);
            free(Suggestion);
        }
    }

    SSSSSymbol *Symbol = &Context -> Symbols[Context -> SymbolCount++];

    Symbol -> Name = Name;
    Symbol -> State = SSSS_LIFECYCLE_UNINITIALIZED;
    Symbol -> Traits = Traits;
    Symbol -> ScopeDepth = Context -> CurrentScopeDepth;
    Symbol -> DeclarationLine = Line;
    Symbol -> DeclarationColumn = Column;
    Symbol -> UseCount = 0;
}

static SSSSSymbol *FindSymbol(SSSSContext *Context, SSSlice Name) {
    for (int i = Context -> SymbolCount - 1; i >= 0; i--) {
        SSSSSymbol *Symbol = &Context -> Symbols[i];

        if (Symbol -> Name.Length == Name.Length && memcmp(Symbol -> Name.Start, Name.Start, Name.Length) == 0)
            return Symbol;
    }

    return NULL;
}

SSSSContext *CreateContext() {
    SSSSContext *Context = malloc(sizeof(SSSSContext));
    if (!Context)
        return NULL;

    Context -> Symbols = NULL;
    Context -> SymbolCount = 0;
    Context -> SymbolCapacity = 0;
    Context -> CurrentScopeDepth = 0;
    Context -> ErrorCount = 0;
    Context -> WarningCount = 0;
    Context -> Diagnostics = NULL;
    Context -> EnforceNamingConventions = 1;
    Context -> StrictLinearChecking = 1;

    return Context;
}

void DestroyContext(SSSSContext *Context) {
    if (Context -> Symbols)
        free(Context -> Symbols);

    free(Context);
}

void ReportError(SSSSContext *Context, uint32_t Line, uint32_t Column, const char *Message, const char *Hint) {
    Context -> ErrorCount++;
    if (Context -> Diagnostics) {
        Diagnostic *Entry = DiagnosticError(Context -> Diagnostics, DIAG_STAGE_SSSS, DIAGNOSTIC_SSSS_ANALYSIS, DiagnosticSpanMake(Line, Column, 1), "%s", Message);
        
        if (Hint)
            DiagnosticHint(Entry, "%s", Hint);
    } else
        fprintf(stderr, "[SSSS ERROR] Line %u:%u -> %s\n", Line, Column, Message);
}

void ReportWarning(SSSSContext *Context, uint32_t Line, uint32_t Column, const char *Message, const char *Hint) {
    Context -> WarningCount++;
    if (Context -> Diagnostics) {
        Diagnostic *Entry = DiagnosticWarning(Context -> Diagnostics, DIAG_STAGE_SSSS, DIAGNOSTIC_SSSS_NAMING, DiagnosticSpanMake(Line, Column, 1), "%s", Message);
    
        if (Hint)
            DiagnosticHint(Entry, "%s", Hint);
    } else
        fprintf(stderr, "[SSSS WARN]  Line %u:%u -> %s\n", Line, Column, Message);
}

static void CheckOperandRead(SSSSContext *Context, SSOperand Op, uint32_t Line, uint32_t Column) {
    if (Op.Type != SS_OPERAND_VARIABLE)
        return;

    SSSSSymbol *Symbol = FindSymbol(Context, Op.Variable);
    if (!Symbol) {
        ReportError(Context, Line, Column, "Undeclared variable referenced.", NULL);

        return;
    }

    Symbol -> UseCount++;

    switch (Symbol -> State) {
        case SSSS_LIFECYCLE_UNINITIALIZED:
            ReportError(Context, Line, Column, "Use of uninitialized variable.", NULL);
            
            break;

        case SSSS_LIFECYCLE_MOVED:
            ReportError(Context, Line, Column, "Use of MOVED variable. Ownership was already transferred.", NULL);
            
            break;

        case SSSS_LIFECYCLE_FREED:
            ReportError(Context, Line, Column, "Use of FREED variable. Memory is dead.", NULL);
            
            break;

        default: break;
    }
}

static void ReleaseScopeSymbols(SSSSContext *Context, uint32_t Line, uint32_t Column) {
    while (Context -> SymbolCount > 0) {
        SSSSSymbol *Symbol = &Context -> Symbols[Context -> SymbolCount - 1];

        if (Symbol -> ScopeDepth != Context -> CurrentScopeDepth)
            break;

        if (Context -> StrictLinearChecking && (Symbol -> Traits & SSSS_TRAIT_LINEAR) && Symbol -> UseCount != 1) {
            char Buffer[256];

            snprintf(Buffer, sizeof(Buffer), "Linear variable '%.*s' must be used exactly once. Used %u times.", (int) Symbol -> Name.Length, Symbol -> Name.Start, Symbol -> UseCount);

            ReportError(Context, Line, Column, Buffer, NULL);
        }

        Context -> SymbolCount--;
    }
}

static void HandleScopeEnd(SSSSContext *Context, uint32_t Line, uint32_t Column) {
    ReleaseScopeSymbols(Context, Line, Column);

    if (Context -> CurrentScopeDepth > 0)
        Context -> CurrentScopeDepth--;
}

int AnalyzeProgram(SSSSContext *Context, SSProgram *Program) {
    for (size_t i = 0; i < Program -> Count; i++) {
        SSInstruction *Instruction = &Program -> Instructions[i];

        uint32_t Line = Instruction -> Line;
        uint32_t Column = Instruction -> Column;
        
        switch (Instruction -> Op) {
            case SS_OP_SCOPE_BEGIN:
                Context -> CurrentScopeDepth++;

                break;
                
            case SS_OP_SCOPE_END:
                HandleScopeEnd(Context, Line, Column);

                break;

            case SS_OP_DECLARE: {
                uint32_t Traits = SSSS_TRAIT_NORMAL;

                if (Instruction -> Source2.Type == SS_OPERAND_CONSTANT) {
                    if (Instruction -> Source2.Constant.Int & SS_DECL_STATIC)
                        Traits |= SSSS_TRAIT_STATIC;

                    if (Instruction -> Source2.Constant.Int & SS_DECL_CONST)
                        Traits |= SSSS_TRAIT_CONST;
                }

                if (Context -> CurrentScopeDepth == 0)
                    Traits |= SSSS_TRAIT_GLOBAL;

                AddSymbol(Context, Instruction -> Destination.Variable, Traits, Line, Column);

                break;
            }

            case SS_OP_PARAM: {
                AddSymbol(Context, Instruction -> Destination.Variable, SSSS_TRAIT_NORMAL, Line, Column);

                SSSSSymbol *Parameter = FindSymbol(Context, Instruction -> Destination.Variable);
                if (Parameter)
                    Parameter -> State = SSSS_LIFECYCLE_OWNED;

                break;
            }

            case SS_OP_LOAD:
            case SS_OP_ADDR_OF:
                CheckOperandRead(Context, Instruction -> Source1, Line, Column);

                break;

            case SS_OP_STORE: {
                if (Instruction -> Destination.Type == SS_OPERAND_VARIABLE) {
                    SSSSSymbol *Destination = FindSymbol(Context, Instruction -> Destination.Variable);

                    if (!Destination) {
                        ReportError(Context, Line, Column, "Assignment to undeclared variable.", NULL);

                        break;
                    }

                    if ((Destination -> Traits & SSSS_TRAIT_CONST) && Destination -> State != SSSS_LIFECYCLE_UNINITIALIZED)
                        ReportError(Context, Line, Column, "Cannot reassign a CONST variable.", "CONSTANT variables hold a static value from initialization");

                    Destination -> State = SSSS_LIFECYCLE_OWNED;
                }
                CheckOperandRead(Context, Instruction -> Source1, Line, Column);

                break;
            }

            case SS_OP_MOVE: {
                CheckOperandRead(Context, Instruction -> Source1, Line, Column);
                
                if (Instruction -> Source1.Type == SS_OPERAND_VARIABLE) {
                    SSSSSymbol *Source = FindSymbol(Context, Instruction -> Source1.Variable);
                    if (Source)
                        Source -> State = SSSS_LIFECYCLE_MOVED;
                }

                if (Instruction -> Destination.Type == SS_OPERAND_VARIABLE) {
                    SSSSSymbol *Destination = FindSymbol(Context, Instruction -> Destination.Variable);
                    if (!Destination) {
                        AddSymbol(Context, Instruction -> Destination.Variable, SSSS_TRAIT_NORMAL, Line, Column);
                        
                        Destination = FindSymbol(Context, Instruction -> Destination.Variable);
                    }
                    
                    if (Destination)
                        Destination -> State = SSSS_LIFECYCLE_OWNED;
                }

                break;
            }

            case SS_OP_FREE: {
                CheckOperandRead(Context, Instruction -> Source1, Line, Column);

                if (Instruction -> Source1.Type == SS_OPERAND_VARIABLE) {
                    SSSSSymbol *Source = FindSymbol(Context, Instruction -> Source1.Variable);
                    if (Source) {
                        if (Source -> State == SSSS_LIFECYCLE_FREED)
                            ReportError(Context, Line, Column, "Double free detected.", NULL);

                        Source -> State = SSSS_LIFECYCLE_FREED;
                    }
                }

                break;
            }

            case SS_OP_ADD:
            case SS_OP_SUB:
            case SS_OP_MUL:
            case SS_OP_DIV:
                CheckOperandRead(Context, Instruction -> Source1, Line, Column);
                CheckOperandRead(Context, Instruction -> Source2, Line, Column);

                break;

            default: break;
        }
    }

    ReleaseScopeSymbols(Context, 0, 0);

    #ifdef SS_DEBUG
        printf("[SSSS] Analysis Complete. Errors: %u, Warnings: %u\n", Context -> ErrorCount, Context -> WarningCount);
    #endif

    return Context -> ErrorCount == 0;
}
