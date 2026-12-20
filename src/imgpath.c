/**
 * @file imgpath.c
 * @brief Kickdown - which pictures the preview may load (HTML_ImageHook).
 *
 * From version 1.3 on, html.gadget opens only paths relative to the
 * document; anything with a ':' is left out, so that a page cannot open
 * a console window, the printer or a requester. Markdown documents in
 * Kickdown are the user's own files and often name pictures with an
 * absolute path (Work:Pictures/x.png), so the hook lets those through
 * as well, but only on real drives:
 *
 * - a volume (Work:, Ram Disk:) whose disk is in the drive,
 * - an assign to a directory (SYS:, T:); late and non-binding assigns
 *   only if their target passes the same check,
 * - a device (DH0:, DF0:) only if a volume of the same handler process
 *   is mounted. Handlers such as CON:, PIPE:, PRT:, SER: or PS: never
 *   have a volume.
 *
 * Only the DOS list is read for this (LockDosList()), no packet is sent
 * and no handler started: IsFileSystem(), GetDeviceProc() or a test
 * Lock() could start a handler, and that might open a window. URLs
 * (http:, cid:, data:) are no DOS names and fail the same way. Relative
 * paths stay with the gadget (HTMLIMR_Default).
 *
 * An older html.gadget ignores the hook and loads absolute paths itself.
 * The hook runs on Kickdown's process while the document is set, so it
 * may use dos.library.
 *
 * Copyright (c) 2026 Andr\xe9 Gewert <agewert@ubergeek.de>
 * Released under the MIT License, see LICENSE.
 */
#include <exec/types.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <utility/hooks.h>
#include <intuition/classusr.h>
#include <gadgets/html.h>

#include <proto/dos.h>

#include "kickdown.h"

/** @brief How deep late or non-binding assigns are followed (X: -> Y: -> Z:). */
#define MAX_DEPTH 4

/** @brief Length of the longest DOS name the check looks up. */
#define NAME_LEN 108

static BOOL real_drive(struct DosList *dl, const char *path, int depth);

/**
 * @brief Is a device the handler of a mounted volume?
 * @param dl The DOS list, locked with LDF_ALL (as LockDosList() returned it).
 * @param dev The device entry.
 * @return TRUE if a volume with the same handler process is in the list.
 */
static BOOL has_volume(struct DosList *dl, struct DosList *dev)
{
    if (!dev->dol_Task) return FALSE;               /* not started: no disk */
    while ((dl = NextDosEntry(dl, LDF_VOLUMES)))
        if (dl->dol_Task == dev->dol_Task) return TRUE;
    return FALSE;
}

/**
 * @brief Does a DOS list entry lead to a file system?
 * @param dl The DOS list, locked with LDF_ALL.
 * @param e The entry the name was found as.
 * @param depth How many assigns were followed to get here.
 * @return TRUE for a mounted volume, a directory assign, a device with a
 *         mounted volume, and late or non-binding assigns to one of these.
 */
static BOOL real_entry(struct DosList *dl, struct DosList *e, int depth)
{
    switch (e->dol_Type) {
    case DLT_VOLUME:
        return e->dol_Task != NULL;                 /* NULL: disk taken out */
    case DLT_DIRECTORY:
        return e->dol_Lock != 0;                    /* only file systems hand out locks */
    case DLT_LATE:
    case DLT_NONBINDING:
        return depth < MAX_DEPTH && e->dol_misc.dol_assign.dol_AssignName &&
               real_drive(dl, (const char *)e->dol_misc.dol_assign.dol_AssignName, depth + 1);
    case DLT_DEVICE:
        return has_volume(dl, e);
    }
    return FALSE;
}

/**
 * @brief Does an absolute path start with the name of a real drive?
 * @param dl The DOS list, locked with LDF_ALL.
 * @param path The path ("Name:rest").
 * @param depth How many assigns were followed to get here.
 * @return TRUE if the name before ':' passes real_entry(); FALSE for
 *         ":rest", names without ':' and names that are too long.
 */
static BOOL real_drive(struct DosList *dl, const char *path, int depth)
{
    char name[NAME_LEN];
    struct DosList *e;
    int n = 0;

    while (path[n] && path[n] != ':') {
        if (path[n] == '/' || n >= NAME_LEN - 1) return FALSE;
        name[n] = path[n];
        n++;
    }
    if (path[n] != ':' || n == 0) return FALSE;
    name[n] = 0;
    /* the same search as DOS: devices, assigns and volumes, first match */
    if (!(e = FindDosEntry(dl, (STRPTR)name, LDF_ALL))) return FALSE;
    return real_entry(dl, e, depth);
}

/**
 * @brief HTML_ImageHook: relative paths as the gadget does, absolute ones
 *        only on real drives.
 * @param h The hook.
 * @param o The preview gadget.
 * @param m The picture.
 * @return HTMLIMR_Default for a relative path, HTMLIMR_File for a path on
 *         a real drive, HTMLIMR_None for anything else.
 */
static ULONG image_func(struct Hook *h __asm("a0"), Object *o __asm("a2"),
                        struct HTMLImageMsg *m __asm("a1"))
{
    struct DosList *dl;
    BOOL ok;

    (void)h;
    (void)o;
    if (m->him_Path) return HTMLIMR_Default;
    if (!m->him_Source) return HTMLIMR_None;
    dl = LockDosList(LDF_ALL | LDF_READ);
    ok = real_drive(dl, (const char *)m->him_Source, 0);
    UnLockDosList(LDF_ALL | LDF_READ);
    if (!ok) return HTMLIMR_None;
    m->him_File = m->him_Source;
    return HTMLIMR_File;
}

/** @brief The hook, set once with HTML_ImageHook. */
static struct Hook hook = { { NULL, NULL }, (ULONG (*)())image_func, NULL, NULL };

struct Hook *image_hook(void)
{
    return &hook;
}
