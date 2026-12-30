/*
 * hostguide - host test of mdguide (make check)
 *
 *   hostguide <empty drawer to work in>
 *   hostguide <file.md|drawer> <file.guide>     just converts
 *
 * The mdfs_* functions are those of hostfs.c.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "mdconv.h"
#include "mdguide.h"
#include "mdtree.h"

extern char messages[8192];     /* hostfs.c */
static int failures, checks;
static char *guide;             /* the last one made */

#define CHECK(cond) do { \
        checks++; \
        if (!(cond)) { \
            printf("FAIL line %d: %s\n", __LINE__, #cond); \
            failures++; \
        } \
    } while (0)

static int run(const char *from, const char *to, int split)
{
    struct MDGuideOptions opt;
    int rc;

    memset(&opt, 0, sizeof(opt));
    opt.flags = mdconv_default_flags();
    opt.width = MDGUIDE_WIDTH;
    opt.split = split;
    messages[0] = 0;
    rc = mdguide_convert(from, to, &opt);
    free(guide);
    guide = rc == MDTREE_ERROR ? NULL : mdfs_read(to, NULL);
    return rc;
}

static void put(const char *path, const char *text)
{
    if (!mdfs_write(path, text, strlen(text))) {
        perror(path);
        exit(1);
    }
}

/* converts a text as a single page; its lines between @node and @endnode */
static char *page(const char *text)
{
    char *s, *e;

    put("t.md", text);
    if (run("t.md", "t.guide", 1) == MDTREE_ERROR || !(s = strstr(guide, "@node"))) return "";
    s = strchr(s, '\n') + 1;
    if ((e = strstr(s, "@endnode"))) *e = 0;
    return s;
}

static int is(const char *text, const char *expected)
{
    const char *got = page(text);

    if (!strcmp(got, expected)) return 1;
    printf("--- got:\n%s--- expected:\n%s", got, expected);
    return 0;
}

static int has(const char *text)
{
    return guide && strstr(guide, text) != NULL;
}

/* non-zero if the texts are in the guide in this order */
static int ordered(const char *a, const char *b)
{
    const char *p = guide ? strstr(guide, a) : NULL;

    return p && strstr(p, b);
}

static void test_blocks(void)
{
    CHECK(is("a *b* **c** `d` ~~e~~\n", "a @{i}b@{ui} @{b}c@{ub} @{b}d@{ub} e\n"));
    CHECK(is("one\ntwo  \nthree\n\nfour\n", "one two\nthree\n\nfour\n"));
    CHECK(is("@node \\\\ a@b.c\n", "\\@node \\\\ a\\@b.c\n"));
    CHECK(is("- a\n- b\n  - c\n- d\n", "- a\n- b\n  - c\n- d\n"));
    CHECK(is("- a\n\n- b\n", "- a\n\n- b\n"));
    CHECK(is("9. a\n10. b\n", "9. a\n10. b\n"));
    CHECK(is("- [ ] a\n- [x] b\n", "[ ] a\n[x] b\n"));
    CHECK(is("-\n- b\n", "- \n- b\n"));
    CHECK(is("> a\n>\n> b\n\nc\n", "| a\n|\n| b\n\nc\n"));
    CHECK(is("- a\n\n  > b\n", "- a\n\n  | b\n"));
    CHECK(is("```\nint @x;\n\n\ty\\n\n```\nz\n", "  int \\@x;\n\n      y\\\\n\n\nz\n"));
    CHECK(is("&auml;&#228;&lt;&bogus;&#x41; &hellip;\n", "\344\344<&bogus;A ...\n"));
    CHECK(is("a<br>b <i>c</i>\n", "a\nb c\n"));
    CHECK(is("<!-- @{b} no -->\n\n<p align=\"center\">Hi &amp; <b>ho</b></p>\n\nx\n", "Hi & ho\n\nx\n"));
    CHECK(is("![a pic](x.png) ![](d/y.png)\n", "[a pic] [y.png]\n"));
    CHECK(is("a[^1]\n\n[^1]: note\n", "a[1]\n\n--------------------\n\n[1] note\n"));
    CHECK(is("a \1b\2 c\n", "a b c\n"));

    /* lines: 74 characters, codes do not count and end with the line */
    CHECK(is("0123456789 0123456789 0123456789 0123456789 0123456789 0123456789 01234567 9\n",
             "0123456789 0123456789 0123456789 0123456789 0123456789 0123456789 01234567\n9\n"));
    CHECK(is("0123456789 0123456789 0123456789 0123456789 0123456789 0123456789 **01234567 9**\n",
             "0123456789 0123456789 0123456789 0123456789 0123456789 0123456789 @{b}01234567@{ub}\n"
             "@{b}9@{ub}\n"));

    CHECK(is("| A | Bcd |\n|---|--:|\n| x@ | 1 |\n",
             "@{b}A@{ub}   @{b}Bcd@{ub}\n--  ---\nx\\@    1\n"));
    CHECK(strstr(page("| A | B |\n|---|---|\n| x | 0123456789 0123456789 0123456789 0123456789 "
                      "0123456789 0123456789 0123456789 |\n| y | z |\n"),
                 "0123456789 0123456789\n   0123456789\n\ny  z\n") != NULL);
}

