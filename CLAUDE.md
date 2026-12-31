# Amiga-Kickdown – Hinweise für Claude

Kickdown (ReAction-Markdown-Editor mit HTML-Vorschau) sowie mdtohtml und mdtoguide (CLI) für AmigaOS 3.2,
cross-kompiliert mit bebbos amiga-gcc. Überblick, Optionen und Build in `README.de.md`.
Gestaltung und Arbeitsweise: `amiga-devkit/docs/ReAction-Styleguide.md` (verbindlich).

Gemeinsame Regeln aller Amiga-Projekte (Zeichensatz, Bauen, Testen, Versionen, Aminet-Paket,
Icons) kommen aus dem Submodule `amiga-devkit`:

@amiga-devkit/docs/Amiga-Regeln.md

## Aufbau

- `src/mdconv.c`: gemeinsamer Konverter (reines ANSI-C, baut auch auf dem Host). Ruft md4c
  auf, vergibt Überschriften-IDs, setzt das Template zusammen.
- `src/mdtohtml.c`: CLI (ReadArgs, dos.library). `src/fileio.c`: Datei-I/O für alle Programme.
- `src/mdtree.c`: `mdtohtml ALL` (ganzer Verzeichnisbaum, Links, Prüfungen), reines ANSI-C gegen
  die `mdfs_*`-Funktionen aus `mdtree.h`; `src/mdtree_dos.c` setzt sie mit der dos.library um,
  `test/hostfs.c` mit POSIX. Nur mdtohtml und mdtoguide binden das ein, Kickdown nicht. Die Links kommen über
  `MDConvOptions.link_func` aus `mdconv.c`; ohne diese Funktion bleibt die Ausgabe wie sie ist.
- `src/mdguide.c`: Markdown nach AmigaGuide (eine Datei oder ein Baum wird ein Guide), reines ANSI-C
  direkt auf den Callbacks von md4c, ohne HTML dazwischen; Pfade und Dateisystem aus `mdtree.h`,
  Reihenfolge mit `natsort.c` aus dem Devkit. Bricht selbst um, weil Links auf Überschriften deren
  Zeile brauchen. `src/mdtoguide.c`: die CLI dazu.
- `src/kickdown.c`: Programmlogik des Editors, `src/gui.c`: Fenster, Menü, Speedbar,
  `src/sync.c`: Scroll-Synchronisation (Überschriften als Fixpunkte, Umbruch des Editors wird
  geschätzt und an `GA_TEXTEDITOR_Prop_Entries` kalibriert), `src/highlight.c`: Syntax-Hook,
  `src/settings.c`: Einstellungen in den Tooltypes des Programm-Icons (geschrieben mit
  `icontypes_merge()` aus dem Devkit), `src/prefswin.c`:
  Einstellungsfenster (listbrowser + page.gadget). Gruppen dort komplett per Tagliste bauen:
  `CHILD_Label` gilt nur für das Kind in derselben Tagliste, `LAYOUT_AddChild` per OM_SET erst
  ab V47. Gadgets auf verdeckten Seiten mit `SetPageGadgetAttrs()` ändern.
- `src/printwin.c`: Fenster „Drucken“ (auch PostScript/PDF) und die Ausgabe über das Vorschau-Gadget
  (html_gadget 1.2): PS/PDF mit `HTMLM_Export`, Bitmap-Druck mit `HTMLM_PrintBegin/Render` und
  printer.device (`PRD_DUMPRPORTTAGS`, `DRPA_SourceHook`). Verbindlich: Mit TurboPrint printer.device
  nie öffnen (auch nicht `OpenDevice()`/`CloseDevice()`), keinen Grafikdruck, kein `SPECIAL_NOPRINT`,
  nichts in `PrinterData` schreiben; TurboPrint nur mit `turboprint_running()` erkennen. Warum und wie
  der Druck abläuft: `TECHNICAL.md`, „Printing and TurboPrint“.
- `src/splash.c`: Startfenster, nur Intuition/graphics (öffnet vor den ReAction-Klassen);
  `splash_step()` an jeder Ladestufe, die Schrittzahl steht in `main()`.
- Formatierung (Toolbar, Menü *Format*): `src/mdformat.c` ändert den Text (reines ANSI-C,
  Host-Test `test/hostfmt.c`), `src/format.c` verbindet es mit texteditor.gadget (Positionen
  x/y = Zeichen im Absatz/Absatznummer, Absatz = Zeile der Datei). Die Reihenfolge von
  `CMD_BOLD`…`CMD_QUOTE` (kickdown.h) entspricht `FMT_...` (mdformat.h).
