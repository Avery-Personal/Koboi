#ifndef BUILD_DIRECTORY_H
#define BUILD_DIRECTORY_H

    #define DIRECTORY_PREFIX "KoboiTemp"
    #define DIRECTORY_ID_LENGTH 12
    #define RUNTIME_HEADER_NAME "CodegenRuntime.h"

    typedef struct {
        char *Path;

        int Keep;
    } Directory;

    int DirectoryCreate(Directory *_Directory);
    int DirectoryDestroy(Directory *_Directory);

    char *DirectoryFile(const Directory *_Directory, const char *Name);

    char *FindRuntimeHeader(const char *argv, const char *SourceTreeHint);

    int InstallRuntime(const char *argv, const char *SourceTreeHint, const char *DestinationDirectory);

    char *PathDirectory(const char *Path);
    char *PathStem(const char *Path);

    const char *LastError(void);

#endif
