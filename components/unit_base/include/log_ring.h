#ifndef LOG_RING_H
#define LOG_RING_H

#include <stddef.h>
#include <stdint.h>

// Every log line, kept in PSRAM for the remote control as well as written to the console

void log_ring_init(void);

// Copy the log from position `from` (a count of every byte ever logged) into buf. Sets *next to the position after
// the copy and *start to the oldest position still kept; a `from` older than that starts there
size_t log_ring_read(uint32_t from, char *buf, size_t size, uint32_t *next, uint32_t *start);

// The position after the last byte logged
uint32_t log_ring_end(void);

#endif  // LOG_RING_H
