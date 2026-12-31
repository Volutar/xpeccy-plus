# How netplay keeps machines together

```{index} Netplay; how it works, rollback, netplay; delay, netplay; resync
```

In a [netplay](netplay.md) session every computer runs the whole machine itself. Only the
players' presses travel between them, never the picture or the sound. This page explains
how the machines stay the same, frame by frame, when the presses take time to arrive.

## One machine on every computer

When a guest joins, the host sends its machine as it stands at the end of a frame: the
memory, the processor, the chips, the tapes and disks in it, and the settings that change
how it runs. The guest's machine becomes that machine. From there both run the same frames.

A machine is exact: given the same presses at the same moments, it always does the same
thing. The rest must be equal too, so the session has one time and one random seed, the
host's. The machine's clocks, such as a CMOS clock, read the host's time at the start of
the session plus the time the machine has run since.

## Presses as records

Each side collects its player's presses during a frame and closes them into a record at the
frame's end. The record goes to the others, and every machine applies it at that frame
end. A key pressed and let go within one frame still counts: the release goes into the next
frame's record.

A record that has not arrived yet is guessed: the other player is taken to hold what they
held before. That guess is usually right, since presses change rarely compared to 50 frames
a second. When the real record differs, the machine goes back to the last frame end it kept
(it keeps the last 64) and runs the frames since then again, with the right presses. This
takes a few milliseconds, so what you see is the other player's figure jumping a little.
A machine runs at most 8 frames on guesses; past that it waits.

A frame whose records are all in is final. Only final frames write to a tape or a disk; a
frame on a guess holds its writes until it is sure.

## The delay

Running frames again costs time. A slow computer may not manage it within a frame, and a
long link means many frames to run again. So each side puts its own presses a few frames
later than they were made: they reach the others in time, and fewer frames are run again.
That number is the **D** next to the netplay light.

Each side works it out by itself: how many frames it can run again within 80 % of a frame's
time, and how late its records reach each other player. The delay goes up at once when it
has to, and down one frame at a time after five seconds of being more than needed. It goes
down only on a frame with no press in it, so a press is never lost or moved.

The two sides also keep the same pace. The one that runs ahead slows down by up to half a
percent, too little to see or hear. Three frames ahead, it also waits a whole frame.

## Finding the machines apart

Every 50 frames each guest sums its machine and sends the sum to the host. The host
compares it with its own of the same frame. Different sums mean the machines went apart, for
example through something the records do not carry, or two builds that emulate the machine
in other ways. Then the host sends its machine to everyone again, and the session goes on
from it. The light's tooltip counts these as **Resyncs**; in a healthy session the number
stays at 0.

Which builds play together is decided by what they do, not by their version: each sends a number
for its netplay and a hash of the code that runs the machine. Another netplay is refused; other
machine code plays, with a warning on both sides. The guest also sends a hash of the list of
values that go into the machine's checksum. If the host's list is different, the checksums could
never match, so the host refuses the guest on this machine.

The host's machine also goes to everyone when the host changes it outside the game: opens a
file, resets it, changes the processor clock, sets a poke. While the host pauses, has the Debugger
open or loads a tape at full speed, the session holds: the host's machine runs alone, and
the guests wait for it to come over when that is done.

## More players, navigators and observers

Guests talk only to the host. The host passes each guest's records on to the others, so a
session of four still has one link per guest. Navigators and observers have no records of
their own: their machines run only final frames and never need to go back, so their
picture is always right and a little later than the players'. Each keeps three final frames
in hand and steers its clock, within 1 %, to keep them: a record that comes a little late
still finds a frame to show, and the picture goes on at the host's pace with no frame lost.

Pointers and marks go the same way, through the host, but apart from the records: they
are drawn over the picture and never reach the machine.

## The link

The server only introduces the computers: it lists the sessions and passes each side's
addresses to the other. The two then look for a direct path through both routers. When
there is none, the link goes through the server's relay.

Every packet is sealed. The two sides agree on keys by themselves, and with a password the
keys depend on it, so no one without the password can read or change what they send. The
details are under [Privacy](netplay.md#privacy).

A side that hears nothing from another for three seconds while it waits for its records
takes it as gone.

A side that sends nothing but is still connected is only busy (reading a big file, for
example). The others wait ten seconds for it instead of three.