static void test_links(void)
{
    CHECK(is("[x](http://a.b/) <http://c.d/> [m](mailto:e@f.g)\n",
             "x (http://a.b/) http://c.d/ m (e\\@f.g)\n"));
    /* a single file: others are not in the guide, but no mistakes either */
    CHECK(is("[x](other.md) [y](../z.txt)\n", "x (other.md) y (../z.txt)\n"));
    CHECK(strstr(messages, "0 warnings"));
    /* the line of the second heading of this name, the first line is 0 */
    CHECK(strstr(page("[go \"@\" there](#two-1)\n\n## Two\n\n## Two\n"),
                 "@{\"go '@' there\" link \"MAIN\" 4}\n\n@{b}Two@{ub}\n\n@{b}Two@{ub}\n") != NULL);
    CHECK(is("[x](#gone)\n", "@{\"x\" link \"MAIN\"}\n") && strstr(messages, "t.md: dead anchor \"#gone\"\n"));
}

static void test_utf8(void)
{
    CHECK(is("\xC3\xBC \xE2\x80\x93 \xE2\x82\xAC \xE2\x80\x9Eq\xE2\x80\x9C\n", "\374 - EUR \"q\"\n"));
    CHECK(strstr(messages, "0 warnings"));
    CHECK(is("\xEF\xBB\xBF# \xC3\x9C\n\n[a](#%C3%9C) \xF0\x9F\x98\x80\n",
             "@{b}@{u}\334@{ub}@{uu}\n\n@{\"a\" link \"MAIN\"} ?\n"));
    CHECK(strstr(messages, "1 warnings"));
}

/* headings as pages */
static void test_split(void)
{
    put("s.md", "# Title\n\nIntro [b](#b)\n\n## A\n\n### A1\n\ntext\n\n## B\n\nmore\n");
    CHECK(run("s.md", "s.guide", 0) == MDTREE_OK);
    CHECK(has("@database \"s.guide\"\n\n@node \"MAIN\" \"Title\"\n@toc \"Contents\"\n"));
    CHECK(has("Intro @{\"b\" link \"b\"}\n\n  @{\" A \" link \"a\"}\n  @{\" B \" link \"b\"}\n@endnode\n"));
    CHECK(has("@node \"a\" \"A\"\n@toc \"Contents\"\n@{b}A@{ub}\n\n@{b}@{i}A1@{ub}@{ui}\n\ntext\n@endnode\n"));
    CHECK(has("@node \"Contents\" \"Title\"\n@toc \"MAIN\"\n@{b}Title@{ub}\n\n"
              "  @{\" Title \" link \"MAIN\"}\n  @{\" A \" link \"a\"}\n"));
    CHECK(run("s.md", "s.guide", 3) == MDTREE_OK);
    CHECK(has("@node \"a1\" \"A1\"\n"));
    CHECK(has("@{b}A@{ub}\n\n  @{\" A1 \" link \"a1\"}\n@endnode\n"));
}

