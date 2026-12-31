#include <stdio.h>
#include <stdlib.h>
#include <string.h>

//#define SS_DEBUG
#include "SS.h"
#include "../../Common/KoboiBuiltins.h"
#include "../../Common/KoboiRuntime.h"

static uint32_t EmitLine = 0;
static uint32_t EmitColumn = 0;
static uint32_t EmitOffset = 0;

typedef struct {
    SSOperand Base;
    SSOperand Selector;

    int IsMemory;
} SSLValue;

static int LowerMatch(SSContext *Context);
static int LowerSimpleStatement(SSContext *Context);

static void ReportError(SSContext *Context, const char *Message);

#define SS_DECL_STATIC 1
#define SS_DECL_CONST 2

#define SS_FREE_SCOPE 1
#define SS_FREE_OVERWRITE 2

typedef struct {
    const char *Start;
    uint32_t Length;

    uint32_t Scope;

    SSOwnershipKind Kind;

    int Pinned;
    int IsEnumType;
} SSSymbol;

static SSSymbol *Symbols = NULL;

static size_t SymbolCount = 0;
static size_t SymbolCapacity = 0;

static SSSymbol *FindSymbolEntry(const char *Name, uint32_t Length) {
    for (size_t i = SymbolCount; i > 0; i--) {
        if (Symbols[i - 1].Length == Length && memcmp(Symbols[i - 1].Start, Name, Length) == 0)
            return &Symbols[i - 1];
    }

    return NULL;
}

static int IsDeclared(const char *Name, uint32_t Length) {
    return FindSymbolEntry(Name, Length) != NULL;
}

static SSSymbol *DeclareSymbol(SSContext *Context, const char *Name, uint32_t Length, SSOwnershipKind Kind, int Pinned) {
    if (SymbolCount >= SymbolCapacity) {
        size_t NewCapacity = SymbolCapacity ? SymbolCapacity * 2 : 64;

        SSSymbol *Grown = realloc(Symbols, sizeof(SSSymbol) * NewCapacity);
        if (!Grown) {
            ReportError(Context, "out of memory");

            exit(1);
        }

        Symbols = Grown;
        SymbolCapacity = NewCapacity;
    }

    SSSymbol *Entry = &Symbols[SymbolCount++];

    Entry -> Start = Name;
    Entry -> Length = Length;
    Entry -> Scope = Context -> CurrentScope;
    Entry -> Kind = Kind;
    Entry -> Pinned = Pinned;
    Entry -> IsEnumType = 0;

    return Entry;
}

static void ReleaseSymbols(uint32_t Scope) {
    while (SymbolCount > 0 && Symbols[SymbolCount - 1].Scope == Scope)
        SymbolCount--;
}

const char *SSOpToString(SSOp Op) {
    switch (Op) {
        case SS_OP_NOP: return "NOP";
        case SS_OP_DECLARE: return "DECLARE";
        case SS_OP_CONST: return "CONST";
        case SS_OP_LOAD: return "LOAD";
        case SS_OP_STORE: return "STORE";
        case SS_OP_LOAD_MEM: return "LOAD_MEM";
        case SS_OP_STORE_MEM: return "STORE_MEM";
        case SS_OP_ADDR_OF: return "ADDR_OF";
        case SS_OP_COPY: return "COPY";
        case SS_OP_MOVE: return "MOVE";
        case SS_OP_FREE: return "FREE";
        case SS_OP_ADD: return "ADD";
        case SS_OP_SUB: return "SUB";
        case SS_OP_MUL: return "MUL";
        case SS_OP_DIV: return "DIV";
        case SS_OP_MOD: return "MOD";
        case SS_OP_EQ: return "EQ";
        case SS_OP_NE: return "NE";
        case SS_OP_GT: return "GT";
        case SS_OP_GE: return "GE";
        case SS_OP_LT: return "LT";
        case SS_OP_LE: return "LE";
        case SS_OP_AND: return "AND";
        case SS_OP_OR: return "OR";
        case SS_OP_NOT: return "NOT";
        case SS_OP_LABEL: return "LABEL";
        case SS_OP_JMP: return "JMP";
        case SS_OP_JMP_IF: return "JMP_IF";
        case SS_OP_JMP_IF_NOT: return "JMP_IF_NOT";
        case SS_OP_CALL: return "CALL";
        case SS_OP_CALL_INDIRECT: return "CALL_INDIRECT";
        case SS_OP_RET: return "RET";
        case SS_OP_SYS: return "SYS";
        case SS_OP_PARAM: return "PARAM";
        case SS_OP_ARG: return "ARG";
        case SS_OP_SCOPE_BEGIN: return "SCOPE_BEGIN";
        case SS_OP_SCOPE_END: return "SCOPE_END";
        case SS_OP_LINE: return "LINE";
        case SS_OP_NOP_DEBUG: return "NOP_DEBUG";

        default: return "UNKNOWN";
    }
}

static void FreeOperand(SSOperand *Operand) {
    if (Operand -> Type == SS_OPERAND_CONSTANT && Operand -> Constant.Kind == CONST_STRING && Operand -> Constant.String) {
        free((void *) Operand -> Constant.String);

        Operand -> Constant.String = NULL;
    }
}

SSProgram SSCreate(void) {
    SSProgram Program = {0};

    return Program;
}

void SSDestroy(SSProgram *Program) {
    if (!Program)
        return;

    for (size_t i = 0; i < Program -> Count; i++) {
        FreeOperand(&Program -> Instructions[i].Destination);
        FreeOperand(&Program -> Instructions[i].Source1);
        FreeOperand(&Program -> Instructions[i].Source2);
    }

    free(Program -> Instructions);

    Program -> Instructions = NULL;
    Program -> Count = 0;
    Program -> Capacity = 0;
    Program -> NextLabel = 0;
}

SSContext *SSContextCreate(TokenStream *Tokens, SSProgram *Program) {
    SSContext *Context = calloc(1, sizeof(SSContext));
    if (!Context)
        return NULL;

    Context -> Tokens = Tokens;
    Context -> Program = Program;

    Context -> LoopDepth = 0;

    Context -> CurrentScope = 0;
    Context -> NextScope = 1;

    Context -> PanicMode = 0;

    return Context;
}

void SSContextDestroy(SSContext *Context) {
    free(Context);
}

static void Emit(SSContext *Context, SSOp Op, SSOperand Destination, SSOperand S1, SSOperand S2) {
    SSProgram *Program = Context -> Program;

    if (Program -> Count >= Program -> Capacity) {
        size_t NewCapacity = Program -> Capacity ? Program -> Capacity * 2 : 64;

        SSInstruction *Grown = realloc(Program -> Instructions, sizeof(SSInstruction) * NewCapacity);
        if (!Grown) {
            ReportError(Context, "out of memory\n");

            exit(1);
        }

        Program -> Instructions = Grown;
        Program -> Capacity = NewCapacity;
    }

    SSInstruction Instruction = {
        .Op = Op,

        .Destination = Destination,
        .Source1 = S1,
        .Source2 = S2,

        .FileID = Context -> FileID,

        .Line = Context -> CurrentLine,
        .Column = Context -> CurrentColumn,
        .Offset = Context -> CurrentOffset
    };

    Program -> Instructions[Program -> Count++] = Instruction;

    #ifdef SS_DEBUG
        SSPrintInstruction(&Instruction, Program -> Count - 1);
    #endif
}

SSOperand OperandNone(void) {
    SSOperand Op = {0};

    Op.Type = SS_OPERAND_NONE;

    return Op;
}

SSOperand OperandVariable(const char *Name, uint32_t Length) {
    SSOperand Op = {0};

    Op.Type = SS_OPERAND_VARIABLE;
    Op.Variable.Start = Name;
    Op.Variable.Length = Length;

    return Op;
}

SSOperand OperandSymbol(const char *Name, uint32_t Length) {
    SSOperand Op = {0};

    Op.Type = SS_OPERAND_SYMBOL;
    Op.Symbol.Start = Name;
    Op.Symbol.Length = Length;

    return Op;
}

SSOperand OperandType(const char *Name, uint32_t Length) {
    SSOperand Op = {0};

    Op.Type = SS_OPERAND_TYPE;
    Op.DataType.Start = Name;
    Op.DataType.Length = Length;

    return Op;
}

SSOperand OperandConstantInt(int64_t Value) {
    SSOperand Op = {0};

    Op.Type = SS_OPERAND_CONSTANT;
    Op.Constant.Kind = CONST_INT;
    Op.Constant.Int = Value;

    return Op;
}

