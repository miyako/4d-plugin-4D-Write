# Troubleshooting

## The commands are not there

- Is `Write.bundle` directly in `Plugins`, and `Plugins` beside `Project`?
- Restart 4D: plug-ins load when the project opens.
- macOS says that the plug-in cannot be checked: use the package of a release, which is notarized.

## The area stays empty or gray

- The type of the plug-in area must be **4D Write**.
- The variable must be a longint, and no other object may use it.
- In `On Load`, the area of another form page does not exist yet.

## Error 1022, the area does not exist

The reference is 0, or belongs to an area that has closed. A variable of another process has another value: pass the reference as a parameter.

## Error 1101, an original 4D Write document

This plug-in does not read files of 4D Write 2004. See [Old documents](../migration/README.md#old-documents).

## Error 1110

The file is a Word 97–2003 document (`.doc`). Save it as `.docx` in Word first.

## Error 1118, or an expression stays blank

The document is not trusted, so its expressions do not run. See [Trust](06-files-and-printing.md#trust).

A blank expression without an error has no value yet: the variable is not set, or there is no current record. `WR Validate references` lists what is wrong.

## Error 1114

Fields and expressions need a cooperative process. A preemptive one can write, convert and print documents without computing them.

## Error 1107

The command is not possible now: undo with nothing to undo, a section break in a table, or no such object selected.

## Values are old on paper

Printing does not compute references. Run `wr cmd compute references` first.

## A font looks different

The font is not installed on this machine. `WR Get import report` lists it under `substitutedFonts`. `WR SET FONT` refuses a font that is not installed (error 1077).

## Lines or pages break elsewhere than in 4D Write 2004

This is a new engine with new fonts. Check pre-printed forms and labels. See the [migration guide](../migration/README.md#layout).

## The area is blank when a form prints on Windows

See [Print a form](06-files-and-printing.md#print-a-form).

## It uses much memory

About 90 MB for 10,000 paragraphs. Delete offscreen areas when you are done, and merge to files one at a time.

## Report a problem

Give the versions of 4D and the system, the error number, and the shortest method that shows the problem. A sample document helps; take private data out first.

For problems with typing or drawing, start 4D from a terminal with `WR_TRACE=1`. It prints the events that the area gets.
