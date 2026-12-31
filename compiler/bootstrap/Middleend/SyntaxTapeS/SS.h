#ifndef SS_H
#define SS_H

    #include <stdint.h>
    #include <stddef.h>

    #include "../../Frontend/Lexer/Lexer.h"

    #define SS_FLOAT_SENTINEL INT64_MIN

    #define LOOP_STACK_MAX 64

    typedef enum {
        SS_OP_NOP,

        SS_OP_DECLARE,

        SS_OP_CONST,
        SS_OP_LOAD,
        SS_OP_STORE,

        SS_OP_LOAD_MEM,
        SS_OP_STORE_MEM,
        SS_OP_ADDR_OF,
        SS_OP_COPY,
        SS_OP_MOVE,
        SS_OP_FREE,

        SS_OP_ADD,
        SS_OP_SUB,
        SS_OP_MUL,
        SS_OP_DIV,
        SS_OP_MOD,

        SS_OP_EQ,
        SS_OP_NE,
        SS_OP_GT,
        SS_OP_GE,
        SS_OP_LT,
        SS_OP_LE,

        SS_OP_AND,
        SS_OP_OR,
        SS_OP_NOT,

        SS_OP_LABEL,
        SS_OP_JMP,
        SS_OP_JMP_IF,
        SS_OP_JMP_IF_NOT,

        SS_OP_CALL,
        SS_OP_CALL_INDIRECT,
        SS_OP_RET,

        SS_OP_SYS,

        SS_OP_PARAM,
        SS_OP_ARG,

        SS_OP_SCOPE_BEGIN,
        SS_OP_SCOPE_END,

        SS_OP_LINE,
        SS_OP_NOP_DEBUG
    } SSOp;

    typedef enum {
        SS_OPERAND_NONE,

        SS_OPERAND_REGISTER,
        SS_OPERAND_VARIABLE,
        SS_OPERAND_CONSTANT,
        SS_OPERAND_LABEL,

        SS_OPERAND_OFFSET,
        SS_OPERAND_TYPE,
        SS_OPERAND_SYMBOL
    } SSOperandType;

    typedef enum {
        CONST_NONE,
        CONST_INT,
        CONST_FLOAT,
        CONST_STRING
    } SSConstantKind;

    typedef enum {
        SS_KIND_UNKNOWN,
        SS_KIND_COPY,
        SS_KIND_OWNED,
        SS_KIND_BORROW
    } SSOwnershipKind;

    typedef struct {
        const char *Start;
        uint32_t Length;
    } SSSlice;

    typedef struct {
        SSOperandType Type;

        union {
            int Register;

            SSSlice Variable;
            SSSlice Symbol;
            SSSlice DataType;

            struct {
                SSConstantKind Kind;

                int64_t Int;
                double Float;
                
                const char *String;
            } Constant;

            int Offset;
        };
    } SSOperand;

    typedef struct {
        SSOp Op;

        SSOperand Destination;
        SSOperand Source1;
        SSOperand Source2;

        uint32_t FileID;

        uint32_t Line;
        uint32_t Column;

        uint32_t Offset;
    } SSInstruction;

    typedef struct {
        SSInstruction *Instructions;

        size_t Count;
        size_t Capacity;

        uint32_t NextLabel;
    } SSProgram;

    typedef struct {
        uint32_t StartLabel;
        uint32_t EndLabel;
    } SSLoop;

    typedef struct {
        TokenStream *Tokens;

        SSProgram *Program;

        SSLoop LoopStack[LOOP_STACK_MAX];
        size_t LoopDepth;

        uint32_t CurrentScope;
        uint32_t NextScope;

        uint32_t FileID;

        uint32_t CurrentLine;
        uint32_t CurrentColumn;
        uint32_t CurrentOffset;

        int TemporaryCounter;
        int ErrorCount;

        int PanicMode;
    } SSContext;

    SSProgram SSCreate(void);
    void SSDestroy(SSProgram *Program);

    SSContext *SSContextCreate(TokenStream *Tokens, SSProgram *Program);
    void SSContextDestroy(SSContext *Context);

    SSOperand OperandNone(void);
    SSOperand OperandVariable(const char *Name, uint32_t Length);
    SSOperand OperandSymbol(const char *Name, uint32_t Length);
    SSOperand OperandType(const char *Name, uint32_t Length);
    SSOperand OperandConstantInt(int64_t Value);
    SSOperand OperandConstantFloat(double Value);
    SSOperand OperandConstantString(const char *Value);
    SSOperand OperandConstantBool(int Value);
    SSOperand OperandConstantChar(char Value);
    SSOperand OperandLabel(uint32_t Label);

    Token *Peek(SSContext *Context);
    Token *Previous(SSContext *Context);
    Token *Advance(SSContext *Context);

    int Check(SSContext *Context, TokenType Type);
    int Match(SSContext *Context, TokenType Type);
    int Consume(SSContext *Context,TokenType Type, const char *Message);

    uint32_t NewLabel(SSProgram *Program);

    void EmitLabel(SSContext *Context, uint32_t Label);

    SSOwnershipKind KindFromType(SSOperand Type);
    SSOwnershipKind ExpressionKind(SSContext *Context, size_t Start, int Register);

    void ApplyOwnership(SSContext *Context, size_t Start, int Value);

    int LowerExpression(SSContext *Context);
    int LowerPrecedence(SSContext *Context, int Precedence);

    int LowerPrimary(SSContext *Context);
    int LowerUnary(SSContext *Context);
    int LowerBinary(SSContext *Context, int Precedence);
    int LowerIdentifierExpression(SSContext *Context);
    int LowerLiteral(SSContext *Context);

    int LowerStatement(SSContext *Context);
    int LowerDeclaration(SSContext *Context);
    int LowerAssignment(SSContext *Context);
    int LowerExpressionStatement(SSContext *Context);

    int LowerReturn(SSContext *Context);
    int LowerIf(SSContext *Context);
    int LowerWhile(SSContext *Context);
    int LowerFor(SSContext *Context);
    int LowerBreak(SSContext *Context);
    int LowerBlock(SSContext *Context);

    int LowerFunction(SSContext *Context);
    int LowerParameters(SSContext *Context);
    int LowerArguments(SSContext *Context);

    int LowerOwnership(SSContext *Context);

    SSProgram *SSMerge(SSProgram **Programs, size_t Count);
    SSProgram *LowerSS(TokenStream *Tokens, uint32_t FileID);

    void SSOperandToString(SSOperand Op, char *Buffer, size_t Size);
    void SSPrintInstruction(SSInstruction *Instruction, size_t Index);

#endif