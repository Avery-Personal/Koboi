#ifdef _WIN32
    #define _CRT_RAND_S
    #define _CRT_SECURE_NO_WARNINGS
#else
    #ifndef _POSIX_C_SOURCE
        #define _POSIX_C_SOURCE 200809L
    #endif

    #ifndef _DEFAULT_SOURCE
        #define _DEFAULT_SOURCE
    #endif
#endif

#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <stdint.h>
#include <string.h>
#include <errno.h>
#include <time.h>

#ifdef _WIN32
    #include <windows.h>
    #include <direct.h>
    #include <bcrypt.h>

    //#pragma comment(lib, "bcrypt.lib")

    #define SEPARATOR '\\'
#else
    #include <unistd.h>
    #include <dirent.h>
    #include <sys/stat.h>
    #include <sys/types.h>

    #ifdef __APPLE__
        #include <mach-o/dyld.h>
    #endif

    #define SEPARATOR '/'
#endif

#include "Directory.h"

#ifndef PATH_MAX
    #define PATH_MAX 4096
#endif

static char Error[512];

static void SetError(const char *Format, ...) {
    va_list Arguments;

    va_start(Arguments, Format);

    vsnprintf(Error, sizeof(Error), Format, Arguments);

    va_end(Arguments);
}

const char *LastError(void) {
    return Error[0] ? Error : "unknown build directory error";
}

static int IsSeparator(char Character) {
    #ifdef _WIN32
        return Character == '/' || Character == '\\';
    #else
        return Character == '/';
    #endif
}

static const char *LastSeparator(const char *Path) {
    const char *Last = NULL;

    for (const char *Cursor = Path; *Cursor; Cursor++) {
        if (IsSeparator(*Cursor))
            Last = Cursor;
    }

    return Last;
}

static char *Duplicate(const char *Text, size_t Length) {
    char *Copy = malloc(Length + 1);
    if (!Copy)
        return NULL;

    memcpy(Copy, Text, Length);

    Copy[Length] = '\0';

    return Copy;
}

static char *JoinPath(const char *Directory, const char *Name) {
    size_t Length = strlen(Directory);

    int NeedsSeparator = Length > 0 && !IsSeparator(Directory[Length - 1]);

    char *Path = malloc(Length + strlen(Name) + 2);
    if (!Path)
        return NULL;

    memcpy(Path, Directory, Length);

    if (NeedsSeparator)
        Path[Length++] = SEPARATOR;

    strcpy(Path + Length, Name);

    return Path;
}

char *PathDirectory(const char *Path) {
    const char *Separator = LastSeparator(Path);
    if (!Separator)
        return Duplicate(".", 1);

    if (Separator == Path)
        return Duplicate(Path, 1);

    return Duplicate(Path, (size_t) (Separator - Path));
}

char *PathStem(const char *Path) {
    const char *Separator = LastSeparator(Path);
    const char *Name = Separator ? Separator + 1 : Path;
    const char *Dot = strrchr(Name, '.');

    size_t Length = Dot && Dot != Name ? (size_t) (Dot - Name) : strlen(Name);

    return Duplicate(Name, Length);
}