SSOperand OperandConstantFloat(double Value) {
    SSOperand Op = {0};

    Op.Type = SS_OPERAND_CONSTANT;
    Op.Constant.Kind = CONST_FLOAT;
    Op.Constant.Float = Value;
    Op.Constant.Int = SS_FLOAT_SENTINEL;

    return Op;
}

SSOperand OperandConstantString(const char *Value) {
    SSOperand Op = {0};

    size_t Length = strlen(Value);
    char *Copy = malloc(Length + 1);

    if (Copy)
        memcpy(Copy, Value, Length + 1);

    Op.Type = SS_OPERAND_CONSTANT;
    Op.Constant.Kind = CONST_STRING;
    Op.Constant.String = Copy;

    return Op;
}

SSOperand OperandConstantBool(int Value) {
    return OperandConstantInt(Value ? 1 : 0);
}

SSOperand OperandConstantChar(char Value) {
    return OperandConstantInt((int64_t) Value);
}

SSOperand OperandLabel(uint32_t Label) {
    SSOperand Op = {0};

    Op.Type = SS_OPERAND_LABEL;
    Op.Offset = (int) Label;

    return Op;
}

static SSOperand OperandRegister(int Register) {
    SSOperand Op = {0};

    Op.Type = SS_OPERAND_REGISTER;
    Op.Register = Register;

    return Op;
}

static int NewTemporary(SSContext *Context) {
    return Context -> TemporaryCounter++;
}

Token *Peek(SSContext *Context) {
    TokenStream *Tokens = Context -> Tokens;

    if (Tokens -> Cursor >= Tokens -> Count)
        return &Tokens -> Data[Tokens -> Count - 1];

    return &Tokens -> Data[Tokens -> Cursor];
}

Token *Previous(SSContext *Context) {
    TokenStream *Tokens = Context -> Tokens;

    if (Tokens -> Cursor == 0)
        return &Tokens -> Data[0];

    return &Tokens -> Data[Tokens -> Cursor - 1];
}

Token *Advance(SSContext *Context) {
    TokenStream *Tokens = Context -> Tokens;
    Token *Current = Peek(Context);

    if (Current -> Type != TOKEN_EOF)
        Tokens -> Cursor++;

    EmitLine = Current -> Line;
    EmitColumn = Current -> Column;
    EmitOffset = Current -> Offset;

    Tokens -> Previous = Current;
    Tokens -> Current = Peek(Context);

    return Current;
}

static Token *PeekAhead(SSContext *Context, size_t Distance) {
    TokenStream *Tokens = Context -> Tokens;
    size_t Index = Tokens -> Cursor + Distance;

    if (Index >= Tokens -> Count)
        Index = Tokens -> Count - 1;

    return &Tokens -> Data[Index];
}

static int LineBreakBefore(SSContext *Context) {
    if (Context -> Tokens -> Cursor == 0)
        return 0;

    return Peek(Context) -> Line > Previous(Context) -> Line;
}

int Check(SSContext *Context, TokenType Type) {
    return Peek(Context) -> Type == Type;
}

int Match(SSContext *Context, TokenType Type) {
    if (!Check(Context, Type))
        return 0;

    Advance(Context);

    return 1;
}

static void ReportError(SSContext *Context, const char *Message) {
    Token *Current = Peek(Context);

    if (Context -> PanicMode)
        return;

    Context -> PanicMode = 1;

    DiagnosticEngine *Engine = Context -> Tokens -> Diagnostics;
    if (Engine)
        DiagnosticError(Engine, DIAG_STAGE_SS, DIAGNOSTIC_SS_SYNTAX, DiagnosticSpanMake(Current -> Line, Current -> Column, Current -> Length ? Current -> Length : 1), "%s", Message);
    else
        fprintf(stderr, "[SS] error at %u:%u: %s\n", Current -> Line, Current -> Column, Message);

    Context -> ErrorCount++;
}

int Consume(SSContext *Context, TokenType Type, const char *Message) {
    if (Check(Context, Type)) {
        Advance(Context);

        return 1;
    }

    ReportError(Context, Message);

    return 0;
}

static void SkipNewlines(SSContext *Context) {
    while (Check(Context, TOKEN_NEWLINE))
        Advance(Context);
}

static void SkipTerminators(SSContext *Context) {
    while (Check(Context, TOKEN_NEWLINE) || Check(Context, TOKEN_SEMICOLON))
        Advance(Context);
}

static void Synchronize(SSContext *Context) {
    size_t Start = Context -> Tokens -> Cursor;

    while (!Check(Context, TOKEN_EOF)) {
        if (Check(Context, TOKEN_SEMICOLON)) {
            Advance(Context);

            break;
        }

        if (Check(Context, TOKEN_RBRACE))
            break;

        if (Context -> Tokens -> Cursor > Start && LineBreakBefore(Context))
            break;

        Advance(Context);
    }

    Context -> PanicMode = 0;
}

static int EndStatement(SSContext *Context) {
    if (Check(Context, TOKEN_SEMICOLON)) {
        Advance(Context);

        return 1;
    }

    if (Check(Context, TOKEN_RBRACE) || Check(Context, TOKEN_EOF) || LineBreakBefore(Context))
        return 1;

    ReportError(Context, "expected end of statement");

    return 0;
}

uint32_t NewLabel(SSProgram *Program) {
    return Program -> NextLabel++;
}

void EmitLabel(SSContext *Context, uint32_t Label) {
    Emit(Context, SS_OP_LABEL, OperandLabel(Label), OperandNone(), OperandNone());
}

static int SSIsFunctionLabel(const SSInstruction *Instruction) {
    return Instruction -> Op == SS_OP_LABEL && Instruction -> Destination.Type == SS_OPERAND_SYMBOL;
}

static void SSShiftLabel(SSOperand *Operand, uint32_t Base) {
    if (Operand -> Type == SS_OPERAND_LABEL)
        Operand -> Offset += (int) Base;
}

static int PushLoop(SSContext *Context, uint32_t Start, uint32_t End) {
    if (Context -> LoopDepth >= LOOP_STACK_MAX) {
        ReportError(Context, "loops nested too deeply");

        return 0;
    }

    Context -> LoopStack[Context -> LoopDepth].StartLabel = Start;
    Context -> LoopStack[Context -> LoopDepth].EndLabel = End;

    Context -> LoopDepth++;

    return 1;
}

static void PopLoop(SSContext *Context) {
    if (Context -> LoopDepth > 0)
        Context -> LoopDepth--;
}

static uint32_t BeginScope(SSContext *Context, uint32_t *Outer) {
    uint32_t Scope = Context -> NextScope++;

    *Outer = Context -> CurrentScope;

    Context -> CurrentScope = Scope;

    Emit(Context, SS_OP_SCOPE_BEGIN, OperandConstantInt((int64_t) Scope), OperandNone(), OperandNone());

    return Scope;
}

static void EndScope(SSContext *Context, uint32_t Scope, uint32_t Outer) {
    for (size_t i = SymbolCount; i > 0; i--) {
        SSSymbol *Entry = &Symbols[i - 1];
        if (Entry -> Scope != Scope)
            break;

        if (Entry -> Kind == SS_KIND_OWNED && !Entry -> Pinned)
            Emit(Context, SS_OP_FREE, OperandNone(), OperandVariable(Entry -> Start, Entry -> Length), OperandConstantInt(SS_FREE_SCOPE));
    }

    Emit(Context, SS_OP_SCOPE_END, OperandConstantInt((int64_t) Scope), OperandNone(), OperandNone());

    ReleaseSymbols(Scope);

    Context -> CurrentScope = Outer;
}

static char DecodeEscape(char Character) {
    switch (Character) {
        case 'n': return '\n';
        case 't': return '\t';
        case 'r': return '\r';
        case '0': return '\0';

        default: return Character;
    }
}

static char *DecodeString(const char *Source, uint32_t Length) {
    char *Buffer = malloc((size_t) Length + 1);
    if (!Buffer)
        return NULL;

    size_t Size = 0;

    for (uint32_t i = 0; i < Length; i++) {
        if (Source[i] == '\\' && i + 1 < Length) {
            Buffer[Size++] = DecodeEscape(Source[++i]);
        } else {
            Buffer[Size++] = Source[i];
        }
    }

    Buffer[Size] = '\0';

    return Buffer;
}

