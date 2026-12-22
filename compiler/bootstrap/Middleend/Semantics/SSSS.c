#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#include "SSSS.h"

#define SS_DECL_STATIC 1
#define SS_DECL_CONST 2

static int IsPascalCase(const char *String) {
    if (!String || !isupper(String[0]))
        return 0;
    
    for (int i = 1; String[i]; i++) {
        if (String[i] == '_')
            return 0;
    }
    
    return 1;
}

static int IsCamelCase(const char *String) {
    if (!String || !islower(String[0]))
        return 0;
    
    for (int i = 1; String[i]; i++) {
        if (String[i] == '_')
            return 0;
    }
    
    return 1;
}

static int IsUpperSnakeCase(const char *String) {
    if (!String)
        return 0;

    for (int i = 0; String[i]; i++) {
        if (!isupper(String[i]) && !isdigit(String[i]) && String[i] != '_')
            return 0;
    }

    return 1;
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
            fprintf(stderr, "[SSSS] out of memory\n");

            exit(1);
        }

        Context -> Symbols = Grown;
        Context -> SymbolCapacity = NewCapacity;
    }

    if (Context -> EnforceNamingConventions) {
        char Buffer[128];

        CopySlice(Name, Buffer, sizeof(Buffer));

        if (Traits & SSSS_TRAIT_CONST) {
            if (!IsUpperSnakeCase(Buffer))
                ReportWarning(Context, Line, Column, "Constants should be UPPER_SNAKE_CASE.", NULL);
        } else if (!IsCamelCase(Buffer) && !IsPascalCase(Buffer)) {
            ReportWarning(Context, Line, Column, "Variables should be camelCase or PascalCase.", NULL);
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
