/*
 * mdguide - converts Markdown files into one AmigaGuide file (mdtoguide)
 *
 * The text of a paragraph is collected as characters with attributes (style
 * and link), then broken into lines here: The guide has no @wordwrap, as
 * only then the line of a heading is known, which a link to it needs. An
 * attribute never goes over the end of a line.
 *
 * All pages stay in memory until the last file is read. A link in them is
 * \1<number>\1<label>\2 and gets its final form when they are written.
 *
 * Copyright (c) 2026 André Gewert <agewert@ubergeek.de>
 * Released under the MIT License, see LICENSE.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "md4c.h"
#include "mdconv.h"
#include "mdguide.h"
#include "mdtree.h"
#include "natsort.h"

#define PATHMAX  512
#define MAXDEPTH 16     /* of drawers, as in mdtree.c */
#define MAXNEST  24     /* lists and quotes in each other that are indented */
#define MAXCOLS  32     /* columns of a table */

/* growing text, always with a NUL behind it once something was added */
struct buf {
    char  *data;
    size_t len, size;
};

/* attributes of a character: style bits, above them the number of a link */
#define ST_BOLD   1
#define ST_ITALIC 2
#define ST_UNDER  4
#define ST_MASK   7
#define ST_BITS   3

/* characters with attributes; '\n' is a hard line break */
struct run {
    char          *ch;
    unsigned long *at;
    size_t         len, size;
};

/* a page */
struct node {
    char *name, *title;
    const char *file;       /* its Markdown file, NULL for a drawer's menu */
    int   first;            /* it begins the file */
    int   parent;           /* index of the page above, -1 for MAIN */
    int   level;            /* heading level that began it, 1 for a file */
    int   menu;             /* ends with links to the pages below */
    unsigned long lines;    /* number of lines written */
    struct buf body;
};

/* a heading */
struct anchor {
    struct anchor *next;
    const char *file;
    char *name;
    int   node;
    unsigned long line;
};

/* a link inside the guide */
struct glink {
    const char *source;     /* the file it stands in */
    char *url;              /* as written there */
    char *file, *anchor;    /* where it leads to */
};

/* a list item, quote or footnote: what lines in it begin with */
struct nest {
    char first[16], rest[16];
    int  used;              /* first has been written */
    int  tight;             /* no empty lines between its blocks */
};

struct list {
    int ordered, tight;
    unsigned number;
    char delimiter;
};

static struct {
    struct MDGuideOptions opt;
    const char *from;               /* drawer of the files, may be "" */
    int whole_tree;
    int failed;                     /* out of memory */
    unsigned long files, warnings;

    struct node **nodes;
    int nnodes, nodes_size;
    struct node *node;              /* the page being written */
    struct glink *links;
    unsigned long nlinks, links_size;
    struct anchor *anchors, *last_anchor;
    char **names;                   /* of the files, freed at the end */
    int nnames, names_size;

    /* the file at hand */
    const char *file;               /* relative to from */
    int file_node, titled;
    struct run run;                 /* the text collected */
    int raw;                        /* it is code or HTML: keep it as it is */
    int bold, italic, under;        /* open spans */
    int need_blank;                 /* an empty line before the next text */
    struct nest nest[MAXNEST];
    struct list list[MAXNEST];
    int nnest, nlist;               /* may be greater than MAXNEST */
    int in_link;
    size_t link_start, image_start;
    struct run *cells;              /* of the table at hand */
    int ncells, cells_size, ncols;
    MD_ALIGN align[MAXCOLS];

    char path[PATHMAX];             /* not kept over a recursion */
} g;

/* ---- memory ---------------------------------------------------------- */

/* makes room for one more of 'size' bytes in an array */
static int grow(void **array, long count, long *size, size_t item)
{
    void *p;

    if (count < *size) return 1;
    if (g.failed || !(p = realloc(*array, (size_t)(*size ? *size * 2 : 32) * item))) {
        g.failed = 1;
        return 0;
    }
    *array = p;
    *size = *size ? *size * 2 : 32;
    return 1;
}

static void add(struct buf *b, const char *s, size_t n)
{
    if (g.failed) return;
    if (b->len + n + 1 > b->size) {
        size_t size = b->size ? b->size : 512;
        char *d;
        while (b->len + n + 1 > size) size *= 2;
        if (!(d = realloc(b->data, size))) {
            g.failed = 1;
            return;
        }
        b->data = d;
        b->size = size;
    }
    memcpy(b->data + b->len, s, n);
    b->len += n;
    b->data[b->len] = 0;
}

static void adds(struct buf *b, const char *s)
{
    add(b, s, strlen(s));
}

static void run_add(struct run *r, int c, unsigned long at)
{
    if (g.failed) return;
    if (r->len == r->size) {
        size_t size = r->size ? r->size * 2 : 256;
        char *ch = realloc(r->ch, size);
        unsigned long *a;
        if (ch) r->ch = ch;
        a = ch ? realloc(r->at, size * sizeof(*a)) : NULL;
        if (!a) {
            g.failed = 1;
            return;
        }
        r->at = a;
        r->size = size;
    }
    r->ch[r->len] = (char)c;
    r->at[r->len++] = at;
}

static void run_free(struct run *r)
{
    free(r->ch);
    free(r->at);
    memset(r, 0, sizeof(*r));
}

static char *copy_text(const char *s, size_t n)
{
    char *d = malloc(n + 1);

    if (!d) {
        g.failed = 1;
        return NULL;
    }
    memcpy(d, s, n);
    d[n] = 0;
    return d;
}

/* ---- characters ------------------------------------------------------ */