static void test_tree(void)
{
    mdfs_make_dir("src");
    mdfs_make_dir("src/2-part");
    mdfs_make_dir("src/11-empty");
    mdfs_make_dir("src/10-plain");
    mdfs_make_dir("src/.git");
    put("src/.git/x.md", "no");
    put("src/11-empty/pic.png", "p");
    put("src/index.md", "# Home\n\n[part](2-part/index.md) [find](2-part/1-find.md#Options) [txt](a.txt)\n");
    put("src/index.md.info", "icon");
    put("src/a.txt", "a");
    put("src/1-first.md", "No heading. [up](INDEX.md)\n");
    put("src/2-part/index.md", "# Part\n");
    put("src/2-part/1-find.md", "# Find\n\ntext\n\n## options\n\n[home](../index.md)\n");
    put("src/10-plain/a b.markdown", "# AB\n");
    CHECK(run("src/", "out.guide", 0) == MDTREE_WARN);
    CHECK(strstr(messages, "src/index.md: dead anchor \"2-part/1-find.md#Options\"\n"));
    CHECK(strstr(messages, "5 files, 6 pages, 1 warnings\n"));
    put("src/index.md", "# Home\n\n[part](2-part/index.md) [find](2-part/1-find.md#options) [txt](a.txt)\n");
    CHECK(run("src", "out.guide", 0) == MDTREE_OK);
    CHECK(has("@node \"MAIN\" \"Home\"\n"));
    CHECK(has("@{\"part\" link \"2-part\"} @{\"find\" link \"2-part_1-find\" 4} txt (a.txt)\n"));
    CHECK(has("@node \"1-first\" \"1-first\"\n@toc \"Contents\"\nNo heading. @{\"up\" link \"MAIN\"}\n"));
    CHECK(has("@node \"2-part\" \"Part\"\n"));
    CHECK(has("@{\"home\" link \"MAIN\"}\n"));
    /* a drawer without a page of its own gets one with a menu */
    CHECK(has("@node \"10-plain\" \"10-plain\"\n@toc \"Contents\"\n@{b}@{u}10-plain@{ub}@{uu}\n\n"
              "  @{\" AB \" link \"10-plain_a b\"}\n@endnode\n"));
    CHECK(!has("11-empty") && !has("\nno\n") && !has("pic"));
    CHECK(ordered("@node \"2-part_1-find\"", "@node \"10-plain\""));
    CHECK(has("  @{\" Part \" link \"2-part\"}\n    @{\" Find \" link \"2-part_1-find\"}\n"));

    put("src/dead.md", "[a](gone.md) [b](../x.md) [c](gone.png) [d](2-part/)\n");
    CHECK(run("src", "out.guide", 0) == MDTREE_WARN);
    CHECK(strstr(messages, "src/dead.md: dead link \"gone.md\"\n"));
    CHECK(strstr(messages, "src/dead.md: dead link \"../x.md\"\n"));
    CHECK(strstr(messages, "src/dead.md: dead link \"gone.png\"\n"));
    CHECK(strstr(messages, "4 warnings"));
    CHECK(has("\na b c d\n"));

    /* without index.md the first page is a menu */
    unlink("src/index.md");
    unlink("src/dead.md");
    run("src", "out.guide", 0);
    CHECK(has("@node \"MAIN\" \"src\"\n@toc \"Contents\"\n@{b}@{u}src@{ub}@{uu}\n\n  @{\" 1-first \" link \"1-first\"}\n"));

    CHECK(run("src/11-empty", "out.guide", 0) == MDTREE_ERROR);
    CHECK(run("gone", "out.guide", 0) == MDTREE_ERROR);
    CHECK(run("src", "gone/out.guide", 0) == MDTREE_ERROR);
}

int main(int argc, char **argv)
{
    if (argc == 3) {
        int rc = run(argv[1], argv[2], 0);
        printf("%s%s: %s", rc == MDTREE_ERROR ? "FAIL " : "ok   ", argv[1], messages);
        free(guide);
        return rc == MDTREE_ERROR;
    }
    if (argc != 2 || chdir(argv[1])) {
        fprintf(stderr, "usage: hostguide <empty drawer> | <file.md|drawer> <file.guide>\n");
        return 2;
    }
    test_blocks();
    test_links();
    test_utf8();
    test_split();
    test_tree();
    free(guide);
    if (failures) {
        printf("--- messages of the last run:\n%s", messages);
        printf("%d of %d checks failed\n", failures, checks);
        return 1;
    }
    printf("ok   guides (%d checks)\n", checks);
    return 0;
}