static void CopyTokenText(const Token *Source, char *Buffer, size_t Size) {
    size_t Length = 0;

    for (uint32_t i = 0; i < Source -> Length && Length + 1 < Size; i++) {
        if (Source -> Start[i] != '_')
            Buffer[Length++] = Source -> Start[i];
    }

    Buffer[Length] = '\0';
}

static int64_t ParseInt(const Token *Source) {
    char Buffer[96];

    CopyTokenText(Source, Buffer, sizeof(Buffer));

    if (Buffer[0] == '0' && (Buffer[1] == 'x' || Buffer[1] == 'X'))
        return (int64_t) strtoull(Buffer + 2, NULL, 16);

    if (Buffer[0] == '0' && (Buffer[1] == 'b' || Buffer[1] == 'B'))
        return (int64_t) strtoull(Buffer + 2, NULL, 2);

    return (int64_t) strtoull(Buffer, NULL, 10);
}

static double ParseFloat(const Token *Source) {
    char Buffer[96];

    CopyTokenText(Source, Buffer, sizeof(Buffer));

    return strtod(Buffer, NULL);
}

static int BinaryPrecedence(TokenType Type) {
    switch (Type) {
        case TOKEN_OR: return 1;
        case TOKEN_AND: return 2;

        case TOKEN_EQUAL_EQUAL:
        case TOKEN_NE:
            return 3;

        case TOKEN_GT:
        case TOKEN_GE:
        case TOKEN_LT:
        case TOKEN_LE:
            return 4;

        case TOKEN_PLUS:
        case TOKEN_MINUS:
            return 5;

        case TOKEN_STAR:
        case TOKEN_SLASH:
        case TOKEN_PERCENT:
            return 6;

        default: return 0;
    }
}

static SSOp BinaryOp(TokenType Type) {
    switch (Type) {
        case TOKEN_PLUS: return SS_OP_ADD;
        case TOKEN_MINUS: return SS_OP_SUB;
        case TOKEN_STAR: return SS_OP_MUL;
        case TOKEN_SLASH: return SS_OP_DIV;
        case TOKEN_PERCENT: return SS_OP_MOD;

        case TOKEN_EQUAL_EQUAL: return SS_OP_EQ;
        case TOKEN_NE: return SS_OP_NE;
        case TOKEN_GT: return SS_OP_GT;
        case TOKEN_GE: return SS_OP_GE;
        case TOKEN_LT: return SS_OP_LT;
        case TOKEN_LE: return SS_OP_LE;

        case TOKEN_AND: return SS_OP_AND;
        case TOKEN_OR: return SS_OP_OR;

        default: return SS_OP_NOP;
    }
}

int LowerExpression(SSContext *Context) {
    return LowerPrecedence(Context, 1);
}

int LowerPrecedence(SSContext *Context, int Precedence) {
    return LowerBinary(Context, Precedence);
}

int LowerBinary(SSContext *Context, int Precedence) {
    int Left = LowerUnary(Context);
    if (Left < 0)
        return -1;

    while (1) {
        if (LineBreakBefore(Context))
            break;

        TokenType Type = Peek(Context) -> Type;

        int Current = BinaryPrecedence(Type);
        if (Current == 0 || Current < Precedence)
            break;

        Advance(Context);
        SkipNewlines(Context);

        int Right = LowerPrecedence(Context, Current + 1);
        if (Right < 0)
            return -1;

        int Result = NewTemporary(Context);

        Emit(Context, BinaryOp(Type), OperandRegister(Result), OperandRegister(Left), OperandRegister(Right));

        Left = Result;
    }

    return Left;
}

int LowerUnary(SSContext *Context) {
    if (Match(Context, TOKEN_PLUS))
        return LowerUnary(Context);

    if (Match(Context, TOKEN_MINUS)) {
        int Value = LowerUnary(Context);
        if (Value < 0)
            return -1;

        int Result = NewTemporary(Context);

        Emit(Context, SS_OP_SUB, OperandRegister(Result), OperandConstantInt(0), OperandRegister(Value));

        return Result;
    }

    if (Match(Context, TOKEN_EXCLAMATION)) {
        int Value = LowerUnary(Context);
        if (Value < 0)
            return -1;

        int Result = NewTemporary(Context);

        Emit(Context, SS_OP_NOT, OperandRegister(Result), OperandRegister(Value), OperandNone());

        return Result;
    }

    if (Match(Context, TOKEN_STAR)) {
        int Pointer = LowerUnary(Context);
        if (Pointer < 0)
            return -1;

        int Result = NewTemporary(Context);

        Emit(Context, SS_OP_LOAD_MEM, OperandRegister(Result), OperandRegister(Pointer), OperandConstantInt(0));

        return Result;
    }

    if (Check(Context, TOKEN_AMPERSAND))
        return LowerOwnership(Context);

    return LowerPrimary(Context);
}

int LowerOwnership(SSContext *Context) {
    if (!Consume(Context, TOKEN_AMPERSAND, "expected '&'"))
        return -1;

    int Result = NewTemporary(Context);

    if (Check(Context, TOKEN_IDENTIFIER) || Check(Context, TOKEN_IDENTIFIER_SPECIAL)) {
        TokenType Next = PeekAhead(Context, 1) -> Type;
        if (Next != TOKEN_LBRACKET && Next != TOKEN_DOT && Next != TOKEN_LPAREN && Next != TOKEN_DOUBLE_COLON) {
            Token *Name = Advance(Context);

            Emit(Context, SS_OP_ADDR_OF, OperandRegister(Result), OperandVariable(Name -> Start, Name -> Length), OperandNone());

            return Result;
        }
    }

    int Target = LowerUnary(Context);
    if (Target < 0)
        return -1;

    Emit(Context, SS_OP_ADDR_OF, OperandRegister(Result), OperandRegister(Target), OperandNone());

    return Result;
}

int LowerLiteral(SSContext *Context) {
    Token *Literal = Advance(Context);
    SSOperand Constant;

    switch (Literal -> Type) {
        case TOKEN_INT_LITERAL:
            Constant = OperandConstantInt(Literal -> Literal.Int);

            break;

        case TOKEN_FLOAT_LITERAL:
            Constant = OperandConstantFloat(Literal -> Literal.Float);

            break;

        case TOKEN_STRING_LITERAL: {
            char *Decoded = DecodeString(Literal -> Start, Literal -> Length);

            Constant = OperandConstantString(Decoded ? Decoded : "");

            free(Decoded);

            break;
        }

        case TOKEN_CHAR_LITERAL: {
            Constant = OperandConstantChar(Literal -> Literal.Int);

            break;
        }

        case TOKEN_BOOL_LITERAL:
            Constant = OperandConstantBool(Literal -> Start[0] == 't');

            break;

        case TOKEN_NONE:
            Constant = OperandConstantInt(0);
            Constant.Constant.Kind = CONST_NONE;

            break;

        default:
            ReportError(Context, "expected literal");

            return -1;
    }

    int Result = NewTemporary(Context);

    Emit(Context, SS_OP_CONST, OperandRegister(Result), Constant, OperandNone());

    return Result;
}

int LowerArguments(SSContext *Context) {
    if (!Consume(Context, TOKEN_LPAREN, "expected '(' before arguments"))
        return -1;

    int *Registers = NULL;

    size_t Count = 0;
    size_t Capacity = 0;

    SkipNewlines(Context);

    while (!Check(Context, TOKEN_RPAREN) && !Check(Context, TOKEN_EOF)) {
        int Argument = LowerExpression(Context);
        if (Argument < 0) {
            free(Registers);

            return -1;
        }

        if (Count >= Capacity) {
            Capacity = Capacity ? Capacity * 2 : 8;
            Registers = realloc(Registers, sizeof(int) * Capacity);
            if (!Registers) {
                ReportError(Context, "out of memory");

                exit(1);
            }
        }

        Registers[Count++] = Argument;

        SkipNewlines(Context);

        if (!Match(Context, TOKEN_COMMA))
            break;

        SkipNewlines(Context);
    }

    if (!Consume(Context, TOKEN_RPAREN, "expected ')' after arguments")) {
        free(Registers);

        return -1;
    }

    for (size_t i = 0; i < Count; i++)
        Emit(Context, SS_OP_ARG, OperandRegister(Registers[i]), OperandConstantInt((int64_t) i), OperandNone());

    free(Registers);

    return (int) Count;
}

