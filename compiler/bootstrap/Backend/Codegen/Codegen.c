#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdarg.h>
#include <string.h>
#include <math.h>
#include <errno.h>
#include <inttypes.h>

#include "Codegen.h"

typedef struct {
    SSSlice *Items;

    size_t Count;
    size_t Capacity;
} CodegenVariableList;

typedef struct {
    int *Items;

    size_t Count;
    size_t Capacity;
} CodegenRegisterList;

void CodegenSetDiagnostics(CodegenContext *Context, DiagnosticEngine *Diagnostics) {
    if (!Context)
        return;

    Context -> Diagnostics = Diagnostics;
}

const char *CodegenRuntimeHeaderPath() {
    static char Path[4096];
    static int Ready = 0;
    if (!Ready) {
        const char Name[] = "CodegenRuntime.h";
        const char *Source = __FILE__;
        const char *Slash = strrchr(Source, '/');

        #ifdef _WIN32
            const char *Backslash = strrchr(Source, '\\');
            if (!Slash || (Backslash && Backslash > Slash))
                Slash = Backslash;
        #endif

        size_t Directory = Slash ? (size_t) (Slash - Source) + 1 : 0;
        if (Directory + sizeof(Name) > sizeof(Path))
            return NULL;

        memcpy(Path, Source, Directory);
        memcpy(Path + Directory, Name, sizeof(Name));

        Ready = 1;
    }

    return Path;
}

static void CodegenSetErrorCode(CodegenContext *Context, const char *Code, DiagnosticSpan Span, const char *Format, ...) {
    if (!Context)
        return;

    Context -> ErrorCount++;
    Context -> Failed = 1;

    va_list Arguments;
    va_start(Arguments, Format);

    vsnprintf(Context -> LastError, sizeof(Context -> LastError), Format, Arguments);

    va_end(Arguments);

    if (Context -> Diagnostics) {
        DiagnosticError(Context -> Diagnostics, DIAG_STAGE_CODEGEN, Code, Span, "%s", Context -> LastError);
    } else {
        fprintf(stderr, "koboi codegen: %s\n", Context -> LastError);
    }
}

static void CodegenSetError(CodegenContext *Context, const char *Format, ...) {
    if (!Context)
        return;

    Context -> ErrorCount++;
    Context -> Failed = 1;

    va_list Arguments;
    va_start(Arguments, Format);

    vsnprintf(Context -> LastError, sizeof(Context -> LastError), Format, Arguments);

    va_end(Arguments);

    if (Context -> Diagnostics) {
        DiagnosticError(Context -> Diagnostics, DIAG_STAGE_CODEGEN, DIAGNOSTIC_CODEGEN_FAILURE, Context -> CurrentSpan, "%s", Context -> LastError);
    } else {
        fprintf(stderr, "koboi codegen: %s\n", Context -> LastError);
    }
}

static int CodegenWrite(CodegenContext *Context, const char *Format, ...) {
    if (!Context || !Context -> Output || Context -> Failed)
        return 0;

    va_list Arguments;
    va_start(Arguments, Format);

    int Result = vfprintf(Context -> Output, Format, Arguments);

    va_end(Arguments);

    if (Result < 0 || ferror(Context -> Output)) {
        CodegenSetErrorCode(Context, DIAGNOSTIC_CODEGEN_OUTPUT, Context -> CurrentSpan, "failed writing generated C output: %s", errno ? strerror(errno) : "stream write error");
        
        return 0;
    }

    return 1;
}

static int CodegenSlicesEqual(SSSlice Left, SSSlice Right) {
    if (Left.Length != Right.Length)
        return 0;

    if (Left.Length == 0)
        return 1;

    if (!Left.Start || !Right.Start)
        return 0;

    return memcmp(Left.Start, Right.Start, Left.Length) == 0;
}

