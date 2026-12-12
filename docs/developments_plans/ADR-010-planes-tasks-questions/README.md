# ADR-010: Her face and the pages over it as two planes; one owner of the screen; tasks by how soon they must answer; questions she can ask

**Status: Built** (2026-12-12), closed by the owner after its checks (`progress.md`, "Closing checks"): a tap on a page answered on the panel within 21 ms every time over 5 minutes; the screen's longest stretch without reading a touch 39 ms on the pages and 83 ms on her face, over the 20 ms first written (see the closing checks); her questions asked, answered and timed out on the unit; power off during her turn with her files whole; the audit of what a user cannot set, its fixes for ADR-011. Approved by the owner with the four recommendations (one compositor; fixed priorities; a question as an event; she is told when someone opens her settings).

## What we want

What is on the screen over her face (her bubble, the power button's menu, her settings, and next a question she asks) is its own plane, drawn apart from her face, so more can happen on it without disturbing her: she asks something, and it is answered on the screen or from a browser. With more than one plane on the screen, no pixel is drawn that is not seen, and none is drawn twice.

The screen answers a finger at once, whatever her agent is doing. Her agent never waits on the screen, nor on a person: a question she asks has a time limit, and she goes on while it is open.

The design holds as planes, questions and tasks are added: each new one follows a rule, not a fix of its own.

## The owner's direction (2026-12-12)

- "review the software stack design, in particular the threads and priority. I don't want the ad-hoc fix, and I want the flexible design."
- "In the future, I want the screen overlay to be rendered separately from the character. This should allow the more interaction, including but not limited to: Ask a question from the agent; Answer the question from the screen, or from the web."
- "if multiple layers are rendered, I want a smart way of rendering the pixels, so pixels are not rendered twice."
- "consider what happen when the user is in the menu, while the agent is doing things."
- "for ask & answer, I don't want the agent to be blocked, so the architecture should allow a timeout for each question, and while the agent is waiting for answer, should we allow the agent to continue to run?"
- "consider the priority between the backend agent and the frontend UI. Should we implement fix, or dynamic priority so the CPU scheduling is accurate and be responsive?"

## What we know (2026-12-12)

### The tasks today (read from the code and from the unit: `GET /tasks`, new for this review)

| Task | What it does | Priority | Core | CPU share of both cores (8 s windows) |
|---|---|---|---|---|
| `taskLVGL` (esp_lvgl_port) | LVGL: input, timers (her face's clock and **her composing**), refresh, flush | 4 | 1 | 1% her face still; 13–14% her face busy |
| `swdraw` ×2 (LVGL draw units) | LVGL's drawing (her face's frame blitted, the pages) | 3 | any | 0–9% |
| `sensor_poller` (BNO08x) | the IMU over I2C | 8 | 1 | 3–4% |
| `body` | the IMU's reports into motion, sleep, turning, events; **calls into her face** | 4 | 1 | 0.3% |
| `power` | the PMIC: the button, readings, power off | 4 | any | 0% |
| `her` | her agent: the engine over HTTP, tools, her storage; **calls into her face** | 3 | 0 | under 1% a turn (19–36 ms); see the flash stall |
| `httpd` | the remote control; **some handlers call into the screen** | 5 | any | 0% |
| `wifi`, `tcpip`, `esp_timer`, `ipc0/1`, `sys_evt` | ESP-IDF's own | 18–24 | 0 / any | under 1% |

- **The CPU is mostly idle.** The busiest ordinary window (her face moving all the time) left 85% of core 0 and 58% of core 1 idle; the screen's task took 28% of its core. **The lag is not a shortage of CPU; it is how long the screen's task is kept from answering**, by three things:
  1. **Her composing runs inside the screen's task**, between its input reads: 17 ms a frame on average, 32 ms at worst; a refresh after it took up to 50–62 ms while she moved. A tap waits behind both.
  2. **Other tasks change the screen themselves.** Her agent, her body, the power button and the remote control take LVGL's lock and call her face's functions. Some of those compose her there and then, in the caller's task, with the lock held (her mood and her settling: `show_expression` → `layers_show`), so the screen's task waits on her agent's task. ADR-009's pause under the menu stops her clock only; these calls still compose her under the menu, unseen. That pause is the kind of fix this ADR replaces.
  3. **Writing flash stops the other core.** Once (her first turn after a restart, which wrote her memory file), her task and `ipc1` (priority 24, on the screen's core) were both busy for about 1.1 s while her harness counted 36 ms of its own work: the signature of ESP-IDF's flash driver holding the other core still while it erases (inferred, not traced). With 20 ms erase slices (`SPI_FLASH_YIELD_DURING_ERASE`) the screen gets a tick between them. Ten writes of her settings did not reproduce it: an erase comes only now and then. Flash auto-suspend, which lets the other core run, is off (`SPI_FLASH_AUTO_SUSPEND`); whether this unit's flash chip supports it is not yet known.
- **Equal priorities share the CPU in turns.** The screen (4) shares its priority with `body` and `power`; LVGL's draw units (3) share theirs with her agent. The remote control (5) is above the screen, so an upload or a screen capture runs before a tap.

### A pixel today

- Her face is composed (her layers, in order, with their alpha) into her frame in PSRAM, only where something changed. LVGL then blits that frame into its draw buffer wherever it redraws, draws the pages over it, and the flush copies the result into DMA buffers for the panel.
- Each of her pixels is composed once a change, which is the costly step. Under an opaque page LVGL skips drawing her (it starts each area from the topmost object covering it), but she is still composed there, and anywhere a page covers only part of an area she is blitted and then painted over.
- Her frame is also what makes a page's change over her cheap: redrawing her under it is a copy, not a compose.

### Her agent today

- One task, one turn at a time: a message, an event, or her quiet compaction, from her inbox. A turn on the local engine takes 1–2 s, her harness's own CPU 20–40 ms of it. A setting that changes her (her character, her engine, her agent off) reaches her inbox and is taken between turns.
- Her tools run inside her turn. A tool that waited for a person would hold her turn open, and nothing else could reach her until it ended.
- Restart and power off do not wait for her storage: one during a write can leave her transcript or memory half written.

## What we do

### 1. One owner of the screen: commands in, events out

The screen's task is the only code that touches the screen's state. Every other task (her agent, her body, the power button, the remote control) sends it a **command** through one queue: her expression, where she looks, what she says, a question, the menu, a page. It takes each command at its next tick, in order, and the command returns at once. Nothing outside it takes LVGL's lock any more, except the remote control's screen capture, which reads only.

What happens on the screen goes the other way, as **events**, through the feed her agent and any outside agent already read (ADR-008): a touch, a page opened, a question answered.

- **Why:** the screen's task never waits on another task; no caller composes her; a new feature is a new command, not a new lock.
- **Cost:** a call no longer reports at once what the screen did with it (her expression unknown, for instance); the command is checked before it is queued, and the answer, where one matters, comes back as an event.

### 2. Two planes, and nothing drawn that is not seen

- **Her face** is one plane: her clock (blinks, glances, springs, moments) runs every tick whether or not she is seen, so she is always in the right state, and her composing is drawn only where she is seen.
- **What is over her** is the other: her bubble, the menu, her pages, a question's card, each an LVGL object over her face, with its own state and owner.
- **Each plane says what it covers.** The plane over her keeps a short list of the rectangles it covers opaquely (a page: the whole screen; her bubble or a card: its inner rectangle; their rounded and soft edges are not in it). Her face composes each changed row only in the spans outside those rectangles, and asks LVGL to redraw only those spans. A change of hers wholly under a page composes nothing and redraws nothing. When a page closes, LVGL redraws what it covered and she is composed there then, once.
- **Where a plane is see-through** (its edges, a translucent card), she is composed once below it and it is blended once over her.
- **Her frame stays** as her plane's cache: a card fading in over her redraws her as a copy, not a compose. Dropping it (composing straight into LVGL's draw buffer) would save a copy of each pixel and the PSRAM it takes, but make every change over her a compose; measure before choosing it.
- ADR-009's pause under the menu goes: it is this rule's special case.

The other way, a plane drawn by its own task into its own buffer and merged at the flush, was considered and not chosen: a second buffer, a merge we would own, and the same pixel drawn twice wherever planes overlap.

### 3. No long stretch on the screen's task

*Changed with the owner (2026-12-12, from the measures in `progress.md`): her composing came down to 20 ms at most once flash stopped stalling the screen, and splitting it would save about 10 ms. A full-screen change was the long stretch, and its time went to drawing and sending taking turns, not to a busy core (both cores mostly idle). Step 5 became: the flush on its own task, so LVGL draws the next piece while the panel takes the last; a page change at most about 30 ms. The text below is the plan as first written.*

- Her composing is split between two workers, one pinned to each core (LVGL's draw units, or two of our own at their priority): a changed area is shared between them. The screen's task only decides what changed.
- A refresh is kept short enough that a tap is read within one panel frame (17 ms): a large change is drawn over several refreshes, not in one.
- **The measure:** the time from a touch to the panel showing its answer, logged by the unit (new: a probe on the touch read and the flush that follows it), and the screen's longest stretch without reading input.

### 4. Tasks by how soon they must answer: fixed priorities

Each task's priority is set by how soon it must answer, and nothing changes it at run time.

| Priority | Tasks | Core | Why |
|---|---|---|---|
| ESP-IDF's (18–24) | Wi-Fi, TCP/IP, timers, IPC | as ESP-IDF sets | Short, and the network's timing needs them |
| 8 | the IMU's poller | 1 | It must empty the IMU's buffer in time; short |
| 6 | **the screen** (LVGL) | 1 | A finger answered at once |
| 6 | LVGL's draw units (or her composing workers) | one on 0, one on 1 | They are the screen's hands: below it, the screen would wait on whatever runs above them |
| 5 | her body, the power button | any | Short, periodic; a press or a fall answered soon |
| 4 | the remote control | any | A person or an agent over the network, but never before a finger |
| 2 | **her agent** | 0 | Long stretches (her JSON, compaction); everything above may cut in |
| 1 | her storage's slow work (compaction's writes, see 6) | 0 | Whenever nothing else needs the CPU |

- **Why fixed, not dynamic:** the CPU is mostly idle, so the order in which tasks are taken, not their share, decides how soon the screen answers; fixed priorities give that order and are easy to reason about and to measure. Raising the screen on a touch, or lowering her agent while a page is open, would add states to get wrong and answer nothing fixed priorities do not. FreeRTOS has no fair scheduler to make shares "accurate", and none is needed while the CPU is idle. The one change at run time we keep is FreeRTOS's own priority inheritance on the few locks left.
- **When to look again:** if a measure shows a core busy more than half of the time, or the touch-to-panel time misses its mark while a lower task runs; then the answer is a shorter stretch in that task, or another core, before any dynamic priority.

### 5. When someone is in the menu while her agent works

- **Her agent goes on.** A turn in progress finishes; what she shows and says changes her state as usual, and is drawn when she is seen again; what she says waits for the menu to close and is shown then (and is in the chat already).
- **She is told**, as any event: "someone opened your settings", "... closed them". What she does with it is hers (ADR-008).
- **A setting that changes her** (her agent off, her character, her engine) is taken between turns, as today.
- **Restart, power off and an upload wait for her storage**: her storage keeps a count of writes in progress; each waits until it is idle, at most 2 s, then goes ahead. Her transcript and memory files are never left half written by a button.

### 6. Flash that does not stop the screen

- Check this unit's flash chip; if ESP-IDF's auto-suspend supports it, turn it on, and an erase no longer holds the screen's core.
- If not: her storage's large writes (compaction) run at the lowest priority, and an erase is measured by the touch-to-panel probe.

### 7. Questions she asks

*Added by the owner (2026-12-12), as in Cyberpunk 2077 and Fallout 4's dialogues: a question with answers to choose has her own choice among them, which stands if nobody answers in time, and its time shows as a bar counting down.*

- **A tool, `ask`:** her question, up to four answers to choose from (or none, for a typed answer), and how long it stays open (10 s to 10 minutes; 60 s if she says nothing). It returns at once, "asked: the answer comes as an event", and **her turn goes on**: she can say something, look, do other things, end her turn.
- **The answer is an event** in her feed, in words: "someone answered your question 'Tea or coffee?' on the screen: tea", or "no answer to 'Tea or coffee?' in 60 s", or "... (your settings were on the screen the whole time)". It wakes her as any event does (ADR-008). She can ask again, or not.
- **On the screen** a question is a card over her face, on the plane over her (section 2): her question and its answers as buttons; a question to type says where to answer it (`xiaoman-<n>.local/chat`). One card at a time; others wait in order. A card waits behind the menu or a page, and shows when it closes; its time counts from when she asked.
- **From the web and from another agent:** `GET /questions` lists the open ones; `POST /answer?id=` answers one; the chat page shows them with their buttons or a text box. The first answer wins; the card goes and the others are told it is answered.
- **A question is not a wait.** The other way, a tool that holds her turn until an answer or its time limit, keeps her from hearing anything else meanwhile (a touch, a message), and holds a request to her engine open. Asking and hearing back as an event is her model already: everything that happens to her is an event.

### Order

1. The probes: `/tasks` (done for this review), the touch-to-panel time, the screen's longest stretch.
2. One owner of the screen (section 1), with her face's calls as commands; the measures again.
3. Priorities and cores (section 4); the measures again.
4. The planes and what each covers (section 2); ADR-009's pause goes.
5. Her composing on the draw units (section 3).
6. Her storage's gate for restart and power off (section 5); the flash chip and auto-suspend (section 6).
7. Questions (section 7).

Each step ends on the unit with its measure.

Before the ADR closes (the owner's request, 2026-12-12): an audit of what is fixed in the code or on flash that a user should be able to set and cannot (her engine's address, for one, is in no settings page), with a proposed fix for each, brought to the owner.

## How the unit shows it works

- With her face busy and her agent talking, a tap on the screen is answered on the panel within 50 ms every time over a 5-minute run (the probe), and the screen's task never goes more than 20 ms without reading input.
- With a page open, her agent's changes to her face compose nothing and redraw nothing (`/stats`, the face's stats), and she is right, whole and moving the moment the page closes.
- A card over her face: she is composed only outside it, and once below its soft edges (her face's stats against the card's area).
- No task but the screen's takes LVGL's lock (a check at the lock), except the screen capture.
- She asks a question with a 30 s limit: answered on the screen, she hears the answer; answered in a browser, the card goes and she hears it; unanswered, she hears so at 30 s; asked while the menu is open, the card shows when it closes; during all of it she still answers a message.
- Power off pressed during her compaction: the unit waits for the write, then powers off; her files read back whole.

## Decisions for the owner (taken 2026-12-12: each as recommended)

- **One compositor or two.** Recommended: LVGL stays the only compositor, with each plane saying what it covers, so nothing is drawn unseen or twice. Its cost: her plane and the plane over her share one task's drawing, so section 3 is needed. The other way, each plane drawn by its own task and merged at the flush, draws overlapping pixels twice and is a merge we would own.
- **Fixed or dynamic priorities.** Recommended: fixed, by how soon a task must answer (section 4). Its cost: a task that runs long at a high priority starves those below; the measures catch it. Dynamic priorities answer nothing more while the CPU is mostly idle, and add states.
- **A question as an event or as a wait.** Recommended: an event: she asks, goes on, and hears the answer or its time running out. Its cost: she has to keep the thread herself (the event names her question). The other way, a tool that waits up to its limit, keeps her deaf to everything else meanwhile.
- **She is told when someone opens her settings.** Recommended: yes, as any event; what she does with it is hers. Its cost: one more event in her feed, and a turn of her engine each time if she answers it.