int LowerIdentifierExpression(SSContext *Context) {
    Token *First = Advance(Context);
    Token *Last = First;

    int IsPath = 0;

    while (Check(Context, TOKEN_DOUBLE_COLON)) {
        Advance(Context);

        if (Check(Context, TOKEN_LPAREN) && !LineBreakBefore(Context)) {
            ReportError(Context, "expected identifier after '::'");

            return -1;
        }

        Last = Advance(Context);
        IsPath = 1;
    }

    const char *Start = First -> Start;
    uint32_t Length = (uint32_t) ((Last -> Start + Last -> Length) - Start);

    if (Check(Context, TOKEN_LPAREN)) {
        int Count = LowerArguments(Context);
        if (Count < 0)
            return -1;

        const KoboiBuiltin *Builtin = IsPath ? NULL : KoboiFindBuiltin(Start, Length);
        const KoboiRuntime *Runtime = IsPath ? NULL : KoboiFindRuntime(Start, Length);
        
        if (Builtin && !KoboiBuiltinAcceptsArgumentCount(Builtin, Count)) {
            ReportError(Context, "built-in function called with an invalid number of arguments");

            return -1;
        }
        
        if (Runtime && !KoboiRuntimeAcceptsArgumentCount(Runtime, Count)) {
            ReportError(Context, "runtime function called with an invalid number of arguments");

            return -1;
        }

        int Result = NewTemporary(Context);

        if (Builtin) {
            Emit(Context, SS_OP_SYS, OperandRegister(Result), OperandSymbol(Builtin -> Name, (uint32_t) Builtin -> NameLength), OperandConstantInt((int64_t) Count));
        } else if (Runtime) {
            Emit(Context, SS_OP_SYS, OperandRegister(Result), OperandSymbol(Runtime -> Name, (uint32_t) Runtime -> NameLength), OperandConstantInt((int64_t) Count));
        } else {
            Emit(Context, SS_OP_CALL, OperandRegister(Result), OperandSymbol(Start, Length), OperandConstantInt((int64_t) Count));
        }

        return Result;
    }

    int Result = NewTemporary(Context);

    Emit(Context, SS_OP_LOAD, OperandRegister(Result), IsPath ? OperandSymbol(Start, Length) : OperandVariable(Start, Length), OperandNone());

    return Result;
}

int LowerPrimary(SSContext *Context) {
    int Result = -1;

    switch (Peek(Context) -> Type) {
        case TOKEN_INT_LITERAL:
        case TOKEN_FLOAT_LITERAL:
        case TOKEN_STRING_LITERAL:
        case TOKEN_CHAR_LITERAL:
        case TOKEN_BOOL_LITERAL:
        case TOKEN_NONE:
            Result = LowerLiteral(Context);

            break;

        case TOKEN_IDENTIFIER:
        case TOKEN_IDENTIFIER_SPECIAL:
            Result = LowerIdentifierExpression(Context);

            break;

        case TOKEN_LPAREN:
            Advance(Context);
            SkipNewlines(Context);

            Result = LowerExpression(Context);

            SkipNewlines(Context);

            if (Result >= 0 && !Consume(Context, TOKEN_RPAREN, "expected ')' after expression"))
                return -1;

            break;

        case TOKEN_LBRACE:
        case TOKEN_LBRACKET: {
            TokenType Closing = Peek(Context) -> Type == TOKEN_LBRACE ? TOKEN_RBRACE : TOKEN_RBRACKET;

            Advance(Context);
            SkipNewlines(Context);

            Result = NewTemporary(Context);

            int64_t Index = 0;

            while (!Check(Context, Closing) && !Check(Context, TOKEN_EOF)) {
                int Element = LowerExpression(Context);

                if (Element < 0)
                    return -1;

                Emit(Context, SS_OP_STORE_MEM, OperandRegister(Result), OperandRegister(Element), OperandConstantInt(Index++));

                SkipNewlines(Context);

                if (!Match(Context, TOKEN_COMMA))
                    break;

                SkipNewlines(Context);
            }

            if (!Consume(Context, Closing, "expected closing bracket after array literal"))
                return -1;

            break;
        }

        default:
            ReportError(Context, "expected expression");

            return -1;
    }

    if (Result < 0)
        return -1;

    while (1) {
        if (LineBreakBefore(Context))
            break;

        if (Check(Context, TOKEN_LBRACKET)) {
            Advance(Context);
            SkipNewlines(Context);

            int Index = LowerExpression(Context);

            if (Index < 0)
                return -1;

            SkipNewlines(Context);

            if (!Consume(Context, TOKEN_RBRACKET, "expected ']' after index"))
                return -1;

            int Loaded = NewTemporary(Context);

            Emit(Context, SS_OP_LOAD_MEM, OperandRegister(Loaded), OperandRegister(Result), OperandRegister(Index));

            Result = Loaded;
        } else if (Check(Context, TOKEN_DOT)) {
            Advance(Context);

            if (!Check(Context, TOKEN_IDENTIFIER) && !Check(Context, TOKEN_IDENTIFIER_SPECIAL)) {
                ReportError(Context, "expected field name after '.'");

                return -1;
            }

            Token *Field = Advance(Context);
            int Loaded = NewTemporary(Context);

            Emit(Context, SS_OP_LOAD_MEM, OperandRegister(Loaded), OperandRegister(Result), OperandSymbol(Field -> Start, Field -> Length));

            Result = Loaded;
        } else if (Check(Context, TOKEN_LPAREN)) {
            int Count = LowerArguments(Context);

            if (Count < 0)
                return -1;

            int Called = NewTemporary(Context);

            Emit(Context, SS_OP_CALL_INDIRECT, OperandRegister(Called), OperandRegister(Result), OperandConstantInt((int64_t) Count));

            Result = Called;
        } else {
            break;
        }
    }

    return Result;
}

static int IsTypeToken(TokenType Type) {
    return Type == TOKEN_INT || Type == TOKEN_FLOAT || Type == TOKEN_BOOL || Type == TOKEN_STRING || Type == TOKEN_VOID;
}

static int ParseType(SSContext *Context, SSOperand *Out) {
    Token *Start = Peek(Context);
    if (Start -> Type == TOKEN_LBRACKET) {
        int Depth = 0;

        do {
            Token *Current = Advance(Context);

            if (Current -> Type == TOKEN_LBRACKET)
                Depth++;
            else if (Current -> Type == TOKEN_RBRACKET)
                Depth--;

            if (Depth > 0 && (Check(Context, TOKEN_EOF) || Check(Context, TOKEN_NEWLINE))) {
                ReportError(Context, "expected ']' in type");

                return 0;
            }
        } while (Depth > 0);
    } else if (!IsTypeToken(Start -> Type) && Start -> Type != TOKEN_IDENTIFIER && Start -> Type != TOKEN_IDENTIFIER_SPECIAL) {
        ReportError(Context, "expected type");

        return 0;
    } else {
        Advance(Context);
    }

    while (Check(Context, TOKEN_LBRACKET)) {
        Advance(Context);

        while (!Check(Context, TOKEN_RBRACKET) && !Check(Context, TOKEN_NEWLINE) && !Check(Context, TOKEN_EOF))
            Advance(Context);

        if (!Consume(Context, TOKEN_RBRACKET, "expected ']' in type"))
            return 0;
    }

    Token *End = Previous(Context);

    *Out = OperandType(Start -> Start, (uint32_t) ((End -> Start + End -> Length) - Start -> Start));

    return 1;
}

static int IsDeclarationAhead(SSContext *Context) {
    TokenType Type = Peek(Context) -> Type;

    if (Type == TOKEN_STATIC || Type == TOKEN_CONST || IsTypeToken(Type))
        return 1;

    if (Type == TOKEN_IDENTIFIER || Type == TOKEN_IDENTIFIER_SPECIAL) {
        Token *Next = PeekAhead(Context, 1);
        if (Next -> Line != Peek(Context) -> Line)
            return 0;

        return Next -> Type == TOKEN_IDENTIFIER || Next -> Type == TOKEN_IDENTIFIER_SPECIAL || Next -> Type == TOKEN_COLON;
    }

    return 0;
}

