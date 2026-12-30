/*
 * hostfs - the mdfs_* functions of mdtree.h with POSIX calls, for the host
 * tests hosttree and hostguide. Messages are collected in 'messages'.
 */
#include <dirent.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "mdtree.h"

char messages[8192];

void *mdfs_open_dir(const char *path)
{
    return opendir(path);
}

int mdfs_next(void *dir, char *name, int *is_dir)
{
    struct dirent *e;

    while ((e = readdir(dir))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        strncpy(name, e->d_name, MDFS_NAMEMAX - 1);
        name[MDFS_NAMEMAX - 1] = 0;
        *is_dir = e->d_type == DT_DIR;
        return 1;
    }
    return 0;
}

void mdfs_close_dir(void *dir)
{
    closedir(dir);
}

int mdfs_exists(const char *path)
{
    struct stat st;

    if (stat(path, &st)) return MDFS_NONE;
    return S_ISDIR(st.st_mode) ? MDFS_DIR : MDFS_FILE;
}

int mdfs_make_dir(const char *path)
{
    return !mkdir(path, 0777) || mdfs_exists(path) == MDFS_DIR;
}

char *mdfs_read(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    char *data;
    long size;

    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if ((data = malloc(size + 1)) && fread(data, 1, size, f) != (size_t)size) {
        free(data);
        data = NULL;
    }
    fclose(f);
    if (data) {
        data[size] = 0;
        if (len) *len = size;
    }
    return data;
}

void mdfs_free(char *data)
{
    free(data);
}

int mdfs_write(const char *path, const char *data, size_t len)
{
    FILE *f = fopen(path, "wb");
    int ok;

    if (!f) return 0;
    ok = fwrite(data, 1, len, f) == len;
    return !fclose(f) && ok;
}

int mdfs_copy(const char *from, const char *to)
{
    size_t len = 0;
    char *data = mdfs_read(from, &len);
    int ok;

    if (!data) return 0;
    ok = mdfs_write(to, data, len);
    free(data);
    return ok;
}

int mdfs_is_inside(const char *inner, const char *outer)
{
    char i[PATH_MAX], o[PATH_MAX];
    size_t n;

    if (!realpath(inner, i) || !realpath(outer, o)) return 0;
    n = strlen(o);
    return !strncmp(i, o, n) && (i[n] == 0 || i[n] == '/');
}

void mdfs_print(const char *text)
{
    strncat(messages, text, sizeof(messages) - strlen(messages) - 1);
}

void mdfs_fault(const char *path)
{
    mdfs_print("fault: ");
    mdfs_print(path);
    mdfs_print("\n");
}

int mdfs_break(void)
{
    return 0;
}