- Neue Einstellung: Feld in `struct Settings`, Standard in `settings_default()`, Tooltype in
  `settings_from_tooltypes()` und `settings_save_icon()`, Gadget in `prefswin.c`, Übernahme in
  `apply_settings()` (kickdown.c), Test in `test/hostset.c`, Zeile in der Tooltype-Tabelle beider READMEs.
- Syntax-Hook (`GA_TEXTEDITOR_HighlighterHook`, V47): läuft beim Tippen im input.device-Kontext,
  also kein DOS, kein malloc, wenig Stack. `HighlightSetFormat(obj, pos, end, style)`: `end`
  exklusiv, Stile werden verodert, eine Farbe (`TBSTYLE_SETCOLOR | n << 8`, n = Eintrag n-1 von
  `GA_TEXTEDITOR_ColorMap`) ersetzt die vorige. Der Rückgabewert des Hooks ist der Status der
  Zeile (offene Code-Umzäunung); ändert er sich, ruft die Klasse den Hook für die Folgezeilen
  auf. Das wurde im Maschinencode der OS3.2-Klasse nachgesehen, die Autodocs sagen es nicht.
- `md4c/`: Git-Submodule, auf ein Release-Tag gepinnt. Nicht verändern; Anpassungen gehören
  nach `mdconv.c`. `src/entity_stub.c` ersetzt md4cs `entity.c` (Entities bleiben wörtlich
  stehen, `MD_HTML_FLAG_VERBATIM_ENTITIES`).
- `html_gadget/`: Git-Submodule (Amiga-HTML-Gadget); benutzt werden die Header aus
  `html_gadget/include`, `demo/boing.gif` fürs Archiv und html.gadget selbst: Dessen Makefile
  baut es nach `build/html_gadget/`, es liegt Kickdown in `Classes/Gadgets/` bei (htmlttf.gadget
  nicht). Eine installierte Klasse geht vor. Steht auf dem Tag
  `v1.3` (seit Kickdown 1.3); Kickdown braucht weiterhin nur 1.2. Ab V1.3 lädt das
  Gadget nur relative Bildpfade; absolute auf echten Laufwerken lässt `src/imgpath.c`
  (`HTML_ImageHook`) zu, geprüft nur an der DOS-Liste, ohne Pakete an Handler. Das Mausrad
  scrollt in der Klasse selbst (`wheel()` in kickdown.c bleibt für ältere Intuition).
  Braucht Kickdown neue Attribute, das Submodule auf ein neueres Tag/Commit setzen (`git -C html_gadget checkout <tag>`, dann `git add html_gadget`).
  Nicht im Submodule ändern; Gadget-Änderungen gehören ins Projekt `~/Dokumente/html_gadget`.
- `amiga-devkit/`: Git-Submodule mit `catcomp.py`, dem Icon-Werkzeug, `distlib.py`,
  `charcheck.mk` und den gemeinsamen Regeln (siehe oben).

## Technical notes

`TECHNICAL.md` (englisch) hält, was mehrere Module betrifft; es wird nicht mit `@` geladen.
Vor Änderungen den passenden Abschnitt lesen:

- Öffnen der Klassen in `main()`, Mindestversionen oder Funktionen, die neuere Klassen brauchen:
  „Class versions and fallbacks“;
- `splash.c`, Ladestufen oder Toolbar (Modi, Formatierungsknöpfe, zweite Zeile): „Start, splash
  window and toolbar“;
- Aktualisieren der Vorschau, Überschriften-IDs in `mdconv.c`, Links oder `sync.c`: „Preview
  refresh, anchors and scroll sync“;
- Tooltypes, Shell-/Workbench-Start oder Speichern der Einstellungen: „Settings and their
  precedence“;
- `printwin.c`, printer.device, TurboPrint, PostScript/PDF: „Printing and TurboPrint“.

Dokumentation gehört dorthin, wo sie gelesen wird (`amiga-devkit/docs/Dokumentation.md`, „Wohin
welches Wissen gehört“): Für Anwender Sichtbares knapp in `README.md` und `README.de.md`
(Stichpunkt, Zeile der Tooltype- oder Optionstabelle), was nur ein Modul betrifft in dessen
Kopfkommentar (`@file`) oder an der Funktion, was mehrere Module übergreift in `TECHNICAL.md`.
Keine Implementierungsdetails in die READMEs.

## Übersetzungen (locale.library)

