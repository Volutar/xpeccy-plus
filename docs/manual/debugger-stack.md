# STACK panel

```{index} STACK panel, Stack offset
```

![The STACK panel](images/dbg-stack.png)

Each line of the **STACK** panel is a word in memory, starting near the address SP holds.
The shaded line is the word at SP, labeled with its address. The lines above and below it
are labeled with their distance from SP: `-02:`, `+02:`, `+04:` and so on. The panel shows
as many lines as fit in its height. The address and the words are written the same way as
the Debugger's other addresses, and the distances use the same base: see
[Hex or decimal](debugger-code.md#hex-or-decimal).

The two arrows at the top scroll the lines by one word. The first line can be anywhere from
16 bytes before SP to 16 bytes after it. You set where the panel starts with
**Stack offset** on the **Debugger** page of **Options**. It is `-2` by default, so the word
just above SP is in view too.
