#ifndef KOBOI_BUILTINS_H
#define KOBOI_BUILTINS_H

    #include <stddef.h>
    #include <stdint.h>
    #include <string.h>

    #define KOBOI_BUILTIN_VARIADIC SIZE_MAX

    typedef enum {
        KOBOI_BUILTIN_PRINT,
    } KoboiBuiltinID;

    typedef struct {
        const char *Name;
        size_t NameLength;

        KoboiBuiltinID ID;

        size_t MinimumArguments;
        size_t MaximumArguments;
        
        const char *RuntimeFunction;
    } KoboiBuiltin;

    static const KoboiBuiltin KOBOI_BUILTIN_TABLE[] = {
        {"print", sizeof("print") - 1, KOBOI_BUILTIN_PRINT, 0, KOBOI_BUILTIN_VARIADIC, "KPrintLine"},
    };

    static inline const KoboiBuiltin *KoboiFindBuiltin(const char *Name, size_t Length) {
        if (!Name || Length == 0)
            return NULL;

        for (size_t i = 0; i < sizeof(KOBOI_BUILTIN_TABLE) / sizeof(KOBOI_BUILTIN_TABLE[0]); ++i) {
            const KoboiBuiltin *Builtin = &KOBOI_BUILTIN_TABLE[i];

            if (Builtin -> NameLength == Length && memcmp(Builtin -> Name, Name, Length) == 0)
                return Builtin;
        }

        return NULL;
    }

    static inline int KoboiBuiltinAcceptsArgumentCount(const KoboiBuiltin *Builtin, size_t Count) {
        return Builtin && Count >= Builtin -> MinimumArguments && Count <= Builtin -> MaximumArguments;
    }

#endif