static int lower(int c)
{
    return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

static int same_name(const char *a, const char *b)
{
    while (*a && lower((unsigned char)*a) == lower((unsigned char)*b)) a++, b++;
    return *a == *b;
}

/* What stands for a Unicode character in ISO-8859-1. Never longer than the
 * character in UTF-8. NULL if there is nothing for it.                   */
static const char *latin1(unsigned long u, char *one)
{
    static const struct { unsigned short u; const char *s; } known[] = {
        { 0x0152, "OE" }, { 0x0153, "oe" }, { 0x0160, "S" }, { 0x0161, "s" },
        { 0x200B, "" }, { 0x200D, "" }, { 0x2010, "-" }, { 0x2011, "-" }, { 0x2012, "-" },
        { 0x2013, "-" }, { 0x2014, "-" }, { 0x2018, "'" }, { 0x2019, "'" }, { 0x201A, "," },
        { 0x201C, "\"" }, { 0x201D, "\"" }, { 0x201E, "\"" }, { 0x2022, "\267" },
        { 0x2026, "..." }, { 0x202F, "\240" }, { 0x2032, "'" }, { 0x2033, "\"" },
        { 0x2039, "<" }, { 0x203A, ">" }, { 0x20AC, "EUR" }, { 0x2122, "TM" },
        { 0x2190, "<-" }, { 0x2191, "^" }, { 0x2192, "->" }, { 0x2193, "v" }, { 0x21D2, "=>" },
        { 0x2212, "-" }, { 0x2248, "~" }, { 0x2260, "!=" }, { 0x2264, "<=" }, { 0x2265, ">=" },
        { 0x2500, "-" }, { 0x2502, "|" }, { 0x250C, "+" }, { 0x2510, "+" }, { 0x2514, "+" },
        { 0x2518, "+" }, { 0x251C, "+" }, { 0x2524, "+" }, { 0x252C, "+" }, { 0x2534, "+" },
        { 0x253C, "+" }, { 0x2713, "x" }, { 0x2714, "x" }, { 0xFE0F, "" }, { 0xFEFF, "" }
    };
    size_t i;

    if (u < 0x100) {
        one[0] = (char)u;
        one[1] = 0;
        return one;
    }
    for (i = 0; i < sizeof(known) / sizeof(known[0]); i++)
        if (known[i].u == u) return known[i].s;
    return NULL;
}

/* Converts valid UTF-8 in place; returns the new length. *lost counts the
 * characters replaced by '?'.                                            */
static size_t from_utf8(char *text, size_t size, unsigned long *lost)
{
    const unsigned char *s = (const unsigned char *)text, *end = s + size;
    char *d = text;

    while (s < end) {
        unsigned long u = *s++;
        char one[2];
        const char *t;
        int n = u < 0xC0 ? 0 : u < 0xE0 ? 1 : u < 0xF0 ? 2 : 3;

        if (n) u &= 0x3F >> n;
        while (n-- && s < end) u = u << 6 | (*s++ & 0x3F);
        if (u == 0) {
            *d++ = 0;
            continue;
        }
        if (!(t = latin1(u, one))) {
            t = "?";
            ++*lost;
        }
        while (*t) *d++ = *t++;
    }
    return (size_t)(d - text);
}

/* the same for a decoded link: it may hold UTF-8 as %XX */
static void link_from_utf8(char *s)
{
    size_t n = strlen(s);
    unsigned long lost = 0;

    if (mdconv_guess_charset(s, n)[0] == 'U') s[from_utf8(s, n, &lost)] = 0;
}

/* The text of an entity ("&auml;"), or NULL if it is unknown. */
static const char *entity(const char *s, size_t n, char *one)
{
    static const char names[] =     /* 160 to 255 */
        "nbsp iexcl cent pound curren yen brvbar sect uml copy ordf laquo not shy reg macr "
        "deg plusmn sup2 sup3 acute micro para middot cedil sup1 ordm raquo frac14 frac12 "
        "frac34 iquest Agrave Aacute Acirc Atilde Auml Aring AElig Ccedil Egrave Eacute Ecirc "
        "Euml Igrave Iacute Icirc Iuml ETH Ntilde Ograve Oacute Ocirc Otilde Ouml times Oslash "
        "Ugrave Uacute Ucirc Uuml Yacute THORN szlig agrave aacute acirc atilde auml aring "
        "aelig ccedil egrave eacute ecirc euml igrave iacute icirc iuml eth ntilde ograve "
        "oacute ocirc otilde ouml divide oslash ugrave uacute ucirc uuml yacute thorn yuml ";
    static const struct { const char *name; unsigned short u; } others[] = {
        { "amp", '&' }, { "lt", '<' }, { "gt", '>' }, { "quot", '"' }, { "apos", '\'' },
        { "ndash", 0x2013 }, { "mdash", 0x2014 }, { "lsquo", 0x2018 }, { "rsquo", 0x2019 },
        { "sbquo", 0x201A }, { "ldquo", 0x201C }, { "rdquo", 0x201D }, { "bdquo", 0x201E },
        { "bull", 0x2022 }, { "hellip", 0x2026 }, { "euro", 0x20AC }, { "trade", 0x2122 },
        { "larr", 0x2190 }, { "uarr", 0x2191 }, { "rarr", 0x2192 }, { "darr", 0x2193 },
        { "minus", 0x2212 }, { "ne", 0x2260 }, { "le", 0x2264 }, { "ge", 0x2265 }
    };
    const char *p;
    size_t i;
    unsigned long u = 0;

    if (n < 3) return NULL;
    s++;                            /* without & and ; */
    n -= 2;
    if (*s == '#') {
        int hex = n > 1 && lower((unsigned char)s[1]) == 'x';
        for (i = hex ? 2 : 1; i < n && u < 0x110000; i++) {
            int c = lower((unsigned char)s[i]);
            u = u * (hex ? 16 : 10) + (unsigned long)(c >= 'a' ? c - 'a' + 10 : c - '0');
        }
        return u ? latin1(u, one) : NULL;
    }
    for (i = 0; i < sizeof(others) / sizeof(others[0]); i++)
        if (strlen(others[i].name) == n && !memcmp(others[i].name, s, n))
            return latin1(others[i].u, one);
    for (p = names, i = 160; *p; i++) {
        size_t k = strcspn(p, " ");
        if (k == n && !memcmp(p, s, n)) return latin1(i, one);
        p += k + 1;
    }
    return NULL;
}

/* ---- paths and messages ---------------------------------------------- */

/* a + '/' + b into out, zero if it does not fit */
static int join(char *out, size_t size, const char *a, const char *b)
{
    size_t la = strlen(a), lb = strlen(b);
    int sep = la && lb && a[la - 1] != '/' && a[la - 1] != ':';

    if (la + sep + lb + 1 > size) return 0;
    memcpy(out, a, la);
    if (sep) out[la] = '/';
    memcpy(out + la + sep, b, lb + 1);
    return 1;
}

/* the part of a path behind the last '/' or ':' */
static const char *file_part(const char *path)
{
    const char *p = path + strlen(path);

    while (p > path && p[-1] != '/' && p[-1] != ':') p--;
    return p;
}

static void say(const char *a, const char *b, const char *c)
{
    mdfs_print(a);
    mdfs_print(b);
    mdfs_print(c);
}

/* a message about a file of the source */
static void warn(const char *file, const char *what, const char *detail, const char *end)
{
    g.warnings++;
    if (join(g.path, sizeof(g.path), g.from, file)) mdfs_print(g.path);
    else mdfs_print(file);
    say(what, detail, end);
}

/* ---- pages ----------------------------------------------------------- */

/* a name for a page that no other one has yet */
static char *node_name(const char *wish)
{
    char *name = malloc(strlen(wish) + 14);
    size_t base;
    int i, n = 1;

    if (!name) {
        g.failed = 1;
        return NULL;
    }
    strcpy(name, wish);
    for (base = 0; name[base]; base++)      /* "file/node" would be another guide */
        if (strchr("/:\"\\@{}", name[base])) name[base] = '_';
    for (i = 0; i < g.nnodes; i++)
        if (same_name(g.nodes[i]->name, name) || same_name(name, "Contents")) {
            sprintf(name + base, "-%d", ++n);
            i = -1;
        }
    return name;
}

/* Begins a page, which is then g.node. Returns its index or -1. */
static int new_node(const char *name, const char *title, const char *file, int parent, int level)
{
    struct node *n;
    long size = g.nodes_size;

    if (!grow((void **)&g.nodes, g.nnodes, &size, sizeof(*g.nodes))) return -1;
    g.nodes_size = (int)size;
    if (!(n = calloc(1, sizeof(*n)))) {
        g.failed = 1;
        return -1;
    }
    n->name = node_name(name);
    n->title = copy_text(title, strlen(title));
    n->file = file;
    n->parent = parent;
    n->level = level;
    g.nodes[g.nnodes] = n;
    g.node = n;
    g.need_blank = 0;
    return g.nnodes++;
}

static void free_node(struct node *n)
{
    free(n->name);
    free(n->title);
    free(n->body.data);
    free(n);
}

/* ---- lines ----------------------------------------------------------- */

static int nesting(void)
{
    return g.nnest < MAXNEST ? g.nnest : MAXNEST;
}

static void end_line(void)
{
    add(&g.node->body, "\n", 1);
    g.node->lines++;
}

/* an empty line, with the bars of the quotes around it */
static void blank_line(void)
{
    char line[MAXNEST * 16 + 1];
    size_t n = 0;
    int i;

    for (i = 0; i < nesting(); i++) {
        strcpy(line + n, g.nest[i].rest);
        n += strlen(line + n);
    }
    while (n && line[n - 1] == ' ') n--;
    add(&g.node->body, line, n);
    end_line();
}

static void flush_blank(void)
{
    if (g.need_blank && g.node->lines) blank_line();
    g.need_blank = 0;
}

static void begin_line(void)
{
    int i;

    flush_blank();
    for (i = 0; i < nesting(); i++) {
        adds(&g.node->body, g.nest[i].used ? g.nest[i].rest : g.nest[i].first);
        g.nest[i].used = 1;
    }
}

/* characters left in a line */
static size_t line_width(void)
{
    size_t n = 0;
    int i;

    for (i = 0; i < nesting(); i++) n += strlen(g.nest[i].rest);
    return n + 20 < (size_t)g.opt.width ? (size_t)g.opt.width - n : 20;
}

/* after a block: an empty line, except in a list without them */
static void end_block(void)
{
    if (!g.nnest || !g.nest[nesting() - 1].tight) g.need_blank = 1;
}

static void set_style(unsigned *now, unsigned next)
{
    static const char *const on[] = { "@{b}", "@{i}", "@{u}" };
    static const char *const off[] = { "@{ub}", "@{ui}", "@{uu}" };
    int i;

    for (i = 0; i < 3; i++)
        if ((*now ^ next) & (1u << i)) adds(&g.node->body, next & (1u << i) ? on[i] : off[i]);
    *now = next;
}

static void add_spaces(size_t n)
{
    while (n--) add(&g.node->body, " ", 1);
}

/* the characters from a up to b */
static void put_range(const struct run *r, size_t a, size_t b)
{
    struct buf *out = &g.node->body;
    unsigned style = 0;
    unsigned long link = 0;
    char number[24];

    for (; a < b; a++) {
        unsigned long l = r->at[a] >> ST_BITS;
        if (l != link && link) add(out, "\2", 1);
        set_style(&style, l ? 0 : (unsigned)(r->at[a] & ST_MASK));
        if (l != link && l) {
            sprintf(number, "\1%lu\1", l);
            adds(out, number);
        }
        link = l;
        if (!l && (r->ch[a] == '@' || r->ch[a] == '\\')) add(out, "\\", 1);
        add(out, r->ch + a, 1);
    }
    if (link) add(out, "\2", 1);
    set_style(&style, 0);
}

/* Finds the end of the line that begins at pos. Returns where the next one
 * begins. A link is not broken, a word only gets too long.               */
static size_t break_line(const struct run *r, size_t pos, size_t width, size_t *end)
{
    size_t i, last = 0;

    for (i = pos; i < r->len; i++) {
        if (r->ch[i] == '\n') {
            *end = i;
            return i + 1;
        }
        if (r->ch[i] == ' ' && !(r->at[i] >> ST_BITS)) last = i;
        if (i - pos >= width && last > pos) {
            *end = last;
            return last + 1;
        }
    }
    *end = r->len;
    return r->len;
}

/* Writes the text collected as a paragraph and forgets it. */
static void put_paragraph(void)
{
    struct run *r = &g.run;
    size_t pos, end;

    while (r->len && (r->ch[r->len - 1] == ' ' || r->ch[r->len - 1] == '\n')) r->len--;
    for (pos = 0; pos < r->len && !g.failed; ) {
        size_t next = break_line(r, pos, line_width(), &end);
        while (end > pos && r->ch[end - 1] == ' ') end--;
        begin_line();
        put_range(r, pos, end);
        end_line();
        pos = next;
    }
    r->len = 0;
}

/* the text of a tight list item, which is in no paragraph */
static void flush_text(void)
{
    if (g.run.len) {
        put_paragraph();
        end_block();
    }
}

/* ---- text of a block ------------------------------------------------- */

static unsigned long style_now(void)
{
    return (g.bold ? ST_BOLD : 0) | (g.italic ? ST_ITALIC : 0) | (g.under ? ST_UNDER : 0);
}

/* a character of running text: spaces only count once */
static void text_char(int c)
{
    struct run *r = &g.run;
    int before = r->len ? r->ch[r->len - 1] : '\n';

    if (c == '\t') c = ' ';
    if (c == ' ' && (before == ' ' || before == '\n')) return;
    if (c == '\n' && (!r->len || before == '\n')) return;
    if ((unsigned char)c < 32 && c != '\n') return;     /* also our own marks */
    run_add(r, c, style_now());
}

static void text_chars(const char *s)
{
    while (*s) text_char((unsigned char)*s++);
}

static void text_entity(const char *s, size_t n)
{
    char one[2];
    const char *t = entity(s, n, one);

    if (t) text_chars(t);
    else while (n--) text_char((unsigned char)*s++);
}

/* The text of an HTML block without its tags and comments; the block has
 * been collected in g.run.                                               */
static void strip_html(void)
{
    static const char *const breaks[] = { "br", "/p", "/li", "/tr", "/div", "/h" };
    struct run html = g.run;
    size_t i = 0, k;

    memset(&g.run, 0, sizeof(g.run));
    while (i < html.len) {
        const char *s = html.ch + i;
        size_t left = html.len - i;

        if (*s == '<' && left >= 4 && !memcmp(s, "<!--", 4)) {
            for (i += 4; i < html.len && !(html.len - i >= 3 && !memcmp(html.ch + i, "-->", 3)); ) i++;
            i += 3;
        } else if (*s == '<') {
            for (k = 0; k < sizeof(breaks) / sizeof(breaks[0]); k++) {
                size_t n = strlen(breaks[k]), j;
                for (j = 0; j < n && j + 1 < left; j++)
                    if (lower((unsigned char)s[j + 1]) != breaks[k][j]) break;
                if (j == n) {
                    text_char('\n');
                    break;
                }
            }
            while (i < html.len && html.ch[i] != '>') i++;
            i++;
        } else if (*s == '&') {
            for (k = 1; k < left && k < 12 && s[k] != ';' && s[k] != ' '; ) k++;
            if (k < left && s[k] == ';') {
                text_entity(s, k + 1);
                i += k + 1;
            } else {
                text_char('&');
                i++;
            }
        } else {
            text_char(*s == '\n' ? ' ' : (unsigned char)*s);
            i++;
        }
    }
    run_free(&html);
}

/* ---- links ----------------------------------------------------------- */

/* an address of a link or picture as text, to be freed */
static char *attribute(const MD_ATTRIBUTE *a)
{
    struct buf b = { NULL, 0, 0 };
    int i;

    add(&b, "", 0);
    for (i = 0; a->size && a->substr_offsets[i] < a->size; i++) {
        const char *s = a->text + a->substr_offsets[i];
        size_t n = a->substr_offsets[i + 1] - a->substr_offsets[i];
        char one[2];
        const char *t = a->substr_types[i] == MD_TEXT_ENTITY ? entity(s, n, one) : NULL;
        if (t) adds(&b, t);
        else add(&b, s, n);
    }
    return b.data;
}

/* notes a link inside the guide; returns its number, 0 on failure */
static unsigned long new_link(const char *url, const char *file, const char *anchor)
{
    long size = (long)g.links_size;
    struct glink *l;

    if (!grow((void **)&g.links, (long)g.nlinks, &size, sizeof(*g.links))) return 0;
    g.links_size = (unsigned long)size;
    l = &g.links[g.nlinks];
    l->source = g.file;
    l->url = copy_text(url, strlen(url));
    l->file = copy_text(file, strlen(file));
    l->anchor = copy_text(anchor, strlen(anchor));
    return ++g.nlinks;
}

/* The label of a link has been collected since g.link_start. */
static void end_link(const MD_SPAN_A_DETAIL *d)
{
    char file[PATHMAX], anchor[PATHMAX];
    struct run *r = &g.run;
    char *url = attribute(&d->href);
    const char *shown = url;
    size_t i, n;
    int kind;

    if (!url) return;
    for (i = g.link_start; i < r->len; i++)
        if (r->ch[i] == '\n') r->ch[i] = ' ';
    kind = mdtree_link_target(g.file, url, file, sizeof(file), anchor, sizeof(anchor));
    if (kind == MDTREE_LINK_LOCAL) {
        link_from_utf8(file);
        link_from_utf8(anchor);
        if (same_name(file, g.file) || (g.whole_tree && mdtree_is_markdown(file))) {
            unsigned long number = new_link(url, file, anchor);
            for (i = g.link_start; i < r->len; i++) r->at[i] = number << ST_BITS;
            free(url);
            return;
        }
    }
    if (g.whole_tree && kind != MDTREE_LINK_EXTERNAL &&
        (kind == MDTREE_LINK_BAD || !join(g.path, sizeof(g.path), g.from, file) ||
         mdfs_exists(g.path) != MDFS_FILE)) {
        warn(g.file, ": dead link \"", url, "\"\n");
    } else {
        if (!strncmp(shown, "mailto:", 7)) shown += 7;
        n = strlen(shown);
        if (!d->is_autolink && n &&
            !(r->len - g.link_start == n && !memcmp(r->ch + g.link_start, shown, n))) {
            text_chars(" (");
            text_chars(shown);
            text_char(')');
        }
    }
    free(url);
}

/* ---- headings -------------------------------------------------------- */

/* the anchor of a heading, made like that of mdconv.c, but unique only
 * after add_anchor()                                                     */
static void slug(struct buf *b, const struct run *r)
{
    size_t i;

    add(b, "", 0);
    for (i = 0; i < r->len; i++) {
        int c = lower((unsigned char)r->ch[i]);
        char out = (char)c;
        if (c == ' ' || c == '\n') out = '-';
        else if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c >= 0x80))
            continue;
        add(b, &out, 1);
    }
}

