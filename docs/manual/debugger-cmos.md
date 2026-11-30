# CMOS panel

```{index} CMOS panel, clock chip
```

```{index} see: RTC; clock chip
```

![The CMOS panel](images/dbg-cmos.png)

The **CMOS** panel shows the 256 bytes of the clock chip's memory, eight to a row. The
number at the start of a row is the address of its first byte. The panel is on a tab beside
**DUMP**, but only on a machine that has a clock chip:

- **ZX Evolution (BaseConf)** and **ZX Evolution (TSConf)**;
- **Pentagon 1024 SL**, **ZXM-Phoenix**, and the **Pentagon** with the Gluk clock fitted (see
  [The Gluk clock](options-machine.md#the-gluk-clock));
- **Profi v5**;
- any machine with the **SMUC** hard disk interface, such as the
  **Scorpion ZS 256 Turbo+**.

To change a byte, double-click it and type a new value in hex. Rest the mouse on a byte to
see its value in hex, decimal and binary, and the word read from it (see
[Typing a number](debugger-code.md#typing-a-number)).

The time and date in bytes 00 to 09 are not kept here. When the machine reads them, it
gets the time of your computer's clock, so the panel shows only what a program wrote
there. A BIOS keeps its settings in the clock chip in the bytes from 0E on.

Use it to see which settings a BIOS has stored, or to change one by hand.
