/*
 * mdguide - converts Markdown files into one AmigaGuide file (mdtoguide)
 *
 * Plain ANSI C on top of md4c, so it builds for the Amiga and for the host
 * (make check). The file system is the mdfs_* functions of mdtree.h.
 *
 * Copyright (c) 2026 André Gewert <agewert@ubergeek.de>
 * Released under the MIT License, see LICENSE.
 */
#ifndef MDGUIDE_H
#define MDGUIDE_H

#define MDGUIDE_WIDTH     74    /* fits into 640 pixels with an 8 pixel font */
#define MDGUIDE_MINWIDTH  40
#define MDGUIDE_MAXWIDTH  250

struct MDGuideOptions {
    unsigned    flags;      /* md4c parser flags, see mdconv_dialect() */
    const char *title;      /* NULL: the title of the first page */
    const char *author;     /* NULL: no @author */
    const char *version;    /* written after the name in $VER:, NULL: no $VER: */
    int         width;      /* characters in a line */
    int         split;      /* headings from level 2 up to this one begin a page
                             * of their own; 0: 2 for a file, none for a drawer */
};

/* Converts the Markdown file or the drawer 'from' into the guide 'to'.
 *
 * Every file is a page (node). In a drawer the names give the order, as
 * numbers if they contain any, and index.md is the page of its drawer; a
 * drawer without one gets a page with a menu. The first page is MAIN. If
 * there are several, a last page "Contents" shows them all as a tree.
 *
 * Links between the pages become links of the guide, those to a heading
 * lead to its line. A link to something else keeps its label and shows the
 * address behind it. Pictures are only named. The guide is ISO-8859-1;
 * UTF-8 texts are converted.
 *
 * Reports dead links and characters that do not exist in ISO-8859-1.
 * Returns MDTREE_OK, MDTREE_WARN or MDTREE_ERROR; messages go to
 * mdfs_print().                                                          */
int mdguide_convert(const char *from, const char *to, const struct MDGuideOptions *opt);

#endif /* MDGUIDE_H */