static int IsAssignmentAhead(SSContext *Context) {
    int Depth = 0;

    for (size_t i = 0; ; i++) {
        Token *Current = PeekAhead(Context, i);
        TokenType Type = PeekAhead(Context, i) -> Type;

        if (Type == TOKEN_EOF || Type == TOKEN_SEMICOLON || Type == TOKEN_LBRACE || Type == TOKEN_RBRACE)
            return 0;

        if (Depth == 0) {
            if (Type == TOKEN_NEWLINE || Type == TOKEN_COMMA || Type == TOKEN_MATCH_ARROW)
                return 0;

            if (i > 0 && Current -> Line > PeekAhead(Context, i - 1) -> Line)
                return 0;
        }

        if (Type == TOKEN_LPAREN || Type == TOKEN_LBRACKET)
            Depth++;
        else if (Type == TOKEN_RPAREN || Type == TOKEN_RBRACKET)
            Depth--;
        else if (Depth == 0 && (Type == TOKEN_EQUAL || Type == TOKEN_PLUS_EQUAL || Type == TOKEN_MINUS_EQUAL))
            return 1;
    }
}

int LowerDeclaration(SSContext *Context) {
    int64_t Flags = 0;

    while (Check(Context, TOKEN_STATIC) || Check(Context, TOKEN_CONST))
        Flags |= (Advance(Context) -> Type == TOKEN_STATIC) ? SS_DECL_STATIC : SS_DECL_CONST;

    Token *Name;
    SSOperand Type = OperandNone();

    int IsNamed = Check(Context, TOKEN_IDENTIFIER) || Check(Context, TOKEN_IDENTIFIER_SPECIAL);

    TokenType Next = PeekAhead(Context, 1) -> Type;
    if (IsNamed && Next == TOKEN_COLON) {
        Name = Advance(Context);

        Advance(Context);

        if (!ParseType(Context, &Type))
            return 0;
    } else if (IsNamed && Next == TOKEN_EQUAL) {
        Name = Advance(Context);
    } else {
        if (!ParseType(Context, &Type))
            return 0;

        if (!Check(Context, TOKEN_IDENTIFIER) && !Check(Context, TOKEN_IDENTIFIER_SPECIAL)) {
            ReportError(Context, "expected variable name");

            return 0;
        }

        Name = Advance(Context);
    }

    SSOwnershipKind Kind = KindFromType(Type);
    SSOperand Variable = OperandVariable(Name -> Start, Name -> Length);

    Emit(Context, SS_OP_DECLARE, Variable, Type, Flags ? OperandConstantInt(Flags) : OperandNone());

    if (Match(Context, TOKEN_EQUAL)) {
        SkipNewlines(Context);

        size_t Start = Context -> Program -> Count;

        int Value = LowerExpression(Context);
        if (Value < 0)
            return 0;

        ApplyOwnership(Context, Start, Value);

        if (Kind == SS_KIND_UNKNOWN)
            Kind = ExpressionKind(Context, Start, Value);

        Emit(Context, SS_OP_STORE, Variable, OperandRegister(Value), OperandNone());
    }

    DeclareSymbol(Context, Name -> Start, Name -> Length, Kind, Flags != 0);

    return 1;
}

static int IsSlice(SSSlice Slice, const char *Text) {
    size_t Length = strlen(Text);

    return Slice.Length == Length && memcmp(Slice.Start, Text, Length) == 0;
}

SSOwnershipKind KindFromType(SSOperand Type) {
    if (Type.Type != SS_OPERAND_TYPE)
        return SS_KIND_UNKNOWN;

    SSSlice Name = Type.DataType;
    if (IsSlice(Name, "int") || IsSlice(Name, "float") || IsSlice(Name, "bool") || IsSlice(Name, "char") || IsSlice(Name, "void"))
        return SS_KIND_COPY;

    SSSymbol *Entry = FindSymbolEntry(Name.Start, Name.Length);
    if (Entry && Entry -> IsEnumType)
        return SS_KIND_COPY;

    return SS_KIND_OWNED;
}

SSOwnershipKind ExpressionKind(SSContext *Context, size_t Start, int Register) {
    SSProgram *Program = Context -> Program;

    for (size_t i = Program -> Count; i > Start; i--) {
        SSInstruction *Instruction = &Program -> Instructions[i - 1];
        if (Instruction -> Destination.Type != SS_OPERAND_REGISTER || Instruction -> Destination.Register != Register)
            continue;

        switch (Instruction -> Op) {
            case SS_OP_CONST: return Instruction -> Source1.Constant.Kind == CONST_STRING ? SS_KIND_OWNED : SS_KIND_COPY;

            case SS_OP_MOVE:
            case SS_OP_COPY:
            case SS_OP_STORE_MEM:
                return SS_KIND_OWNED;

            case SS_OP_ADDR_OF:
                return SS_KIND_BORROW;

            case SS_OP_LOAD: {
                if (Instruction -> Source1.Type == SS_OPERAND_VARIABLE) {
                    SSSymbol *Entry = FindSymbolEntry(Instruction -> Source1.Variable.Start, Instruction -> Source1.Variable.Length);
                    if (Entry)
                        return Entry -> Kind;
                }

                return SS_KIND_UNKNOWN;
            }

            case SS_OP_ADD:
            case SS_OP_SUB:
            case SS_OP_MUL:
            case SS_OP_DIV:
            case SS_OP_MOD:
            case SS_OP_EQ:
            case SS_OP_NE:
            case SS_OP_GT:
            case SS_OP_GE:
            case SS_OP_LT:
            case SS_OP_LE:
            case SS_OP_AND:
            case SS_OP_OR:
            case SS_OP_NOT:
                return SS_KIND_COPY;

            default: return SS_KIND_UNKNOWN;
        }
    }

    return SS_KIND_UNKNOWN;
}

void ApplyOwnership(SSContext *Context, size_t Start, int Value) {
    SSProgram *Program = Context -> Program;
    if (Program -> Count != Start + 1)
        return;

    SSInstruction *Load = &Program -> Instructions[Start];
    if (Load -> Op != SS_OP_LOAD || Load -> Source1.Type != SS_OPERAND_VARIABLE || Load -> Destination.Register != Value)
        return;

    SSSymbol *Source = FindSymbolEntry(Load -> Source1.Variable.Start, Load -> Source1.Variable.Length);
    if (!Source || Source -> Kind != SS_KIND_OWNED)
        return;

    Load -> Op = Source -> Pinned ? SS_OP_COPY : SS_OP_MOVE;
}

static int LowerLValue(SSContext *Context, SSLValue *Target) {
    memset(Target, 0, sizeof(*Target));

    if (Match(Context, TOKEN_STAR)) {
        int Pointer = LowerUnary(Context);
        if (Pointer < 0)
            return 0;

        Target -> Base = OperandRegister(Pointer);
        Target -> Selector = OperandConstantInt(0);
        Target -> IsMemory = 1;

        return 1;
    }

    if (!Check(Context, TOKEN_IDENTIFIER) && !Check(Context, TOKEN_IDENTIFIER_SPECIAL)) {
        ReportError(Context, "expected assignment target");

        return 0;
    }

    Token *Name = Advance(Context);

    Target -> Base = OperandVariable(Name -> Start, Name -> Length);
    Target -> IsMemory = 0;

    while (Check(Context, TOKEN_LBRACKET) || Check(Context, TOKEN_DOT)) {
        if (Target -> IsMemory) {
            int Loaded = NewTemporary(Context);

            Emit(Context, SS_OP_LOAD_MEM, OperandRegister(Loaded), Target -> Base, Target -> Selector);

            Target -> Base = OperandRegister(Loaded);
        }

        if (Match(Context, TOKEN_LBRACKET)) {
            SkipNewlines(Context);

            int Index = LowerExpression(Context);

            if (Index < 0)
                return 0;

            SkipNewlines(Context);

            if (!Consume(Context, TOKEN_RBRACKET, "expected ']' after index"))
                return 0;

            Target -> Selector = OperandRegister(Index);
        } else {
            Advance(Context);

            if (!Check(Context, TOKEN_IDENTIFIER) && !Check(Context, TOKEN_IDENTIFIER_SPECIAL)) {
                ReportError(Context, "expected field name after '.'");

                return 0;
            }

            Token *Field = Advance(Context);

            Target -> Selector = OperandSymbol(Field -> Start, Field -> Length);
        }

        Target -> IsMemory = 1;
    }

    return 1;
}