static struct anchor *find_anchor(const char *file, const char *name)
{
    struct anchor *a;

    for (a = g.anchors; a; a = a->next)
        if (!strcmp(a->name, name) && same_name(a->file, file)) return a;
    return NULL;
}

/* A heading of the file at hand is about to be written as the next line. */
static void add_anchor(struct buf *name)
{
    size_t base = name->len;
    struct anchor *a;
    char number[12];
    int n = 0;

    if (g.failed || !base) return;
    while (find_anchor(g.file, name->data)) {
        name->len = base;
        sprintf(number, "-%d", ++n);
        adds(name, number);
        if (g.failed) return;
    }
    if (!(a = malloc(sizeof(*a)))) {
        g.failed = 1;
        return;
    }
    a->next = NULL;
    a->file = g.file;
    a->name = copy_text(name->data, name->len);
    a->node = g.nnodes - 1;
    a->line = g.node->lines;
    if (!a->name) {
        free(a);
        return;
    }
    if (g.last_anchor) g.last_anchor->next = a;
    else g.anchors = a;
    g.last_anchor = a;
}

/* A page is named by its text in a line of commands: no quotes there. */
static char *title_text(const struct run *r)
{
    char *t = copy_text(r->len ? r->ch : "", r->len), *p;

    for (p = t; p && *p; p++) {
        if (*p == '"') *p = '\'';
        if (*p == '\n') *p = ' ';
    }
    return t;
}

