#ifndef CLI_H
#define CLI_H

    #include "KoboiC.h"

    #define CLI_MAX_INPUTS 256

    typedef struct {
        const char *InputFile;
        const char *OutputFile;
        const char *CompilerName;

        const char *InputFiles[CLI_MAX_INPUTS];
        int InputCount;

        int EmitC;
        int Verbose;
        int Debug;

        int KeepTemp;

        int CompilerSpecified;
    } CLIOptions;

    typedef enum {
        CLI_RESULT_SUCCESS,
        CLI_RESULT_ERROR,
        CLI_RESULT_HELP,
        CLI_RESULT_VERSION
    } CLIResult;

    void CLIPrintHelp(const char *ProgramName);
    CLIResult CLIParseArguments(int argc, char **argv, CLIOptions *Options);

#endif
