/*
 * mdtoguide - converts Markdown files into an AmigaGuide file
 *
 *   mdtoguide [FROM] <file.md|drawer> [TO] <file.guide> [TITLE <text>]
 *             [AUTHOR <name>] [VERSION <text>] [WIDTH <n>] [SPLIT <level>]
 *             [DIALECT GitHub|CommonMark]
 *
 * A drawer becomes one guide with all its Markdown files, see mdguide.h.
 *
 * Copyright (c) 2026 André Gewert <agewert@ubergeek.de>
 * Released under the MIT License, see LICENSE.
 */
#include <exec/types.h>
#include <dos/dos.h>
#include <proto/exec.h>
#include <proto/dos.h>

#include <string.h>

#include "mdconv.h"
#include "mdguide.h"

static const char version[] = "$VER: mdtoguide 1.0 (30.12.2026)";

/* minimum stack, libnix swaps to a bigger one at startup if needed */
unsigned long __stack = 32768;

#define TEMPLATE "FROM=FILE/A,TO=OUTFILE/A,TITLE/K,AUTHOR/K,VERSION/K,WIDTH/K/N,SPLIT/K/N,DIALECT=MODE/K"
enum { ARG_FROM, ARG_TO, ARG_TITLE, ARG_AUTHOR, ARG_VERSION, ARG_WIDTH, ARG_SPLIT, ARG_DIALECT, ARG_COUNT };

int main(void)
{
    LONG args[ARG_COUNT] = { 0 };
    struct RDArgs *rda;
    struct MDGuideOptions opt;
    int rc = RETURN_FAIL;

    if (!(rda = ReadArgs((STRPTR)TEMPLATE, args, NULL))) {
        PrintFault(IoErr(), (STRPTR)"mdtoguide");
        return RETURN_FAIL;
    }

    memset(&opt, 0, sizeof(opt));
    opt.flags = mdconv_default_flags();
    opt.title = (const char *)args[ARG_TITLE];
    opt.author = (const char *)args[ARG_AUTHOR];
    opt.version = (const char *)args[ARG_VERSION];
    opt.width = args[ARG_WIDTH] ? (int)*(LONG *)args[ARG_WIDTH] : MDGUIDE_WIDTH;
    opt.split = args[ARG_SPLIT] ? (int)*(LONG *)args[ARG_SPLIT] : 0;
    if (args[ARG_DIALECT] && !mdconv_dialect((const char *)args[ARG_DIALECT], &opt.flags))
        Printf((STRPTR)"mdtoguide: unknown dialect \"%s\" (GitHub, CommonMark)\n", args[ARG_DIALECT]);
    else if (opt.width < MDGUIDE_MINWIDTH || opt.width > MDGUIDE_MAXWIDTH)
        Printf((STRPTR)"mdtoguide: WIDTH must be from %ld to %ld\n", (LONG)MDGUIDE_MINWIDTH, (LONG)MDGUIDE_MAXWIDTH);
    else if (args[ARG_SPLIT] && (opt.split < 1 || opt.split > 6))
        PutStr((STRPTR)"mdtoguide: SPLIT must be from 1 (only files are pages) to 6\n");
    else
        rc = mdguide_convert((const char *)args[ARG_FROM], (const char *)args[ARG_TO], &opt);

    FreeArgs(rda);
    (void)version;
    return rc;
}