static int CodegenAddVariable(CodegenContext *Context, CodegenVariableList *Variables, SSSlice Name) {
    if (!Name.Start || Name.Length == 0) {
        CodegenSetError(Context, "encountered a variable operand with an empty name");
        
        return 0;
    }

    for (size_t i = 0; i < Variables -> Count; ++i) {
        if (CodegenSlicesEqual(Variables -> Items[i], Name))
            return 1;
    }

    if (Variables -> Count == Variables -> Capacity) {
        size_t NewCapacity = Variables -> Capacity ? Variables -> Capacity * 2 : 16;
        if (NewCapacity < Variables -> Capacity || NewCapacity > SIZE_MAX / sizeof(*Variables -> Items)) {
            CodegenSetError(Context, "too many variables for C code generation");
            
            return 0;
        }

        SSSlice *Grown = realloc(Variables -> Items, NewCapacity * sizeof(*Grown));
        if (!Grown) {
            CodegenSetError(Context, "out of memory while collecting variables");
            
            return 0;
        }

        Variables -> Items = Grown;
        Variables -> Capacity = NewCapacity;
    }

    Variables -> Items[Variables -> Count++] = Name;
    
    return 1;
}

static int CodegenAddRegister(CodegenContext *Context, CodegenRegisterList *Registers, int Register) {
    if (Register < 0) {
        CodegenSetError(Context, "invalid negative SS register number %d", Register);
        
        return 0;
    }

    for (size_t i = 0; i < Registers -> Count; ++i) {
        if (Registers -> Items[i] == Register)
            return 1;
    }

    if (Registers -> Count == Registers -> Capacity) {
        size_t NewCapacity = Registers -> Capacity ? Registers -> Capacity * 2 : 16;
        if (NewCapacity < Registers -> Capacity || NewCapacity > SIZE_MAX / sizeof(*Registers -> Items)) {
            CodegenSetError(Context, "too many registers for C code generation");
            
            return 0;
        }

        int *Grown = realloc(Registers -> Items, NewCapacity * sizeof(*Grown));
        if (!Grown) {
            CodegenSetError(Context, "out of memory while collecting registers");
            
            return 0;
        }

        Registers -> Items = Grown;
        Registers -> Capacity = NewCapacity;
    }

    Registers -> Items[Registers -> Count++] = Register;
    
    return 1;
}

static int CodegenCollectOperand(CodegenContext *Context, CodegenVariableList *Variables, CodegenRegisterList *Registers, SSOperand Operand) {
    switch (Operand.Type) {
        case SS_OPERAND_VARIABLE: return CodegenAddVariable(Context, Variables, Operand.Variable);
        case SS_OPERAND_REGISTER: return CodegenAddRegister(Context, Registers, Operand.Register);

        default: return 1;
    }
}

static int CodegenCollectStorage(CodegenContext *Context, SSProgram *Program, CodegenVariableList *Variables, CodegenRegisterList *Registers) {
    for (size_t i = 0; i < Program -> Count; ++i) {
        SSInstruction *Instruction = &Program -> Instructions[i];

        Context -> CurrentSpan = DiagnosticSpanMake(Instruction -> Line, Instruction -> Column, 1);

        if (!CodegenCollectOperand(Context, Variables, Registers, Instruction -> Destination) || !CodegenCollectOperand(Context, Variables, Registers, Instruction -> Source1) || !CodegenCollectOperand(Context, Variables, Registers, Instruction -> Source2))
            return 0;
    }

    return 1;
}

static int CodegenWriteVariableName(CodegenContext *Context, SSSlice Name) {
    static const char Hex[] = "0123456789abcdef";

    if (!Name.Start || Name.Length == 0) {
        CodegenSetError(Context, "cannot emit an empty variable name");

        return 0;
    }

    if (!CodegenWrite(Context, "__k_v_"))
        return 0;

    for (uint32_t i = 0; i < Name.Length; ++i) {
        unsigned char Byte = (unsigned char) Name.Start[i];
        if (!CodegenWrite(Context, "%c%c", Hex[Byte >> 4], Hex[Byte & 0x0f]))
            return 0;
    }

    return 1;
}

