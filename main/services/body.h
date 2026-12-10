#ifndef BODY_H
#define BODY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Her body (ADR-004): the IMU (BNO085 on the second I2C bus) as her sense of being moved. Its motion swings her hair
// and face; the chip's own detectors tell a knock, a shake and being picked up, which her face reacts to and she hears
// of in her next message; laid face down and still, she sleeps with her screen dark; the screen turns with gravity.

// Start the IMU and her body's task. False when the IMU does not answer: her face goes on without it
bool body_start(void);

// What happens to her reaches her as it happens (ADR-005): picked up, put down, laid down flat, sat up, laid face
// down and lifted, knocked on, shaken, carried, riding. `fn` is called (from her body's task) at each event
void body_on_event(void (*fn)(void));

// An event as if her body had felt it ("picked up off the table"), to test her event turns without moving the unit
void body_test_event(const char *what);

// The events since the previous call, as her device's line ("[device] Something happened to ..."). False if none
bool body_take_events(char *out, size_t size);

// The screen turns with gravity (true, the default), or stays as the remote control set it. Kept across restarts
void body_auto_rotate(bool on);

// How the device is held and what has happened to it, in words, for her device tool
void body_describe(char *out, size_t size);

// For finding out what the IMU can do: start SH-2 sensor `id` with reports every interval_us (0: only read) and its
// sensor-specific word, and the newest report since the previous read. The hub logs "Sensor Config, <id>" when it
// takes a sensor on
bool body_probe(int id, uint32_t interval_us, uint32_t specific, char *out, size_t size);

// Her body's state, as a JSON object: gravity, the chip's stillness, asleep, auto-rotate, the counts so far
size_t body_status(char *buf, size_t size);

#endif  // BODY_H