- Kein sichtbarer Text fest im Code: jeder Text steht in `catalogs/Kickdown.cd` (Englisch, eingebaut)
  und in `catalogs/deutsch.ct`, im Code `S(MSG_...)` (`src/locale.c`). `src/strings.h` erzeugt
  `make` aus der `.cd` (`amiga-devkit/tools/catcomp.py`); die Datei ist eingecheckt, nicht von Hand ändern.
- Neue Texte ans Ende der `.cd` oder an passender Stelle einfügen, die Nummern ergeben sich aus
  der Reihenfolge. Werden Texte entfernt oder umsortiert, `CATALOG_VERSION` in `locale.c` und die
  Version in allen `.ct` erhöhen, sonst lädt ein alter Katalog falsche Texte.
- Platzhalter (`%s`, `%lu` …) müssen in Übersetzungen gleich bleiben, `catcomp.py` prüft das.
- Tastenkürzel (`_`) innerhalb eines Fensters eindeutig halten, auch gegenüber den immer
  sichtbaren Knöpfen (Einstellungen: Save/Use/Cancel); Labels in Formularen enden mit einem
  Leerzeichen (Abstand zum Gadget).
- Kataloge werden im Format der OS3.2-Kataloge (CatComp) geschrieben; das wurde an
  `installer.catalog` der OS3.2-CD geprüft.

## Zeichenkodierung: ISO-8859-1

- ISO-8859-1 sind hier: `src/`, `catalogs/`, `test/`, `package/`, `Makefile`, `LICENSE`.
  UTF-8: `README*.md`, `CLAUDE.md`, `tools/*.py` und `test/utf8.*` (testet die
  Zeichensatzerkennung).
- Der Claude-Code-Hook (`.claude/settings.json`) führt `make charcheck` nach jedem Write/Edit aus.

## Bauen und Testen

- `make`: Cross-Build nach `bin/`. md4c wird mit `-DMD4C_USE_ASCII` übersetzt (byteweise,
  Latin-1 und UTF-8 laufen unverändert durch).
- Stack: Beide Programme setzen `__stack` (siehe Amiga-Regeln); html.gadget ruft die Datatypes
  auf unserem Stack auf. Die Basis von texteditor.gadget heißt `TextFieldBase`.
- `make check`: Konverter auf dem Host (ASan/UBSan), vergleicht `test/<name>.md` mit
  `test/<name>.expected`. Zusätzlich läuft `test/hostsync` (bindet `src/sync.c` mit den
  Gadget-Attrappen aus `test/hoststubs.h` und den leeren Headern in `test/hostinc/` ein) und
  `test/hosthl` (Highlighting, Vergleich mit `test/<name>.hl`) und `test/hostset` (Schreiben und
  Lesen der Tooltypes: fremde Einträge und NewIcons-Block müssen erhalten bleiben) und
  `test/hostfmt` (Formatierungsbefehle) und `test/hosttree` (`mdtohtml ALL` auf einem kleinen
  Baum unter `build/test/tree`) und `test/hostguide` (mdtoguide: Einzelfälle, ein Baum und
  `test/features.md` gegen `test/features.guide`).
  Neue `test/*.md` werden automatisch mitgetestet.

## Icons und Aminet-Paket

- `tools/icons.py` registriert die Motive von Kickdown und Markdown-Dokumenten in
  `amiga-devkit/tools/amigaicons.py` (Stile, Dateiformat, Vorschau kommen von dort).
- `icons/Masonicons/`: Ausnahme von „icons/ wird erzeugt“, von Hand gezeichnet von Martin
  „Mason“ Merz (Erlaubnis, siehe `AUTHOR`), nicht ändern. Gleich aufgebaut wie die erzeugten
  Sätze in `Icons/<Stil>/`; neue Dateien im Archiv brauchen dort ein Icon vom Benutzer.
  `make dist` warnt, wenn eines fehlt oder übrig ist (ersatzweise ein passendes Icon des Satzes
  kopieren). `package_icons()` aus dem Devkit legt sie neben die Dateien und als Satz mit
  `UseMasonicons` (Icon: `icons/UseMasonicons.info`) ins Archiv; `make icons`
  liest die Farbbilder für die Vorschau `icons/masonicons.png` (READMEs) aus.
- `tools/mkdist.py` (`make dist`) baut `dist/Kickdown.lha` samt Icons, Doku (README*.md nach
  ISO-8859-1) und der Lizenz von md4c (`Licenses/`), ohne Quellen: Die Readme nennt das Repository.
- Versionsgeschichte in `package/Kickdown.readme` unter der Version aus `VERSION_TEXT`.

## Versionen

- `$VER` in `src/kickdown.c` (`VERSION_TEXT`) und `src/mdtohtml.c` bei Änderungen erhöhen.
