#pragma once

// The screen has one owner, its own task (LVGL's): every other task asks it to do something by a command, which runs
// there at its next pass (within 10 ms), in the order sent. A command never waits on the task that sent it, and the
// sender does not wait for it (ADR-010). What the screen does comes back as events (events.h), not as answers.

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SCREEN_ARG_MAX 48   // a command's argument is copied: a pointer for anything larger (the command frees it)

typedef void (*screen_fn)(void *arg);

// Start running commands, once LVGL is up (from the start-up)
void screen_start(void);

// Run fn(arg) on the screen's task (arg copied, size bytes). On the screen's task itself it runs now. False if the
// queue is full (the sender drops what it asked)
bool screen_run(screen_fn fn, const void *arg, size_t size);

// The same, and wait until it has run (at most timeout_ms): for a sender that must know it is done, or what it found
// (arg is given back as the command left it). False if not run in time
bool screen_run_wait(screen_fn fn, void *arg, size_t size, uint32_t timeout_ms);

// Run the commands waiting, now: for the remote control standing in for the screen's clock (LVGL's lock held,
// screen_read_lock on), so what it was asked before moving the clock on happens at the time it was asked
void screen_run_waiting(void);

// Have the task watchdog watch the screen's task: stuck, it is a crash, with every task's stack kept and a restart, instead
// of a screen that stands still for good. After screen_start
void screen_watch(void);

// Not watched while the remote control stands in for the screen's clock (it may stop it for as long as it likes)
void screen_watch_pause(bool pause);

// Whether the calling task is the screen's
bool screen_is_mine(void);

// The remote control's tools that read the screen as it is (its picture) or stand in for its clock (a recording, the
// clock stopped) take LVGL's lock themselves: on while they hold it, so the check below passes them
void screen_read_lock(bool on);

// The tasks other than the screen's that took LVGL's lock since start (each named once, in the log too)
void screen_lock_takers(char *out, size_t size);
