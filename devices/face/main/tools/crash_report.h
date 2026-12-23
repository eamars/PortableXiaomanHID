#ifndef CRASH_REPORT_H
#define CRASH_REPORT_H

// Why the unit last stopped, read once at start: for a crash, the task, where it stopped and its backtrace from the
// core dump in flash, so a crash can be read over Wi-Fi, without a cable. Logged, and kept for /status
void crash_report_read(void);

// As JSON: {"crashed":false} or {"crashed":true,"task":"...","pc":"0x...","backtrace":"0x... 0x..."} (no dump:
// "task":null). Before crash_report_read: null
const char *crash_report_json(void);

#endif  // CRASH_REPORT_H