int LowerAssignment(SSContext *Context) {
    SSLValue Target;

    if (!LowerLValue(Context, &Target))
        return 0;

    TokenType Type = Peek(Context) -> Type;
    if (Type != TOKEN_EQUAL && Type != TOKEN_PLUS_EQUAL && Type != TOKEN_MINUS_EQUAL) {
        ReportError(Context, "expected assignment operator");

        return 0;
    }

    Advance(Context);
    SkipNewlines(Context);

    int Inferred = 0;

    if (Type == TOKEN_EQUAL && !Target.IsMemory && Target.Base.Type == SS_OPERAND_VARIABLE && !IsDeclared(Target.Base.Variable.Start, Target.Base.Variable.Length)) {
        Inferred = 1;

        Emit(Context, SS_OP_DECLARE, Target.Base, OperandNone(), OperandNone());
    }

    size_t Start = Context -> Program -> Count;

    int Value = LowerExpression(Context);
    if (Value < 0)
        return 0;

    if (Type == TOKEN_EQUAL)
        ApplyOwnership(Context, Start, Value);

    if (Inferred)
        DeclareSymbol(Context, Target.Base.Variable.Start, Target.Base.Variable.Length, ExpressionKind(Context, Start, Value), 0);

    int Stored = Value;

    if (Type != TOKEN_EQUAL) {
        int Current = NewTemporary(Context);
        int Result = NewTemporary(Context);

        if (Target.IsMemory)
            Emit(Context, SS_OP_LOAD_MEM, OperandRegister(Current), Target.Base, Target.Selector);
        else
            Emit(Context, SS_OP_LOAD, OperandRegister(Current), Target.Base, OperandNone());

        Emit(Context, Type == TOKEN_PLUS_EQUAL ? SS_OP_ADD : SS_OP_SUB, OperandRegister(Result), OperandRegister(Current), OperandRegister(Value));

        Stored = Result;
    }

    if (Target.IsMemory) {
        Emit(Context, SS_OP_STORE_MEM, Target.Base, OperandRegister(Stored), Target.Selector);

        return 1;
    }

    if (Type == TOKEN_EQUAL && !Inferred) {
        SSSymbol *Entry = FindSymbolEntry(Target.Base.Variable.Start, Target.Base.Variable.Length);
        if (Entry && Entry -> Kind == SS_KIND_OWNED && !Entry -> Pinned)
            Emit(Context, SS_OP_FREE, OperandNone(), Target.Base, OperandConstantInt(SS_FREE_OVERWRITE));
    }

    Emit(Context, SS_OP_STORE, Target.Base, OperandRegister(Stored), OperandNone());

    return 1;
}

int LowerExpressionStatement(SSContext *Context) {
    return LowerExpression(Context) >= 0;
}

static int LowerSimpleStatement(SSContext *Context) {
    if (IsDeclarationAhead(Context))
        return LowerDeclaration(Context);

    if (IsAssignmentAhead(Context))
        return LowerAssignment(Context);

    return LowerExpressionStatement(Context);
}

int LowerBlock(SSContext *Context) {
    if (!Consume(Context, TOKEN_LBRACE, "expected '{'"))
        return 0;

    uint32_t Outer;
    uint32_t Scope = BeginScope(Context, &Outer);

    SkipTerminators(Context);

    while (!Check(Context, TOKEN_RBRACE) && !Check(Context, TOKEN_EOF)) {
        if (!LowerStatement(Context))
            Synchronize(Context);

        SkipTerminators(Context);
    }

    int Closed = Consume(Context, TOKEN_RBRACE, "expected '}'");

    EndScope(Context, Scope, Outer);

    return Closed;
}

int LowerReturn(SSContext *Context) {
    Advance(Context);

    if (Check(Context, TOKEN_NEWLINE) || Check(Context, TOKEN_SEMICOLON) || Check(Context, TOKEN_RBRACE) || Check(Context, TOKEN_EOF) || LineBreakBefore(Context)) {
        Emit(Context, SS_OP_RET, OperandNone(), OperandNone(), OperandNone());

        return 1;
    }

    size_t Start = Context -> Program -> Count;

    int Value = LowerExpression(Context);
    if (Value < 0)
        return 0;

    ApplyOwnership(Context, Start, Value);

    Emit(Context, SS_OP_RET, OperandRegister(Value), OperandNone(), OperandNone());

    return 1;
}

int LowerIf(SSContext *Context) {
    Advance(Context);

    int Condition = LowerExpression(Context);

    if (Condition < 0)
        return 0;

    uint32_t LabelElse = NewLabel(Context -> Program);
    uint32_t LabelEnd = NewLabel(Context -> Program);

    Emit(Context, SS_OP_JMP_IF_NOT, OperandLabel(LabelElse), OperandRegister(Condition), OperandNone());

    if (!LowerBlock(Context))
        return 0;

    Emit(Context, SS_OP_JMP, OperandLabel(LabelEnd), OperandNone(), OperandNone());

    EmitLabel(Context, LabelElse);

    size_t Saved = Context -> Tokens -> Cursor;

    SkipNewlines(Context);

    if (Match(Context, TOKEN_ELSE)) {
        if (Check(Context, TOKEN_IF)) {
            if (!LowerIf(Context))
                return 0;
        } else if (!LowerBlock(Context)) {
            return 0;
        }
    } else {
        Context -> Tokens -> Cursor = Saved;
    }

    EmitLabel(Context, LabelEnd);

    return 1;
}

int LowerWhile(SSContext *Context) {
    Advance(Context);

    uint32_t LabelStart = NewLabel(Context -> Program);
    uint32_t LabelEnd = NewLabel(Context -> Program);

    EmitLabel(Context, LabelStart);

    int Condition = LowerExpression(Context);

    if (Condition < 0)
        return 0;

    Emit(Context, SS_OP_JMP_IF_NOT, OperandLabel(LabelEnd), OperandRegister(Condition), OperandNone());

    if (!PushLoop(Context, LabelStart, LabelEnd))
        return 0;

    int Success = LowerBlock(Context);

    PopLoop(Context);

    if (!Success)
        return 0;

    Emit(Context, SS_OP_JMP, OperandLabel(LabelStart), OperandNone(), OperandNone());

    EmitLabel(Context, LabelEnd);

    return 1;
}

static int SkipToBlock(SSContext *Context) {
    int Depth = 0;

    while (!Check(Context, TOKEN_EOF)) {
        TokenType Type = Peek(Context) -> Type;

        if (Type == TOKEN_LBRACE && Depth == 0)
            return 1;

        if (Type == TOKEN_LPAREN || Type == TOKEN_LBRACKET)
            Depth++;
        else if (Type == TOKEN_RPAREN || Type == TOKEN_RBRACKET)
            Depth--;

        Advance(Context);
    }

    ReportError(Context, "expected '{' after for header");

    return 0;
}

static int MatchSeparator(SSContext *Context) {
    return Match(Context, TOKEN_COMMA) || Match(Context, TOKEN_SEMICOLON);
}

int LowerFor(SSContext *Context) {
    Advance(Context);

    uint32_t LabelStart = NewLabel(Context -> Program);
    uint32_t LabelEnd = NewLabel(Context -> Program);

    uint32_t Outer;
    uint32_t Scope = BeginScope(Context, &Outer);

    if (!Check(Context, TOKEN_COMMA) && !Check(Context, TOKEN_SEMICOLON) && !LowerSimpleStatement(Context))
        return 0;

    if (!MatchSeparator(Context)) {
        ReportError(Context, "expected ',' after for initializer");

        return 0;
    }

    EmitLabel(Context, LabelStart);

    if (!Check(Context, TOKEN_COMMA) && !Check(Context, TOKEN_SEMICOLON)) {
        int Condition = LowerExpression(Context);

        if (Condition < 0)
            return 0;

        Emit(Context, SS_OP_JMP_IF_NOT, OperandLabel(LabelEnd), OperandRegister(Condition), OperandNone());
    }

    if (!MatchSeparator(Context)) {
        ReportError(Context, "expected ',' after for condition");

        return 0;
    }

    size_t StepCursor = Context -> Tokens -> Cursor;

    if (!SkipToBlock(Context))
        return 0;

    if (!PushLoop(Context, LabelStart, LabelEnd))
        return 0;

    int Success = LowerBlock(Context);

    PopLoop(Context);

    if (!Success)
        return 0;

    size_t AfterBody = Context -> Tokens -> Cursor;

    Context -> Tokens -> Cursor = StepCursor;

    if (!Check(Context, TOKEN_LBRACE) && !LowerSimpleStatement(Context))
        return 0;

    Context -> Tokens -> Cursor = AfterBody;

    Emit(Context, SS_OP_JMP, OperandLabel(LabelStart), OperandNone(), OperandNone());

    EmitLabel(Context, LabelEnd);

    EndScope(Context, Scope, Outer);

    return 1;
}

