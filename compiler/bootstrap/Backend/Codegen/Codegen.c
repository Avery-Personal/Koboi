#ifndef _WIN32
    #define _XOPEN_SOURCE 700
#endif

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdarg.h>
#include <string.h>
#include <math.h>
#include <errno.h>
#include <inttypes.h>

#include "Codegen.h"
#include "../../Common/KoboiBuiltins.h"
#include "../../Common/KoboiRuntime.h"

#define KOBOI_RUNTIME_DIRECTORY "../../Runtime/"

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

typedef struct {
    size_t LabelIndex;
    size_t Start;
    size_t End;
    SSSlice Name;

    size_t ParameterCount;
    size_t ArgumentCapacity;
} CodegenFunction;

typedef struct {
    const char *Header;
} KoboiDependencyInfo;

static const KoboiDependencyInfo KOBOI_DEPENDENCY_TABLE[] = {
    [KOBOI_DEPENDENCY_FILESYSTEM] = {"fs/KoboiFileSystem.h"},
};

void CodegenSetDiagnostics(CodegenContext *Context, DiagnosticEngine *Diagnostics) {
    if (!Context)
        return;

    Context -> Diagnostics = Diagnostics;
}

void CodegenSetFiles(CodegenContext *Context, DiagnosticEngine *const *Diagnostics, const char *const *Names, size_t Count) {
    if (!Context)
        return;

    Context -> FileDiagnostics = Diagnostics;
    Context -> FileNames = Names;
    Context -> FileCount = Count;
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

static DiagnosticEngine *CodegenEngine(const CodegenContext *Context) {
    if (Context -> FileDiagnostics && Context -> CurrentFile < Context -> FileCount && Context -> FileDiagnostics[Context -> CurrentFile])
        return Context -> FileDiagnostics[Context -> CurrentFile];

    return Context -> Diagnostics;
}

static void CodegenSetPosition(CodegenContext *Context, const SSInstruction *Instruction) {
    Context -> CurrentSpan = DiagnosticSpanMake(Instruction -> Line, Instruction -> Column, 1);
    Context -> CurrentFile = Instruction -> FileID;
}

static const char *CodegenFileName(const CodegenContext *Context, uint32_t FileID) {
    if (Context -> FileNames && FileID < Context -> FileCount && Context -> FileNames[FileID])
        return Context -> FileNames[FileID];

    return NULL;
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

    DiagnosticEngine *Engine = CodegenEngine(Context);
    if (Engine) {
        DiagnosticError(Engine, DIAG_STAGE_CODEGEN, Code, Span, "%s", Context -> LastError);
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

    DiagnosticEngine *Engine = CodegenEngine(Context);
    if (Engine) {
        DiagnosticError(Engine, DIAG_STAGE_CODEGEN, DIAGNOSTIC_CODEGEN_FAILURE, Context -> CurrentSpan, "%s", Context -> LastError);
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

static int CodegenResolveRuntime(const char *Header, char *Out, size_t Size) {
    char Joined[4096];
    int Length;

    const char *Root = getenv("KOBOI_RUNTIME");
    if (Root && *Root) {
        Length = snprintf(Joined, sizeof(Joined), "%s/%s", Root, Header);
    } else {
        const char *Source = __FILE__;
        const char *Slash = strrchr(Source, '/');

        #ifdef _WIN32
            const char *Backslash = strrchr(Source, '\\');
            if (!Slash || (Backslash && Backslash > Slash))
                Slash = Backslash;
        #endif

        int Directory = Slash ? (int) (Slash - Source + 1) : 0;
        
        Length = snprintf(Joined, sizeof(Joined), "%.*s" KOBOI_RUNTIME_DIRECTORY "%s", Directory, Source, Header);
    }

    if (Length < 0 || (size_t) Length >= sizeof(Joined))
        return 0;

    #ifdef _WIN32
        if (!_fullpath(Out, Joined, Size))
            return 0;

        for (char *Character = Out; *Character; ++Character) {
            if (*Character == '\\')
                *Character = '/';
        }
    #else
        char *Full = realpath(Joined, NULL);
        if (!Full)
            return 0;

        int Written = snprintf(Out, Size, "%s", Full);
        free(Full);

        if (Written < 0 || (size_t) Written >= Size)
            return 0;
    #endif

    FILE *File = fopen(Out, "rb");
    if (!File)
        return 0;

    fclose(File);

    return 1;
}

static int CodegenWriteDependencies(CodegenContext *Context, const KoboiDependencySet *Dependencies) {
    for (size_t i = 1; i < KOBOI_DEPENDENCY_COUNT; ++i) {
        if (!KoboiHasDependency(Dependencies, (KoboiRuntimeDependency) i))
            continue;

        if (i >= sizeof(KOBOI_DEPENDENCY_TABLE) / sizeof(KOBOI_DEPENDENCY_TABLE[0])) {
            CodegenSetError(Context, "invalid runtime dependency %zu", i);

            return 0;
        }

        const KoboiDependencyInfo *Dependency = &KOBOI_DEPENDENCY_TABLE[i];
        if (!Dependency -> Header) {
            CodegenSetError(Context, "runtime dependency %zu has no registered header", i);
            
            return 0;
        }

        char Path[4096];
        if (!CodegenResolveRuntime(Dependency -> Header, Path, sizeof(Path))) {
            CodegenSetError(Context, "cannot find runtime library '%s' (set KOBOI_RUNTIME to the Runtime directory)", Dependency -> Header);

            return 0;
        }

        if (!CodegenWrite(Context, "#include \"%s\"\n", Path))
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

static int CodegenCollectStorage(CodegenContext *Context, SSProgram *Program, size_t Start, size_t End, CodegenVariableList *Variables, CodegenRegisterList *Registers) {
    if (Start > End || End > Program -> Count) {
        CodegenSetError(Context, "invalid instruction range while collecting storage");
        
        return 0;
    }

    for (size_t i = Start; i < End; ++i) {
        SSInstruction *Instruction = &Program -> Instructions[i];

        CodegenSetPosition(Context, Instruction);

        if (!CodegenCollectOperand(Context, Variables, Registers, Instruction -> Destination) || !CodegenCollectOperand(Context, Variables, Registers, Instruction -> Source1) || !CodegenCollectOperand(Context, Variables, Registers, Instruction -> Source2))
            return 0;
    }

    return 1;
}

static int CodegenCollectDependencies(CodegenContext *Context, SSProgram *Program, KoboiDependencySet *Dependencies) {
    if (!Context || !Program || !Dependencies)
        return 0;

    for (size_t i = 0; i < Program -> Count; ++i) {
        SSInstruction *Instruction = &Program -> Instructions[i];

        CodegenSetPosition(Context, Instruction);

        if (Instruction -> Op != SS_OP_SYS)
            continue;

        if (Instruction -> Source1.Type != SS_OPERAND_SYMBOL) {
            CodegenSetError(Context, "SYS instruction requires a valid system function symbol");

            return 0;
        }

        const KoboiRuntime *Runtime = KoboiFindRuntime(Instruction -> Source1.Symbol.Start, Instruction -> Source1.Symbol.Length);

        if (!Runtime)
            continue;

        KoboiAddDependency(Dependencies, Runtime -> Dependency);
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

static int CodegenWriteFunctionName(CodegenContext *Context, SSSlice Name) {
    static const char Hex[] = "0123456789abcdef";

    if (!Name.Start || Name.Length == 0) {
        CodegenSetError(Context, "cannot emit an empty function name");
        
        return 0;
    }

    if (!CodegenWrite(Context, "__k_function_"))
        return 0;

    for (uint32_t i = 0; i < Name.Length; ++i) {
        uint8_t Byte = (unsigned char) Name.Start[i];
        if (!CodegenWrite(Context, "%c%c", Hex[Byte >> 4], Hex[Byte & 0x0f]))
            return 0;
    }

    return 1;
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

            return CodegenWriteFunctionName(Context, Operand.Symbol);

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

static int CodegenWriteLineDirective(CodegenContext *Context, const SSInstruction *Instruction) {
    const char *Name = CodegenFileName(Context, Instruction -> FileID);
    if (!Name)
        Name = "Koboi";

    if (!CodegenWrite(Context, "#line %" PRIu32 " ", Instruction -> Line))
        return 0;

    if (!CodegenWriteCString(Context, Name, strlen(Name)))
        return 0;

    return CodegenWrite(Context, "\n");
}

static int CodegenIsFunctionLabel(const SSInstruction *Instruction) {
    return Instruction && Instruction -> Op == SS_OP_LABEL && Instruction -> Destination.Type == SS_OPERAND_SYMBOL;
}

static int CodegenReadIndex(CodegenContext *Context, SSOperand Operand, size_t *Value, const char *Description) {
    if (Operand.Type != SS_OPERAND_CONSTANT || Operand.Constant.Kind != CONST_INT || Operand.Constant.Int < 0 || (uint64_t) Operand.Constant.Int > (uint64_t) SIZE_MAX) {
        CodegenSetError(Context, "%s must be a non-negative integer constant", Description);

        return 0;
    }

    *Value = (size_t) Operand.Constant.Int;

    return 1;
}

static int CodegenMeasureRange(CodegenContext *Context, SSProgram *Program, size_t Start, size_t End, size_t *ParameterCount, size_t *ArgumentCapacity) {
    *ParameterCount = 0;
    *ArgumentCapacity = 0;

    for (size_t i = Start; i < End; ++i) {
        SSInstruction *Instruction = &Program -> Instructions[i];
        size_t Index = 0;

        if (Instruction -> Op == SS_OP_PARAM) {
            CodegenSetPosition(Context, Instruction);

            if (!CodegenReadIndex(Context, Instruction -> Source1, &Index, "parameter index"))
                return 0;
            
                if (Index == SIZE_MAX) {
                CodegenSetError(Context, "parameter index is too large");
                
                return 0;
            }

            if (Index + 1 > *ParameterCount)
                *ParameterCount = Index + 1;
        } else if (Instruction -> Op == SS_OP_ARG) {
            CodegenSetPosition(Context, Instruction);

            if (!CodegenReadIndex(Context, Instruction -> Source1, &Index, "argument index"))
                return 0;
            
            if (Index == SIZE_MAX) {
                CodegenSetError(Context, "argument index is too large");
                
                return 0;
            }

            if (Index + 1 > *ArgumentCapacity)
                *ArgumentCapacity = Index + 1;
        }
    }

    return 1;
}

static int CodegenWriteStorageDeclarations(CodegenContext *Context, CodegenVariableList *Variables, CodegenRegisterList *Registers) {
    for (size_t i = 0; i < Registers -> Count; ++i) {
        if (!CodegenWrite(Context, "    KValue ") || !CodegenWriteRegisterName(Context, Registers -> Items[i]) || !CodegenWrite(Context, " = KNone();\n"))
            return 0;
    }

    for (size_t i = 0; i < Variables -> Count; ++i) {
        if (!CodegenWrite(Context, "    KValue ") || !CodegenWriteVariableName(Context, Variables -> Items[i]) || !CodegenWrite(Context, " = KNone();\n"))
            return 0;
    }

    return 1;
}

static int CodegenWriteArgumentArray(CodegenContext *Context, size_t ArgumentCapacity) {
    size_t Capacity = ArgumentCapacity ? ArgumentCapacity : 1;
    
    return CodegenWrite(Context, "    KValue __k_call_args[%zu] = {0};\n", Capacity);
}

static int CodegenReleaseArgumentArray(CodegenContext *Context, size_t ArgumentCapacity) {
    size_t Capacity = ArgumentCapacity ? ArgumentCapacity : 1;
    
    for (size_t i = 0; i < Capacity; ++i) {
        if (!CodegenWrite(Context, "    KRelease(&__k_call_args[%zu]);\n", i))
            return 0;
    }
    
    return 1;
}

static int CodegenEmitArgument(CodegenContext *Context, SSInstruction *Instruction, size_t ArgumentCapacity) {
    size_t Index = 0;
    
    if (!CodegenReadIndex(Context, Instruction -> Source1, &Index, "argument index"))
        return 0;

    if (Index >= ArgumentCapacity) {
        CodegenSetError(Context, "argument index %zu exceeds this function's argument buffer", Index);
        
        return 0;
    }

    if (!CodegenWrite(Context, "KAssign(&__k_call_args[%zu], ", Index) || !CodegenWriteValue(Context, Instruction -> Destination))
        return 0;

    return CodegenWrite(Context, ");\n");
}

static int CodegenEmitParameter(CodegenContext *Context, SSInstruction *Instruction, int InFunction, size_t ParameterCount) {
    size_t Index = 0;
    
    if (!InFunction) {
        CodegenSetError(Context, "PARAM instruction appears outside a function");
        
        return 0;
    }

    if (!CodegenReadIndex(Context, Instruction -> Source1, &Index, "parameter index"))
        return 0;

    if (Index >= ParameterCount) {
        CodegenSetError(Context, "parameter index %zu is outside the function parameter list", Index);
        
        return 0;
    }

    if (!CodegenWrite(Context, "KAssign(" ) || !CodegenWriteAddress(Context, Instruction -> Destination) || !CodegenWrite(Context, ", __k_args[%zu]);\n", Index))
        return 0;

    return 1;
}

static int CodegenEmitCall(CodegenContext *Context, SSInstruction *Instruction, size_t ArgumentCapacity) {
    size_t ArgumentCount = 0;
    if (!CodegenReadIndex(Context, Instruction -> Source2, &ArgumentCount, "call argument count"))
        return 0;

    if (ArgumentCount > ArgumentCapacity) {
        CodegenSetError(Context, "call requests %zu arguments but only %zu argument slots were emitted", ArgumentCount, ArgumentCapacity);
        
        return 0;
    }

    if (Instruction -> Source1.Type != SS_OPERAND_SYMBOL) {
        CodegenSetError(Context, "direct CALL requires a function symbol");
        
        return 0;
    }

    if (!CodegenWrite(Context, "{ KValue __k_call_result = ") || !CodegenWriteFunctionName(Context, Instruction -> Source1.Symbol) || !CodegenWrite(Context, "(__k_call_args, %zu);\n    KAssign(", ArgumentCount) || !CodegenWriteAddress(Context, Instruction -> Destination) || !CodegenWrite(Context, ", __k_call_result);\n    KRelease(&__k_call_result);\n"))
        return 0;

    for (size_t i = 0; i < ArgumentCount; ++i) {
        if (!CodegenWrite(Context, "    KRelease(&__k_call_args[%zu]);\n", i))
            return 0;
    }

    return CodegenWrite(Context, "}\n");
}

static int CodegenEmitBuiltin(CodegenContext *Context, SSInstruction *Instruction, size_t ArgumentCapacity) {
    size_t ArgumentCount = 0;
    if (!CodegenReadIndex(Context, Instruction -> Source2, &ArgumentCount, "built-in argument count"))
        return 0;

    if (ArgumentCount > ArgumentCapacity) {
        CodegenSetError(Context, "built-in call requests more arguments than its argument buffer contains");
        
        return 0;
    }

    if (Instruction -> Source1.Type != SS_OPERAND_SYMBOL) {
        CodegenSetError(Context, "SYS instruction requires a built-in function symbol");
        
        return 0;
    }

    const KoboiBuiltin *Builtin = KoboiFindBuiltin(Instruction -> Source1.Symbol.Start, Instruction -> Source1.Symbol.Length);
    if (!Builtin) {
        CodegenSetError(Context, "unknown built-in function '%.*s'", (int) Instruction -> Source1.Symbol.Length, Instruction -> Source1.Symbol.Start);
        
        return 0;
    }

    if (!KoboiBuiltinAcceptsArgumentCount(Builtin, ArgumentCount)) {
        CodegenSetError(Context, "built-in function '%s' called with an invalid number of arguments", Builtin -> Name);
        
        return 0;
    }

    if (!CodegenWrite(Context, "{ KValue __k_call_result = %s(__k_call_args, %zu);\n    KAssign(", Builtin -> RuntimeFunction, ArgumentCount) || !CodegenWriteAddress(Context, Instruction -> Destination) || !CodegenWrite(Context, ", __k_call_result);\n    KRelease(&__k_call_result);\n"))
        return 0;

    for (size_t i = 0; i < ArgumentCount; ++i) {
        if (!CodegenWrite(Context, "    KRelease(&__k_call_args[%zu]);\n", i))
            return 0;
    }

    return CodegenWrite(Context, "}\n");
}

static int CodegenEmitRuntime(CodegenContext *Context, SSInstruction *Instruction, size_t ArgumentCapacity) {
    size_t ArgumentCount = 0;
    if (!CodegenReadIndex(Context, Instruction -> Source2, &ArgumentCount, "runtime argument count"))
        return 0;

    if (ArgumentCount > ArgumentCapacity) {
        CodegenSetError(Context, "runtime call requests more arguments than its argument buffer contains");
        
        return 0;
    }

    if (Instruction -> Source1.Type != SS_OPERAND_SYMBOL) {
        CodegenSetError(Context, "SYS instruction requires a built-in function symbol");
        
        return 0;
    }

    const KoboiRuntime *Runtime = KoboiFindRuntime(Instruction -> Source1.Symbol.Start, Instruction -> Source1.Symbol.Length);
    if (!Runtime) {
        CodegenSetError(Context, "unknown built-in function '%.*s'", (int) Instruction -> Source1.Symbol.Length, Instruction -> Source1.Symbol.Start);
        
        return 0;
    }

    if (!KoboiRuntimeAcceptsArgumentCount(Runtime, ArgumentCount)) {
        CodegenSetError(Context, "Runtime function '%s' called with an invalid number of arguments", Runtime -> Name);
        
        return 0;
    }

    if (!CodegenWrite(Context, "{ KValue __k_call_result = %s(__k_call_args, %zu);\n    KAssign(", Runtime -> RuntimeFunction, ArgumentCount) || !CodegenWriteAddress(Context, Instruction -> Destination) || !CodegenWrite(Context, ", __k_call_result);\n    KRelease(&__k_call_result);\n"))
        return 0;

    for (size_t i = 0; i < ArgumentCount; ++i) {
        if (!CodegenWrite(Context, "    KRelease(&__k_call_args[%zu]);\n", i))
            return 0;
    }

    return CodegenWrite(Context, "}\n");
}

static int CodegenEmitInstruction(CodegenContext *Context, SSInstruction *Instruction, size_t Index, int InFunction, size_t ParameterCount, size_t ArgumentCapacity) {
    if (Context -> Configuration.EmitComments) {
        if (!CodegenWrite(Context, "    /* SS[%zu]: %s */\n", Index, CodegenOpcodeName(Instruction -> Op)))
            return 0;
    }

    if (Context -> Configuration.EmitLineDirectives && Instruction -> Line > 0) {
        if (!CodegenWriteLineDirective(Context, Instruction))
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
            if (InFunction) {
                if (!CodegenWrite(Context, "{ KValue __k_return_temp = ")) return 0;
                if (!CodegenWriteValue(Context, Instruction -> Destination)) return 0;
                return CodegenWrite(Context, "; KRetain(__k_return_temp); KRelease(&__k_return_value); __k_return_value = __k_return_temp; goto __k_function_cleanup; }\n");
            }

            if (!CodegenWrite(Context, "{ KValue __k_return_value = ")) return 0;
            if (!CodegenWriteValue(Context, Instruction -> Destination)) return 0;
            if (!CodegenWrite(Context,
                ";\n      if (__k_return_value.Type == K_INT) __k_exit_code = (int)__k_return_value.As.Int;\n"
                "      else if (__k_return_value.Type == K_BOOL) __k_exit_code = (int)__k_return_value.As.Bool;\n"
                "      else __k_exit_code = 0;\n    }\n    goto __k_cleanup;\n")) return 0;

            return 1;

        case SS_OP_CALL: return CodegenEmitCall(Context, Instruction, ArgumentCapacity);
        case SS_OP_PARAM: return CodegenEmitParameter(Context, Instruction, InFunction, ParameterCount);
        case SS_OP_ARG: return CodegenEmitArgument(Context, Instruction, ArgumentCapacity);
        case SS_OP_SYS: {
            if (Instruction -> Source1.Type != SS_OPERAND_SYMBOL) {
                CodegenSetError(Context, "SYS instruction requires a valid system function symbol");

                return 0;
            }

            const KoboiRuntime *Runtime = KoboiFindRuntime(Instruction -> Source1.Symbol.Start, Instruction -> Source1.Symbol.Length);

            if (Runtime)
                return CodegenEmitRuntime(Context, Instruction, ArgumentCapacity);

            return CodegenEmitBuiltin(Context, Instruction, ArgumentCapacity);
        }

        case SS_OP_CALL_INDIRECT:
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

static int CodegenBuildFunctionList(CodegenContext *Context, SSProgram *Program, CodegenFunction **OutFunctions, size_t *OutFunctionCount, size_t *OutMainEnd) {
    *OutFunctions = NULL;
    *OutFunctionCount = 0;
    *OutMainEnd = Program -> Count;

    if (Program -> Count == 0)
        return 1;

    if (Program -> Count > SIZE_MAX / sizeof(CodegenFunction)) {
        CodegenSetError(Context, "too many function instructions");
        
        return 0;
    }

    CodegenFunction *Functions = calloc(Program -> Count, sizeof(*Functions));
    if (!Functions) {
        CodegenSetError(Context, "out of memory while collecting functions");
        
        return 0;
    }

    for (size_t i = 0; i < Program -> Count; ++i) {
        SSInstruction *Instruction = &Program -> Instructions[i];
        if (!CodegenIsFunctionLabel(Instruction))
            continue;

        if (*OutFunctionCount == 0)
            *OutMainEnd = i;
        else
            Functions[*OutFunctionCount - 1].End = i;

        if (!Instruction -> Destination.Symbol.Start || Instruction -> Destination.Symbol.Length == 0) {
            CodegenSetPosition(Context, Instruction);
            CodegenSetError(Context, "function label has an empty symbol name");
            
            free(Functions);
            
            return 0;
        }

        CodegenFunction *Function = &Functions[(*OutFunctionCount)++];
        
        Function -> LabelIndex = i;
        Function -> Start = i + 1;
        Function -> End = Program -> Count;
        Function -> Name = Instruction -> Destination.Symbol;
    }

    for (size_t i = 0; i < *OutFunctionCount; ++i) {
        CodegenFunction *Function = &Functions[i];
        if (!CodegenMeasureRange(Context, Program, Function -> Start, Function -> End, &Function -> ParameterCount, &Function -> ArgumentCapacity)) {
            free(Functions);
            
            return 0;
        }
    }

    *OutFunctions = Functions;
    
    return 1;
}

static CodegenFunction *CodegenFindFunction(CodegenFunction *Functions, size_t FunctionCount, SSSlice Name) {
    for (size_t i = 0; i < FunctionCount; ++i) {
        if (Functions[i].Name.Length == Name.Length && Functions[i].Name.Start && Name.Start && memcmp(Functions[i].Name.Start, Name.Start, Name.Length) == 0)
            return &Functions[i];
    }

    return NULL;
}

static int CodegenValidateFunctions(CodegenContext *Context, SSProgram *Program, size_t MainEnd, CodegenFunction *Functions, size_t FunctionCount) {
    int Valid = 1;

    for (size_t i = 0; i < FunctionCount; ++i) {
        for (size_t j = i + 1; j < FunctionCount; ++j) {
            if (Functions[i].Name.Length != Functions[j].Name.Length || memcmp(Functions[i].Name.Start, Functions[j].Name.Start, Functions[i].Name.Length) != 0)
                continue;

            SSInstruction *First = &Program -> Instructions[Functions[i].LabelIndex];
            SSInstruction *Later = &Program -> Instructions[Functions[j].LabelIndex];

            const char *FirstFile = CodegenFileName(Context, First -> FileID);

            CodegenSetPosition(Context, Later);

            if (FirstFile)
                CodegenSetError(Context, "function '%.*s' is already defined in '%s' (line %u)", (int) Functions[i].Name.Length, Functions[i].Name.Start, FirstFile, First -> Line);
            else
                CodegenSetError(Context, "duplicate function definition '%.*s'", (int) Functions[i].Name.Length, Functions[i].Name.Start);
                
            Valid = 0;
        }
    }

    for (size_t i = 0; i < Program -> Count; ++i) {
        SSInstruction *Instruction = &Program -> Instructions[i];
        if (Instruction -> Op != SS_OP_CALL)
            continue;

        CodegenSetPosition(Context, Instruction);

        if (Instruction -> Source1.Type != SS_OPERAND_SYMBOL) {
            CodegenSetError(Context, "CALL instruction does not reference a named function");
            
            Valid = 0;

            continue;
        }

        CodegenFunction *Function = CodegenFindFunction(Functions, FunctionCount, Instruction -> Source1.Symbol);
        if (!Function) {
            CodegenSetError(Context, "call to undefined function '%.*s'", (int) Instruction -> Source1.Symbol.Length, Instruction -> Source1.Symbol.Start);
            
            Valid = 0;

            continue;
        }

        size_t ArgumentCount = 0;
        if (!CodegenReadIndex(Context, Instruction -> Source2, &ArgumentCount, "call argument count")) {
            Valid = 0;

            continue;
        }

        if (ArgumentCount != Function -> ParameterCount) {
            CodegenSetError(Context, "function '%.*s' expects %zu arguments, but call supplies %zu", (int) Function -> Name.Length, Function -> Name.Start, Function -> ParameterCount, ArgumentCount);
            
            Valid = 0;
        }
    }

    (void) MainEnd;

    return Valid;
}

static int CodegenEmitFunction(CodegenContext *Context, SSProgram *Program, CodegenFunction *Function) {
    CodegenVariableList Variables = {0};
    CodegenRegisterList Registers = {0};

    if (!CodegenCollectStorage(Context, Program, Function -> Start, Function -> End, &Variables, &Registers))
        goto Failure;

    if (!CodegenWrite(Context, "\nstatic KValue ") || !CodegenWriteFunctionName(Context, Function -> Name) || !CodegenWrite(Context, "(const KValue *__k_args, size_t __k_arg_count) {\n"))
        goto Failure;

    if (!CodegenWriteStorageDeclarations(Context, &Variables, &Registers) || !CodegenWriteArgumentArray(Context, Function -> ArgumentCapacity))
        goto Failure;

    if (!CodegenWrite(Context, "    KValue __k_return_value = KNone();\n    if (__k_arg_count != %zu) KPanic(\"function called with an incorrect argument count (expected %%zu, got %%zu)\", (size_t)%zu, __k_arg_count);\n\n", Function -> ParameterCount, Function -> ParameterCount))
        goto Failure;

    for (size_t i = Function -> Start; i < Function -> End; ++i) {
        SSInstruction *Instruction = &Program -> Instructions[i];
        
        CodegenSetPosition(Context, Instruction);

        if (!CodegenWrite(Context, "    ") || !CodegenEmitInstruction(Context, Instruction, i, 1, Function -> ParameterCount, Function -> ArgumentCapacity))
            goto Failure;
    }

    if (!CodegenWrite(Context, "    goto __k_function_cleanup;\n\n__k_function_cleanup: ;\n"))
        goto Failure;

    if (!CodegenReleaseArgumentArray(Context, Function -> ArgumentCapacity))
        goto Failure;

    for (size_t i = 0; i < Registers.Count; ++i) {
        if (!CodegenWrite(Context, "    KRelease(&") || !CodegenWriteRegisterName(Context, Registers.Items[i]) || !CodegenWrite(Context, ");\n"))
            goto Failure;
    }

    for (size_t i = 0; i < Variables.Count; ++i) {
        if (!CodegenWrite(Context, "    KRelease(&") || !CodegenWriteVariableName(Context, Variables.Items[i]) || !CodegenWrite(Context, ");\n"))
            goto Failure;
    }

    if (!CodegenWrite(Context, "    return __k_return_value;\n}\n"))
        goto Failure;

    free(Variables.Items);
    free(Registers.Items);
    
    return 1;

    Failure:
        free(Variables.Items);
        free(Registers.Items);

    return 0;
}

int CodegenGenerate(CodegenContext *Context, SSProgram *Program) {
    if (!Context)
        return 0;

    Context -> ErrorCount = 0;
    Context -> WarningCount = 0;
    Context -> Failed = 0;
    Context -> CurrentFile = 0;
    Context -> LastError[0] = '\0';

    if (!Context -> Output) {
        CodegenSetError(Context, "output stream is null");
        
        return 0;
    }

    if (!Program || (Program -> Count > 0 && !Program -> Instructions)) {
        CodegenSetErrorCode(Context, DIAGNOSTIC_CODEGEN_INVALID_PROGRAM, DIAGNOSTIC_NO_SPAN, "invalid SS program");
        
        return 0;
    }

    CodegenFunction *Functions = NULL;

    size_t FunctionCount = 0;
    size_t MainEnd = 0;
    size_t MainParameterCount = 0;
    size_t MainArgumentCapacity = 0;

    CodegenVariableList Variables = {0};
    CodegenRegisterList Registers = {0};

    KoboiDependencySet Dependencies = {0};

    if (!CodegenBuildFunctionList(Context, Program, &Functions, &FunctionCount, &MainEnd))
        goto Failure;

    if (!CodegenMeasureRange(Context, Program, 0, MainEnd, &MainParameterCount, &MainArgumentCapacity))
        goto Failure;

    if (!CodegenCollectStorage(Context, Program, 0, MainEnd, &Variables, &Registers))
        goto Failure;

    if (!CodegenValidateFunctions(Context, Program, MainEnd, Functions, FunctionCount))
        goto Failure;

    if (!CodegenCollectDependencies(Context, Program, &Dependencies))
        goto Failure;

    if (!CodegenWrite(Context, "/* Generated by Koboi C Codegen. Do not edit. */\n") || !CodegenWrite(Context, "#include <stdint.h>\n#include <stddef.h>\n#include <math.h>\n"))
        goto Failure;

    if (MainParameterCount != 0) {
        CodegenSetError(Context, "PARAM instruction appears in top-level code");
        
        goto Failure;
    }

    if (Context -> Configuration.Debug) {
        if (!CodegenWrite(Context, "#ifndef KOBOI_DEBUG\n#define KOBOI_DEBUG 1\n#endif\n"))
            goto Failure;
    }

    if (Context -> Configuration.EmitRuntime) {
        if (!CodegenWrite(Context, "#include \"CodegenRuntime.h\"\n"))
            goto Failure;
    }

    if (!CodegenWriteDependencies(Context, &Dependencies))
        goto Failure;
    
    for (size_t i = 0; i < FunctionCount; ++i) {
        if (!CodegenWrite(Context, "static KValue ") || !CodegenWriteFunctionName(Context, Functions[i].Name) || !CodegenWrite(Context, "(const KValue *__k_args, size_t __k_arg_count);\n"))
            goto Failure;
    }

    for (size_t i = 0; i < FunctionCount; ++i) {
        if (!CodegenEmitFunction(Context, Program, &Functions[i]))
            goto Failure;
    }
    
    if (!CodegenWrite(Context, "\nint main(void) {\n    int __k_exit_code = 0;\n"))
        goto Failure;

     if (!CodegenWriteStorageDeclarations(Context, &Variables, &Registers) || !CodegenWriteArgumentArray(Context, MainArgumentCapacity))
        goto Failure;

    if (!CodegenWrite(Context, "\n    KRuntimeInitialize();\n\n"))
        goto Failure;

    for (size_t i = 0; i < MainEnd; ++i) {
        SSInstruction *Instruction = &Program -> Instructions[i];

        CodegenSetPosition(Context, Instruction);

        if (!CodegenWrite(Context, "    ") || !CodegenEmitInstruction(Context, Instruction, i, 0, 0, MainArgumentCapacity))
            goto Failure;
    }

    SSSlice EntryName = {
        .Start = "main",
        .Length = sizeof("main") - 1
    };

    CodegenFunction *Entry = CodegenFindFunction(Functions, FunctionCount, EntryName);
    if (Entry) {
        if (Entry -> ParameterCount != 0) {
            CodegenSetPosition(Context, &Program -> Instructions[Entry -> LabelIndex]);
            CodegenSetError(Context, "entry function 'main' must not have parameters");

            goto Failure;
        }

        if (!CodegenWrite(Context, "    { KValue __k_entry_result = ") || !CodegenWriteFunctionName(Context, Entry -> Name) || !CodegenWrite(Context, "(NULL, 0); KRelease(&__k_entry_result); }\n"))
            goto Failure;
    }

    if (!CodegenWrite(Context, "\n    goto __k_cleanup;\n\n__k_cleanup: ;\n"))
        goto Failure;

    if (!CodegenReleaseArgumentArray(Context, MainArgumentCapacity))
        goto Failure;

    for (size_t i = 0; i < Registers.Count; ++i) {
        if (!CodegenWrite(Context, "    KRelease(&") || !CodegenWriteRegisterName(Context, Registers.Items[i]) || !CodegenWrite(Context, ");\n"))
            goto Failure;
    }

    for (size_t i = 0; i < Variables.Count; ++i) {
        if (!CodegenWrite(Context, "    KRelease(&") || !CodegenWriteVariableName(Context, Variables.Items[i]) || !CodegenWrite(Context, ");\n"))
            goto Failure;
    }

    if (!CodegenWrite(Context, "    KRuntimeShutdown();\n    return __k_exit_code;\n}\n"))
        goto Failure;

    free(Functions);
    free(Variables.Items);
    free(Registers.Items);

    if (fflush(Context -> Output) != 0 || ferror(Context -> Output)) {
        CodegenSetError(Context, "failed flushing generated C output");
        
        return 0;
    }

    return 1;

    Failure:
        free(Functions);
        free(Variables.Items);
        free(Registers.Items);
        
        return 0;
}