static int CodegenWriteRegisterName(CodegenContext *Context, int Register) {
    if (Register < 0) {
        CodegenSetError(Context, "invalid negative SS register number %d", Register);

        return 0;
    }

    return CodegenWrite(Context, "__k_r_%d", Register);
}

static int CodegenWriteTarget(CodegenContext *Context, SSOperand Operand) {
    switch (Operand.Type) {
        case SS_OPERAND_VARIABLE: return CodegenWriteVariableName(Context, Operand.Variable);
        case SS_OPERAND_REGISTER: return CodegenWriteRegisterName(Context, Operand.Register);

        default:
            CodegenSetError(Context, "instruction destination is not assignable (operand type %d)", Operand.Type);
            
            return 0;
    }
}

static int CodegenWriteAddress(CodegenContext *Context, SSOperand Operand) {
    if (!CodegenWrite(Context, "&"))
        return 0;

    return CodegenWriteTarget(Context, Operand);
}

static int CodegenWriteCString(CodegenContext *Context, const char *String, size_t Length) {
    if (!CodegenWrite(Context, "\""))
        return 0;

    for (size_t i = 0; i < Length; ++i) {
        unsigned char Byte = (unsigned char) String[i];
        switch (Byte) {
            case '"': if (!CodegenWrite(Context, "\\\"")) return 0; break;
            case '\\': if (!CodegenWrite(Context, "\\\\")) return 0; break;
            case '\n': if (!CodegenWrite(Context, "\\n")) return 0; break;
            case '\r': if (!CodegenWrite(Context, "\\r")) return 0; break;
            case '\t': if (!CodegenWrite(Context, "\\t")) return 0; break;
            case '\0': if (!CodegenWrite(Context, "\\000")) return 0; break;
            default:
                if (Byte >= 32 && Byte <= 126) {
                    if (!CodegenWrite(Context, "%c", Byte)) return 0;
                } else {
                    if (!CodegenWrite(Context, "\\%03o", (unsigned int) Byte)) return 0;
                }

                break;
        }
    }

    return CodegenWrite(Context, "\"");
}

static int CodegenWriteIntegerConstant(CodegenContext *Context, int64_t Value) {
    if (Value == INT64_MIN)
        return CodegenWrite(Context, "KMakeInt(INT64_MIN)");

    if (Value < 0)
        return CodegenWrite(Context, "KMakeInt(-INT64_C(%" PRIu64 "))", (uint64_t) -Value);

    return CodegenWrite(Context, "KMakeInt(INT64_C(%" PRIu64 "))", (uint64_t) Value);
}

static int CodegenWriteFloatConstant(CodegenContext *Context, double Value) {
    if (isnan(Value))
        return CodegenWrite(Context, "KMakeFloat(NAN)");

    if (isinf(Value))
        return CodegenWrite(Context, Value < 0.0 ? "KMakeFloat(-INFINITY)" : "KMakeFloat(INFINITY)");

    char Buffer[96];

    int Length = snprintf(Buffer, sizeof(Buffer), "%.17g", Value);
    if (Length < 0 || (size_t) Length >= sizeof(Buffer)) {
        CodegenSetError(Context, "failed formatting floating-point constant");
        
        return 0;
    }

    if (!strpbrk(Buffer, ".eE")) {
        size_t Used = (size_t) Length;
        if (Used + 2 >= sizeof(Buffer)) {
            CodegenSetError(Context, "floating-point constant is too long");
            
            return 0;
        }
        
        Buffer[Used++] = '.';
        Buffer[Used++] = '0';
        Buffer[Used] = '\0';
    }

    return CodegenWrite(Context, "KMakeFloat(%s)", Buffer);
}