static void put_heading(int level)
{
    static const unsigned char styles[] = { ST_BOLD | ST_UNDER, ST_BOLD, ST_BOLD | ST_ITALIC };
    struct buf name = { NULL, 0, 0 };
    struct run *r = &g.run;
    char *title;
    size_t i;

    while (r->len && r->ch[r->len - 1] == ' ') r->len--;
    slug(&name, r);
    title = title_text(r);
    if (g.failed) {
        free(title);
        free(name.data);
        return;
    }
    if (level >= 2 && level <= g.opt.split && !g.nnest && r->len) {
        struct buf wish = { NULL, 0, 0 };
        int up = g.nnodes - 1;
        while (up > g.file_node && g.nodes[up]->level >= level) up = g.nodes[up]->parent;
        if (g.nodes[g.file_node]->parent >= 0) {
            adds(&wish, g.nodes[g.file_node]->name);
            adds(&wish, "_");
        }
        adds(&wish, name.data);
        g.nodes[up]->menu = 1;
        if (!g.failed) new_node(wish.data, title, g.file, up, level);
        free(wish.data);
    } else if (level == 1 && !g.titled && r->len) {
        free(g.nodes[g.file_node]->title);
        g.nodes[g.file_node]->title = title;
        title = NULL;
        g.titled = 1;
    }
    if (!g.failed) {
        flush_blank();
        add_anchor(&name);
        for (i = 0; i < r->len; i++)
            if (!(r->at[i] >> ST_BITS)) r->at[i] = styles[level > 3 ? 2 : level - 1];
        put_paragraph();
        g.need_blank = 1;
    }
    free(title);
    free(name.data);
}

