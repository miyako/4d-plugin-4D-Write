# 4D Write manual

4D Write puts a word processor in a 4D form. People write, format and print, as in any word processor. Your code fills in fields, merges a letter with records, reacts to what people do, and saves DOCX, RTF, HTML or PDF.

This plug-in is for **4D 21 LTS or later** on macOS 14 or later (Apple silicon and Intel) and Windows 11 (64-bit). It keeps the command language of the 4D Write that came with 4D 2004, so old code runs. If you have such code, start with the [migration guide](../migration/README.md).

> The Windows version has not been built or tested yet. Everything here was checked on macOS, except where the text says otherwise.

## Chapters

1. [Getting started](01-getting-started.md): install the plug-in and write a first document
2. [Concepts](02-concepts.md): areas, positions, looks, sections, errors
3. [The editor](03-editor.md): what people can do, the keyboard, and how to change that
4. [Events and menus](04-events.md): run your code when something happens
5. [Working with data](05-database.md): record fields, templates, references, merge
6. [Files and printing](06-files-and-printing.md): formats, what a file can lose, trust, paper and PDF
7. [The WriteKit classes](07-writekit.md): `cs.Write`
8. [Troubleshooting](08-troubleshooting.md)

## Reference

- [Commands](reference/README.md): the 158 of 2004 and 15 new ones, by theme
- [Constants](reference/codes.md)
- [Error codes](reference/errors.md)
- [Compatibility](../compatibility.md) with the 2004 plug-in, command by command

The longer examples in this manual are methods of the project in `Write/Write-test`, which the tests run.
