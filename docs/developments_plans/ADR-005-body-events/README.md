# ADR-005: What happens to her body reaches her as it happens

**Status: Built** (2026-12-11): the owner tried her on the unit and closed it with "I think she it good, actually, very good" (progress.md). Approved by the owner on 2026-12-11 as drafted. Follows [ADR-004](../ADR-004-her-body/README.md), her body.

## What we want

When something happens to the device she lives on, such as being picked up, put down, laid flat or carried around, she hears of it then, and may answer it or let it pass. Not every reading of the sensor reaches her: only the changes a person would notice about their own body.

## The owner's direction (2026-12-11)

- "can you learn what kind of event that BNO085 can report, for example, moving from laying down to sitting up, so you can send an event to her. But I don't want all type of event to be transmitted."
- What the chip can report is learned from the OWMC firmware; how she lets things pass, from Xiaoman's Asuna project.
- "She don't need the adjustability. The harness will simply allow her to ignore events, messages etc. This should eliminate her from responding to every sensor event."

## What we know (2026-12-11)

- **What this BNO085 runs, tried on the unit** (`POST /imu?id=`, new). The hub answers "Sensor Config" for a sensor it takes on.
  - **Taken:**
    - tap (0x10);
    - shake (0x19);
    - the stability classifier (0x13: on a table, still, held steady, moving);
    - the stability detector (0x1C);
    - the step detector and counter (0x18, 0x11);
    - the activity classifier (0x1E: still, on foot, walking, running, in a vehicle, on a bicycle, tilting). It reports only when asked for its states: with them, its first report read "still", 79% sure, on the desk.
  - **No answer:** pickup (0x1B), flip, significant motion, sleep, tilt, pocket, circle. The datasheet's list of classifiers (BNO080/085 datasheet 2.4, in the OWMC's `references/`) matches: it names no pickup, flip, tilt, sleep, pocket or circle.
  - **So ADR-004's pickup reaction never fires.** Being picked up has to come from the stability classifier: from "on a table" to "moving".
- **What the device itself can tell** from gravity (ADR-004): lying flat with the screen up, lying face down, upright, and how far it leans; the turn of the screen.
- **How Xiaoman lets things pass** (Asuna):
  - Notices reach her as one-off lines, like messages (ADR-064). She may ignore any of them.
  - She can end a turn without a word (`stay_silent`, ADR-086 E3), and nothing is sent.
  - Her own settings (`set_policy`) are not needed here, by the owner's direction.
- **Today:**
  - Body events and touches wait for her owner's next message, as a line in her device note.
  - Every turn ends in words. Her character says "[device]" lines are to be followed and not talked about.

## What we do

1. **The events.** Each is a change a person would notice about their own body, judged by the chip where it has a detector, held for a moment so a wobble is not two events:
   - **picked up:** the classifier goes from on a table to moving. **put down:** it goes back to on a table.
   - **laid down** (flat, screen up), **sat up** (upright again), **laid face down** (her sleep, ADR-004) and **lifted** from it: gravity, held about a second.
   - **knocked** (single or double) and **shaken**: the chip's detectors, as now.
   - **carried**, while someone walks or runs with her, and **riding**, in a vehicle or on a bicycle: the activity classifier's most likely state, once it has held for about 10 s, and when it ends.
   - **Not events:** each step, each small change of stillness, the turn of the screen, her hair's motion.
2. **They reach her as a turn of their own.**
   - Her device note says what happened and when ("[device] 22:14: you were picked up off the table, then shaken."), with no message from anyone.
   - Events that come within a few seconds of each other go in one turn.
   - While she is in a turn, they wait for the next one.
   - Touches stay as they are, in her next message's note.
3. **She may let any turn pass.**
   - A new tool, `stay_silent`, ends her turn without words and without another request.
   - It works for an event and for a message alike.
   - Her character's line on "[device]" changes: events are hers to answer or let pass.
4. **Her face still reacts at once** (ADR-004): surprised at a knock or a pickup, dizzy at a shake, asleep face down, whatever she then says.
5. **Not built:** settings for which events reach her (the owner's direction); the turret's own moves, which come with step 3 of the plan.

**The cost:** each event turn is one request, its context mostly from the cache. The local engine charges nothing. On the Claude API, events grouped a few seconds at a time cost about a message's worth each.

## How the unit shows it works

- **Pick it up and put it down:** she hears of each in a turn of its own. She answers some and lets others pass, and the transcript shows `stay_silent` for those.
- **Lay it flat, then stand it up:** "laid down", then "sat up".
- **Walk around the room with it:** one "carried" when it starts and one when it ends, not one per step.
- **Knock twice quickly:** one turn, not two.
- **Ask her something she'd rather not answer:** she may use `stay_silent` for a message too.