static int CodegenWriteValue(CodegenContext *Context, SSOperand Operand) {
    switch (Operand.Type) {
        case SS_OPERAND_NONE: return CodegenWrite(Context, "KNone()");
        case SS_OPERAND_VARIABLE: return CodegenWriteVariableName(Context, Operand.Variable);
        case SS_OPERAND_REGISTER: return CodegenWriteRegisterName(Context, Operand.Register);

        case SS_OPERAND_CONSTANT:
            switch (Operand.Constant.Kind) {
                case CONST_NONE: return CodegenWrite(Context, "KNone()");
                case CONST_INT: return CodegenWriteIntegerConstant(Context, Operand.Constant.Int);
                case CONST_FLOAT: return CodegenWriteFloatConstant(Context, Operand.Constant.Float);

                case CONST_STRING: {
                    if (!Operand.Constant.String) {
                        CodegenSetError(Context, "string constant has a null data pointer");
                        
                        return 0;
                    }

                    size_t Length = strlen(Operand.Constant.String);

                    if (!CodegenWrite(Context, "KMakeStringCopy("))
                        return 0;
                    if (!CodegenWriteCString(Context, Operand.Constant.String, Length))
                        return 0;

                    return CodegenWrite(Context, ", %zu)", Length);
                }

                default:
                    CodegenSetError(Context, "unknown constant kind %d", (int) Operand.Constant.Kind);
                    
                    return 0;
            }

        case SS_OPERAND_OFFSET: return CodegenWrite(Context, "KMakeInt((KInt)%d)", Operand.Offset);

        default:
            CodegenSetError(Context, "operand type %d cannot be used as a runtime value", Operand.Type);
            
            return 0;
    }
}

static int CodegenWriteLabel(CodegenContext *Context, SSOperand Operand) {
    switch (Operand.Type) {
        case SS_OPERAND_LABEL:
        case SS_OPERAND_OFFSET:
            if (Operand.Offset < 0) {
                CodegenSetError(Context, "invalid negative label offset");
                
                return 0;
            }

            return CodegenWrite(Context, "__k_label_%d", Operand.Offset);

        case SS_OPERAND_SYMBOL:
            if (!Operand.Symbol.Start || Operand.Symbol.Length == 0) {
                CodegenSetError(Context, "expected a valid symbol label");
                
                return 0;
            }

            return CodegenWrite(Context, "__k_function_");

        default:
            CodegenSetError(Context, "expected a valid label operand (got type %d)", Operand.Type);
            
            return 0;
    }
}

static int CodegenEmitAssign(CodegenContext *Context, SSOperand Destination, SSOperand Source, int PoolManaged) {
    if (PoolManaged && !CodegenWrite(Context, "{ size_t __k_mark = KPoolMark();\n        "))
        return 0;

    if (!CodegenWrite(Context, "KAssign("))
        return 0;

    if (!CodegenWriteAddress(Context, Destination))
        return 0;

    if (!CodegenWrite(Context, ", "))
        return 0;

    if (!CodegenWriteValue(Context, Source))
        return 0;

    if (!CodegenWrite(Context, ");\n"))
        return 0;

    if (PoolManaged && !CodegenWrite(Context, "        KPoolDrain(__k_mark); }\n"))
        return 0;

    return 1;
}

