#ifndef KOBOI_STANDARD_LIBARY_FILE_SYSTEM_H
#define KOBOI_STANDARD_LIBARY_FILE_SYSTEM_H

    #include <stdio.h>
    #include <stdlib.h>
    #include <string.h>

    #define KFS_IS_STRING(V) ((V).Type == K_STRING)
    #define KFS_DATA(V) ((V).As.String -> Data)
    #define KFS_LENGTH(V) ((V).As.String -> Length)

    #define KFS_MAX_FILES 256

    static FILE *KFSFiles[KFS_MAX_FILES];

    static inline const char *KFSPath(KValue Value) {
        if (!KFS_IS_STRING(Value) || memchr(KFS_DATA(Value), '\0', KFS_LENGTH(Value)))
            KPanic("filesystem: path must be a string without NUL bytes");

        return KFS_DATA(Value);
    }

    static inline FILE **KFSSlot(KValue Handle) {
        if (Handle.Type != K_INT || Handle.As.Int < 0 || Handle.As.Int >= KFS_MAX_FILES || !KFSFiles[Handle.As.Int])
            KPanic("filesystem: invalid or closed file handle");

        return &KFSFiles[Handle.As.Int];
    }

    static inline KValue __KOBOI_FILESYSTEM_CREATE(const KValue *Args, size_t Count) {
        (void) Count;
        FILE *File = fopen(KFSPath(Args[0]), "ab");

        return KMakeInt(File != NULL && fclose(File) == 0);
    }

    static inline KValue __KOBOI_FILESYSTEM_OPEN(const KValue *Args, size_t Count) {
        (void) Count;

        const char *Path = KFSPath(Args[0]);

        for (int i = 0; i < KFS_MAX_FILES; i++) {
            if (KFSFiles[i])
                continue;

            KFSFiles[i] = fopen(Path, "r+b");

            return KMakeInt(KFSFiles[i] ? i : -1);
        }

        return KMakeInt(-1);
    }

    static inline KValue __KOBOI_FILESYSTEM_READ(const KValue *Args, size_t Count) {
        (void) Count;

        FILE *File = *KFSSlot(Args[0]);

        if (fseek(File, 0, SEEK_END) != 0)
            return KNone();

        long Size = ftell(File);
        if (Size < 0 || fseek(File, 0, SEEK_SET) != 0)
            return KNone();

        char *Buffer = malloc((size_t) Size + 1);
        if (!Buffer)
            return KNone();

        size_t Read = fread(Buffer, 1, (size_t) Size, File);
        if (ferror(File)) {
            clearerr(File);
            free(Buffer);

            return KNone();
        }

        Buffer[Read] = '\0';

        size_t Mark = KPoolMark();

        KValue Result = KMakeStringCopy(Buffer, Read);

        KRetain(Result);
        KPoolDrain(Mark);

        free(Buffer);

        return Result;
    }

    static inline KValue __KOBOI_FILESYSTEM_WRITE(const KValue *Args, size_t Count) {
        (void) Count;
        FILE *File = *KFSSlot(Args[0]);

        if (!KFS_IS_STRING(Args[1]))
            KPanic("filesystem: write expects a string");

        size_t Length = KFS_LENGTH(Args[1]);
        int Success = fseek(File, 0, SEEK_END) == 0
            && fwrite(KFS_DATA(Args[1]), 1, Length, File) == Length
            && fflush(File) == 0;

        return KMakeInt(Success);
    }

    static inline KValue __KOBOI_FILESYSTEM_CLOSE(const KValue *Args, size_t Count) {
        (void) Count;

        FILE **Slot = KFSSlot(Args[0]);
        
        int Success = fclose(*Slot) == 0;

        *Slot = NULL;

        return KMakeInt(Success);
    }

    static inline KValue __KOBOI_FILESYSTEM_DELETE(const KValue *Args, size_t Count) {
        (void) Count;

        return KMakeInt(remove(KFSPath(Args[0])) == 0);
    }

#endif
