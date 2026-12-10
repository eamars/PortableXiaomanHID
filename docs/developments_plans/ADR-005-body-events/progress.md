# ADR-005 progress

## Built (2026-12-11)

- **`body.c`:**
  - Picked up and put down come from the stability classifier (on a table, then moving, then on a table again). The pickup detector is gone: this chip never took it on.
  - Laid down flat and sat up come from gravity, held 1 s.
  - Face down and lifted come with her sleep.
  - Knocks and shakes, as before.
  - Carried and riding come from the activity classifier, asked for its states, held 10 s at the start and at the end.
  - Each event goes into one list (12 kept). Her service is told.
- **`her.c`:** an event puts one mark in her inbox. She waits 3 s, so events close together go in one turn, then takes them as one "[device] Something happened to the device you live on: at 01:31 you were picked up off the table; at 01:31 you were shaken." Events during a turn wait for the next one. Touches stay in her next message's note.
- **Harness core:** `stay_silent` ends her turn after that step. Its receipt goes with the next turn, as when a turn stops at its step limit. Her service shows nothing and writes "[she let it pass]" in the chat.
- **Her character:** "[device]" events are hers to answer or let pass, and so is any message.
- **Remote control:** `POST /event?what=` puts an event in as her body would, to test the turns without moving the unit. `POST /imu?id=` starts any SH-2 sensor, which is how the chip's sensors were found.
- **Fixed on the way:** `xh.py harness-setup` took where the chat ended after sending `/reload`, so it never saw the reload and waited out its 10 minutes.

## On the unit (2026-12-11, the local engine)

- A pickup and a shake one second apart reached her as one turn. She showed surprise and said her hair was getting messy.
- Asked "No need to answer this one, just let it pass.", she called `stay_silent`: no bubble, and the turn ended without another request.
- The next turn, an event ("put down"), ran on the transcript with the left-over receipt, 97% from the cache. She answered it.

## The hand checks (the owner, 2026-12-11)

The events from the sensors themselves:
- Pick it up and put it down. "Put down" comes only once the chip says it is on a table again, which takes it a few seconds of stillness.
- Lay it flat, then stand it up.
- Lay it face down, then lift it.
- Knock twice quickly.
- Walk around the room with it, then set it down.

The log shows each as a `Body: {"event":...}` line, and the chat shows her turn.

## Closed (2026-12-11)

The owner tried her on the unit: "I think she it good, actually, very good."