static const char *CodegenOpcodeName(SSOp Op) {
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

static int CodegenEmitBinary(CodegenContext *Context, SSInstruction *Instruction, const char *RuntimeFunction) {
    if (!CodegenWrite(Context, "{ size_t __k_mark = KPoolMark();\n        KAssign("))
        return 0;

    if (!CodegenWriteAddress(Context, Instruction -> Destination) || !CodegenWrite(Context, ", %s(", RuntimeFunction) || !CodegenWriteValue(Context, Instruction -> Source1) || !CodegenWrite(Context, ", ") || !CodegenWriteValue(Context, Instruction -> Source2) || !CodegenWrite(Context, "));\n        KPoolDrain(__k_mark); }\n"))
        return 0;

    return 1;
}

static int CodegenEmitInstruction(CodegenContext *Context, SSInstruction *Instruction, size_t Index) {
    if (Context -> Configuration.EmitComments) {
        if (!CodegenWrite(Context, "    /* SS[%zu]: %s */\n", Index, CodegenOpcodeName(Instruction -> Op)))
            return 0;
    }

    if (Context -> Configuration.EmitLineDirectives && Instruction -> Line > 0) {
        if (!CodegenWrite(Context, "#line %" PRIu32 " \"Koboi\"\n", Instruction -> Line))
            return 0;
    }

    switch (Instruction -> Op) {
        case SS_OP_NOP:
        case SS_OP_NOP_DEBUG:
        case SS_OP_SCOPE_BEGIN:
        case SS_OP_SCOPE_END:
        case SS_OP_DECLARE:
            return 1;

        case SS_OP_LINE:
            if (Context -> Configuration.EmitLineDirectives && Instruction -> Line > 0)
                return 1;

            return 1;

        case SS_OP_CONST: return CodegenEmitAssign(Context, Instruction -> Destination, Instruction -> Source1, 1);

        case SS_OP_LOAD:
        case SS_OP_STORE:
            return CodegenEmitAssign(Context, Instruction -> Destination, Instruction -> Source1, 0);

        case SS_OP_ADD: return CodegenEmitBinary(Context, Instruction, "KAdd");
        case SS_OP_SUB: return CodegenEmitBinary(Context, Instruction, "KSubtract");
        case SS_OP_MUL: return CodegenEmitBinary(Context, Instruction, "KMultiply");
        case SS_OP_DIV: return CodegenEmitBinary(Context, Instruction, "KDivide");
        case SS_OP_MOD: return CodegenEmitBinary(Context, Instruction, "KModulo");
        case SS_OP_EQ: return CodegenEmitBinary(Context, Instruction, "KEqual");
        case SS_OP_NE: return CodegenEmitBinary(Context, Instruction, "KNotEqual");
        case SS_OP_GT: return CodegenEmitBinary(Context, Instruction, "KGreater");
        case SS_OP_GE: return CodegenEmitBinary(Context, Instruction, "KGreaterEqual");
        case SS_OP_LT: return CodegenEmitBinary(Context, Instruction, "KLess");
        case SS_OP_LE: return CodegenEmitBinary(Context, Instruction, "KLessEqual");
        case SS_OP_AND: return CodegenEmitBinary(Context, Instruction, "KAnd");
        case SS_OP_OR: return CodegenEmitBinary(Context, Instruction, "KOr");

        case SS_OP_NOT:
            if (!CodegenWrite(Context, "KAssign(")) return 0;
            if (!CodegenWriteAddress(Context, Instruction -> Destination)) return 0;
            if (!CodegenWrite(Context, ", KNot(")) return 0;
            if (!CodegenWriteValue(Context, Instruction -> Source1)) return 0;

            return CodegenWrite(Context, "));\n");

        case SS_OP_LOAD_MEM:
            if (!CodegenWrite(Context, "KAssign(")) return 0;
            if (!CodegenWriteAddress(Context, Instruction -> Destination)) return 0;
            if (!CodegenWrite(Context, ", KIndexLoad(")) return 0;
            if (!CodegenWriteValue(Context, Instruction -> Source1)) return 0;
            if (!CodegenWrite(Context, ", ")) return 0;
            if (!CodegenWriteValue(Context, Instruction -> Source2)) return 0;

            return CodegenWrite(Context, "));\n");

        case SS_OP_STORE_MEM:
            if (!CodegenWrite(Context, "KIndexStore(")) return 0;
            if (!CodegenWriteValue(Context, Instruction -> Destination)) return 0;
            if (!CodegenWrite(Context, ", ")) return 0;
            if (!CodegenWriteValue(Context, Instruction -> Source1)) return 0;
            if (!CodegenWrite(Context, ", ")) return 0;
            if (!CodegenWriteValue(Context, Instruction -> Source2)) return 0;

            return CodegenWrite(Context, ");\n");

        case SS_OP_ADDR_OF:
            if (!CodegenWrite(Context, "KAssign(")) return 0;
            if (!CodegenWriteAddress(Context, Instruction -> Destination)) return 0;
            if (!CodegenWrite(Context, ", KMakePointer(")) return 0;
            if (!CodegenWriteAddress(Context, Instruction -> Source1)) return 0;

            return CodegenWrite(Context, "));\n");

        case SS_OP_COPY:
            if (!CodegenWrite(Context, "{ size_t __k_mark = KPoolMark();\n        KAssign(")) return 0;
            if (!CodegenWriteAddress(Context, Instruction -> Destination)) return 0;
            if (!CodegenWrite(Context, ", KClone(")) return 0;
            if (!CodegenWriteValue(Context, Instruction -> Source1)) return 0;

            return CodegenWrite(Context, "));\n        KPoolDrain(__k_mark); }\n");

        case SS_OP_MOVE:
            if (!CodegenWrite(Context, "{ size_t __k_mark = KPoolMark();\n        KAssign(")) return 0;
            if (!CodegenWriteAddress(Context, Instruction -> Destination)) return 0;
            if (!CodegenWrite(Context, ", KTake(")) return 0;
            if (!CodegenWriteAddress(Context, Instruction -> Source1)) return 0;

            return CodegenWrite(Context, "));\n        KPoolDrain(__k_mark); }\n");

        case SS_OP_FREE:
            if (!CodegenWrite(Context, "KRelease(")) return 0;
            if (!CodegenWriteAddress(Context, Instruction -> Source1)) return 0;

            return CodegenWrite(Context, ");\n");

        case SS_OP_LABEL:
            if (!CodegenWrite(Context, "")) return 0;
            if (!CodegenWriteLabel(Context, Instruction -> Destination)) return 0;

            return CodegenWrite(Context, ": ;\n");

        case SS_OP_JMP:
            if (!CodegenWrite(Context, "goto ")) return 0;
            if (!CodegenWriteLabel(Context, Instruction -> Destination)) return 0;

            return CodegenWrite(Context, ";\n");

        case SS_OP_JMP_IF:
        case SS_OP_JMP_IF_NOT:
            if (!CodegenWrite(Context, "if (%sKIsTrue(", Instruction -> Op == SS_OP_JMP_IF_NOT ? "!" : "")) return 0;
            if (!CodegenWriteValue(Context, Instruction -> Source1)) return 0;
            if (!CodegenWrite(Context, ")) goto ")) return 0;
            if (!CodegenWriteLabel(Context, Instruction -> Destination)) return 0;

            return CodegenWrite(Context, ";\n");

        case SS_OP_RET:
            if (!CodegenWrite(Context, "{ KValue __k_return_value = ")) return 0;
            if (!CodegenWriteValue(Context, Instruction -> Source1)) return 0;
            if (!CodegenWrite(Context,
                ";\n      if (__k_return_value.Type == K_INT) __k_exit_code = (int)__k_return_value.As.Int;\n"
                "      else if (__k_return_value.Type == K_BOOL) __k_exit_code = (int)__k_return_value.As.Bool;\n"
                "      else __k_exit_code = 0;\n    }\n    goto __k_cleanup;\n")) return 0;

            return 1;

        case SS_OP_CALL:
        case SS_OP_CALL_INDIRECT:
        case SS_OP_PARAM:
        case SS_OP_ARG:
        case SS_OP_SYS:
            CodegenSetErrorCode(Context, DIAGNOSTIC_CODEGEN_UNSUPPORTED, Context -> CurrentSpan, "SS[%zu] uses %s, which needs function/call ABI support not present in this backend version", Index, CodegenOpcodeName(Instruction -> Op));

            return 0;

        default:
            CodegenSetErrorCode(Context, DIAGNOSTIC_CODEGEN_UNSUPPORTED, Context -> CurrentSpan, "SS[%zu] has unknown opcode %d", Index, Instruction -> Op);

            return 0;
    }
}

CodegenContext *CodegenCreate(CodegenConfiguration Configuration, FILE *Output) {
    if (!Output)
        return NULL;

    CodegenContext *Context = calloc(1, sizeof(*Context));
    if (!Context)
        return NULL;

    Context -> Configuration = Configuration;
    Context -> Output = Output;
    Context -> Diagnostics = NULL;
    Context -> CurrentSpan = DIAGNOSTIC_NO_SPAN;

    return Context;
}

void CodegenDestroy(CodegenContext *Context) {
    free(Context);
}

const char *CodegenGetLastError(const CodegenContext *Context) {
    return Context ? Context -> LastError : "invalid codegen context";
}

int CodegenGenerate(CodegenContext *Context, SSProgram *Program) {
    if (!Context)
        return 0;

    Context -> ErrorCount = 0;
    Context -> WarningCount = 0;
    Context -> Failed = 0;
    Context -> LastError[0] = '\0';

    if (!Context -> Output) {
        CodegenSetError(Context, "output stream is null");
        
        return 0;
    }

    if (!Program || (Program -> Count > 0 && !Program -> Instructions)) {
        CodegenSetErrorCode(Context, DIAGNOSTIC_CODEGEN_INVALID_PROGRAM, DIAGNOSTIC_NO_SPAN, "invalid SS program");
        
        return 0;
    }

    CodegenVariableList Variables = {0};
    CodegenRegisterList Registers = {0};

    if (!CodegenCollectStorage(Context, Program, &Variables, &Registers))
        goto Failure;

    if (!CodegenWrite(Context, "/* Generated by Koboi C Codegen. Do not edit. */\n") || !CodegenWrite(Context, "#include <stdint.h>\n#include <stddef.h>\n#include <math.h>\n"))
        goto Failure;

    if (Context -> Configuration.Debug) {
        if (!CodegenWrite(Context, "#ifndef KOBOI_DEBUG\n#define KOBOI_DEBUG 1\n#endif\n"))
            goto Failure;
    }

    if (Context -> Configuration.EmitRuntime) {
        if (!CodegenWrite(Context, "#include \"CodegenRuntime.h\"\n"))
            goto Failure;
    }

    if (!CodegenWrite(Context, "\nint main(void) {\n   int __k_exit_code = 0;\n"))
        goto Failure;

    for (size_t i = 0; i < Registers.Count; ++i) {
        if (!CodegenWrite(Context, "    KValue ") || !CodegenWriteRegisterName(Context, Registers.Items[i]) || !CodegenWrite(Context, " = KNone();\n"))
            goto Failure;
    }

    for (size_t i = 0; i < Variables.Count; ++i) {
        if (!CodegenWrite(Context, "    KValue ") || !CodegenWriteVariableName(Context, Variables.Items[i]) || !CodegenWrite(Context, " = KNone();\n"))
            goto Failure;
    }

    if (!CodegenWrite(Context, "\n    KRuntimeInitialize();\n\n"))
        goto Failure;

    for (size_t i = 0; i < Program -> Count; ++i) {
        SSInstruction *Instruction = &Program -> Instructions[i];

        Context -> CurrentSpan = DiagnosticSpanMake(Instruction -> Line, Instruction -> Column, 1);

        if (!CodegenWrite(Context, "    "))
            goto Failure;

        if (!CodegenEmitInstruction(Context, Instruction, i))
            goto Failure;
    }

    if (!CodegenWrite(Context, "\n    goto __k_cleanup;\n\n__k_cleanup: ;\n"))
        goto Failure;

    for (size_t i = 0; i < Registers.Count; ++i) {
        if (!CodegenWrite(Context, "    KRelease(&") || !CodegenWriteRegisterName(Context, Registers.Items[i]) || !CodegenWrite(Context, ");\n"))
            goto Failure;
    }

    for (size_t i = 0; i < Variables.Count; ++i) {
        if (!CodegenWrite(Context, "    KRelease(&") || !CodegenWriteVariableName(Context, Variables.Items[i]) || !CodegenWrite(Context, ");\n"))
            goto Failure;
    }

    if (!CodegenWrite(Context, "    KRuntimeShutdown();\n    return __k_exit_code;\n" "}\n"))
        goto Failure;

    free(Variables.Items);
    free(Registers.Items);

    if (fflush(Context -> Output) != 0 || ferror(Context -> Output)) {
        CodegenSetError(Context, "failed flushing generated C output");
        
        return 0;
    }

    return 1;

    Failure:
        free(Variables.Items);
        free(Registers.Items);
        
        return 0;
}