/* ---- code and tables ------------------------------------------------- */

static void put_code(void)
{
    struct run *r = &g.run, line = { NULL, NULL, 0, 0 };
    size_t i, end = r->len;

    if (end && r->ch[end - 1] == '\n') end--;
    flush_blank();
    for (i = 0; i <= end && r->len && !g.failed; i++) {
        if (i < end && r->ch[i] == '\t') {
            do run_add(&line, ' ', 0); while (line.len % 8 && !g.failed);
        } else if (i < end && r->ch[i] != '\n') {
            if ((unsigned char)r->ch[i] >= 32) run_add(&line, r->ch[i], 0);
        } else if (line.len) {
            begin_line();
            add_spaces(2);
            put_range(&line, 0, line.len);
            end_line();
            line.len = 0;
        } else {
            blank_line();
        }
    }
    run_free(&line);
    r->len = 0;
    end_block();
}

static void end_cell(void)
{
    long size = g.cells_size;

    while (g.run.len && g.run.ch[g.run.len - 1] == ' ') g.run.len--;
    if (!grow((void **)&g.cells, g.ncells, &size, sizeof(*g.cells))) return;
    g.cells_size = (int)size;
    g.cells[g.ncells++] = g.run;
    memset(&g.run, 0, sizeof(g.run));
}

/* the longest piece of a cell that cannot be broken */
static size_t longest_word(const struct run *r)
{
    size_t i, start = 0, max = 0;

    for (i = 0; i <= r->len; i++)
        if (i == r->len || r->ch[i] == '\n' || (r->ch[i] == ' ' && !(r->at[i] >> ST_BITS))) {
            if (i - start > max) max = i - start;
            start = i + 1;
        }
    return max;
}

static void put_row(const struct run *cells, const size_t *width, int cols)
{
    size_t pos[MAXCOLS] = { 0 };
    int c, more = 1;

    while (more && !g.failed) {
        size_t pending = 0;
        begin_line();
        for (c = 0, more = 0; c < cols; c++) {
            size_t end = pos[c], start = pos[c], len, left = 0;
            if (start < cells[c].len) pos[c] = break_line(&cells[c], start, width[c], &end);
            len = end - start;
            if (len < width[c] && g.align[c] == MD_ALIGN_RIGHT) left = width[c] - len;
            if (len < width[c] && g.align[c] == MD_ALIGN_CENTER) left = (width[c] - len) / 2;
            if (len) {
                add_spaces(pending + left);
                put_range(&cells[c], start, end);
                pending = 0;
                left += len;
            }
            pending += (left < width[c] ? width[c] - left : 0) + 2;
            if (pos[c] < cells[c].len) more = 1;
        }
        end_line();
    }
}

static void put_table(void)
{
    size_t width[MAXCOLS] = { 0 }, least[MAXCOLS] = { 0 }, sum, i;
    int cols = g.ncols, c, k, wraps = 0;

    for (k = 0; k < g.ncells; k++) {
        size_t word = longest_word(&g.cells[k]);
        c = k % cols;
        if (g.cells[k].len > width[c]) width[c] = g.cells[k].len;
        if (word > least[c]) least[c] = word;
    }
    /* too wide: take from the widest column that has something to give */
    for (;;) {
        int widest = -1;
        for (c = 0, sum = 2 * (size_t)(cols - 1); c < cols; c++) {
            sum += width[c];
            if (width[c] > least[c] && (widest < 0 || width[c] > width[widest])) widest = c;
        }
        if (sum <= line_width() || widest < 0) break;
        width[widest]--;
        wraps = 1;
    }
    for (k = 0; k + cols <= g.ncells && !g.failed; k += cols) {
        if (!k)
            for (c = 0; c < cols; c++)
                for (i = 0; i < g.cells[c].len; i++)
                    if (!(g.cells[c].at[i] >> ST_BITS)) g.cells[c].at[i] |= ST_BOLD;
        put_row(g.cells + k, width, cols);
        if (!k) {
            begin_line();
            for (c = 0; c < cols; c++) {
                if (c) add_spaces(2);
                for (i = 0; i < width[c]; i++) add(&g.node->body, "-", 1);
            }
            end_line();
        } else if (wraps && k + 2 * cols <= g.ncells) {
            blank_line();
        }
    }
    for (k = 0; k < g.ncells; k++) run_free(&g.cells[k]);
    g.ncells = 0;
    end_block();
}

/* ---- callbacks of md4c ----------------------------------------------- */

static void enter_nest(const char *first, const char *rest, int tight)
{
    flush_blank();
    if (g.nnest < MAXNEST) {
        struct nest *n = &g.nest[g.nnest];
        strcpy(n->first, first);
        strcpy(n->rest, rest);
        n->used = 0;
        n->tight = tight;
    }
    g.nnest++;
}

