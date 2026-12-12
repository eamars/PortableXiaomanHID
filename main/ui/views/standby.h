#ifndef STANDBY_H
#define STANDBY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The screen's state (ADR-012): Awake, or Dark (the panel asleep, nothing drawn, her face's clock stopped). It is the
// screen's alone: Wi-Fi, the sensor, her agent, the web interface and touch go on in every state. Each change is an
// event in her feed (going dark a quiet one, which starts no turn) and a record of its timing (GET /standby). Any
// task may call these; the change happens on the screen's task

typedef enum { STANDBY_AWAKE, STANDBY_DARK } standby_state_t;

// After the face starts (from the start-up)
void standby_start(void);

// Her body: lying face down and still (true), or lifted again (false)
void standby_face_down(bool down);

standby_state_t standby_state(void);

// The state as JSON: state, why it is so, seconds in it, the last change's cause
void standby_describe(char *out, size_t size);

// On the screen's task: a refresh that drew something, started at start_us (for the first frame after lighting)
void standby_frame(int64_t start_us);

// The transitions from position `from`, one JSON object a line; *next is where the next read starts
size_t standby_read(uint32_t from, char *out, size_t size, uint32_t *next);

#endif  // STANDBY_H
