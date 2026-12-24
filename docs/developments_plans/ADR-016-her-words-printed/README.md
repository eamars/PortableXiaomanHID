# ADR-016: Her words printed as they come, at one pace on every device

**Status: Built** (2026-12-24): approved by the owner ("Write and build it"); built and measured on both devices: [progress.md](progress.md).

## What we want

Her words appear as her engine writes them, letter by letter as if she says them, and never fall far behind it. The same on every device.

## The owner's direction (2026-12-24)

- The speed of what is shown, for all devices.
- Her agent stays as it is: how many requests a turn takes is not touched. What is refined is the printing against her engine's writing.
- The small unit prints as the Tab5 does: from the first words, and faster when more of them wait.

## What we know (measured the same day)

- **Printing is what takes the time.** On the unit four sentences were there after 1.9 s and printed 17 s later; one sentence took 5.8 s. It prints 7 characters of Chinese a second, however many wait.
- **The Tab5 prints faster when more wait:** the same four sentences in 6.5 s, one sentence in 2.1 s.
- **The unit starts only when her whole turn is over.** After her words she may still use a tool, which is another request or two.
- **The local engine sends her words in one piece** while her thinking is on: it holds them back until they are finished, about 0.4 s for four sentences. Without thinking it sends them word by word. So with it there is little to win by starting early; with an engine that sends them as they come there is.
- **Her thinking face stayed on** while her first words appeared on the Tab5: her own face came back only at the end of her turn.

## What we do

1. **One pace for every device** (`components/her/pace.c`), the Tab5's: 32 letters a second, a character of Chinese counting as three, faster the more of them wait, twice as fast for 150. Each device draws them its own way.
2. **The unit shows her words as they come.** Her bubble opens at the first ones and stays while more may come. When all that came are printed her mouth rests, and goes on with the next.
3. **Words taken back leave the bubble:** her engine did not keep them, or she lets it pass after all.
4. **Her own face comes with her first word,** not at the end of her turn, on both devices. Once she has spoken in a turn, the thinking face does not come back over her words.
5. **Her round trip times it** (`GET /rtt`): when the first and the last of her words came from her engine, and when the last was printed.

## How the devices show it works

- The same questions before and after, on both: the time from the last word her engine wrote to the last one printed. The unit's is the Tab5's.
- An engine that sends word by word: the first word on the unit's screen while the rest is still being written.
- Words taken back, and a turn that ends in silence after some words: the bubble closes.
- The Tab5's pace is what it was.