int LowerBreak(SSContext *Context) {
    Advance(Context);

    if (Context -> LoopDepth == 0) {
        ReportError(Context, "'break' outside of a loop");

        return 0;
    }

    Emit(Context, SS_OP_JMP, OperandLabel(Context -> LoopStack[Context -> LoopDepth - 1].EndLabel), OperandNone(), OperandNone());

    return 1;
}

static int LowerMatch(SSContext *Context) {
    Advance(Context);

    int Target = LowerExpression(Context);

    if (Target < 0)
        return 0;

    SkipNewlines(Context);

    if (!Consume(Context, TOKEN_LBRACE, "expected '{' after match target"))
        return 0;

    uint32_t LabelEnd = NewLabel(Context -> Program);

    SkipTerminators(Context);

    while (!Check(Context, TOKEN_RBRACE) && !Check(Context, TOKEN_EOF)) {
        uint32_t LabelNext = NewLabel(Context -> Program);

        Token *Current = Peek(Context);

        if (Current -> Type == TOKEN_IDENTIFIER && Current -> Length == 1 && Current -> Start[0] == '_') {
            Advance(Context);
        } else {
            int Pattern = LowerExpression(Context);

            if (Pattern < 0)
                return 0;

            int Condition = NewTemporary(Context);

            Emit(Context, SS_OP_EQ, OperandRegister(Condition), OperandRegister(Target), OperandRegister(Pattern));
            Emit(Context, SS_OP_JMP_IF_NOT, OperandLabel(LabelNext), OperandRegister(Condition), OperandNone());
        }

        if (Match(Context, TOKEN_IF)) {
            int Guard = LowerExpression(Context);

            if (Guard < 0)
                return 0;

            Emit(Context, SS_OP_JMP_IF_NOT, OperandLabel(LabelNext), OperandRegister(Guard), OperandNone());
        }

        if (!Consume(Context, TOKEN_MATCH_ARROW, "expected '=>' in match arm"))
            return 0;

        SkipNewlines(Context);

        if (Check(Context, TOKEN_LBRACE)) {
            if (!LowerBlock(Context))
                return 0;
        } else if (!LowerSimpleStatement(Context)) {
            return 0;
        }

        Emit(Context, SS_OP_JMP, OperandLabel(LabelEnd), OperandNone(), OperandNone());

        EmitLabel(Context, LabelNext);

        Match(Context, TOKEN_COMMA);
        SkipTerminators(Context);
    }

    if (!Consume(Context, TOKEN_RBRACE, "expected '}' after match arms"))
        return 0;

    EmitLabel(Context, LabelEnd);

    return 1;
}

static int SkipDeclaration(SSContext *Context) {
    Advance(Context);

    while (!Check(Context, TOKEN_LBRACE) && !Check(Context, TOKEN_EOF))
        Advance(Context);

    int Depth = 0;

    while (!Check(Context, TOKEN_EOF)) {
        Token *Current = Advance(Context);

        if (Current -> Type == TOKEN_LBRACE) {
            Depth++;
        } else if (Current -> Type == TOKEN_RBRACE) {
            Depth--;

            if (Depth == 0)
                return 1;
        }
    }

    ReportError(Context, "unterminated declaration");

    return 0;
}

static int LowerEnum(SSContext *Context) {
    Advance(Context);

    if (!Check(Context, TOKEN_IDENTIFIER) && !Check(Context, TOKEN_IDENTIFIER_SPECIAL)) {
        ReportError(Context, "expected enum name");

        return 0;
    }

    Token *Name = Advance(Context);
    SSSymbol *EnumType = DeclareSymbol(Context, Name -> Start, Name -> Length, SS_KIND_COPY, 1);

    EnumType -> IsEnumType = 1;

    if (!Consume(Context, TOKEN_LBRACE, "expected '{' after enum name"))
        return 0;

    SkipTerminators(Context);

    int64_t Value = 0;

    while (!Check(Context, TOKEN_RBRACE) && !Check(Context, TOKEN_EOF)) {
        if (!Check(Context, TOKEN_IDENTIFIER) && !Check(Context, TOKEN_IDENTIFIER_SPECIAL)) {
            ReportError(Context, "expected enum member name");

            return 0;
        }

        Token *Member = Advance(Context);

        if (Match(Context, TOKEN_EQUAL)) {
            if (!Check(Context, TOKEN_INT_LITERAL)) {
                ReportError(Context, "enum member value must be an integer literal");

                return 0;
            }

            Value = (int64_t) Advance(Context) -> Literal.Int;
        }

        SSOperand Variable = OperandVariable(Member -> Start, Member -> Length);

        int Register = NewTemporary(Context);

        Emit(Context, SS_OP_DECLARE, Variable, OperandType(Name -> Start, Name -> Length), OperandConstantInt(SS_DECL_CONST));
        Emit(Context, SS_OP_CONST, OperandRegister(Register), OperandConstantInt(Value++), OperandNone());
        Emit(Context, SS_OP_STORE, Variable, OperandRegister(Register), OperandNone());

        DeclareSymbol(Context, Member -> Start, Member -> Length, SS_KIND_COPY, 1);

        Match(Context, TOKEN_COMMA);
        SkipTerminators(Context);
    }

    return Consume(Context, TOKEN_RBRACE, "expected '}' after enum members");
}

int LowerStatement(SSContext *Context) {
    SkipTerminators(Context);

    switch (Peek(Context) -> Type) {
        case TOKEN_EOF:
        case TOKEN_RBRACE:
            return 1;

        case TOKEN_IF: return LowerIf(Context);
        case TOKEN_WHILE: return LowerWhile(Context);
        case TOKEN_FOR: return LowerFor(Context);
        case TOKEN_MATCH: return LowerMatch(Context);
        case TOKEN_LBRACE: return LowerBlock(Context);

        case TOKEN_RETURN: return LowerReturn(Context) && EndStatement(Context);
        case TOKEN_BREAK: return LowerBreak(Context) && EndStatement(Context);

        case TOKEN_ENUM: return LowerEnum(Context);
        case TOKEN_STRUCT: return SkipDeclaration(Context);

        case TOKEN_FUNCTION:
            ReportError(Context, "functions must be declared at the top level");

            return 0;

        default:
            return LowerSimpleStatement(Context) && EndStatement(Context);
    }
}

int LowerParameters(SSContext *Context) {
    if (!Consume(Context, TOKEN_LPAREN, "expected '(' before parameters"))
        return -1;

    int Count = 0;

    SkipNewlines(Context);

    while (!Check(Context, TOKEN_RPAREN) && !Check(Context, TOKEN_EOF)) {
        Token *Name;
        SSOperand Type;

        if ((Check(Context, TOKEN_IDENTIFIER) || Check(Context, TOKEN_IDENTIFIER_SPECIAL)) && PeekAhead(Context, 1) -> Type == TOKEN_COLON) {
            Name = Advance(Context);

            Advance(Context);

            if (!ParseType(Context, &Type))
                return -1;
        } else {
            if (!ParseType(Context, &Type))
                return -1;

            if (!Check(Context, TOKEN_IDENTIFIER) && !Check(Context, TOKEN_IDENTIFIER_SPECIAL)) {
                ReportError(Context, "expected parameter name");

                return -1;
            }

            Name = Advance(Context);
        }

        Emit(Context, SS_OP_PARAM, OperandVariable(Name -> Start, Name -> Length), OperandConstantInt((int64_t) Count), Type);

        DeclareSymbol(Context, Name -> Start, Name -> Length, KindFromType(Type) == SS_KIND_COPY ? SS_KIND_COPY : SS_KIND_BORROW, 0);

        Count++;

        SkipNewlines(Context);

        if (!Match(Context, TOKEN_COMMA))
            break;

        SkipNewlines(Context);
    }

    if (!Consume(Context, TOKEN_RPAREN, "expected ')' after parameters"))
        return -1;

    return Count;
}

