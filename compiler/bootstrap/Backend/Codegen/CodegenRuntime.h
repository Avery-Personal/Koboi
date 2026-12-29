#ifndef CODEGEN_RUNTIME_H
#define CODEGEN_RUNTIME_H
    
    #include <stdio.h>
    #include <stdlib.h>
    #include <stdint.h>
    #include <stdarg.h>
    #include <string.h>
    #include <math.h>

    #if defined(__clang__)
        #pragma clang diagnostic ignored "-Wunknown-warning-option"
        #pragma clang diagnostic ignored "-Wunused-label"
        #pragma clang diagnostic ignored "-Wunused-variable"
        #pragma clang diagnostic ignored "-Wunused-function"
        #pragma clang diagnostic ignored "-Wunused-but-set-variable"
    #elif defined(__GNUC__)
        #pragma GCC diagnostic ignored "-Wunused-label"
        #pragma GCC diagnostic ignored "-Wunused-variable"
        #pragma GCC diagnostic ignored "-Wunused-function"
        #pragma GCC diagnostic ignored "-Wunused-but-set-variable"
    #endif
    
    #if defined(__GNUC__) || defined(__clang__)
        #define K_NORETURN __attribute__((noreturn))
        #define K_PRINTF(Format, First) __attribute__((format(printf, Format, First)))
    #else
        #define K_NORETURN
        #define K_PRINTF(Format, First)
    #endif
    
    typedef int64_t KInt;
    typedef double KFloat;
    typedef uint8_t KBool;
    
    #define K_UNORDERED 2
    #define K_INCOMPARABLE 3
    
    #define K_TRUE ((KBool) 1)
    #define K_FALSE ((KBool) 0)
    
    typedef enum {
        K_NONE = 0,
        K_INT,
        K_FLOAT,
        K_BOOL,
        K_STRING,
        K_ARRAY,
        K_POINTER
    } KType;
    
    struct KValue;
    
    typedef struct KString {
        size_t ReferenceCount;
        size_t Length;
        
        const char *Data;
    } KString;
    
    typedef struct KArray {
        size_t ReferenceCount;
        size_t Count;
        size_t Capacity;

        struct KValue *Items;
    } KArray;
    
    typedef struct KValue {
        KType Type;
    
        union {
            KInt Int;
            KFloat Float;
            KBool Bool;

            KString *String;
            KArray *Array;

            struct KValue *Pointer;
        } As;
    } KValue;
    
    typedef struct KRuntime {
        KValue *Pool;
        size_t PoolCount;
        size_t PoolCapacity;
    
        size_t LiveObjects;
        size_t TotalObjects;
    } KRuntime;
    
    static KRuntime KRuntimeState;
    
    static void KRelease(KValue *Slot);
    static void KPanic(const char *Format, ...) K_PRINTF(1, 2) K_NORETURN;

    static void KPanic(const char *Format, ...) {
        va_list Arguments;

        fflush(stdout);

        fprintf(stderr, "koboi: runtime error: ");

        va_start(Arguments, Format);
        vfprintf(stderr, Format, Arguments);
        va_end(Arguments);

        fputc('\n', stderr);

        exit(70);
    }
    
    static const char *KTypeName(KType Type) {
        switch (Type) {
            case K_NONE: return "none";
            case K_INT: return "int";
            case K_FLOAT: return "float";
            case K_BOOL: return "bool";
            case K_STRING: return "string";
            case K_ARRAY: return "array";
            case K_POINTER: return "pointer";
    
            default: return "unknown";
        }
    }
    
    static inline KValue KNone(void) {
        KValue Value = {0};
    
        return Value;
    }
    
    static inline KValue KMakeInt(KInt Number) {
        KValue Value = {0};
    
        Value.Type = K_INT;
        Value.As.Int = Number;
    
        return Value;
    }
    
    static inline KValue KMakeFloat(KFloat Number) {
        KValue Value = {0};
    
        Value.Type = K_FLOAT;
        Value.As.Float = Number;
    
        return Value;
    }
    
    static inline KValue KMakeBool(int Flag) {
        KValue Value = {0};
    
        Value.Type = K_BOOL;
        Value.As.Bool = Flag ? K_TRUE : K_FALSE;
    
        return Value;
    }
    
    static inline KValue KMakeStringLiteral(KString *String) {
        KValue Value = {0};
    
        Value.Type = K_STRING;
        Value.As.String = String;
    
        return Value;
    }
    
    static inline KValue KMakePointer(KValue *Target) {
        KValue Value = {0};
    
        Value.Type = K_POINTER;
        Value.As.Pointer = Target;
    
        return Value;
    }
    
    static int KIsHeap(KValue Value) {
        return Value.Type == K_STRING || Value.Type == K_ARRAY;
    }
    
    static size_t *KReferenceCount(KValue Value) {
        return Value.Type == K_STRING ? &Value.As.String -> ReferenceCount : &Value.As.Array -> ReferenceCount;
    }
    
    static void KRetain(KValue Value) {
        if (!KIsHeap(Value))
            return;
    
        size_t *Count = KReferenceCount(Value);
        if (*Count != 0)
            (*Count)++;
    }
    
    static void KPoolPush(KValue Value) {
        if (!KIsHeap(Value) || *KReferenceCount(Value) == 0)
            return;
    
        if (KRuntimeState.PoolCount >= KRuntimeState.PoolCapacity) {
            size_t NewCapacity = KRuntimeState.PoolCapacity ? KRuntimeState.PoolCapacity * 2 : 64;
            KValue *Grown = realloc(KRuntimeState.Pool, sizeof(KValue) * NewCapacity);
            if (!Grown)
                KPanic("out of memory");
    
            KRuntimeState.Pool = Grown;
            KRuntimeState.PoolCapacity = NewCapacity;
        }
    
        KRuntimeState.Pool[KRuntimeState.PoolCount++] = Value;
    }

    static size_t KPoolMark(void) {
        return KRuntimeState.PoolCount;
    }

    static void KPoolDrain(size_t Mark) {
        while (KRuntimeState.PoolCount > Mark) {
            KValue Value = KRuntimeState.Pool[--KRuntimeState.PoolCount];

            KRelease(&Value);
        }
    }
    
    static void KRelease(KValue *Slot) {
        KValue Value = *Slot;

        *Slot = KNone();

        if (!KIsHeap(Value))
            return;

        size_t *Count = KReferenceCount(Value);
        if (*Count == 0 || --(*Count) != 0)
            return;
        if (Value.Type == K_STRING) {
            free((void *) Value.As.String -> Data);
            free(Value.As.String);
        } else {
            for (size_t i = 0; i < Value.As.Array -> Count; i++)
                KRelease(&Value.As.Array -> Items[i]);
    
            free(Value.As.Array -> Items);
            free(Value.As.Array);
        }
    
        KRuntimeState.LiveObjects--;
    }
    
    static void KAssign(KValue *Slot, KValue Value) {
        KRetain(Value);
        KRelease(Slot);
    
        *Slot = Value;
    }
    
    static KValue KTake(KValue *Slot) {
        KValue Value = *Slot;
    
        *Slot = KNone();
    
        KPoolPush(Value);
    
        return Value;
    }
    
    static KValue KArrayNew(void) {
        KArray *Array = calloc(1, sizeof(KArray));
        if (!Array)
            KPanic("out of memory");
    
        Array -> ReferenceCount = 1;
    
        KRuntimeState.LiveObjects++;
        KRuntimeState.TotalObjects++;
    
        KValue Value = {0};
    
        Value.Type = K_ARRAY;
        Value.As.Array = Array;
    
        KPoolPush(Value);
    
        return Value;
    }
    
    static KInt KIndexOf(KValue Index) {
        if (Index.Type != K_INT)
            KPanic("an index must be an int, not %s", KTypeName(Index.Type));
    
        return Index.As.Int;
    }
    
    static KValue KIndexLoad(KValue Base, KValue Index) {
        if (Base.Type == K_POINTER) {
            if (!Base.As.Pointer)
                KPanic("null pointer dereference");
    
            return *Base.As.Pointer;
        }
    
        if (Base.Type != K_ARRAY)
            KPanic("cannot index a value of type %s", KTypeName(Base.Type));
    
        KInt Position = KIndexOf(Index);
        if (Position < 0 || (size_t) Position >= Base.As.Array -> Count)
            KPanic("index %lld is out of range (length %zu)", (long long) Position, Base.As.Array -> Count);
        return Base.As.Array -> Items[Position];
    }

    static void KIndexStore(KValue Base, KValue Index, KValue Value) {
        if (Base.Type == K_POINTER) {
            if (!Base.As.Pointer)
                KPanic("null pointer dereference");

            KAssign(Base.As.Pointer, Value);

            return;
        }

        if (Base.Type != K_ARRAY)
            KPanic("cannot index a value of type %s", KTypeName(Base.Type));

        KInt Position = KIndexOf(Index);
        if (Position < 0)
            KPanic("index %lld is out of range", (uint32_t) Position);

        KArray *Array = Base.As.Array;
    
        if ((size_t) Position >= Array -> Count) {
            size_t Needed = (size_t) Position + 1;
            if (Needed > Array -> Capacity) {
                size_t NewCapacity = Array -> Capacity ? Array -> Capacity : 4;
                while (NewCapacity < Needed)
                    NewCapacity *= 2;
    
                KValue *Grown = realloc(Array -> Items, sizeof(KValue) * NewCapacity);
                if (!Grown)
                    KPanic("out of memory");
    
                Array -> Items = Grown;
                Array -> Capacity = NewCapacity;
            }
    
            memset(Array -> Items + Array -> Count, 0, sizeof(KValue) * (Needed - Array -> Count));
    
            Array -> Count = Needed;
        }
    
        KAssign(&Array -> Items[Position], Value);
    }
    
    static KValue KClone(KValue Value) {
        if (Value.Type != K_ARRAY)
            return Value;
    
        KValue Copy = KArrayNew();
    
        for (size_t i = 0; i < Value.As.Array -> Count; i++)
            KIndexStore(Copy, KMakeInt((KInt) i), KClone(Value.As.Array -> Items[i]));
    
        return Copy;
    }
    
    static KValue KStringConcat(KValue Left, KValue Right) {
        size_t Length = Left.As.String -> Length + Right.As.String -> Length;
    
        KString *String = malloc(sizeof(KString));
        char *Data = malloc(Length + 1);
        if (!String || !Data)
            KPanic("out of memory");
    
        memcpy(Data, Left.As.String -> Data, Left.As.String -> Length);
        memcpy(Data + Left.As.String -> Length, Right.As.String -> Data, Right.As.String -> Length);
    
        Data[Length] = '\0';
    
        String -> ReferenceCount = 1;
        String -> Length = Length;
        String -> Data = Data;
    
        KRuntimeState.LiveObjects++;
        KRuntimeState.TotalObjects++;
    
        KValue Value = KMakeStringLiteral(String);
    
        KPoolPush(Value);
    
        return Value;
    }

    static KValue KMakeStringCopy(const char *Data, size_t Length) {
        KString *String = malloc(sizeof(KString));
        char *Copy = malloc(Length + 1);

        if (!String || !Copy)
            KPanic("out of memory");

        memcpy(Copy, Data, Length);

        Copy[Length] = '\0';

        String -> ReferenceCount = 1;
        String -> Length = Length;
        String -> Data = Copy;

        KRuntimeState.LiveObjects++;
        KRuntimeState.TotalObjects++;

        KValue Value = KMakeStringLiteral(String);

        KPoolPush(Value);

        return Value;
    }
    
    static int KIsNumber(KValue Value) {
        return Value.Type == K_INT || Value.Type == K_FLOAT;
    }
    
    static KFloat KToFloat(KValue Value) {
        return Value.Type == K_INT ? (KFloat) Value.As.Int : Value.As.Float;
    }
    
    static KValue KCoerceFloat(KValue Value) {
        return Value.Type == K_INT ? KMakeFloat((KFloat) Value.As.Int) : Value;
    }
    
    static KValue KAdd(KValue Left, KValue Right) {
        if (Left.Type == K_INT && Right.Type == K_INT)
            return KMakeInt((KInt) ((uint64_t) Left.As.Int + (uint64_t) Right.As.Int));
    
        if (KIsNumber(Left) && KIsNumber(Right))
            return KMakeFloat(KToFloat(Left) + KToFloat(Right));
    
        if (Left.Type == K_STRING && Right.Type == K_STRING)
            return KStringConcat(Left, Right);
    
        KPanic("cannot add %s and %s", KTypeName(Left.Type), KTypeName(Right.Type));
    }
    
    static KValue KSubtract(KValue Left, KValue Right) {
        if (Left.Type == K_INT && Right.Type == K_INT)
            return KMakeInt((KInt) ((uint64_t) Left.As.Int - (uint64_t) Right.As.Int));
    
        if (KIsNumber(Left) && KIsNumber(Right))
            return KMakeFloat(KToFloat(Left) - KToFloat(Right));
    
        KPanic("cannot subtract %s from %s", KTypeName(Right.Type), KTypeName(Left.Type));
    }
    
    static KValue KMultiply(KValue Left, KValue Right) {
        if (Left.Type == K_INT && Right.Type == K_INT)
            return KMakeInt((KInt) ((uint64_t) Left.As.Int * (uint64_t) Right.As.Int));
    
        if (KIsNumber(Left) && KIsNumber(Right))
            return KMakeFloat(KToFloat(Left) * KToFloat(Right));
    
        KPanic("cannot multiply %s and %s", KTypeName(Left.Type), KTypeName(Right.Type));
    }
    
    static KValue KDivide(KValue Left, KValue Right) {
        if (Left.Type == K_INT && Right.Type == K_INT) {
            if (Right.As.Int == 0)
                KPanic("division by zero");
    
            if (Right.As.Int == -1)
                return KMakeInt((KInt) (0 - (uint64_t) Left.As.Int));
    
            return KMakeInt(Left.As.Int / Right.As.Int);
        }
    
        if (KIsNumber(Left) && KIsNumber(Right))
            return KMakeFloat(KToFloat(Left) / KToFloat(Right));
    
        KPanic("cannot divide %s by %s", KTypeName(Left.Type), KTypeName(Right.Type));
    }
    
    static KValue KModulo(KValue Left, KValue Right) {
        if (Left.Type == K_INT && Right.Type == K_INT) {
            if (Right.As.Int == 0)
                KPanic("modulo by zero");
    
            if (Right.As.Int == -1)
                return KMakeInt(0);
    
            return KMakeInt(Left.As.Int % Right.As.Int);
        }
    
        if (KIsNumber(Left) && KIsNumber(Right)) {
            KFloat Dividend = KToFloat(Left);
            KFloat Divisor = KToFloat(Right);
    
            return KMakeFloat(Dividend - (KFloat) (KInt) (Dividend / Divisor) * Divisor);
        }
    
        KPanic("cannot take %s modulo %s", KTypeName(Left.Type), KTypeName(Right.Type));
    }
    
    static int KCompare(KValue Left, KValue Right) {
        if (Left.Type == K_INT && Right.Type == K_INT)
            return Left.As.Int < Right.As.Int ? -1 : Left.As.Int > Right.As.Int;
    
        if (KIsNumber(Left) && KIsNumber(Right)) {
            KFloat A = KToFloat(Left);
            KFloat B = KToFloat(Right);
    
            if (isnan(A) || isnan(B))
                return K_UNORDERED;
    
            return A < B ? -1 : A > B;
        }
    
        if (Left.Type == K_BOOL && Right.Type == K_BOOL)
            return (int) Left.As.Bool - (int) Right.As.Bool;
    
        if (Left.Type == K_STRING && Right.Type == K_STRING) {
            size_t Shortest = Left.As.String -> Length < Right.As.String -> Length ? Left.As.String -> Length : Right.As.String -> Length;
            int Order = memcmp(Left.As.String -> Data, Right.As.String -> Data, Shortest);
            if (Order == 0)
                return Left.As.String -> Length < Right.As.String -> Length ? -1 : Left.As.String -> Length > Right.As.String -> Length;
    
            return Order < 0 ? -1 : 1;
        }
    
        return K_INCOMPARABLE;
    }
    
    static int KOrder(KValue Left, KValue Right) {
        int Order = KCompare(Left, Right);
        if (Order == K_INCOMPARABLE)
            KPanic("cannot compare %s and %s", KTypeName(Left.Type), KTypeName(Right.Type));
    
        return Order;
    }
    
    static KValue KEqual(KValue Left, KValue Right) {
        int Order = KCompare(Left, Right);
        if (Order != K_INCOMPARABLE)
            return KMakeBool(Order == 0);
    
        if (Left.Type != Right.Type)
            return KMakeBool(0);
    
        switch (Left.Type) {
            case K_NONE: return KMakeBool(1);
            case K_ARRAY: return KMakeBool(Left.As.Array == Right.As.Array);
            case K_POINTER: return KMakeBool(Left.As.Pointer == Right.As.Pointer);
    
            default: return KMakeBool(0);
        }
    }
    
    static KValue KNotEqual(KValue Left, KValue Right) {
        return KMakeBool(!KEqual(Left, Right).As.Bool);
    }
    
    static KValue KLess(KValue Left, KValue Right) {
        return KMakeBool(KOrder(Left, Right) == -1);
    }
    
    static KValue KLessEqual(KValue Left, KValue Right) {
        int Order = KOrder(Left, Right);
    
        return KMakeBool(Order == -1 || Order == 0);
    }
    
    static KValue KGreater(KValue Left, KValue Right) {
        return KMakeBool(KOrder(Left, Right) == 1);
    }
    
    static KValue KGreaterEqual(KValue Left, KValue Right) {
        int Order = KOrder(Left, Right);
    
        return KMakeBool(Order == 1 || Order == 0);
    }
    
    static int KIsTrue(KValue Value) {
        switch (Value.Type) {
            case K_NONE: return 0;
            case K_INT: return Value.As.Int != 0;
            case K_FLOAT: return Value.As.Float != 0;
            case K_BOOL: return Value.As.Bool != 0;
            case K_STRING: return Value.As.String -> Length > 0;
            case K_ARRAY: return 1;
            case K_POINTER: return Value.As.Pointer != NULL;
    
            default: return 0;
        }
    }
    
    static KValue KAnd(KValue Left, KValue Right) {
        return KMakeBool(KIsTrue(Left) && KIsTrue(Right));
    }
    
    static KValue KOr(KValue Left, KValue Right) {
        return KMakeBool(KIsTrue(Left) || KIsTrue(Right));
    }
    
    static KValue KNot(KValue Value) {
        return KMakeBool(!KIsTrue(Value));
    }
    
    static void KWriteFloat(FILE *Stream, KFloat Number) {
        char Buffer[64];
    
        snprintf(Buffer, sizeof(Buffer), "%.15g", Number);
    
        if (!strpbrk(Buffer, ".eEnN"))
            strcat(Buffer, ".0");
    
        fputs(Buffer, Stream);
    }
    
    static void KWriteValue(FILE *Stream, KValue Value, int Quote) {
        switch (Value.Type) {
            case K_NONE:
                fputs("none", Stream);
    
                break;
    
            case K_INT:
                fprintf(Stream, "%lld", (uint32_t) Value.As.Int);
    
                break;
    
            case K_FLOAT:
                KWriteFloat(Stream, Value.As.Float);
    
                break;
    
            case K_BOOL:
                fputs(Value.As.Bool ? "true" : "false", Stream);
    
                break;
    
            case K_STRING:
                if (Quote)
                    fputc('"', Stream);
    
                fwrite(Value.As.String -> Data, 1, Value.As.String -> Length, Stream);
    
                if (Quote)
                    fputc('"', Stream);
    
                break;
    
            case K_ARRAY:
                fputc('[', Stream);
    
                for (size_t i = 0; i < Value.As.Array -> Count; i++) {
                    if (i > 0)
                        fputs(", ", Stream);
    
                    KWriteValue(Stream, Value.As.Array -> Items[i], 1);
                }
    
                fputc(']', Stream);
    
                break;
    
            case K_POINTER:
                fprintf(Stream, "<pointer %p>", (void *) Value.As.Pointer);
    
                break;
        }
    }
    
    static KValue KPrint(const KValue *Arguments, size_t Count) {
        for (size_t i = 0; i < Count; i++)
            KWriteValue(stdout, Arguments[i], 0);
    
        return KNone();
    }
    
    static KValue KPrintLine(const KValue *Arguments, size_t Count) {
        KPrint(Arguments, Count);

        fputc('\n', stdout);
    
        return KNone();
    }
    
    static void KRuntimeInitialize(void) {
        memset(&KRuntimeState, 0, sizeof(KRuntimeState));
    }
    
    static void KRuntimeShutdown(void) {
        KPoolDrain(0);
    
        free(KRuntimeState.Pool);
    
        KRuntimeState.Pool = NULL;
        KRuntimeState.PoolCount = 0;
        KRuntimeState.PoolCapacity = 0;
    
        #ifdef KOBOI_DEBUG
            fprintf(stderr, "[KRuntime] %zu objects allocated, %zu still alive\n", KRuntimeState.TotalObjects, KRuntimeState.LiveObjects);
        #endif
    
        fflush(stdout);
    }

#endif
