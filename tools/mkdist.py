#!/usr/bin/env python3
# mkdist.py - builds the Aminet archive Kickdown.lha from the built tree
#
# Copyright (c) 2026 André Gewert <agewert@ubergeek.de>, MIT License
#
# Creates dist/Kickdown/ with the programs, html.gadget, an example, the documentation
# (README*.md converted to ISO-8859-1), the licence of md4c and the icons
# (the Masonicons of icons/Masonicons/ next to the files, every style in
# Icons/, see icons.py), then packs it with lha. The sources are not in the
# archive, the readme names the repository. The common parts come from
# amiga-devkit/tools/distlib.py. Run "make dist".

import os, shutil, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from icons import ROOT, WBDRAWER, WBTOOL, WBPROJECT  # noqa: E402  (registers the motifs)
from distlib import copy, latin1_copy, package_icons, pack, to_latin1_text  # noqa: E402

NAME = 'Kickdown'
DRAWER_ICON = NAME + '-Drawer'      # Icons/<Style>/: icon of the package drawer
DIST = os.path.join(ROOT, 'dist')
PKG = os.path.join(DIST, NAME)
MULTIVIEW = 'SYS:Utilities/MultiView'


def main():
    b = lambda *p: os.path.join(ROOT, *p)
    shutil.rmtree(DIST, ignore_errors=True)
    os.makedirs(PKG)

    copy(b('package', NAME + '.readme'), os.path.join(PKG, NAME + '.readme'))
    copy(b('package', 'Install'), os.path.join(PKG, 'Install'))
    # translations; next to Kickdown they work without installing (PROGDIR:Catalogs)
    languages = sorted(os.listdir(b('bin', 'Catalogs')))
    for lang in languages:
        copy(b('bin', 'Catalogs', lang, 'Kickdown.catalog'), os.path.join(PKG, 'Catalogs', lang, 'Kickdown.catalog'))
    copy(b('LICENSE'), os.path.join(PKG, 'LICENSE'))
    copy(b('bin', 'Kickdown'), os.path.join(PKG, 'Kickdown'))
    for tool in ('mdtohtml', 'mdtoguide'):
        copy(b('bin', tool), os.path.join(PKG, 'C', tool))
    # next to Kickdown it works without installing (PROGDIR:Classes/Gadgets)
    copy(b('bin', 'Classes', 'Gadgets', 'html.gadget'), os.path.join(PKG, 'Classes', 'Gadgets', 'html.gadget'))
    copy(b('test', 'features.md'), os.path.join(PKG, 'Example.md'))
    copy(b('html_gadget', 'demo', 'boing.gif'), os.path.join(PKG, 'boing.gif'))
    copy(b('test', 'template.html'), os.path.join(PKG, 'Template.html'))

    docs = os.path.join(PKG, 'Docs')
    # under their own names: they link to each other
    for name in ('README.md', 'README.de.md'):
        latin1_copy(b(name), os.path.join(docs, name))
    # what the READMEs show or link to, at the same relative paths
    copy(b('screenshot-amiga.png'), os.path.join(docs, 'screenshot-amiga.png'))
    for png in ('preview.png', 'masonicons.png'):
        copy(b('icons', png), os.path.join(docs, 'icons', png))
    copy(b('LICENSE'), os.path.join(docs, 'LICENSE'))

    # md4c is part of all three programs; everything else is ours, see LICENSE
    with open(b('md4c', 'LICENSE.md'), encoding='utf-8') as f:
        text = f.read().replace('\u0161', 's')      # no s with caron in ISO-8859-1
    os.makedirs(os.path.join(PKG, 'Licenses'))
    with open(os.path.join(PKG, 'Licenses', 'md4c.license'), 'wb') as f:
        f.write(to_latin1_text(text))

    icons = [('Install', 'install', WBPROJECT,
              dict(default_tool='Installer', tooltypes=('APPNAME=Kickdown', 'MINUSER=AVERAGE'))),
             ('Kickdown', 'kickdown', WBTOOL,
              dict(stack=65536, tooltypes=('(TEMPLATE=Template.html)', '(DIALECT=GitHub)',
                                           '(CHARSET=ISO-8859-1)', '(TTF)', '(FONTSET=Vera)',
                                           '(SIZE=12)',
                                           '(NOAUTOREFRESH)', '(NOSYNC)', '(NOHIGHLIGHT)',
                                           '(LINENUMBERS)'))),
             ('Example.md', 'markdown', WBPROJECT, dict(default_tool='Kickdown')),
             ('Template.html', 'readme', WBPROJECT, dict(default_tool=MULTIVIEW)),
             (NAME + '.readme', 'readme', WBPROJECT, dict(default_tool=MULTIVIEW)),
             ('LICENSE', 'license', WBPROJECT, dict(default_tool=MULTIVIEW)),
             ('Docs/README.md', 'markdown', WBPROJECT, dict(default_tool=MULTIVIEW)),
             ('Docs/README.de.md', 'markdown', WBPROJECT, dict(default_tool=MULTIVIEW))]
    for d in ['C', 'Classes', 'Classes/Gadgets', 'Docs', 'Icons', 'Licenses', 'Catalogs'] + ['Catalogs/' + l for l in languages]:
        icons.append((d, 'drawer', WBDRAWER, {}))

    top = b('icons', 'Masonicons')
    have = {os.path.relpath(os.path.join(d, f), top)[:-5]
            for d, _, files in os.walk(top) for f in files if f.endswith('.info')}
    want = {i[0] for i in icons} | {DRAWER_ICON, 'AUTHOR'}
    if have != want:
        print('warning: Masonicons missing:', sorted(want - have), 'left over:', sorted(have - want))
    # The icon of the package drawer has a name of its own in Icons/<Style>/:
    # the drawer is called like the program, whose icon is Kickdown.info.
    package_icons(PKG, NAME, icons, DRAWER_ICON)

    pack(DIST, NAME)


if __name__ == '__main__':
    main()