static int RandomBytes(unsigned char *Buffer, size_t Length) {
    #ifdef _WIN32
        return BCryptGenRandom(NULL, Buffer, (ULONG) Length, BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0;
        //for (size_t i = 0; i < Length; i++) {
        //    unsigned int Value;

        //    if (rand_s(&Value) != 0)
        //        return 0;

        //    Buffer[i] = (unsigned char) Value;
        //}

        //return 1;
    #else
        FILE *Source = fopen("/dev/urandom", "rb");
        if (Source) {
            size_t Read = fread(Buffer, 1, Length, Source);

            fclose(Source);

            if (Read == Length)
                return 1;
        }

        static uint64_t State = 0;
        if (State == 0)
            State = (uint64_t) time(NULL) * 6364136223846793005ULL ^ (uint64_t) getpid() ^ (uint64_t) (size_t) Buffer;

        for (size_t i = 0; i < Length; i++) {
            State ^= State << 13;
            State ^= State >> 7;
            State ^= State << 17;

            Buffer[i] = (unsigned char) (State >> 24);
        }

        return 1;
    #endif
}

static const char *TemporaryRoot(void) {
    #ifdef _WIN32
        static const char *Variables[] = { "TEMP", "TMP", NULL };
    #else
        static const char *Variables[] = { "TMPDIR", NULL };
    #endif

    for (int i = 0; Variables[i]; i++) {
        const char *Value = getenv(Variables[i]);
        if (Value && Value[0])
            return Value;
    }

    #ifdef _WIN32
        return ".";
    #else
        return "/tmp";
    #endif
}

static int MakeDirectory(const char *Path) {
    #ifdef _WIN32
        return _mkdir(Path);
    #else
        return mkdir(Path, 0700);
    #endif
}

int DirectoryCreate(Directory *Directory) {
    static const char Alphabet[] = "_-0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";

    Directory -> Path = NULL;

    const char *Root = TemporaryRoot();

    for (int Attempt = 0; Attempt < 32; Attempt++) {
        unsigned char Random[DIRECTORY_ID_LENGTH];

        if (!RandomBytes(Random, sizeof(Random))) {
            SetError("failed to gather random bytes for the build directory name");

            return 0;
        }

        char Name[sizeof(DIRECTORY_PREFIX) + DIRECTORY_ID_LENGTH];

        memcpy(Name, DIRECTORY_PREFIX, sizeof(DIRECTORY_PREFIX) - 1);

        for (int i = 0; i < DIRECTORY_ID_LENGTH; i++)
            Name[sizeof(DIRECTORY_PREFIX) - 1 + i] = Alphabet[Random[i] & 63];

        Name[sizeof(DIRECTORY_PREFIX) - 1 + DIRECTORY_ID_LENGTH] = '\0';

        char *Path = JoinPath(Root, Name);
        if (!Path) {
            SetError("out of memory while creating the build directory path");

            return 0;
        }

        if (MakeDirectory(Path) == 0) {
            Directory -> Path = Path;

            return 1;
        }

        int Code = errno;
        if (Code != EEXIST) {
            SetError("failed to create build directory '%s': %s", Path, strerror(Code));

            free(Path);

            return 0;
        }

        free(Path);
    }

    SetError("failed to find an unused build directory name in '%s'", Root);

    return 0;
}

char *DirectoryFile(const Directory *_Directory, const char *Name) {
    if (!_Directory || !_Directory -> Path)
        return NULL;

    return JoinPath(_Directory -> Path, Name);
}

static int RemoveTree(const char *Path) {
    #ifdef _WIN32
        DWORD Attributes = GetFileAttributesA(Path);
        if (Attributes == INVALID_FILE_ATTRIBUTES)
            return GetLastError() == ERROR_FILE_NOT_FOUND;

        if (!(Attributes & FILE_ATTRIBUTE_DIRECTORY) || (Attributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
            if (Attributes & FILE_ATTRIBUTE_DIRECTORY)
                return RemoveDirectoryA(Path) != 0;

            SetFileAttributesA(Path, FILE_ATTRIBUTE_NORMAL);

            return DeleteFileA(Path) != 0;
        }

        char *Pattern = JoinPath(Path, "*");
        if (!Pattern)
            return 0;

        WIN32_FIND_DATAA Entry;
        HANDLE Handle = FindFirstFileA(Pattern, &Entry);

        free(Pattern);

        int Success = 1;

        if (Handle != INVALID_HANDLE_VALUE) {
            do {
                if (strcmp(Entry.cFileName, ".") == 0 || strcmp(Entry.cFileName, "..") == 0)
                    continue;

                char *Child = JoinPath(Path, Entry.cFileName);

                if (!Child || !RemoveTree(Child))
                    Success = 0;

                free(Child);
            } while (FindNextFileA(Handle, &Entry));

            FindClose(Handle);
        }

        if (!RemoveDirectoryA(Path))
            Success = 0;

        return Success;
    #else
        struct stat Information;

        if (lstat(Path, &Information) != 0)
            return errno == ENOENT;

        if (!S_ISDIR(Information.st_mode))
            return unlink(Path) == 0;

        DIR *_Directory = opendir(Path);
        if (!_Directory)
            return 0;

        int Success = 1;

        struct dirent *Entry;

        while ((Entry = readdir(_Directory)) != NULL) {
            if (strcmp(Entry -> d_name, ".") == 0 || strcmp(Entry -> d_name, "..") == 0)
                continue;

            char *Child = JoinPath(Path, Entry -> d_name);
            if (!Child || !RemoveTree(Child))
                Success = 0;

            free(Child);
        }

        closedir(_Directory);

        if (rmdir(Path) != 0)
            Success = 0;

        return Success;
    #endif
}

int DirectoryDestroy(Directory *Directory) {
    if (!Directory || !Directory -> Path)
        return 1;

    int Success = 1;

    if (!Directory -> Keep) {
        const char *Separator = LastSeparator(Directory -> Path);
        const char *Name = Separator ? Separator + 1 : Directory -> Path;

        if (strncmp(Name, DIRECTORY_PREFIX, sizeof(DIRECTORY_PREFIX) - 1) != 0) {
            SetError("refusing to delete '%s': not a Koboi build directory", Directory -> Path);

            Success = 0;
        } else if (!RemoveTree(Directory -> Path)) {
            SetError("failed to fully remove build directory '%s'", Directory -> Path);

            Success = 0;
        }
    }

    free(Directory -> Path);

    Directory -> Path = NULL;

    return Success;
}

static int FileExists(const char *Path) {
    FILE *File = fopen(Path, "rb");
    if (!File)
        return 0;

    fclose(File);

    return 1;
}

static char *BuildExecutableDirectory(const char *argv) {
    char Buffer[PATH_MAX];

    #if defined(_WIN32)
        DWORD Length = GetModuleFileNameA(NULL, Buffer, (DWORD) sizeof(Buffer));
        if (Length > 0 && Length < sizeof(Buffer))
            return PathDirectory(Buffer);
    #elif defined(__APPLE__)
        uint32_t Size = (uint32_t) sizeof(Buffer);
        if (_NSGetExecutablePath(Buffer, &Size) == 0) {
            char Resolved[PATH_MAX];

            return PathDirectory(realpath(Buffer, Resolved) ? Resolved : Buffer);
        }
    #elif defined(__linux__)
        ssize_t Length = readlink("/proc/self/exe", Buffer, sizeof(Buffer) - 1);
        if (Length > 0) {
            Buffer[Length] = '\0';

            return PathDirectory(Buffer);
        }
    #endif

    if (argv && LastSeparator(argv))
        return PathDirectory(argv);

    return NULL;
}

static int IsDirectory(const char *Path) {
    #ifdef _WIN32
        DWORD Attributes = GetFileAttributesA(Path);

        return Attributes != INVALID_FILE_ATTRIBUTES && (Attributes & FILE_ATTRIBUTE_DIRECTORY);
    #else
        struct stat Information;

        return stat(Path, &Information) == 0 && S_ISDIR(Information.st_mode);
    #endif
}

char *FindRuntimeHeader(const char *argv, const char *SourceTreeHint) {
    const char *Override = getenv("KOBOI_RUNTIME");
    if (Override && Override[0]) {
        char *Candidate = IsDirectory(Override) ? JoinPath(Override, RUNTIME_HEADER_NAME) : Duplicate(Override, strlen(Override));
        if (Candidate && FileExists(Candidate))
            return Candidate;

        free(Candidate);
    }

    char *ExecutableDirectory = BuildExecutableDirectory(argv);
    if (ExecutableDirectory) {
        char *Candidate = JoinPath(ExecutableDirectory, RUNTIME_HEADER_NAME);
        if (Candidate && FileExists(Candidate)) {
            free(ExecutableDirectory);

            return Candidate;
        }

        free(Candidate);

        char *Share = JoinPath(ExecutableDirectory, "../share/koboi");

        Candidate = Share ? JoinPath(Share, RUNTIME_HEADER_NAME) : NULL;

        free(Share);
        free(ExecutableDirectory);

        if (Candidate && FileExists(Candidate))
            return Candidate;

        free(Candidate);
    }

    if (SourceTreeHint && FileExists(SourceTreeHint))
        return Duplicate(SourceTreeHint, strlen(SourceTreeHint));

    return NULL;
}

static int SameFile(const char *Left, const char *Right) {
    #ifdef _WIN32
        char A[MAX_PATH], B[MAX_PATH];
        if (!_fullpath(A, Left, sizeof(A)) || !_fullpath(B, Right, sizeof(B)))
            return 0;

        return _stricmp(A, B) == 0;
    #else
        struct stat A, B;
        if (stat(Left, &A) != 0 || stat(Right, &B) != 0)
            return 0;

        return A.st_dev == B.st_dev && A.st_ino == B.st_ino;
    #endif
}

static int DirectoryCopyFile(const char *Source, const char *Destination) {
    if (SameFile(Source, Destination))
        return 1;

    FILE *Input = fopen(Source, "rb");
    if (!Input) {
        SetError("failed to open '%s': %s", Source, strerror(errno));

        return 0;
    }

    FILE *Output = fopen(Destination, "wb");
    if (!Output) {
        SetError("failed to create '%s': %s", Destination, strerror(errno));

        fclose(Input);

        return 0;
    }

    char Buffer[8192];
    size_t Read;

    int Success = 1;

    while ((Read = fread(Buffer, 1, sizeof(Buffer), Input)) > 0) {
        if (fwrite(Buffer, 1, Read, Output) != Read) {
            Success = 0;

            break;
        }
    }

    if (ferror(Input))
        Success = 0;

    if (fclose(Output) != 0)
        Success = 0;

    fclose(Input);

    if (!Success)
        SetError("failed copying '%s' to '%s'", Source, Destination);

    return Success;
}

int InstallRuntime(const char *argv, const char *SourceTreeHint, const char *DestinationDirectory) {
    char *Source = FindRuntimeHeader(argv, SourceTreeHint);
    if (!Source) {
        SetError("could not find %s (set KOBOI_RUNTIME to its path, or place it next to the compiler)", RUNTIME_HEADER_NAME);

        return 0;
    }

    char *Destination = JoinPath(DestinationDirectory, RUNTIME_HEADER_NAME);
    if (!Destination) {
        free(Source);

        SetError("out of memory while installing the runtime header");

        return 0;
    }

    int Success = DirectoryCopyFile(Source, Destination);

    free(Source);
    free(Destination);

    return Success;
}
