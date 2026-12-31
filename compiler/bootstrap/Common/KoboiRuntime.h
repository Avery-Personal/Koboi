#ifndef KOBOI_RUNTIMES_H
#define KOBOI_RUNTIMES_H

    #include <stddef.h>
    #include <stdint.h>
    #include <string.h>

    #define KOBOI_RUNTIME_VARIADIC SIZE_MAX

    typedef enum {
        KOBOI_RUNTIME_FILESYSTEM_CREATE,
        KOBOI_RUNTIME_FILESYSTEM_OPEN,
        KOBOI_RUNTIME_FILESYSTEM_READ,
        KOBOI_RUNTIME_FILESYSTEM_WRITE,
        KOBOI_RUNTIME_FILESYSTEM_CLOSE,
        KOBOI_RUNTIME_FILESYSTEM_DELETE,
    } KoboiRuntimeID;

    typedef enum {
        KOBOI_DEPENDENCY_NONE = 0,
        KOBOI_DEPENDENCY_FILESYSTEM,

        KOBOI_DEPENDENCY_COUNT
    } KoboiRuntimeDependency;

    typedef struct {
        uint8_t Dependencies[(KOBOI_DEPENDENCY_COUNT + 7) / 8];
    } KoboiDependencySet;

    typedef struct {
        const char *Name;
        size_t NameLength;

        KoboiRuntimeID ID;

        size_t MinimumArguments;
        size_t MaximumArguments;

        const char *RuntimeFunction;
        KoboiRuntimeDependency Dependency;
    } KoboiRuntime;

    static const KoboiRuntime KOBOI_RUNTIME_TABLE[] = {
        {"__KOBOI_FILESYSTEM_CREATE", sizeof("__KOBOI_FILESYSTEM_CREATE") - 1, KOBOI_RUNTIME_FILESYSTEM_CREATE, 1, 1, "__KOBOI_FILESYSTEM_CREATE", KOBOI_DEPENDENCY_FILESYSTEM},
        {"__KOBOI_FILESYSTEM_OPEN", sizeof("__KOBOI_FILESYSTEM_OPEN") - 1, KOBOI_RUNTIME_FILESYSTEM_OPEN, 1, 1, "__KOBOI_FILESYSTEM_OPEN", KOBOI_DEPENDENCY_FILESYSTEM},
        {"__KOBOI_FILESYSTEM_READ", sizeof("__KOBOI_FILESYSTEM_READ") - 1, KOBOI_RUNTIME_FILESYSTEM_READ, 1, 1, "__KOBOI_FILESYSTEM_READ", KOBOI_DEPENDENCY_FILESYSTEM},
        {"__KOBOI_FILESYSTEM_WRITE", sizeof("__KOBOI_FILESYSTEM_WRITE") - 1, KOBOI_RUNTIME_FILESYSTEM_WRITE, 2, 2, "__KOBOI_FILESYSTEM_WRITE", KOBOI_DEPENDENCY_FILESYSTEM},
        {"__KOBOI_FILESYSTEM_CLOSE", sizeof("__KOBOI_FILESYSTEM_CLOSE") - 1, KOBOI_RUNTIME_FILESYSTEM_CLOSE, 1, 1, "__KOBOI_FILESYSTEM_CLOSE", KOBOI_DEPENDENCY_FILESYSTEM},
        {"__KOBOI_FILESYSTEM_DELETE", sizeof("__KOBOI_FILESYSTEM_DELETE") - 1, KOBOI_RUNTIME_FILESYSTEM_DELETE, 1, 1, "__KOBOI_FILESYSTEM_DELETE", KOBOI_DEPENDENCY_FILESYSTEM},
    };

    static inline const KoboiRuntime *KoboiFindRuntime(const char *Name, size_t Length) {
        if (!Name || Length == 0)
            return NULL;

        for (size_t i = 0; i < sizeof(KOBOI_RUNTIME_TABLE) / sizeof(KOBOI_RUNTIME_TABLE[0]); ++i) {
            const KoboiRuntime *Runtime = &KOBOI_RUNTIME_TABLE[i];

            if (Runtime -> NameLength == Length && memcmp(Runtime -> Name, Name, Length) == 0)
                return Runtime;
        }

        return NULL;
    }

    static inline int KoboiRuntimeAcceptsArgumentCount(const KoboiRuntime *Runtime, size_t Count) {
        return Runtime && Count >= Runtime -> MinimumArguments && Count <= Runtime -> MaximumArguments;
    }

    static inline void KoboiAddDependency(KoboiDependencySet *Set, KoboiRuntimeDependency Dependency) {
        if (!Set || Dependency <= KOBOI_DEPENDENCY_NONE || Dependency >= KOBOI_DEPENDENCY_COUNT)
            return;

        size_t Index = (size_t) Dependency;

        Set -> Dependencies[Index / 8] |= (uint8_t) (1u << (Index % 8));
    }

    static inline int KoboiHasDependency(const KoboiDependencySet *Set, KoboiRuntimeDependency Dependency) {
        if (!Set || Dependency <= KOBOI_DEPENDENCY_NONE || Dependency >= KOBOI_DEPENDENCY_COUNT)
            return 0;

        size_t Index = (size_t) Dependency;

        return (Set -> Dependencies[Index / 8] & (uint8_t) (1u << (Index % 8))) != 0;
    }

#endif
