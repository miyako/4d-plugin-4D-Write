# Compatibility with the 2004 plug-in

All 158 commands of the *4D Write 2004 Language Reference* are here, with their names, parameters, constants and error numbers. This page says what each does. The [migration guide](migration/README.md) explains what that means for your project. The 15 new commands are in [Extensions](manual/reference/extensions.md).

| Status | Meaning |
|:--|:--|
| exact | Works as the 2004 manual says |
| adapted | Works, with a difference: mostly in a file format, a picture format or an event |
| obsolete | Was already obsolete in 2004. Old code runs; new code should use another command |
| obsolete, adapted | Obsolete, and different. Four of these five only give error 1092 |

The original plug-in was not available. “Exact” means that the command follows the manual, not that both were compared. Lines and pages can break in other places than before.

Some property values are accepted and do nothing:

| Property | |
|:--|:--|
| `wr convert dialog` | No dialog is needed any more |
| `wr hyphenation` | New, but words are not hyphenated yet |
| `wr save template on server`, `wr load template on server` | Not tested. Saving is not implemented |
| `firstPage` of the picture commands | Obsolete in 2004, ignored |

<!-- BEGIN compatibility -->
### Areas

| Command | Status | What it does |
|:--|:--|:--|
| [WR Area to blob](manual/reference/areas.md#wr-area-to-blob) | adapted | Puts the document in a BLOB, in the `.4ww` format of this plug-in. |
| [WR Area to picture](manual/reference/areas.md#wr-area-to-picture) | adapted | Gives a PNG picture that carries the document inside. Keep the picture as it is: converting it loses the document. |
| [WR BLOB TO AREA](manual/reference/areas.md#wr-blob-to-area) | adapted | Replaces the document with the one in a BLOB. The BLOB may also hold a DOCX, RTF, HTML or text file. One from the original 4D Write gives error 1101. A styled text gives error 1074: use `WR INSERT STYLED TEXT`. |
| [WR DELETE OFFSCREEN AREA](manual/reference/areas.md#wr-delete-offscreen-area) | exact | Deletes an area made by `WR New offscreen area`. An area on a form gives error 1022. |
| [WR New offscreen area](manual/reference/areas.md#wr-new-offscreen-area) | exact | Makes an area without a window, to write, convert or print documents. Delete it with `WR DELETE OFFSCREEN AREA`. |
| [WR PICTURE TO AREA](manual/reference/areas.md#wr-picture-to-area) | adapted | Replaces the document with the one inside a picture made by `WR Area to picture`. A picture without a document gives error 1017. Pictures from the original plug-in are not read. |

### Area Control

| Command | Status | What it does |
|:--|:--|:--|
| [WR SCROLL TO SELECTION](manual/reference/area-control.md#wr-scroll-to-selection) | exact | Scrolls so that the selection is visible. Does nothing while `WR UPDATE MODE` has stopped the drawing. |
| [WR EXECUTE COMMAND](manual/reference/area-control.md#wr-execute-command) | exact | Runs a command of the menus and toolbars, even one that `WR LOCK COMMAND` has locked. Commands that open a panel return at once, and give error 1108 for an offscreen area. A command that is not possible now gives error 1107. |
| [WR GET COMMAND INFO](manual/reference/area-control.md#wr-get-command-info) | exact | Tells whether a command of the menus is on, and whether it can be used now. |
| [WR Get doc property](manual/reference/area-control.md#wr-get-doc-property) | exact | Gives a [document property](manual/reference/codes.md#wr-document-properties), such as a margin, the view or the paper size. |
| [WR LOCK COMMAND](manual/reference/area-control.md#wr-lock-command) | exact | Locks or unlocks a command for the people who use this area. Your code can still run it with `WR EXECUTE COMMAND`. |
| [WR ON COMMAND](manual/reference/area-control.md#wr-on-command) | exact | Runs a method instead of a command that someone chooses in a menu or toolbar. The method gets the area and the command number, and can call `WR EXECUTE COMMAND` to go on. It is not called for commands that your code runs. With area 0 it is the default of areas made later. |
| [WR Get on command method](manual/reference/area-control.md#wr-get-on-command-method) | exact | Gives the name of the method set with `WR ON COMMAND`. |
| [WR REDRAW](manual/reference/area-control.md#wr-redraw) | exact | Draws the area once, also while `WR UPDATE MODE` has stopped the drawing. |
| [WR SET DOC PROPERTY](manual/reference/area-control.md#wr-set-doc-property) | exact | Changes a [document property](manual/reference/codes.md#wr-document-properties). Lengths are in the unit of the document. A few are for reading only. |
| [WR UPDATE MODE](manual/reference/area-control.md#wr-update-mode) | exact | Stops or resumes the drawing of an area, for a long series of changes. |

### Area Options

| Command | Status | What it does |
|:--|:--|:--|
| [WR Build preview](manual/reference/area-options.md#wr-build-preview) | adapted | Gives a picture of one page. It is a PNG at 300 dpi unless the area property `wr preview format` asks for JPEG, SVG or PDF. |
| [WR GET AREA PROPERTY](manual/reference/area-options.md#wr-get-area-property) | exact | Gives an [area property](manual/reference/codes.md#wr-area-properties), as a number or a text. |
| [WR GET CURSOR COORDINATES](manual/reference/area-options.md#wr-get-cursor-coordinates) | exact | Gives the place of the caret on its page, from the top left corner. |
| [WR GET CURSOR POSITION](manual/reference/area-options.md#wr-get-cursor-position) | exact | Gives the page, column, line and character where the selection begins. |
| [WR Get frame](manual/reference/area-options.md#wr-get-frame) | exact | Gives the part of the page that has the caret: the text, a header or a footer. See the constants of the theme [WR Frames](manual/reference/codes.md#wr-frames). |
| [WR SET AREA PROPERTY](manual/reference/area-options.md#wr-set-area-property) | exact | Changes an [area property](manual/reference/codes.md#wr-area-properties). With area 0 it sets the default of areas made later. Refusing undo also forgets the steps so far. `wr on the fly spellchecking` is one switch for all areas. |
| [WR SET CURSOR POSITION](manual/reference/area-options.md#wr-set-cursor-position) | exact | Puts the caret at a page, column, line and character. |
| [WR SET FRAME](manual/reference/area-options.md#wr-set-frame) | exact | Puts the caret in the text, a header or a footer. A header or footer needs the page view, so the area changes to it. |
| [WR TEXT ACCESS](manual/reference/area-options.md#wr-text-access) | exact | Makes the document read-only for its users and hides the menu bar, the rulers and the status bar. Mode 0 allows changes again and leaves the bars hidden. |

### Documents

| Command | Status | What it does |
|:--|:--|:--|
| [WR GET DOCUMENT INFO](manual/reference/documents.md#wr-get-document-info) | exact | Gives the title, subject, author, company, comment and dates of the document. |
| [WR LOCK DOCUMENT](manual/reference/documents.md#wr-lock-document) | exact | Locks the document against changes. Copying, searching and printing still work. The lock is saved with the document. |
| [WR OPEN DOCUMENT](manual/reference/documents.md#wr-open-document) | adapted | Opens a file in the area: native, DOCX, RTF, HTML or text. The content decides what it is, except for the text types. Afterwards the variables hold the real path and type, and `OK` is 1. A file of the original 4D Write gives error 1101, a Word 97–2003 file error 1110. |
| [WR SAVE DOCUMENT](manual/reference/documents.md#wr-save-document) | adapted | Saves the document. Without a type the extension decides, then the area property `wr default save format`, which is DOCX. A PDF or a template is a copy: the document stays unsaved. A file of the original 4D Write is never written over (error 1116). |
| [WR SET DOCUMENT INFO](manual/reference/documents.md#wr-set-document-info) | exact | Changes the title, subject, author, company and comment of the document. |

### Text Manipulation

| Command | Status | What it does |
|:--|:--|:--|
| [WR BACKSPACE](manual/reference/text-manipulation.md#wr-backspace) | exact | Deletes the selection, or the character before the caret. |
| [WR DELETE SELECTION](manual/reference/text-manipulation.md#wr-delete-selection) | exact | Deletes the selection. |
| [WR Direct find](manual/reference/text-manipulation.md#wr-direct-find) | adapted | Looks for a text in a document that is in a BLOB, without opening it in an area. Returns the position of the first character, from 1; -1 when it is not there; -2 when the BLOB holds no document in the native format. |
| [WR Find](manual/reference/text-manipulation.md#wr-find) | exact | Looks for a text after the selection and selects it. Returns 1 when it is found, 0 when not. |
| [WR Get font](manual/reference/text-manipulation.md#wr-get-font) | exact | Gives the font of the selection. |
| [WR GET PARAGRAPHS](manual/reference/text-manipulation.md#wr-get-paragraphs) | exact | Gives the positions where the selected paragraphs begin and end. |
| [WR Get selected text](manual/reference/text-manipulation.md#wr-get-selected-text) | exact | Gives the selected text without its look. |
| [WR GET SELECTION](manual/reference/text-manipulation.md#wr-get-selection) | exact | Gives the positions where the selection begins and ends. They are equal when there is only a caret. |
| [WR Get styled text](manual/reference/text-manipulation.md#wr-get-styled-text) | adapted | Puts the selected text with its look in a BLOB, for `WR INSERT STYLED TEXT`. |
| [WR Get text](manual/reference/text-manipulation.md#wr-get-text) | exact | Gives a part of the text without its look. Pictures and references that show nothing are the character U+FFFC. |
| [WR Get text property](manual/reference/text-manipulation.md#wr-get-text-property) | exact | Gives a property of the selected text or paragraphs. |
| [WR GET WORDS](manual/reference/text-manipulation.md#wr-get-words) | exact | Gives the positions of the words that the selection touches. |
| [WR INSERT STYLED TEXT](manual/reference/text-manipulation.md#wr-insert-styled-text) | adapted | Inserts a text from `WR Get styled text` in place of the selection. A BLOB of the original plug-in is not read. |
| [WR INSERT TEXT](manual/reference/text-manipulation.md#wr-insert-text) | exact | Inserts a text in place of the selection. A carriage return starts a paragraph, a line feed a new line in the paragraph. |
| [WR Mouse to selection](manual/reference/text-manipulation.md#wr-mouse-to-selection) | exact | Gives the position in the text at a point, or the two positions around a picture. Returns 0 for text, 1 for a picture. |
| [WR Replace](manual/reference/text-manipulation.md#wr-replace) | exact | Replaces a text after the selection, or all of them. Returns how many were replaced. |
| [WR SELECT](manual/reference/text-manipulation.md#wr-select) | exact | Selects a part of the text by its kind and number: characters, a paragraph, a word, a picture, a reference. |
| [WR SET FONT](manual/reference/text-manipulation.md#wr-set-font) | exact | Changes the font of the selection. A font that is not installed gives error 1077. |
| [WR SET SELECTION](manual/reference/text-manipulation.md#wr-set-selection) | exact | Selects the characters between two positions. Equal positions put the caret there. A position after the end counts as the end. |
| [WR SET TEXT PROPERTY](manual/reference/text-manipulation.md#wr-set-text-property) | exact | Changes a property of the selected text or paragraphs. |

### Style Sheet

| Command | Status | What it does |
|:--|:--|:--|
| [WR ADD STYLESHEET TAB](manual/reference/style-sheet.md#wr-add-stylesheet-tab) | exact | Adds a tab stop to a style sheet. |
| [WR APPLY STYLESHEET](manual/reference/style-sheet.md#wr-apply-stylesheet) | exact | Gives the selection the look of a style sheet. |
| [WR Create stylesheet](manual/reference/style-sheet.md#wr-create-stylesheet) | exact | Makes a style sheet and returns its number. |
| [WR DELETE STYLESHEET](manual/reference/style-sheet.md#wr-delete-stylesheet) | exact | Deletes a style sheet. Text that uses it keeps its look. |
| [WR DELETE STYLESHEET TAB](manual/reference/style-sheet.md#wr-delete-stylesheet-tab) | exact | Deletes a tab stop of a style sheet. |
| [WR Get stylesheet font](manual/reference/style-sheet.md#wr-get-stylesheet-font) | exact | Gives the font of a style sheet. |
| [WR GET STYLESHEET INFO](manual/reference/style-sheet.md#wr-get-stylesheet-info) | exact | Gives the name and kind of a style sheet. |
| [WR GET STYLESHEET TAB](manual/reference/style-sheet.md#wr-get-stylesheet-tab) | exact | Describes a tab stop of a style sheet. |
| [WR Get stylesheet text prop](manual/reference/style-sheet.md#wr-get-stylesheet-text-prop) | exact | Gives a text property of a style sheet. |
| [WR SET STYLESHEET FONT](manual/reference/style-sheet.md#wr-set-stylesheet-font) | exact | Changes the font of a style sheet. A font that is not installed gives error 1077. |
| [WR SET STYLESHEET INFO](manual/reference/style-sheet.md#wr-set-stylesheet-info) | exact | Changes the name, kind and shortcut of a style sheet. |
| [WR SET STYLESHEET TAB](manual/reference/style-sheet.md#wr-set-stylesheet-tab) | exact | Changes a tab stop of a style sheet. |
| [WR SET STYLESHEET TEXT PROP](manual/reference/style-sheet.md#wr-set-stylesheet-text-prop) | exact | Changes a text property of a style sheet. |
| [WR UPDATE STYLESHEET](manual/reference/style-sheet.md#wr-update-stylesheet) | exact | Gives a style sheet the look of the selection. |

### Tabs

| Command | Status | What it does |
|:--|:--|:--|
| [WR ADD TAB](manual/reference/tabs.md#wr-add-tab) | exact | Adds a tab stop to the selected paragraphs. A paragraph can have 256. |
| [WR DELETE TAB](manual/reference/tabs.md#wr-delete-tab) | exact | Deletes a tab stop from the selected paragraphs. The number is that of the last selected paragraph; the others lose the one at the same place. |
| [WR GET TAB](manual/reference/tabs.md#wr-get-tab) | exact | Describes a tab stop of the last selected paragraph. |
| [WR SET TAB](manual/reference/tabs.md#wr-set-tab) | exact | Changes a tab stop of the selected paragraphs. -1 leaves a number as it is. |

### Picture Control

| Command | Status | What it does |
|:--|:--|:--|
| [WR DELETE PICTURE IN PAGE](manual/reference/picture-control.md#wr-delete-picture-in-page) | exact | Deletes a page picture. The pictures after it get a new number. |
| [WR GET PICTURE IN PAGE INFO](manual/reference/picture-control.md#wr-get-picture-in-page-info) | exact | Gives the page, place and size of a page picture. |
| [WR GET PICTURE SIZE](manual/reference/picture-control.md#wr-get-picture-size) | exact | Gives the size of the selected picture. |
| [WR Get selected picture](manual/reference/picture-control.md#wr-get-selected-picture) | exact | Gives the selected picture. |
| [WR INSERT PICTURE](manual/reference/picture-control.md#wr-insert-picture) | exact | Inserts a picture in the text or on a page. In the text it is made smaller when it is wider than the text. |
| [WR SELECT PICTURE IN PAGE](manual/reference/picture-control.md#wr-select-picture-in-page) | exact | Selects a page picture. |
| [WR SET PICTURE IN PAGE INFO](manual/reference/picture-control.md#wr-set-picture-in-page-info) | exact | Moves or resizes a page picture. -1 leaves a value as it is. |
| [WR SET PICTURE SIZE](manual/reference/picture-control.md#wr-set-picture-size) | exact | Resizes the selected picture. |

### Database Objects

| Command | Status | What it does |
|:--|:--|:--|
| [WR GET REFERENCE](manual/reference/database-objects.md#wr-get-reference) | exact | Describes the field or expression that is selected. |
| [WR INSERT EXPRESSION](manual/reference/database-objects.md#wr-insert-expression) | exact | Inserts a 4D expression in place of the selection and computes it at once. One without a value yet is left blank. It is an error in a document that is not trusted, or in a preemptive process. |
| [WR INSERT FIELD](manual/reference/database-objects.md#wr-insert-field) | exact | Inserts a field in place of the selection. It shows the value of the current record, or nothing when there is no record. BLOB fields are refused. |
| [WR Insert picture area](manual/reference/database-objects.md#wr-insert-picture-area) | exact | Inserts the document that a picture from `WR Area to picture` carries. Returns 0, or the error code. |
| [WR INSERT PAGE NUMBER](manual/reference/database-objects.md#wr-insert-page-number) | exact | Inserts the page number or the number of pages. It is always up to date. |
| [WR GET PAGE NUMBER FORMAT](manual/reference/database-objects.md#wr-get-page-number-format) | exact | Describes the page number that is selected. Error 1107 when none is. |
| [WR INSERT DATE AND TIME](manual/reference/database-objects.md#wr-insert-date-and-time) | exact | Inserts the date, the time or both. They change when the document is opened or its references are computed. |
| [WR GET DATE AND TIME FORMAT](manual/reference/database-objects.md#wr-get-date-and-time-format) | exact | Gives the formats of the date and time that is selected. Error 1107 when none is. |
| [WR INSERT HTML EXPRESSION](manual/reference/database-objects.md#wr-insert-html-expression) | exact | Inserts HTML code that appears only in files saved as HTML. On screen it is invisible, unless references are shown. |
| [WR Get HTML expression](manual/reference/database-objects.md#wr-get-html-expression) | exact | Gives the HTML code that is selected. |
| [WR INSERT RTF EXPRESSION](manual/reference/database-objects.md#wr-insert-rtf-expression) | exact | Inserts RTF code that appears only in files saved as RTF. On screen it is invisible, unless references are shown. |
| [WR Get RTF expression](manual/reference/database-objects.md#wr-get-rtf-expression) | exact | Gives the RTF code that is selected. |
| [WR INSERT HYPERLINK](manual/reference/database-objects.md#wr-insert-hyperlink) | exact | Inserts a link to a method, a URL or a document. The method gets the area, the text of the link and `methodRef`. Links to anything but http, https and mailto ask first. |
| [WR GET HYPERLINK](manual/reference/database-objects.md#wr-get-hyperlink) | exact | Describes the link that is selected. Error 1107 when none is. |

### Printing

| Command | Status | What it does |
|:--|:--|:--|
| [WR PRINT](manual/reference/printing.md#wr-print) | exact | Prints the document without a dialog, with the values of the last computation. Calling it does not compute them again. |
| [WR PRINT MERGE](manual/reference/printing.md#wr-print-merge) | exact | Prints the document once for each record of the current selection of a table, as one job. The references are computed for each record. The document and the selection stay as they were. |
| [WR SET PRINT OPTION](manual/reference/printing.md#wr-set-print-option) | exact | Changes a print option of the area. See [Printing](manual/06-files-and-printing.md#print). A value that is not possible gives an error and changes nothing. Destination 3, a PDF file, is new on Windows. |
| [WR GET PRINT OPTION](manual/reference/printing.md#wr-get-print-option) | exact | Gives a print option of the area. |
| [WR Print settings to BLOB](manual/reference/printing.md#wr-print-settings-to-blob) | adapted | Puts the print options of the area in a BLOB, to use them again. The BLOB is in a new format. |
| [WR BLOB TO PRINT SETTINGS](manual/reference/printing.md#wr-blob-to-print-settings) | adapted | Takes the print options from a BLOB. A BLOB of the original plug-in gives error 1074. |

### Drag and Drop

| Command | Status | What it does |
|:--|:--|:--|
| [WR GET DRAG SOURCE](manual/reference/drag-and-drop.md#wr-get-drag-source) | exact | Tells which object the dragged data comes from. Works only in the method for a drag or drop event, otherwise error 1109. |
| [WR GET DROP TARGET](manual/reference/drag-and-drop.md#wr-get-drop-target) | exact | Tells which object the data is dropped on. Works only in the method for a drag or drop event, otherwise error 1109. |
| [WR GET DROP INFO](manual/reference/drag-and-drop.md#wr-get-drop-info) | exact | Tells where in the document the data is dropped. Works only in a method for a drag or drop event, otherwise error 1109. |

### Utilities

| Command | Status | What it does |
|:--|:--|:--|
| [WR COLOR TO RGB](manual/reference/utilities.md#wr-color-to-rgb) | exact | Splits a color in red, green and blue. |
| [WR Count](manual/reference/utilities.md#wr-count) | exact | Counts characters, words, pages, tables and more. |
| [WR Error number](manual/reference/utilities.md#wr-error-number) | exact | Gives the result of the last command for the area: 0 when it worked, otherwise an [error code](manual/reference/errors.md). Pass 0 for commands that have no area. |
| [WR Error text](manual/reference/utilities.md#wr-error-text) | exact | Gives the message of an [error code](manual/reference/errors.md), in the language of the database. |
| [WR FONTS TO ARRAY](manual/reference/utilities.md#wr-fonts-to-array) | exact | Fills an array with the names of the installed fonts. |
| [WR ON ERROR](manual/reference/utilities.md#wr-on-error) | exact | Sets a method that runs after a command that failed. It gets the area, the error code and the message. |
| [WR Get on error method](manual/reference/utilities.md#wr-get-on-error-method) | exact | Gives the name of the method set with `WR ON ERROR`. |
| [WR ON EVENT](manual/reference/utilities.md#wr-on-event) | adapted | Sets a method that runs when something happens in the area. See [Events](manual/04-events.md). With area 0 it is the default of areas made later. |
| [WR Get on event method](manual/reference/utilities.md#wr-get-on-event-method) | exact | Gives the name of the method set for an event. |
| [WR RGB to color](manual/reference/utilities.md#wr-rgb-to-color) | exact | Makes a color of red, green and blue. |

### Extensions

| Command | Status | What it does |
|:--|:--|:--|

### Obsolete Commands

| Command | Status | What it does |
|:--|:--|:--|
| [WR O Area to picture](manual/reference/obsolete-commands.md#wr-o-area-to-picture) | obsolete | The same as `WR Area to picture` with the picture of the page, without marking the document as saved. New code uses `WR Area to picture`. |
| [WR O AUTO SAVE](manual/reference/obsolete-commands.md#wr-o-auto-save) | obsolete | Saves the document of a form area in its field now. |
| [WR O CHANGE STYLE](manual/reference/obsolete-commands.md#wr-o-change-style) | obsolete | Takes styles away from the selection, then adds others. New code uses `WR SET TEXT PROPERTY`. |
| [WR O COMPUTE NOW](manual/reference/obsolete-commands.md#wr-o-compute-now) | obsolete | Computes the references. The same as `WR EXECUTE COMMAND` with `wr cmd compute references`. |
| [WR O Count Stylesheet](manual/reference/obsolete-commands.md#wr-o-count-stylesheet) | obsolete | Gives the number of style sheets. New code uses `WR Count` with `wr nb stylesheets`. |
| [WR O CREATE STYLESHEET](manual/reference/obsolete-commands.md#wr-o-create-stylesheet) | obsolete | Inserts a style sheet for characters at a number. New code uses `WR Create stylesheet`. |
| [WR O DELETE STYLESHEET](manual/reference/obsolete-commands.md#wr-o-delete-stylesheet) | obsolete | The same as `WR DELETE STYLESHEET`. |
| [WR O DISPLAY MENUBAR](manual/reference/obsolete-commands.md#wr-o-display-menubar) | obsolete | Shows or hides the menu bar. New code uses `WR SET DOC PROPERTY` with `wr view menubar`. |
| [WR O DISPLAY RULER](manual/reference/obsolete-commands.md#wr-o-display-ruler) | obsolete | Shows or hides the rulers. New code uses `WR SET DOC PROPERTY` with `wr view rulers`. |
| [WR O DISPLAY SCROLLBARS](manual/reference/obsolete-commands.md#wr-o-display-scrollbars) | obsolete | Shows or hides both scroll bars. |
| [WR O DO COMMAND](manual/reference/obsolete-commands.md#wr-o-do-command) | obsolete, adapted | Does nothing and gives error 1092: it used the command numbers of version 6.0, which no manual available to us lists. New code uses `WR EXECUTE COMMAND`. |
| [WR O EXPERT COMMAND](manual/reference/obsolete-commands.md#wr-o-expert-command) | obsolete, adapted | Does nothing and gives error 1092: it used the command numbers of version 6.0, which no manual available to us lists. New code uses `WR LOCK COMMAND`. |
| [WR O Find](manual/reference/obsolete-commands.md#wr-o-find) | obsolete | Looks for a text after the selection and selects it. Returns 1 when it is found. New code uses `WR Find`. |
| [WR O Font name](manual/reference/obsolete-commands.md#wr-o-font-name) | obsolete | Gives the name of the font with a number. |
| [WR O Font number](manual/reference/obsolete-commands.md#wr-o-font-number) | obsolete | Gives a number for a font. It is good until 4D quits: keep the name, not the number. |
| [WR O GET ATTRIBUTES](manual/reference/obsolete-commands.md#wr-o-get-attributes) | obsolete | Gives the font, size, styles and color of the selection. New code uses `WR Get font` and `WR Get text property`. |
| [WR O GET MARGINS](manual/reference/obsolete-commands.md#wr-o-get-margins) | obsolete | Gives the margins and the indent of the first selected paragraph. |
| [WR O Get pack options](manual/reference/obsolete-commands.md#wr-o-get-pack-options) | obsolete | Gives an option that areas made later take. |
| [WR O Get page](manual/reference/obsolete-commands.md#wr-o-get-page) | obsolete | Gives the page of a position in the text. |
| [WR O GET PICTURE](manual/reference/obsolete-commands.md#wr-o-get-picture) | obsolete | Gives the size of the selected picture and its distance from the left. New code uses `WR GET PICTURE SIZE`. |
| [WR O GET PREFERENCES](manual/reference/obsolete-commands.md#wr-o-get-preferences) | obsolete | Gives the view, the title page and the unit. The number of the title page does not always match what `WR O SET PREFERENCES` takes, as in the original. |
| [WR O GET RULER](manual/reference/obsolete-commands.md#wr-o-get-ruler) | obsolete | Gives the line spacing and the alignment of the first selected paragraph. |
| [WR O Get ScrollBars](manual/reference/obsolete-commands.md#wr-o-get-scrollbars) | obsolete | Returns 1 when a scroll bar is shown, 0 when not. |
| [WR O GET STYLESHEET](manual/reference/obsolete-commands.md#wr-o-get-stylesheet) | obsolete | Describes a style sheet. |
| [WR O GET TABS](manual/reference/obsolete-commands.md#wr-o-get-tabs) | obsolete | Gives the tab stops of the first selected paragraph. Row 1 has the positions in points, with their number in element 0; row 2 the kinds (0 left, 1 right, 2 decimal, 3 centered); row 3 the fill characters (0 none, 1 dot, 2 hyphen, 3 underscore). It gives ten at most. |
| [WR O INSERT HYPHEN](manual/reference/obsolete-commands.md#wr-o-insert-hyphen) | obsolete | Inserts a soft hyphen in the word at the caret. Error 1072 when the caret is not inside a word. |
| [WR O INSERT PICTURE](manual/reference/obsolete-commands.md#wr-o-insert-picture) | obsolete | Inserts a picture in the text. The same as `WR INSERT PICTURE` with destination 0. |
| [WR O Is Hyphen](manual/reference/obsolete-commands.md#wr-o-is-hyphen) | obsolete | Returns 1 when a soft hyphen is next to the caret. |
| [WR O LINE SPACING](manual/reference/obsolete-commands.md#wr-o-line-spacing) | obsolete | Changes the line spacing of the selected paragraphs. New code uses `WR SET TEXT PROPERTY` with `wr line spacing`. |
| [WR O MENU STATUS](manual/reference/obsolete-commands.md#wr-o-menu-status) | obsolete, adapted | Does nothing and gives error 1092: it used the command numbers of version 6.0, which no manual available to us lists. New code uses `WR GET COMMAND INFO`. |
| [WR O MOVE PICTURE](manual/reference/obsolete-commands.md#wr-o-move-picture) | obsolete, adapted | Moves the selected picture sideways. For a picture in the text, the indent of its paragraph changes. |
| [WR O ON MENU](manual/reference/obsolete-commands.md#wr-o-on-menu) | obsolete, adapted | Does nothing and gives error 1092: it used the command numbers of version 6.0, which no manual available to us lists. New code uses `WR ON COMMAND`. |
| [WR O OPTIONS](manual/reference/obsolete-commands.md#wr-o-options) | obsolete | Changes options of the area. -1 leaves one as it is. New code uses `WR SET AREA PROPERTY`. |
| [WR O Page number](manual/reference/obsolete-commands.md#wr-o-page-number) | obsolete | Gives the page of the caret. Without an area it returns 0. |
| [WR O PICTURE TO AREA](manual/reference/obsolete-commands.md#wr-o-picture-to-area) | obsolete | The same as `WR PICTURE TO AREA`. |
| [WR O Picture to offscreen area](manual/reference/obsolete-commands.md#wr-o-picture-to-offscreen-area) | obsolete | Makes an offscreen area with the document inside a picture, and returns its reference. 0 when the picture has none. |
| [WR O REMOVE HYPHEN](manual/reference/obsolete-commands.md#wr-o-remove-hyphen) | obsolete | Removes the soft hyphen next to the caret. Error 1072 when there is none. |
| [WR O Replace](manual/reference/obsolete-commands.md#wr-o-replace) | obsolete | Replaces a text after the selection, or all of them. Returns how many were replaced. New code uses `WR Replace`. |
| [WR O RESIZE PICTURE](manual/reference/obsolete-commands.md#wr-o-resize-picture) | obsolete | Resizes the selected picture. A size of 0 deletes it. New code uses `WR SET PICTURE SIZE`. |
| [WR O Save to picture](manual/reference/obsolete-commands.md#wr-o-save-to-picture) | obsolete | The same as `WR Area to picture`, and marks the document as saved. |
| [WR O SET ATTRIBUTES](manual/reference/obsolete-commands.md#wr-o-set-attributes) | obsolete | Changes the font, size, styles and color of the selection. A style that all of the selection has already is taken away. New code uses `WR SET FONT` and `WR SET TEXT PROPERTY`. |
| [WR O SET MARGINS](manual/reference/obsolete-commands.md#wr-o-set-margins) | obsolete | Changes the margins and the indent of the selected paragraphs. -1 leaves one as it is. |
| [WR O SET PACK OPTIONS](manual/reference/obsolete-commands.md#wr-o-set-pack-options) | obsolete | Changes an option that areas made later take. |
| [WR O SET PREFERENCES](manual/reference/obsolete-commands.md#wr-o-set-preferences) | obsolete | Changes the view, the title page and the unit. -1 leaves one as it is. |
| [WR O SET STYLESHEET](manual/reference/obsolete-commands.md#wr-o-set-stylesheet) | obsolete | Changes a style sheet. |
| [WR O SET TABS](manual/reference/obsolete-commands.md#wr-o-set-tabs) | obsolete | Replaces, adds or deletes a tab stop of the selected paragraphs. New code uses `WR ADD TAB`, `WR SET TAB` and `WR DELETE TAB`. |
| [WR O STATISTICS](manual/reference/obsolete-commands.md#wr-o-statistics) | obsolete | Counts what is in the document. New code uses `WR Count`. |
| [WR O STRUCTURE ACCESS](manual/reference/obsolete-commands.md#wr-o-structure-access) | obsolete | Allows or refuses the panel that inserts fields and expressions. |
| [WR O TEXT ALIGNMENT](manual/reference/obsolete-commands.md#wr-o-text-alignment) | obsolete | Aligns the selected paragraphs. New code uses `WR SET TEXT PROPERTY` with `wr justification`. |
<!-- END compatibility -->
