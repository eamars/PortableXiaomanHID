#ifndef QUESTIONS_H
#define QUESTIONS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Her questions (ADR-010): asked by her ask tool or by another agent over the network, shown on the screen as a card
// one at a time and in the chat page, answered by a tap, in a browser or over the network. The first answer wins.
// An answer, or the end of a question's time, is an event in her feed. A question is not a wait: asking returns at
// once. Any task may call these.

#define QUESTIONS_MAX 4          // open at once; one shows on the screen, the others wait in order
#define QUESTION_TEXT 200        // bytes of a question, with its end
#define QUESTION_ANSWER 48       // bytes of an answer to choose, with its end
#define QUESTION_ANSWERS 4

typedef struct {
    uint32_t id;
    char text[QUESTION_TEXT];
    char answers[QUESTION_ANSWERS][QUESTION_ANSWER];
    int n;                       // answers to choose from; 0: the answer is typed
    int preferred;               // her own choice among them, which stands if nobody answers in time; -1 if typed
    int seconds;                 // how long it stays open
    int64_t deadline_us;
    bool seen;                   // it has been on the screen
    // Told the answer's place in the list instead of her feed being told the answer; -1: nobody answered in time. On the
    // task that answers. Such a question is answered on the screen only, by somebody who is there
    void (*decided)(int answer);
} question_t;

void questions_start(void);

// What says whether a question fits where it is shown (the card on the screen, in either orientation): false, with
// why in err, refuses it when asked. Set by the screen's card; none, every question within the sizes above is taken
void questions_set_fit_check(bool (*fits)(const question_t *q, char *err, size_t err_size));

// Asks a question: its answers to choose from (none for a typed answer), the one she would pick herself (one of them,
// needed with answers: it stands if nobody answers in time) and how long it stays open (10 to 600 s; 0 for 60).
// Returns its id, or 0 with why in err
uint32_t questions_ask(const char *text, const char *const *answers, int n, const char *preferred, int seconds,
                       char *err, size_t err_size);

// The same for something only somebody at the screen may decide, such as a permission: no answer is hers, and none stands
// when the time runs out
uint32_t questions_ask_here(const char *text, const char *const *answers, int n, int seconds, void (*decided)(int answer),
                            char *err, size_t err_size);

// Answers one: with one of its answers (or anything, for a typed one); `where` says how, for her event ("on the
// screen" (QUESTIONS_HERE), "in a browser"). False, with why in err, if it is not open or the answer is not one of its own
extern const char QUESTIONS_HERE[];
bool questions_answer(uint32_t id, const char *answer, const char *where, char *err, size_t err_size);

// The first open question (the one the screen shows); false if none
bool questions_first(question_t *out);

// The screen shows that one now
void questions_seen(uint32_t id);

// Changes with every question asked, answered or ended
uint32_t questions_version(void);

// The open questions that can be answered from elsewhere, as JSON: [{"id":3,"question":"...","answers":["..."],"default":"...","seconds":60,
// "seconds_left":42}, ...] ("default" null for a typed answer)
size_t questions_json(char *out, size_t size);

#endif  // QUESTIONS_H