/* lines after the first one stand below its text */
static void enter_item(const char *first, int tight)
{
    char rest[16];
    size_t n = strlen(first);

    memset(rest, ' ', n);
    rest[n] = 0;
    enter_nest(first, rest, tight);
}

static void leave_nest(void)
{
    flush_text();
    if (g.nnest <= MAXNEST && !g.nest[g.nnest - 1].used) {     /* an empty item */
        begin_line();
        end_line();
    }
    g.nnest--;
}

static int enter_block(MD_BLOCKTYPE type, void *detail, void *user)
{
    char mark[16];

    (void)user;
    flush_text();
    switch (type) {
    case MD_BLOCK_QUOTE:
        enter_nest("| ", "| ", 0);
        break;
    case MD_BLOCK_UL:
    case MD_BLOCK_OL:
        if (g.nlist < MAXNEST) {
            struct list *l = &g.list[g.nlist];
            l->ordered = type == MD_BLOCK_OL;
            if (l->ordered) {
                l->number = ((MD_BLOCK_OL_DETAIL *)detail)->start;
                l->delimiter = ((MD_BLOCK_OL_DETAIL *)detail)->mark_delimiter;
                l->tight = ((MD_BLOCK_OL_DETAIL *)detail)->is_tight;
            } else {
                l->tight = ((MD_BLOCK_UL_DETAIL *)detail)->is_tight;
            }
        }
        g.nlist++;
        break;
    case MD_BLOCK_LI: {
        struct list *l = &g.list[(g.nlist < MAXNEST ? g.nlist : MAXNEST) - 1];
        const MD_BLOCK_LI_DETAIL *d = detail;
        if (d->is_task) strcpy(mark, d->task_mark == ' ' ? "[ ] " : "[x] ");
        else if (l->ordered) sprintf(mark, "%u%c ", l->number, l->delimiter);
        else strcpy(mark, "- ");
        l->number++;
        enter_item(mark, l->tight);
        break;
    }
    case MD_BLOCK_FOOTNOTE_DEF_SECTION:
        begin_line();
        adds(&g.node->body, "--------------------");
        end_line();
        g.need_blank = 1;
        break;
    case MD_BLOCK_FOOTNOTE_DEF:
        sprintf(mark, "[%u] ", ((MD_BLOCK_FOOTNOTE_DEF_DETAIL *)detail)->id);
        enter_item(mark, 0);
        break;
    case MD_BLOCK_CODE:
    case MD_BLOCK_HTML:
        g.raw = 1;
        break;
    case MD_BLOCK_TABLE:
        flush_blank();
        g.ncols = (int)((MD_BLOCK_TABLE_DETAIL *)detail)->col_count;
        break;
    case MD_BLOCK_TH:
        if (g.ncells < MAXCOLS) g.align[g.ncells] = ((MD_BLOCK_TD_DETAIL *)detail)->align;
        break;
    default:
        break;
    }
    return g.failed;
}

static int leave_block(MD_BLOCKTYPE type, void *detail, void *user)
{
    size_t i;

    (void)user;
    switch (type) {
    case MD_BLOCK_QUOTE:
    case MD_BLOCK_FOOTNOTE_DEF:
        leave_nest();
        end_block();
        break;
    case MD_BLOCK_LI:
        leave_nest();
        break;
    case MD_BLOCK_UL:
    case MD_BLOCK_OL:
        g.nlist--;
        end_block();
        break;
    case MD_BLOCK_HR:
        begin_line();
        for (i = line_width(); i; i--) add(&g.node->body, "-", 1);
        end_line();
        end_block();
        break;
    case MD_BLOCK_H:
        put_heading((int)((MD_BLOCK_H_DETAIL *)detail)->level);
        break;
    case MD_BLOCK_CODE:
        g.raw = 0;
        put_code();
        break;
    case MD_BLOCK_HTML:
        g.raw = 0;
        strip_html();
        flush_text();
        break;
    case MD_BLOCK_P:
        flush_text();
        break;
    case MD_BLOCK_TH:
    case MD_BLOCK_TD:
        end_cell();
        break;
    case MD_BLOCK_TABLE:
        put_table();
        break;
    default:
        break;
    }
    return g.failed;
}

static int enter_span(MD_SPANTYPE type, void *detail, void *user)
{
    char ref[16];

    (void)user;
    switch (type) {
    case MD_SPAN_EM:     g.italic++; break;
    case MD_SPAN_STRONG:
    case MD_SPAN_CODE:   g.bold++; break;
    case MD_SPAN_U:      g.under++; break;
    case MD_SPAN_A:
        if (!g.in_link++) g.link_start = g.run.len;
        break;
    case MD_SPAN_IMG:
        text_char('[');
        g.image_start = g.run.len;
        break;
    case MD_SPAN_FOOTNOTE_REF:
        sprintf(ref, "[%u]", ((MD_SPAN_FOOTNOTE_REF_DETAIL *)detail)->id);
        text_chars(ref);
        break;
    default:
        break;
    }
    return g.failed;
}

static int leave_span(MD_SPANTYPE type, void *detail, void *user)
{
    (void)user;
    switch (type) {
    case MD_SPAN_EM:     g.italic--; break;
    case MD_SPAN_STRONG:
    case MD_SPAN_CODE:   g.bold--; break;
    case MD_SPAN_U:      g.under--; break;
    case MD_SPAN_A:
        if (!--g.in_link) end_link(detail);
        break;
    case MD_SPAN_IMG:
        if (g.run.len == g.image_start) {       /* no text: its file */
            char *src = attribute(&((MD_SPAN_IMG_DETAIL *)detail)->src);
            if (src) text_chars(file_part(src));
            free(src);
        }
        text_char(']');
        break;
    default:
        break;
    }
    return g.failed;
}

static int text(MD_TEXTTYPE type, const MD_CHAR *s, MD_SIZE size, void *user)
{
    (void)user;
    if (g.raw) {
        while (size--) run_add(&g.run, *s++, 0);
        return g.failed;
    }
    switch (type) {
    case MD_TEXT_NULLCHAR: break;
    case MD_TEXT_BR:       text_char('\n'); break;
    case MD_TEXT_SOFTBR:   text_char(' '); break;
    case MD_TEXT_ENTITY:   text_entity(s, size); break;
    case MD_TEXT_HTML:
        if (size >= 3 && s[0] == '<' && lower((unsigned char)s[1]) == 'b' &&
            lower((unsigned char)s[2]) == 'r' && (size < 4 || strchr(" />", s[3])))
            text_char('\n');
        break;
    default:
        while (size--) text_char((unsigned char)*s++);
        break;
    }
    return g.failed;
}

