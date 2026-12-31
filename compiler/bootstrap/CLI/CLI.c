#include <stdio.h>
#include <string.h>

#include "CLI.h"

void CLIPrintHelp(const char *ProgramName) {
    printf(
        "Koboi Compiler\n"
        "\n"
        "Usage: %s [OPTIONS] <INPUT>\n"
        "\n"
        "Arguments:\n"
        "  INPUT                  Koboi source file(s)\n"
        "\n"
        "Options:\n"
        "  -o, --output FILE    ┃  Specify output location\n"
        "  -c, --emit-c         ┃  Generate C source only\n"
        "      --no-compile     ┃  Disable automatic C compilation\n"
        "      --compiler NAME  ┃  Select C compiler\n"
        "      --cc NAME        ┃  Alias for --compiler\n"
        "  -k, --keep-temp      ┃  Keep temporary build directory\n"
        "  -g                   ┃  Enable debug information\n"
        "  -v, --verbose        ┃  Enable verbose output\n"
        "  -h, --help           ┃  Display this help message\n"
        "      --version        ┃  Display compiler version\n"
        "\n"
        "Examples:\n"
        "  %s main.kb\n"
        "  %s main.kb -o build/main\n"
        "  %s main.kb -c -o build/main.c\n"
        "  %s main.kb --compiler clang\n"
        "\n",
        ProgramName,
        ProgramName,
        ProgramName,
        ProgramName,
        ProgramName
    );
}

CLIResult CLIParseArguments(int argc, char **argv, CLIOptions *Options) {
    if (!Options)
        return CLI_RESULT_ERROR;

    *Options = (CLIOptions) {
        .InputFile = NULL,
        .InputCount = 0,
        .OutputFile = NULL,
        .CompilerName = NULL,
        .EmitC = 0,
        .Verbose = 0,
        .Debug = 0,
        .KeepTemp = 0,
        .CompilerSpecified = 0
    };

    int PositionalOnly = 0;

    for (int i = 1; i < argc; i++) {
        const char *Argument = argv[i];

        if (!PositionalOnly && strcmp(Argument, "--") == 0) {
            PositionalOnly = 1;
            
            continue;
        }

        if (!PositionalOnly && (strcmp(Argument, "-h") == 0 || strcmp(Argument, "--help") == 0)) {
                return CLI_RESULT_HELP;
        }

        if (!PositionalOnly && strcmp(Argument, "--version") == 0) {
            return CLI_RESULT_VERSION;
        }

        if (!PositionalOnly && (strcmp(Argument, "-o") == 0 || strcmp(Argument, "--output") == 0)) {
            if (++i >= argc) {
                fprintf(stderr, "Koboi: missing argument for '%s'\n", Argument);
                
                return CLI_RESULT_ERROR;
            }

            Options -> OutputFile = argv[i];
            
            continue;
        }

        if (!PositionalOnly && (strcmp(Argument, "-c") == 0 || strcmp(Argument, "--emit-c") == 0 || strcmp(Argument, "--no-compile") == 0)) {
            Options -> EmitC = 1;

            continue;
        }

        if (!PositionalOnly && (strcmp(Argument, "--compiler") == 0 || strcmp(Argument, "--cc") == 0)) {
            if (++i >= argc) {
                fprintf(stderr, "Koboi: missing compiler name\n");
                
                return CLI_RESULT_ERROR;
            }

            Options -> CompilerName = argv[i];
            Options -> CompilerSpecified = 1;
            
            continue;
        }

        if (!PositionalOnly && (strcmp(Argument, "-k") == 0 || strcmp(Argument, "--keep-temp") == 0)) {
            Options -> KeepTemp = 1;
            
            continue;
        }

        if (!PositionalOnly && strcmp(Argument, "-g") == 0) {
            Options -> Debug = 1;

            continue;
        }

        if (!PositionalOnly && (strcmp(Argument, "-v") == 0 || strcmp(Argument, "--verbose") == 0)) {
            Options -> Verbose = 1;

            continue;
        }
        
        if (!PositionalOnly && Argument[0] == '-') {
            fprintf(stderr, "Koboi: unknown option '%s'\n", Argument);

            return CLI_RESULT_ERROR;
        }

        if (Options -> InputCount >= CLI_MAX_INPUTS) {
            fprintf(stderr, "Koboi: too many input files (the limit is %d)\n", CLI_MAX_INPUTS);

            return CLI_RESULT_ERROR;
        }

        for (int j = 0; j < Options -> InputCount; j++) {
            if (strcmp(Options -> InputFiles[j], Argument) == 0) {
                fprintf(stderr, "Koboi: input file '%s' was given more than once\n", Argument);

                return CLI_RESULT_ERROR;
            }
        }

        Options -> InputFiles[Options -> InputCount++] = Argument;

        if (!Options -> InputFile)
            Options -> InputFile = Argument;
    }

    if (!Options -> InputFile) {
        fprintf(stderr, "Koboi: no input file specified\n");

        return CLI_RESULT_ERROR;
    }

    return CLI_RESULT_SUCCESS;
}
