#ifndef BODY_H
#define BODY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Her body (ADR-004): the IMU (BNO085 on the second I2C bus) as her sense of being moved. Its motion swings her hair
// and face; the chip's own detectors tell a knock, a shake and being picked up, which go into her events in words
// (events.h; her face does not react by itself: ADR-008); laid face down and still, the screen goes dark; the screen
// turns with gravity. Picked up, put down, laid down flat, sat up, laid face down and lifted, knocked on, shaken,
// carried and riding are her events (ADR-005).

// Start the IMU and her body's task. False when the IMU does not answer: her face goes on without it
bool body_start(void);

// The screen turns with gravity (true, the default), or stays as the remote control set it. Kept across restarts
void body_auto_rotate(bool on);
bool body_auto_rotating(void);

// How the device is held and what has happened to it, in words, for her device tool
void body_describe(char *out, size_t size);

// For finding out what the IMU can do: start SH-2 sensor `id` with reports every interval_us (0: only read) and its
// sensor-specific word, and the newest report since the previous read. The hub logs "Sensor Config, <id>" when it
// takes a sensor on
bool body_probe(int id, uint32_t interval_us, uint32_t specific, char *out, size_t size);

// Her body's state, as a JSON object: gravity, the chip's stillness, asleep, auto-rotate, the counts so far
size_t body_status(char *buf, size_t size);

#endif  // BODY_H