/* ---- files ----------------------------------------------------------- */

/* keeps a string until the end */
static const char *keep(const char *s)
{
    long size = g.names_size;
    char *d;

    if (!grow((void **)&g.names, g.nnames, &size, sizeof(*g.names))) return NULL;
    g.names_size = (int)size;
    if (!(d = copy_text(s, strlen(s)))) return NULL;
    return g.names[g.nnames++] = d;
}

/* a name for the page of a file or drawer: its path without extension */
static char *page_name(const char *path)
{
    char *name = copy_text(path, strlen(path)), *dot;

    if (name && (dot = strrchr(file_part(name), '.')) && dot != file_part(name)) *dot = 0;
    return name;
}

/* Makes the page of a file, below the page 'parent' (-1: MAIN). 'name' is
 * its path relative to g.from; for the index of a drawer 'drawer' is that
 * of the drawer, else NULL. Returns the page's index, -1 after an error. */
static int make_file(const char *name, const char *drawer, int parent)
{
    static const MD_PARSER parser = { 0, 0, enter_block, leave_block, enter_span, leave_span, text, NULL, NULL };
    MD_PARSER p = parser;
    unsigned long lost = 0;
    char *wish, *md;
    size_t len;
    int node, rc;

    if (mdfs_break()) {
        mdfs_print("mdtoguide: stopped\n");
        return -1;
    }
    if (!join(g.path, sizeof(g.path), g.from, name)) {
        say("mdtoguide: path too long: ", name, "\n");
        return -1;
    }
    if (!(md = mdfs_read(g.path, &len))) {
        mdfs_fault(g.path);
        return -1;
    }
    if (len >= 3 && !memcmp(md, "\xEF\xBB\xBF", 3)) {
        len -= 3;
        memmove(md, md + 3, len);
    }
    if (mdconv_guess_charset(md, len)[0] == 'U') len = from_utf8(md, len, &lost);

    g.file = keep(name);
    wish = drawer ? copy_text(drawer, strlen(drawer)) : page_name(name);
    if (g.failed) {
        free(wish);
        mdfs_free(md);
        return -1;
    }
    node = g.file_node = new_node(parent < 0 ? "MAIN" : wish, file_part(wish), g.file, parent, 1);
    free(wish);
    if (node >= 0) g.node->first = 1;
    g.titled = g.raw = g.bold = g.italic = g.under = g.in_link = 0;
    g.nnest = g.nlist = g.ncells = 0;
    p.flags = g.opt.flags;
    rc = g.failed ? -1 : md_parse(md, (MD_SIZE)len, &p, NULL);
    mdfs_free(md);
    if (rc || g.failed) {
        g.failed = 1;
        return -1;
    }
    if (lost) warn(name, ": characters that ISO-8859-1 does not have are shown as \"?\"", "", "\n");
    g.files++;
    return node;
}

/* Goes through the drawer 'rel', whose page belongs below 'parent'. Returns
 * zero after an error, which is already reported (except no memory).     */
static int walk(const char *rel, int parent, int depth)
{
    char name[MDFS_NAMEMAX], path[PATHMAX];
    const char **names = NULL;
    char *dirs = NULL;
    int *order = NULL;
    int count = 0, is_dir, more = 0, i, node = -1, made, ok = 0;
    long size = 0, dirs_size = 0;
    void *dir;

    if (!join(path, sizeof(path), g.from, rel) || !(dir = mdfs_open_dir(path))) {
        mdfs_fault(path);
        return 0;
    }
    while (!g.failed && (more = mdfs_next(dir, name, &is_dir)) > 0) {
        if (mdtree_is_skipped(name, is_dir) || (!is_dir && !mdtree_is_markdown(name))) continue;
        if (!grow((void **)&names, count, &size, sizeof(*names)) ||
            !grow((void **)&dirs, count, &dirs_size, 1) || !(names[count] = keep(name))) break;
        dirs[count++] = (char)is_dir;
    }
    mdfs_close_dir(dir);
    if (more < 0) {
        mdfs_fault(path);
        goto out;
    }
    if (g.failed) goto out;
    if (count && !(order = malloc((size_t)count * sizeof(*order)))) {
        g.failed = 1;
        goto out;
    }
    for (i = 0; i < count; i++) order[i] = i;
    natural_order(names, order, count);

    /* the page of the drawer comes first */
    for (i = 0; i < count && node < 0; i++) {
        const char *n = names[order[i]];
        if (dirs[order[i]] || !(same_name(n, "index.md") || same_name(n, "index.markdown"))) continue;
        if (!join(path, sizeof(path), rel, n)) {
            say("mdtoguide: path too long: ", n, "\n");
            goto out;
        }
        if ((node = make_file(path, rel, parent)) < 0) goto out;
        names[order[i]] = NULL;
    }
    if (node < 0) {
        const char *title = depth ? file_part(rel) : g.opt.title ? g.opt.title : file_part(g.from);
        if (!*title) title = "Contents";
        if ((node = new_node(parent < 0 ? "MAIN" : rel, title, NULL, parent, 1)) < 0) goto out;
        g.node->menu = 1;
        g.nnest = 0;
        for (i = 0; title[i]; i++) run_add(&g.run, title[i], ST_BOLD | ST_UNDER);
        put_paragraph();
    }
    made = g.nnodes;
    for (i = 0; i < count; i++) {
        const char *n = names[order[i]];
        if (!n) continue;
        if (!join(path, sizeof(path), rel, n)) {
            say("mdtoguide: path too long: ", n, "\n");
            goto out;
        }
        if (!dirs[order[i]]) {
            if (make_file(path, NULL, node) < 0) goto out;
        } else if (depth + 1 >= MAXDEPTH) {
            warn(path, ": too deep, left out", "", "\n");
        } else if (!walk(path, node, depth + 1)) {
            goto out;
        }
    }
    if (depth && made == g.nnodes && !g.nodes[node]->file) free_node(g.nodes[--g.nnodes]);   /* nothing in it */
    ok = 1;
out:
    free(names);
    free(dirs);
    free(order);
    return ok && !g.failed;
}

/* ---- the guide ------------------------------------------------------- */

static void add_quoted(struct buf *out, const char *s, size_t n)
{
    for (; n--; s++) {
        if (*s == '@' || *s == '\\') add(out, "\\", 1);
        add(out, s, 1);
    }
}

