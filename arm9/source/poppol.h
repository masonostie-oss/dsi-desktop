// SPDX-License-Identifier: MIT
//
// PopPol, stage 1: the rules-only helper. No model yet.
//
// PopPol reads a fact file (sd:/_nds/poppol/facts.txt, written with the
// built-in facts the first time) and answers typed questions by matching them
// against each entry's "ask:" lines. The fact file decides what is true: an
// answer is always an entry's own "say:" line, and an action is always an
// entry's own "do:" line, which the desktop asks about before doing.
//
// This file knows nothing about drawing; main.c shows the replies.

#ifndef POPPOL_H__
#define POPPOL_H__

#define PP_TEXT_MAX 320
#define PP_LINE_MAX 48
#define PP_NSUGGEST 3
#define PP_SURE_SCORE 720   // the rules answer at or above this score
#define PP_BRAIN_BELOW 850  // below this, the brain (if loaded) reads the question too

typedef enum {
    PP_SAY,       // just an answer: text
    PP_ACT,       // an action to confirm: text is the question, act/arg say what
    PP_UNSURE,    // not sure: text says so, suggest[] holds phrases to tap
} pp_kind_t;

typedef enum {
    PP_DO_NONE,
    PP_DO_OPEN,         // arg = window title, e.g. "NOTEBOOK"
    PP_DO_PLAY,         // game = index in the desktop's game list
    PP_DO_MUSIC_TOGGLE,
    PP_DO_MUSIC_NEXT,
    PP_DO_NEW_NOTE,
} pp_do_t;

typedef struct {
    pp_kind_t kind;
    char text[PP_TEXT_MAX];
    pp_do_t act;
    char arg[PP_LINE_MAX];
    int game;
    int nsuggest;
    char suggest[PP_NSUGGEST][PP_LINE_MAX];
    char id[24];        // the fact entry that matched best ("" if none)
    int score;          // how well it matched, 0-1000 (720+ = sure)
} pp_reply_t;

// What the desktop tells PopPol about itself.
typedef struct {
    int (*game_count)(void);
    const char *(*game_name)(int i);
    // Fills in {time} and {date}; returns 0 if it doesn't know the name.
    int (*var)(const char *name, char *out, int n);
} pp_host_t;

// Loads the fact file from dir (e.g. "sd:/_nds/poppol/"), writing the
// built-in one there first if it's missing. dir may be NULL (no SD card):
// the built-in facts are used. Returns the number of entries loaded.
int pp_init(const pp_host_t *host, const char *dir);

// Re-reads the game list for typo fixing (after Arcade refreshes).
void pp_refresh_names(void);

// Answers one typed question. An entry with several say: lines answers
// with one of them at random (stories, jokes).
void pp_ask(const char *question, pp_reply_t *out);

// Answers with a given entry (the brain picked it): its do: (to confirm)
// or a say: line, with slots filled from the question. Returns 0 if there's
// no such entry or it can't answer this question (e.g. no game named).
int pp_answer_id(const char *question, const char *id, pp_reply_t *out);

// Fixes typos in place against PopPol's word list (exported for tests).
void pp_fix_typos(char *words);

// Phrases to show as buttons before anything is asked.
extern const char *const pp_start_suggestions[PP_NSUGGEST];

// Where the facts came from, for the About text: "SD" or "BUILT-IN".
const char *pp_source(void);

#endif // POPPOL_H__
