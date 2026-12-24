#ifndef SPEED_H
#define SPEED_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// The processor's speed (ADR-012): 240 MHz while anything needs it, 80 MHz when nothing does: the screen dark, her
// agent between turns and no web connection open. Each reason holds full speed while it lasts; ESP-IDF's power
// management switches in microseconds. No light sleep

typedef enum { SPEED_SCREEN, SPEED_HER, SPEED_WEB, SPEED_REASONS } speed_reason_t;

// Power management set up, every reason holding full speed until it lets go (from the start-up, early)
void speed_start(void);

// One reason holds full speed (true) or lets go (false). Any task
void speed_hold(speed_reason_t reason, bool hold);

// Whether the processor may slow when nothing holds it (true, the default), or stays at full speed (false): to measure
// what the slow speed costs, on the same firmware. Not kept across a restart
void speed_slow(bool allowed);

// As JSON: which reasons hold now, and the seconds at full and low speed since start
void speed_describe(char *out, size_t size);

#ifdef __cplusplus
}
#endif

#endif  // SPEED_H
