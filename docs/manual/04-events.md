# Events and menus

## React to the user

`WR ON EVENT` names a method for one [event](reference/codes.md#wr-events). It can refuse what the user did.

<!-- BEGIN sample sample_events -->
```4d
var $area : Integer
WR ON EVENT($area; wr on key; "sample_event")
```
<!-- END sample -->

The method:

<!-- BEGIN sample sample_event -->
```4d
// The method for the event wr on key: capitals become small letters.
#DECLARE($area : Integer; $shift : Integer; $alt : Integer; $ctrl : Integer; $event : Integer; $code : Integer) : Integer
If (($event=wr on key) & ($code>=65) & ($code<=90))
	WR INSERT TEXT($area; Lowercase(Char($code)))
	return 1  // the area does not type the key itself
End if
return 0
```
<!-- END sample -->

| Parameter | |
|:--|:--|
| `$1` | The area |
| `$2`, `$3`, `$4` | 1 when Shift, Alt or Option, Ctrl or Command is down |
| `$5` | The event |
| `$6` | More about it, see below |
| Result | 1 to stop what would happen, 0 to let it |

Declare the parameters and the result as Integer.

| Event | `$6` |
|:--|:--|
| `wr on key` | Unicode code point of the character |
| `wr on single click`, `wr on double click`, `wr on triple click` | 1 on a reference, otherwise 0 |
| `wr on right click` | 1 in a header or footer, 2 in the text, 3 on a picture |
| `wr on activate` | 1 when the area gets the keyboard, 0 when it loses it |
| `wr on printing` | The table number in a merge, otherwise 0. Stopping it leaves out that record |
| `wr on compute references` | 0 text, 1 header, 2 footer |
| `wr on timer` | Comes every `wr timer frequency` ticks, 3600 by default |
| `wr on ruler`, `wr on close`, `wr on drag`, `wr on drop` | |

An event of -1 sets the method for all of these at once. Area 0 sets it for areas made later.

Text from an input method, such as Japanese, does not cause `wr on key`. A method that filters what is typed must also use `wr on composition` or `wr on content change`.

### New events

From 100 on: `wr on selection change`, `wr on content change`, `wr on scroll`, `wr on zoom`, `wr on pinch`, `wr on tap`, `wr on long press`, `wr on link hover`, `wr on files dropped` and `wr on composition`. They tell you what happened; ask for each one by its number, since -1 does not include them.

In the method, `WR Get event info` gives an object with more: the place, the page, the pointer and what is under it.

## Change what a menu does

```4d
WR ON COMMAND(letter; "write_command")
WR LOCK COMMAND(letter; wr cmd open; 1)  // nobody opens files here
```

The method gets the area and the [command](reference/codes.md#wr-commands), and runs instead of what the menu, the button and the keys would do. Call `WR EXECUTE COMMAND` for the commands that you do not change.

```4d
// write_command
#DECLARE($area : Integer; $command : Integer)
If ($command=wr cmd save)
	SAVE RECORD([Letters])
Else
	WR EXECUTE COMMAND($area; $command)
End if
```

`WR EXECUTE COMMAND` runs any menu command from your own buttons, also one that is locked. It does not call the method again.

```4d
WR EXECUTE COMMAND(letter; wr cmd bold)
```

`WR GET COMMAND INFO` tells whether a command is on and can be used, to draw your own toolbar.