/* a button; its label cannot hold a quote */
static void add_button(struct buf *out, const char *label, size_t n, const char *node, unsigned long line)
{
    char number[24];

    adds(out, "@{\"");
    for (; n--; label++) add(out, *label == '"' ? "'" : label, 1);
    adds(out, "\" link \"");
    adds(out, node);
    adds(out, "\"");
    if (line) {
        sprintf(number, " %lu", line);
        adds(out, number);
    }
    adds(out, "}");
}

/* Copies the text of a page and gives its links their final form. */
static void add_body(struct buf *out, const struct node *n)
{
    const char *p = n->body.data, *q;

    if (!p) return;
    while ((q = strchr(p, '\1'))) {
        const struct glink *l;
        const char *label, *end;
        const struct anchor *a = NULL;
        const char *what = NULL;
        int i, target = -1;

        add(out, p, (size_t)(q - p));
        l = &g.links[strtoul(q + 1, NULL, 10) - 1];
        label = strchr(q + 1, '\1') + 1;
        end = strchr(label, '\2');
        for (i = 0; i < g.nnodes && target < 0; i++)
            if (g.nodes[i]->first && same_name(g.nodes[i]->file, l->file)) target = i;
        if (target < 0) what = ": dead link \"";
        else if (l->anchor[0] && !(a = find_anchor(l->file, l->anchor))) what = ": dead anchor \"";
        if (what) warn(l->source, what, l->url, "\"\n");
        if (a) target = a->node;
        if (target < 0) add_quoted(out, label, (size_t)(end - label));
        else add_button(out, label, (size_t)(end - label), g.nodes[target]->name, a ? a->line : 0);
        p = end + 1;
    }
    adds(out, p);
}

/* a line with a link to a page */
static void add_entry(struct buf *out, const struct node *n, int indent)
{
    char *label = malloc(strlen(n->title) + 3);

    if (!label) {
        g.failed = 1;
        return;
    }
    sprintf(label, " %s ", n->title);
    while (indent--) adds(out, "  ");
    add_button(out, label, strlen(label), n->name, 0);
    adds(out, "\n");
    free(label);
}

static void add_node_head(struct buf *out, const char *name, const char *title, const char *toc)
{
    const char *p;

    adds(out, "\n@node \"");
    adds(out, name);
    adds(out, "\" \"");
    for (p = title; *p; p++) add(out, *p == '"' ? "'" : p, 1);
    adds(out, "\"\n");
    if (toc) {
        adds(out, "@toc \"");
        adds(out, toc);
        adds(out, "\"\n");
    }
}

static void make_guide(struct buf *out, const char *to)
{
    const char *title = g.opt.title ? g.opt.title : g.nodes[0]->title;
    const char *toc = g.nnodes > 1 ? "Contents" : NULL;
    int i, k;

    adds(out, "@database \"");
    adds(out, file_part(to));
    adds(out, "\"\n");
    if (g.opt.version) {
        adds(out, "@$VER: ");
        adds(out, file_part(to));
        adds(out, " ");
        adds(out, g.opt.version);
        adds(out, "\n");
    }
    if (g.opt.author) {
        adds(out, "@author \"");
        adds(out, g.opt.author);
        adds(out, "\"\n");
    }
    for (i = 0; i < g.nnodes && !g.failed; i++) {
        struct node *n = g.nodes[i];
        add_node_head(out, n->name, i ? n->title : title, toc);
        add_body(out, n);
        if (n->menu) {
            if (n->lines) adds(out, "\n");
            for (k = i + 1; k < g.nnodes; k++)
                if (g.nodes[k]->parent == i && (!n->file || g.nodes[k]->level > 1)) add_entry(out, g.nodes[k], 1);
        }
        adds(out, "@endnode\n");
    }
    if (!toc) return;
    add_node_head(out, toc, title, "MAIN");
    adds(out, "@{b}");
    add_quoted(out, title, strlen(title));
    adds(out, "@{ub}\n\n");
    for (i = 0; i < g.nnodes && !g.failed; i++) {
        int indent = 1;
        for (k = g.nodes[i]->parent; k > 0; k = g.nodes[k]->parent) indent++;
        add_entry(out, g.nodes[i], indent);
    }
    adds(out, "@endnode\n");
}

int mdguide_convert(const char *from, const char *to, const struct MDGuideOptions *opt)
{
    struct buf out = { NULL, 0, 0 };
    struct anchor *a, *next;
    char drawer[PATHMAX], summary[80];
    int kind = mdfs_exists(from), ok = 0, i;
    unsigned long l;

    memset(&g, 0, sizeof(g));
    g.opt = *opt;
    if (kind == MDFS_NONE) {
        mdfs_fault(from);
        return MDTREE_ERROR;
    }
    if (!g.opt.split) g.opt.split = kind == MDFS_DIR ? 1 : 2;
    if (strlen(from) >= sizeof(drawer)) {
        say("mdtoguide: path too long: ", from, "\n");
        return MDTREE_ERROR;
    }
    strcpy(drawer, from);
    g.from = drawer;
    if (kind == MDFS_DIR) {
        size_t n = strlen(drawer);
        while (n > 1 && drawer[n - 1] == '/' && drawer[n - 2] != '/' && drawer[n - 2] != ':') drawer[--n] = 0;
        g.whole_tree = 1;
        ok = walk("", -1, 0);
        if (ok && !g.files) {
            say("mdtoguide: no Markdown files in ", from, "\n");
            ok = 0;
        }
    } else {
        drawer[file_part(from) - from] = 0;
        ok = make_file(file_part(from), NULL, -1) >= 0;
    }
    if (ok && !g.failed) {
        make_guide(&out, to);
        if (!g.failed && !mdfs_write(to, out.data, out.len)) {
            mdfs_fault(to);
            ok = 0;
        }
    }
    if (g.failed) mdfs_print("mdtoguide: out of memory\n");

    free(out.data);
    for (i = 0; i < g.nnodes; i++) free_node(g.nodes[i]);
    free(g.nodes);
    for (l = 0; l < g.nlinks; l++) {
        free(g.links[l].url);
        free(g.links[l].file);
        free(g.links[l].anchor);
    }
    free(g.links);
    for (a = g.anchors; a; a = next) {
        next = a->next;
        free(a->name);
        free(a);
    }
    for (i = 0; i < g.nnames; i++) free(g.names[i]);
    free(g.names);
    for (i = 0; i < g.ncells; i++) run_free(&g.cells[i]);
    free(g.cells);
    run_free(&g.run);

    if (!ok || g.failed) return MDTREE_ERROR;
    sprintf(summary, "%lu files, %d pages, %lu warnings\n", g.files, g.nnodes, g.warnings);
    mdfs_print(summary);
    return g.warnings ? MDTREE_WARN : MDTREE_OK;
}