int LowerFunction(SSContext *Context) {
    Advance(Context);

    if (!Check(Context, TOKEN_IDENTIFIER) && !Check(Context, TOKEN_IDENTIFIER_SPECIAL)) {
        ReportError(Context, "expected function name");

        return 0;
    }

    Token *Name = Advance(Context);
    if (KoboiFindBuiltin(Name -> Start, Name -> Length) || KoboiFindRuntime(Name -> Start, Name -> Length)) {
        ReportError(Context, "cannot redeclare a reserved compiler function name");

        return 0;
    }

    int SavedTemporary = Context -> TemporaryCounter;

    Context -> TemporaryCounter = 0;

    size_t LabelIndex = Context -> Program -> Count;

    Emit(Context, SS_OP_LABEL, OperandSymbol(Name -> Start, Name -> Length), OperandNone(), OperandNone());

    uint32_t Outer;
    uint32_t Scope = BeginScope(Context, &Outer);

    if (LowerParameters(Context) < 0) {
        Context -> TemporaryCounter = SavedTemporary;

        return 0;
    }

    if (Match(Context, TOKEN_ARROW)) {
        SSOperand ReturnType;

        if (!ParseType(Context, &ReturnType)) {
            Context -> TemporaryCounter = SavedTemporary;

            return 0;
        }

        Context -> Program -> Instructions[LabelIndex].Source1 = ReturnType;
    }

    SkipNewlines(Context);

    int Success = LowerBlock(Context);

    Emit(Context, SS_OP_RET, OperandNone(), OperandNone(), OperandNone());

    EndScope(Context, Scope, Outer);

    Context -> TemporaryCounter = SavedTemporary;

    return Success;
}

static void AppendProgram(SSProgram *Destination, SSProgram *Source) {
    if (Source -> Count == 0)
        return;

    size_t Needed = Destination -> Count + Source -> Count;
    if (Needed > Destination -> Capacity) {
        SSInstruction *Grown = realloc(Destination -> Instructions, sizeof(SSInstruction) * Needed);
        if (!Grown) {
            fprintf(stderr, "[SS] out of memory\n");

            exit(1);
        }

        Destination -> Instructions = Grown;
        Destination -> Capacity = Needed;
    }

    memcpy(Destination -> Instructions + Destination -> Count, Source -> Instructions, sizeof(SSInstruction) * Source -> Count);

    Destination -> Count = Needed;
}

SSProgram *SSMerge(SSProgram **Programs, size_t Count) {
    if (!Programs || Count == 0)
        return NULL;

    if (Count == 1)
        return Programs[0];

    size_t Total = 0;

    for (size_t i = 0; i < Count; i++) {
        if (!Programs[i])
            return NULL;

        Total += Programs[i] -> Count;
    }

    SSProgram *Merged = calloc(1, sizeof(SSProgram));
    size_t *Splits = malloc(sizeof(size_t) * Count);
    uint32_t *Bases = malloc(sizeof(uint32_t) * Count);

    size_t Capacity = Total ? Total : 1;

    SSInstruction *Instructions = malloc(sizeof(SSInstruction) * Capacity);

    if (!Merged || !Splits || !Bases || !Instructions) {
        free(Merged);
        free(Splits);
        free(Bases);
        free(Instructions);

        return NULL;
    }

    uint32_t NextBase = 0;

    for (size_t i = 0; i < Count; i++) {
        SSProgram *Program = Programs[i];

        Splits[i] = Program -> Count;

        for (size_t j = 0; j < Program -> Count; j++) {
            if (SSIsFunctionLabel(&Program -> Instructions[j])) {
                Splits[i] = j;

                break;
            }
        }

        Bases[i] = NextBase;
        NextBase += Program -> NextLabel;
    }

    size_t Position = 0;

    for (int Pass = 0; Pass < 2; Pass++) {
        for (size_t i = 0; i < Count; i++) {
            SSProgram *Program = Programs[i];

            size_t Start = Pass == 0 ? 0 : Splits[i];
            size_t End = Pass == 0 ? Splits[i] : Program -> Count;

            for (size_t j = Start; j < End; j++) {
                SSInstruction Instruction = Program -> Instructions[j];

                SSShiftLabel(&Instruction.Destination, Bases[i]);
                SSShiftLabel(&Instruction.Source1, Bases[i]);
                SSShiftLabel(&Instruction.Source2, Bases[i]);

                Instructions[Position++] = Instruction;
            }
        }
    }

    Merged -> Instructions = Instructions;
    Merged -> Count = Position;
    Merged -> Capacity = Capacity;
    Merged -> NextLabel = NextBase;

    for (size_t i = 0; i < Count; i++) {
        free(Programs[i] -> Instructions);
        free(Programs[i]);

        Programs[i] = NULL;
    }

    free(Splits);
    free(Bases);

    return Merged;
}

SSProgram *LowerSS(TokenStream *Tokens, uint32_t FileID) {
    if (!Tokens || !Tokens -> Data || Tokens -> Count == 0)
        return NULL;

    SSProgram *Program = malloc(sizeof(SSProgram));

    if (!Program)
        return NULL;

    *Program = SSCreate();

    SSProgram Functions = SSCreate();
    SSContext *Context = SSContextCreate(Tokens, Program);

    Tokens -> Cursor = 0;

    Context -> TemporaryCounter = 0;
    Context -> ErrorCount = 0;
    Context -> FileID = 0;

    SymbolCount = 0;

    SkipTerminators(Context);

    while (!Check(Context, TOKEN_EOF)) {
        size_t Before = Tokens -> Cursor;

        if (Check(Context, TOKEN_RBRACE)) {
            ReportError(Context, "unexpected '}'");

            Advance(Context);

            Context -> PanicMode = 0;

            SkipTerminators(Context);

            continue;
        }

        int Success;

        if (Check(Context, TOKEN_FUNCTION)) {
            Functions.NextLabel = Program -> NextLabel;
            Context -> Program = &Functions;

            Success = LowerFunction(Context);

            Program -> NextLabel = Functions.NextLabel;
            Context -> Program = Program;
        } else {
            Success = LowerStatement(Context);
        }

        if (!Success) {
            Synchronize(Context);

            if (Check(Context, TOKEN_RBRACE))
                Advance(Context);
        }

        SkipTerminators(Context);

        if (Tokens -> Cursor == Before && !Check(Context, TOKEN_EOF))
            Advance(Context);
    }

    //Emit(Program, SS_OP_RET, OperandNone(), OperandNone(), OperandNone());

    AppendProgram(Program, &Functions);

    free(Functions.Instructions);

    int ErrorCount = Context -> ErrorCount;

    SSContextDestroy(Context);

    free(Symbols);

    Symbols = NULL;
    SymbolCount = 0;
    SymbolCapacity = 0;

    if (ErrorCount > 0) {
        free(Program);

        return NULL;
    }

    return Program;
}

void SSOperandToString(SSOperand Op, char *Buffer, size_t Size) {
    switch (Op.Type) {
        case SS_OPERAND_NONE:
            snprintf(Buffer, Size, "_");

            break;

        case SS_OPERAND_REGISTER:
            snprintf(Buffer, Size, "r%d", Op.Register);

            break;

        case SS_OPERAND_VARIABLE:
            snprintf(Buffer, Size, "%.*s", (int) Op.Variable.Length, Op.Variable.Start);

            break;

        case SS_OPERAND_SYMBOL:
            snprintf(Buffer, Size, "%.*s", (int) Op.Symbol.Length, Op.Symbol.Start);

            break;

        case SS_OPERAND_TYPE:
            snprintf(Buffer, Size, "%.*s", (int) Op.DataType.Length, Op.DataType.Start);

            break;

        case SS_OPERAND_LABEL:
            snprintf(Buffer, Size, "L%d", Op.Offset);

            break;

        case SS_OPERAND_CONSTANT:
            switch (Op.Constant.Kind) {
                case CONST_STRING:
                    snprintf(Buffer, Size, "\"%s\"", Op.Constant.String ? Op.Constant.String : "");

                    break;

                case CONST_FLOAT:
                    snprintf(Buffer, Size, "%g", Op.Constant.Float);

                    break;

                case CONST_NONE:
                    snprintf(Buffer, Size, "none");

                    break;

                default:
                    snprintf(Buffer, Size, "%lld", (long long) Op.Constant.Int);

                    break;
            }

            break;

        case SS_OPERAND_OFFSET:
            snprintf(Buffer, Size, "offset(%d)", Op.Offset);

            break;

        default:
            snprintf(Buffer, Size, "?");

            break;
    }
}

void SSPrintInstruction(SSInstruction *Instruction, size_t Index) {
    char Destination[128], Source1[128], Source2[128];

    SSOperandToString(Instruction -> Destination, Destination, sizeof(Destination));
    SSOperandToString(Instruction -> Source1, Source1, sizeof(Source1));
    SSOperandToString(Instruction -> Source2, Source2, sizeof(Source2));

    printf("[SS] #%zu | %-13s | %s, %s, %s\n", Index, SSOpToString(Instruction -> Op), Destination, Source1, Source2);
}
