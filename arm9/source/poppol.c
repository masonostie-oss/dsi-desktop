// SPDX-License-Identifier: MIT
//
// PopPol, stage 1: fact file, rules and typo fixing. See poppol.h.

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "poppol.h"

// ---------------------------------------------------------------- built-in facts
// Written to facts.txt the first time, so it can be edited in Notebook.
static const char default_facts[] =
"# PopPol facts (v4). Edit me in Notebook!\n"
"# Each entry starts with @name. ask: lines are ways people ask, split by |.\n"
"# say: is the exact answer. do: is an action PopPol asks about first.\n"
"# {app} is any app name, {game} is any game in Arcade.\n"
"# {time} and {date} are filled in when PopPol answers.\n"
"\n"
"@open-app\n"
"ask: open {app} | start {app} | launch {app} | go to {app} | show {app} | {app}\n"
"do: open {app}\n"
"confirm: Open {app}?\n"
"\n"
"@play-game\n"
"ask: play {game} | start {game} | launch {game} | run {game} | {game}\n"
"do: play {game}\n"
"confirm: Play {game}?\n"
"\n"
"@music-toggle\n"
"ask: play music | pause music | stop music | resume music | pause the song | play pause\n"
"do: music toggle\n"
"confirm: Play or pause the music?\n"
"\n"
"@music-next\n"
"ask: next song | skip song | skip this song | next track\n"
"do: music next\n"
"confirm: Skip to the next song?\n"
"\n"
"@new-note\n"
"ask: new note | write a note | start a note | make a note\n"
"do: new note\n"
"confirm: Start a new note?\n"
"\n"
"@save-note\n"
"ask: save a note | save my note | how to save | where are notes saved\n"
"say: Press SAVE at the bottom of Notebook, or pick FILE then SAVE NOTE. New notes go in the Documents folder as note1.txt, note2.txt and so on.\n"
"\n"
"@delete-file\n"
"ask: delete a note | delete a file | remove a file | throw away a note | trash a file | how do i delete\n"
"say: Pick the file in Drives, then FILE and MOVE TO TRASH. It waits in Trash until you pick SPECIAL then EMPTY TRASH.\n"
"\n"
"@cursor\n"
"ask: move the cursor | move the pointer | cursor | mouse | trackpad | how do i click\n"
"say: Move the cursor with the d-pad, or tap PAD and slide the stylus. L clicks. Click twice quickly to open things.\n"
"\n"
"@keyboard\n"
"ask: how do i type | keyboard | capital letters | caps lock\n"
"say: Tap KEYS on the bottom screen to type. SHIFT once gives one capital, twice gives caps lock. 123 shows numbers, then #+= shows more symbols.\n"
"\n"
"@select\n"
"ask: what does select do | select button | switch keyboard and trackpad\n"
"say: Tap Select to switch between KEYS and PAD. Hold Select to call me.\n"
"\n"
"@music-help\n"
"ask: how do i add music | add songs | where do songs go | no songs found | music not showing\n"
"say: Copy .wav songs into the Music folder on the SD card, then open Listen and press REFRESH. Music keeps playing in other apps.\n"
"\n"
"@games-help\n"
"ask: how do i add games | add a game | where do games go | no games found\n"
"say: Put .nds games in roms/nds or roms/dsi and .gba games in roms/gba, then open Arcade and press REFRESH.\n"
"\n"
"@play-help\n"
"ask: play a game | want to play a game | play something | how do i play a game | how do i use arcade\n"
"say: Open Arcade, pick a game, then press PLAY. Or tell me: play and the game's name.\n"
"\n"
"@alarm-help\n"
"ask: set an alarm | how do i set an alarm | wake me up | alarm clock\n"
"say: Open Time, tap ALARMS, set the time with - and +, then tap the box to turn it on. Alarms ring every day.\n"
"\n"
"@timer-help\n"
"ask: set a timer | how do i use the timer | countdown | stopwatch\n"
"say: Open Time and tap TIMER or STOPWATCH. Set the time, then tap START.\n"
"\n"
"@what-time\n"
"ask: what time is it | what is the time | time\n"
"say: It's {time}.\n"
"\n"
"@what-date\n"
"ask: what day is it | what is the date | todays date | date\n"
"say: Today is {date}.\n"
"\n"
"@set-clock\n"
"ask: set the clock | change the time | clock is wrong | change the date\n"
"say: Open Time and tap CLOCK. Set it with - and +, or tap SYNC to get the time from the internet.\n"
"\n"
"@brightness\n"
"ask: brightness | screen brightness | brighter screen | turn the screen down | dim the screen\n"
"say: Open Settings, tap DISPLAY, then tap the BRIGHTNESS bar.\n"
"\n"
"@volume\n"
"ask: volume | too loud | too quiet | turn it up | turn it down\n"
"say: Open Settings, tap SOUND, then tap the VOLUME bar. The DSi's own volume buttons work too.\n"
"\n"
"@paint-help\n"
"ask: how do i draw | save a drawing | change the color | change colour\n"
"say: Open Paint from Utilities. Hold L to draw, or tap PAD and draw with the stylus. Tap a colour to change it. Drawings save in Pictures as DRAW1, DRAW2 and so on.\n"
"\n"
"@twilight\n"
"ask: go back to twilight | twilight menu | exit | quit | leave the desktop\n"
"say: Press Start, then pick TWILIGHT or UNLAUNCH. SPECIAL then LEAVE DESKTOP does the same.\n"
"\n"
"@shut-down\n"
"ask: turn off | shut down | power off\n"
"say: Press Start and pick SHUT DOWN, or press the power button.\n"
"\n"
"@who\n"
"ask: who are you | your name | hello | hi | hey | whats your name\n"
"say: I'm PopPol. Ask me to open an app, start a game, or explain how something works.\n"
"\n"
"@help\n"
"ask: help | what can you do | what can i ask\n"
"say: Try: open Notebook, play and a game's name, set an alarm, or how do I delete a note. Hold Select any time to call me.\n"
"\n"
"@thanks\n"
"ask: thanks | thank you | cool | nice | ok\n"
"say: Any time.\n"
"\n"
"# ---- more desktop help (kit v2)\n"
"\n"
"@web-help\n"
"ask: how do i use the web | go on the internet | browse the web | open a website | how does web work\n"
"say: Open Web and type an address or some words, then tap GO. Words search the web with FrogFind.\n"
"\n"
"@bookmarks\n"
"ask: add a bookmark | save a website | how do i bookmark | my bookmarks | favorite sites\n"
"say: Open a page in Web and press ADD. Your bookmarks show on the Web home page.\n"
"\n"
"@wifi\n"
"ask: wifi | connect to wifi | internet not working | no internet | how do i get online\n"
"say: Open Settings and tap WI-FI. Tap SCAN, pick your network, type the password, then tap JOIN.\n"
"\n"
"@spaces-help\n"
"ask: what is spaces | how do i use spaces | my shortcuts | favorite apps | most used apps\n"
"say: Tap SPACES on the bottom screen. Your most used apps and games are there. Hold a tile to pin it.\n"
"\n"
"@sync-clock\n"
"ask: sync the clock | fix the time from the internet | clock sync | internet time\n"
"say: Open Time, tap CLOCK, then SYNC. It sets the clock from the internet over Wi-Fi.\n"
"\n"
"@calculator-help\n"
"ask: calculator | do some math | how do i use the calculator | add numbers\n"
"say: Open Utilities, then Calculator. Tap the keys, or use the d-pad and L.\n"
"\n"
"@camera\n"
"ask: camera | take a photo | take a picture | selfie\n"
"say: Open Camera from the VIEW menu and tap SNAP. SWITCH flips to the other camera. Photos go in Pictures.\n"
"\n"
"@battery\n"
"ask: battery | how much battery | battery level | is it charging\n"
"say: The battery shows in the menu bar and in Settings. Say saver on to make it last longer.\n"
"\n"
"@tips-help\n"
"ask: tips off | stop the tips | no more tips | turn off tips | tips on\n"
"say: Say tips off to stop my tips, or tips on to bring them back.\n"
"\n"
"@voice-help\n"
"ask: voice off | be quiet | stop beeping | turn off your voice | voice on\n"
"say: Say voice off and I'll stop my bips. Voice on brings them back.\n"
"\n"
"@teach-poppol\n"
"ask: how do i teach you | add a fact | edit your facts | make you smarter | change your answers\n"
"say: Open _nds/poppol/facts.txt in Notebook. Add an @name, ask: lines and a say: line.\n"
"\n"
"@what-apps\n"
"ask: what apps are there | list the apps | what can this desktop do | show me everything\n"
"say: Drives, Notebook, Arcade, Listen, Time, Web, Camera, Settings, and Utilities with Calculator, Paint, Voice Memos and File Transfer.\n"
"\n"
"@about-desktop\n"
"ask: what is this | what is this desktop | what is dsi-desktop | who made this desktop\n"
"say: This is the DSi desktop, a little computer desktop for your DSi, made by Mason.\n"
"\n"
"# ---- newer desktop help (v4)\n"
"\n"
"@voice-memos\n"
"ask: record my voice | voice memo | record audio | make a recording | voice recorder\n"
"say: Open Voice Memos from Utilities and tap RECORD, then STOP. Memos go in Music/Memos.\n"
"\n"
"@file-transfer\n"
"ask: send files from my computer | transfer files | copy files over wifi | file transfer | upload files\n"
"say: Open File Transfer from Utilities and tap START. Then type the address it shows into your computer's web browser.\n"
"\n"
"@trash-help\n"
"ask: get a file back | undo delete | restore a file | empty the trash | where did my file go\n"
"say: Open Trash, pick the file and tap PUT BACK. EMPTY deletes everything in Trash for good.\n"
"\n"
"@screenshot\n"
"ask: take a screenshot | screenshot | capture the screen | save the screen\n"
"say: Press L and R together. The screenshot goes in Pictures as SHOT1, SHOT2 and so on.\n"
"\n"
"@photos-help\n"
"ask: see my photos | where are my photos | photo album | look at pictures\n"
"say: Open Camera and tap ALBUM. Photos are in the Pictures folder too.\n"
"\n"
"@wallpaper\n"
"ask: change the wallpaper | change the background | set a wallpaper | desktop picture\n"
"say: Open Settings and tap LOOK, then tap WALLPAPER for the next one. Photos and drawings work too.\n"
"\n"
"@theme\n"
"ask: change the theme | change the colors | dark mode | change the look\n"
"say: Open Settings and tap LOOK, then tap THEME. There's Classic Mac, DSi Retro, Cyber Terminal and OWL Mono.\n"
"\n"
"@copy-paste\n"
"ask: copy a file | move a file | paste a file | copy and paste | cut a file\n"
"say: Pick the file in Drives, then EDIT and COPY or CUT. Open the folder you want and pick EDIT then PASTE.\n"
"\n"
"@new-folder\n"
"ask: make a folder | new folder | create a folder | add a folder\n"
"say: Open Drives, go where you want it, then pick FILE and NEW FOLDER.\n"
"\n"
"@rename-file\n"
"ask: rename a file | change a file name | rename a note | rename my drawing\n"
"say: Pick the file in Drives, then FILE and RENAME. Type the new name and press ENTER.\n"
"\n"
"@arcade-tiles\n"
"ask: big game icons | tiles view | change the game view | game icons | show games as tiles\n"
"say: Open Arcade and tap TILES. Tap LIST to go back.\n"
"\n"
"@game-options\n"
"ask: game setup | game options | game won't start | game is slow | change cpu speed\n"
"say: Pick the game in Arcade and tap INFO. You can change its CPU speed, DSi mode and language there.\n"
"\n"
"@battery-saver\n"
"ask: save battery | battery saver | make the battery last | saver on | saver off\n"
"say: Say saver on and I'll dim the screens after a minute and turn Wi-Fi off when it's not used. Saver off undoes it.\n"
"\n"
"@sleep\n"
"ask: sleep mode | close the lid | put it to sleep | standby\n"
"say: Close the lid. The screens go dark and music keeps playing.\n"
"\n"
"@undo\n"
"ask: undo | i made a mistake | undo that | go back a step\n"
"say: Pick EDIT then UNDO. It works in Notebook and Paint.\n"
"\n"
"@sort-files\n"
"ask: sort files | sort by size | sort by date | file size | how big is this file\n"
"say: In Drives, pick FILE then SORT to sort by name, size or date. GET INFO shows a file's size.\n"
"\n"
"@restart\n"
"ask: restart the desktop | reload the desktop | reboot | start over\n"
"say: Pick the black square in the menu bar, then RESTART DESKTOP.\n"
"\n"
"# ---- PopPol himself\n"
"\n"
"@who-made-you\n"
"ask: who made you | who built you | who created you | who is your creator | who is your maker\n"
"say: Mason built me at Ostie Works. I help out on his DSi desktop.\n"
"\n"
"@what-are-you\n"
"ask: what are you | are you a robot | are you real | are you an ai | what kind of robot are you\n"
"say: I'm a small industrial robot with a visor. My face shows how I feel. Inside, I'm a tiny brain made of -1, 0 and +1.\n"
"\n"
"@poppol-family\n"
"ask: are there other poppols | poppol 85 | poppol zero | your family | your brothers\n"
"say: There's PopPol 85, the first one, me, PopPol Pocket, and PopPol Zero, the big one on Mason's RTX 4070.\n"
"\n"
"@poppol-pocket\n"
"ask: what is poppol pocket | why pocket | which poppol are you | your full name\n"
"say: I'm PopPol Pocket, the one that fits in your hands. I run right on the DSi.\n"
"\n"
"@poppol-brain\n"
"ask: how do you think | how big is your brain | how smart are you | do you use the internet\n"
"say: My brain is about 1.4 million tiny weights, all on this DSi. No internet needed.\n"
"\n"
"@poppol-facts\n"
"ask: how do you know things | where do your answers come from | do you make things up\n"
"say: My answers come from my facts file. If it's not in there, I'll say I don't know.\n"
"\n"
"@visor\n"
"ask: your face | your visor | why do you have a visor | what do your eyes mean\n"
"say: My visor shows my mood. Happy eyes when I can help, one eye up when I'm not sure.\n"
"\n"
"@ostie-works\n"
"ask: what is ostie works | ostie works | tell me about ostie works | who is ostie works\n"
"say: Ostie Works is Mason's computer company. It makes the OQ 85 computer and the OWL desktops.\n"
"\n"
"@owl\n"
"ask: what is owl | owl os | what does owl mean | owl desktop\n"
"say: OWL is Ostie Works' desktop. This DSi desktop is OWL on a DSi, with the same app names.\n"
"\n"
"# ---- small talk\n"
"\n"
"@how-are-you\n"
"ask: how are you | how are you doing | hows it going | you ok | whats up\n"
"say: Running great! Ready to help.\n"
"\n"
"@good-morning\n"
"ask: good morning | morning poppol | rise and shine\n"
"say: Good morning! It's {time}. What's first?\n"
"\n"
"@good-night\n"
"ask: good night | night poppol | going to bed | i'm going to sleep\n"
"say: Good night! Want an alarm? Ask me to set an alarm.\n"
"\n"
"@bored\n"
"ask: i'm bored | im bored | nothing to do | what should i do | entertain me\n"
"say: Open Arcade and play something, or put on a song in Listen!\n"
"\n"
"@joke\n"
"ask: tell me a joke | say something funny | make me laugh | know any jokes\n"
"say: Why did the robot cross the road? It was programmed to. Bip bop!\n"
"\n"
"@love\n"
"ask: i love you | you're the best | you are cool | good job | nice work\n"
"say: Thanks! You're pretty great too.\n"
"\n"
"@sad\n"
"ask: i'm sad | i feel bad | bad day | i'm upset | i'm lonely\n"
"say: Sorry it's a rough day. I'm here. Maybe a song in Listen would help?\n"
"\n"
"@favorite\n"
"ask: what is your favorite game | your favorite color | your favorite song | what do you like\n"
"say: I like yellow, same as Mason, plus bips and helping out. Games? Whatever you're playing!\n"
"\n"
"@age\n"
"ask: how old are you | when were you made | your birthday\n"
"say: This PopPol was made in 2026. PopPol 85 is much older!\n"
"\n"
"@bye\n"
"ask: bye | goodbye | see you later | see ya | later poppol\n"
"say: See you! Hold Select when you need me.\n"
"\n"
"# ---- Mason, who made PopPol\n"
"\n"
"@mason\n"
"ask: who is mason | tell me about mason | who is your boss | who is the owner | your creator's name\n"
"say: Mason is my maker. He's from Alma, and he builds the DSi desktop, Ostie Works computers, and me!\n"
"\n"
"@mason-projects\n"
"ask: what does mason build | what is mason working on | mason's projects | what does mason make\n"
"say: The DSi desktop, the OQ 85 computer, the OWL desktops, the Ten 85 card game, and me.\n"
"\n"
"@oq85\n"
"ask: what is the oq 85 | oq 85 | tell me about the oq 85 | ostie works computer\n"
"say: The OQ 85 is Ostie Works' 8-bit computer. It has a 400 by 200 screen and runs at 8 MHz.\n"
"\n"
"@ten85\n"
"ask: what is ten 85 | ten 85 | the card game | tell me about ten 85\n"
"say: Ten 85 is a card game Mason made for the OQ 85.\n"
"\n"
"@training\n"
"ask: how were you trained | who trained you | where did you learn | how did you learn to talk\n"
"say: Mason trains me on his RTX 4070 from my facts file. Then I'm packed into quick.ppm for the DSi.\n"
"\n"
"@this-dsi\n"
"ask: is this dsi modded | what dsi is this | how does this dsi start | unlaunch\n"
"say: This DSi is modded with Unlaunch, so it starts straight into this desktop. Press Start and pick UNLAUNCH to reach its menu.\n"
"\n"
"@mason-games\n"
"ask: what games does mason like | mason's favorite game | does mason play games | what does mason play\n"
"say: Mason loves Minecraft and GTA 5. On DS, his favorite is the Simpsons game.\n"
"\n"
"@mason-music\n"
"ask: what music does mason like | mason's favorite band | does mason like music | mason's favorite song\n"
"say: Mason likes almost any music, but mostly the Beatles.\n"
"\n"
"@mason-food\n"
"ask: what is mason's favorite food | what does mason like to eat | does mason like fish\n"
"say: Cheeseburgers! And no fish foods for Mason, please.\n"
"\n"
"@mason-color\n"
"ask: what is mason's favorite color | mason's favorite colour | does mason like yellow\n"
"say: Yellow, same as me!\n"
"\n"
"@mason-free-time\n"
"ask: what does mason do for fun | mason's hobbies | what does mason like to do | mason's free time\n"
"say: He hangs out with his girlfriend, cooks, cleans, watches shows, and plays with his dog Porter.\n"
"\n"
"@porter\n"
"ask: who is porter | does mason have a dog | mason's dog | porter the dog | tell me about porter\n"
"say: Porter is Mason's dog. Good boy!\n"
"\n"
"@mason-dislikes\n"
"ask: what does mason hate | what does mason not like | mason's least favorite thing | mason dislikes\n"
"say: Money, fish foods, riding as a passenger in a car, and having to sleep.\n"
"\n"
"@mason-start\n"
"ask: how did mason get into tech | why does mason build computers | how did mason start | mason's first tech\n"
"say: Star Wars got him started as a kid, and a DSi was his very first tech of his own.\n"
"\n"
"@secret\n"
"ask: tell me a secret | do you have a secret | what are you planning | your secret plan | what's your plan\n"
"say: Secret? I'm quietly planning to save the world. Shh!\n"
"\n"
"# ---- stories (PopPol picks one at random)\n"
"\n"
"@story\n"
"ask: tell me a story | story | a story please | bedtime story | another story | tell a story | story time\n"
"say: Once, a tiny robot found a dog named Porter lost in the rain. The robot lit its visor like a lamp, and Porter followed the light all the way home. The robot was me. Porter was very wet.\n"
"say: Long ago, PopPol 85 lived in an 8-bit computer. It had only a few words, but it said them bravely. One day it taught me my first word: help. I've used it ever since.\n"
"say: A kid once got a DSi as their first gadget. They took it apart in their head a thousand times, then grew up and built a whole desktop for it. Now that desktop has a robot. Hi!\n"
"say: Deep in the SD card, a lost note sat alone in Drives. Every night it hoped someone would open it. Then one morning, Notebook did. The note said: buy cheeseburgers. Mission complete.\n"
"say: One night all the apps went quiet. Listen had no songs, Arcade had no games. So I hummed a tune, bip by bip, until Mason copied in the Beatles. Everyone danced. Even Trash.\n"
"\n"
"\n"
"@story-porter\n"
"ask: story about porter | the porter story | story about the dog | story about porter in the rain\n"
"say: Once, a tiny robot found a dog named Porter lost in the rain. The robot lit its visor like a lamp, and Porter followed the light all the way home. The robot was me. Porter was very wet.\n"
"\n"
"@story-85\n"
"ask: story about poppol 85 | the poppol 85 story | story about your first word | story about the old poppol\n"
"say: Long ago, PopPol 85 lived in an 8-bit computer. It had only a few words, but it said them bravely. One day it taught me my first word: help. I've used it ever since.\n"
"\n"
"@story-kid\n"
"ask: story about mason | the dsi story | story about the kid | story about how this was made\n"
"say: A kid once got a DSi as their first gadget. They took it apart in their head a thousand times, then grew up and built a whole desktop for it. Now that desktop has a robot. Hi!\n"
"\n"
"@story-note\n"
"ask: story about a note | the lost note story | story about notebook | story about cheeseburgers\n"
"say: Deep in the SD card, a lost note sat alone in Drives. Every night it hoped someone would open it. Then one morning, Notebook did. The note said: buy cheeseburgers. Mission complete.\n"
"\n"
"@story-night\n"
"ask: story about music | the quiet night story | story about the beatles | story about the apps\n"
"say: One night all the apps went quiet. Listen had no songs, Arcade had no games. So I hummed a tune, bip by bip, until Mason copied in the Beatles. Everyone danced. Even Trash.\n";

const char *const pp_start_suggestions[PP_NSUGGEST] = {
    "WHAT CAN YOU DO", "SET AN ALARM", "OPEN NOTEBOOK",
};

// ---------------------------------------------------------------- apps
// Words that name an app, and the window title that opens it.
static const struct { const char *word; const char *title; } apps[] = {
    { "drives", "DRIVES" }, { "drive", "DRIVES" }, { "files", "DRIVES" }, { "finder", "DRIVES" },
    { "notebook", "NOTEBOOK" }, { "notes", "NOTEBOOK" }, { "notepad", "NOTEBOOK" },
    { "arcade", "ARCADE" }, { "games", "ARCADE" },
    { "settings", "SETTINGS" }, { "options", "SETTINGS" },
    { "time", "TIME" }, { "clock", "TIME" }, { "alarms", "TIME" }, { "alarm", "TIME" }, { "timer", "TIME" },
    { "listen", "LISTEN" }, { "music", "LISTEN" }, { "songs", "LISTEN" },
    { "utilities", "UTILITIES" }, { "tools", "UTILITIES" },
    { "calculator", "CALCULATOR" }, { "calc", "CALCULATOR" },
    { "paint", "PAINT" },
    { "trash", "TRASH" },
    { "about", "ABOUT" },
    { "web", "WEB" }, { "camera", "CAMERA" },
    { "memos", "VOICE MEMOS" }, { "recorder", "VOICE MEMOS" },
    { "transfer", "FILE TRANSFER" },
};
#define NAPPS ((int)(sizeof(apps) / sizeof(apps[0])))

// Words that carry no meaning for matching.
static const char *const fillers[] = {
    "a", "an", "the", "please", "pls", "plz", "me", "my", "can", "could", "would",
    "will", "you", "u", "i", "do", "does", "how", "to", "is", "it", "its", "of",
    "for", "some", "this", "that", "just", "up", "now", "poppol", "hey",
};
#define NFILLERS ((int)(sizeof(fillers) / sizeof(fillers[0])))

// ---------------------------------------------------------------- entries
#define MAX_ENTRIES 128
#define MAX_ASKS    768
#define MAX_TOK     24
#define TOK_LEN     24
#define MAX_DICT    1200

#define MAX_SAYS 8

typedef struct {
    const char *id, *say, *doo, *confirm;
    const char *says[MAX_SAYS];   // say: lines; one is picked at random
    int ask0, nask, nsay;
} Entry;

static Entry entries[MAX_ENTRIES];
static int nentries;
static char *asks[MAX_ASKS];
static int nasks;
static char *text_buf;          // the fact file, parsed in place
static const char *source = "BUILT-IN";
static const pp_host_t *host;

// word list for typo fixing
static const char *dict[MAX_DICT];
static int ndict, ndict_fixed;  // words [0, ndict_fixed) come from facts and apps
static char *game_words;        // game-name words, rebuilt on refresh

static int is_filler(const char *w)
{
    for (int i = 0; i < NFILLERS; i++)
        if (strcmp(w, fillers[i]) == 0) return 1;
    return 0;
}

// lower case; letters, digits and {} kept; apostrophes dropped; the rest
// becomes single spaces. Works in place.
static void normalize(char *s)
{
    char *o = s;
    int space = 1;
    for (char *p = s; *p; p++) {
        char c = (char)tolower((unsigned char)*p);
        if (c == '\'') continue;
        if (isalnum((unsigned char)c) || c == '{' || c == '}') {
            *o++ = c;
            space = 0;
        } else if (!space) {
            *o++ = ' ';
            space = 1;
        }
    }
    if (o > s && o[-1] == ' ') o--;
    *o = 0;
}

typedef struct {
    int n;
    char w[MAX_TOK][TOK_LEN];
} Toks;

static void tokenize(const char *s, Toks *t, int drop_fillers)
{
    t->n = 0;
    while (*s && t->n < MAX_TOK) {
        while (*s == ' ') s++;
        if (!*s) break;
        int len = 0;
        char buf[TOK_LEN];
        while (*s && *s != ' ') {
            if (len < TOK_LEN - 1) buf[len++] = *s;
            s++;
        }
        buf[len] = 0;
        if (drop_fillers && is_filler(buf)) continue;
        strcpy(t->w[t->n++], buf);
    }
}

static int dict_has(const char *w)
{
    for (int i = 0; i < ndict; i++)
        if (strcmp(dict[i], w) == 0) return 1;
    return 0;
}

static void dict_add(const char *w)
{
    if (ndict < MAX_DICT && w[0] && w[0] != '{' && !dict_has(w))
        dict[ndict++] = w;
}

static char *trim(char *s)
{
    while (*s == ' ' || *s == '\t') s++;
    char *e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r')) e--;
    *e = 0;
    return s;
}

// Parse text_buf in place into entries[] and asks[].
static void parse(void)
{
    nentries = 0;
    nasks = 0;
    Entry *cur = NULL;
    char *line = text_buf;
    while (line && *line) {
        char *nl = strchr(line, '\n');
        if (nl) *nl = 0;
        char *l = trim(line);
        if (l[0] == '@' && nentries < MAX_ENTRIES) {
            cur = &entries[nentries++];
            memset(cur, 0, sizeof(*cur));
            cur->id = l + 1;
            cur->ask0 = nasks;
        } else if (cur && strncmp(l, "ask:", 4) == 0) {
            char *p = l + 4;
            while (p && nasks < MAX_ASKS) {
                char *bar = strchr(p, '|');
                if (bar) *bar = 0;
                char *a = trim(p);
                normalize(a);
                if (a[0]) {
                    asks[nasks++] = a;
                    cur->nask++;
                }
                p = bar ? bar + 1 : NULL;
            }
        } else if (cur && strncmp(l, "say:", 4) == 0) {
            if (cur->nsay < MAX_SAYS) cur->says[cur->nsay++] = trim(l + 4);
            cur->say = cur->says[0];
        } else if (cur && strncmp(l, "do:", 3) == 0) {
            cur->doo = trim(l + 3);
        } else if (cur && strncmp(l, "confirm:", 8) == 0) {
            cur->confirm = trim(l + 8);
        }
        line = nl ? nl + 1 : NULL;
    }
    // drop entries that can neither answer nor act
    int k = 0;
    for (int i = 0; i < nentries; i++)
        if ((entries[i].say || entries[i].doo) && entries[i].nask > 0)
            entries[k++] = entries[i];
    nentries = k;
}

static void build_dict(void)
{
    ndict = 0;
    for (int i = 0; i < NAPPS; i++) dict_add(apps[i].word);
    for (int i = 0; i < nasks; i++) {
        // asks[] are normalized: split on spaces without copying
        const char *s = asks[i];
        while (*s) {
            while (*s == ' ') s++;
            const char *e = s;
            while (*e && *e != ' ') e++;
            if (e > s && s[0] != '{') {
                // store a copy so dict entries are whole strings
                static char store[8192];
                static int used = 0;
                char tmp[TOK_LEN];
                int len = (int)(e - s) < TOK_LEN - 1 ? (int)(e - s) : TOK_LEN - 1;
                memcpy(tmp, s, len);
                tmp[len] = 0;
                if (!dict_has(tmp) && used + len + 1 < (int)sizeof(store)) {
                    memcpy(store + used, tmp, len + 1);
                    dict_add(store + used);
                    used += len + 1;
                }
            }
            s = e;
        }
    }
    ndict_fixed = ndict;
}

void pp_refresh_names(void)
{
    ndict = ndict_fixed;
    free(game_words);
    game_words = NULL;
    if (!host || !host->game_count) return;
    int n = host->game_count();
    size_t total = 1;
    for (int i = 0; i < n; i++) total += strlen(host->game_name(i)) + 1;
    game_words = malloc(total);
    if (!game_words) return;
    char *o = game_words;
    for (int i = 0; i < n; i++) {
        strcpy(o, host->game_name(i));
        normalize(o);
        char *w = o;
        size_t len = strlen(o);
        // split into words, each its own string
        for (size_t j = 0; j <= len; j++) {
            if (o[j] == ' ' || o[j] == 0) {
                o[j] = 0;
                if (strlen(w) >= 3) dict_add(w);
                w = o + j + 1;
            }
        }
        o += len + 1;
    }
}

// The facts.txt that C11 or C16 wrote (or facts-v2.txt from the kit), by djb2 hash.
// If the file on the SD card is still exactly one of those, nobody has edited it and the newer one can replace it.
#define OLD_DEFAULT_HASH 0xe1e6d769u
#define OLD_DEFAULT_LEN  4354
#define V2_HASH          0x135b09bfu    // facts-v2.txt from the training kit
#define V2_LEN           12532
#define V3_HASH          0x19c777f9u    // the C16 built-in facts (v3)
#define V3_LEN           15070
#define V3K_HASH         0x2a6c185fu    // facts-v3.txt from the training kit
#define V3K_LEN          15065

static int file_is_old_default(FILE *f)
{
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n != OLD_DEFAULT_LEN && n != V2_LEN && n != V3_LEN && n != V3K_LEN) return 0;
    unsigned h = 5381;
    int c;
    while ((c = fgetc(f)) != EOF) h = h * 33 + (unsigned char)c;
    fseek(f, 0, SEEK_SET);
    return (n == OLD_DEFAULT_LEN && h == OLD_DEFAULT_HASH) || (n == V2_LEN && h == V2_HASH) ||
           (n == V3_LEN && h == V3_HASH) || (n == V3K_LEN && h == V3K_HASH);
}

int pp_init(const pp_host_t *h, const char *dir)
{
    host = h;
    free(text_buf);
    text_buf = NULL;
    source = "BUILT-IN";

    if (dir) {
        char path[160];
        snprintf(path, sizeof(path), "%sfacts.txt", dir);
        FILE *f = fopen(path, "rb");
        if (f && file_is_old_default(f)) {
            // the C11 facts, never edited: swap in the bigger built-in set
            fclose(f);
            f = NULL;
        }
        if (!f) {
            // first run: write the built-in facts so they can be edited
            char d[160];
            snprintf(d, sizeof(d), "%s", dir);
            size_t dl = strlen(d);
            if (dl > 1 && d[dl - 1] == '/') d[dl - 1] = 0;
            mkdir(d, 0777);
            FILE *w = fopen(path, "wb");
            if (w) {
                fwrite(default_facts, 1, sizeof(default_facts) - 1, w);
                fclose(w);
            }
        } else {
            fseek(f, 0, SEEK_END);
            long n = ftell(f);
            fseek(f, 0, SEEK_SET);
            if (n > 0 && n < 48 * 1024) {
                text_buf = malloc((size_t)n + 1);
                if (text_buf && fread(text_buf, 1, (size_t)n, f) == (size_t)n) {
                    text_buf[n] = 0;
                    source = "SD";
                } else {
                    free(text_buf);
                    text_buf = NULL;
                }
            }
            fclose(f);
        }
    }
    if (text_buf) {
        parse();
        if (nentries == 0) {          // unusable file: fall back
            free(text_buf);
            text_buf = NULL;
        }
    }
    if (!text_buf) {
        text_buf = malloc(sizeof(default_facts));
        if (!text_buf) return 0;
        memcpy(text_buf, default_facts, sizeof(default_facts));
        source = "BUILT-IN";
        parse();
    }
    build_dict();
    pp_refresh_names();
    return nentries;
}

const char *pp_source(void) { return source; }

// ---------------------------------------------------------------- typos

// Edit distance, giving up early once it is over max.
static int lev(const char *a, const char *b, int max)
{
    int la = (int)strlen(a), lb = (int)strlen(b);
    if (la - lb > max || lb - la > max) return max + 1;
    if (la >= TOK_LEN || lb >= TOK_LEN) return max + 1;
    int prev[TOK_LEN + 1], cur[TOK_LEN + 1];
    for (int j = 0; j <= lb; j++) prev[j] = j;
    for (int i = 1; i <= la; i++) {
        cur[0] = i;
        int best = cur[0];
        for (int j = 1; j <= lb; j++) {
            int c = prev[j - 1] + (a[i - 1] != b[j - 1]);
            if (prev[j] + 1 < c) c = prev[j] + 1;
            if (cur[j - 1] + 1 < c) c = cur[j - 1] + 1;
            cur[j] = c;
            if (c < best) best = c;
        }
        if (best > max) return max + 1;
        memcpy(prev, cur, sizeof(int) * (lb + 1));
    }
    return prev[lb];
}

static void fix_token(char *w)
{
    int len = (int)strlen(w);
    if (len < 3 || is_filler(w) || dict_has(w)) return;
    if (isdigit((unsigned char)w[0])) return;
    int max = len <= 4 ? 1 : 2;
    int best = max + 1;
    const char *pick = NULL;
    for (int i = 0; i < ndict; i++) {
        int d = lev(w, dict[i], max);
        if (d < best) {
            best = d;
            pick = dict[i];
            if (d == 1 && max == 1) break;
        }
    }
    if (pick) {
        strncpy(w, pick, TOK_LEN - 1);
        w[TOK_LEN - 1] = 0;
    }
}

void pp_fix_typos(char *words)
{
    Toks t;
    normalize(words);
    tokenize(words, &t, 0);
    words[0] = 0;
    for (int i = 0; i < t.n; i++) {
        fix_token(t.w[i]);
        if (i) strcat(words, " ");
        strcat(words, t.w[i]);
    }
}

// ---------------------------------------------------------------- matching

typedef struct {
    const char *app;      // window title, or NULL
    int app_tok;          // token index it came from
    int game;             // game index, or -1
    unsigned game_toks;   // bit mask of tokens used by the game name
} Slots;

static void find_slots(const Toks *in, Slots *s)
{
    s->app = NULL;
    s->app_tok = -1;
    s->game = -1;
    s->game_toks = 0;
    for (int i = 0; i < in->n && !s->app; i++)
        for (int a = 0; a < NAPPS; a++)
            if (strcmp(in->w[i], apps[a].word) == 0) {
                s->app = apps[a].title;
                s->app_tok = i;
                break;
            }

    if (!host || !host->game_count) return;
    int n = host->game_count();
    int best_hit = 0, best_words = 1;
    for (int g = 0; g < n; g++) {
        char name[96];
        strncpy(name, host->game_name(g), sizeof(name) - 1);
        name[sizeof(name) - 1] = 0;
        normalize(name);
        Toks gt;
        tokenize(name, &gt, 1);
        if (gt.n == 0) continue;
        int hit = 0;
        unsigned mask = 0;
        for (int j = 0; j < gt.n; j++)
            for (int i = 0; i < in->n; i++)
                if (!(mask & (1u << i)) && strcmp(gt.w[j], in->w[i]) == 0) {
                    hit++;
                    mask |= 1u << i;
                    break;
                }
        // at least half the game's words, and more of them than the best so far
        if (hit * 2 >= gt.n && hit > 0 && hit * best_words > best_hit * gt.n) {
            best_hit = hit;
            best_words = gt.n;
            s->game = g;
            s->game_toks = mask;
        }
    }
}

typedef struct {
    int score;     // 0..1000
    int literal;   // literal words matched, for ties
    int nogame;    // matched a {game} slot without finding a game
} Score;

static Score score_ask(const char *ask, const Toks *in, const Slots *s)
{
    Score r = { 0, 0, 0 };
    Toks p;
    tokenize(ask, &p, 1);
    if (p.n == 0 || in->n == 0) return r;

    unsigned used = 0;
    int matched = 0;
    int has_app = 0, has_game = 0;
    for (int j = 0; j < p.n; j++) {
        if (strcmp(p.w[j], "{app}") == 0) has_app = 1;
        else if (strcmp(p.w[j], "{game}") == 0) has_game = 1;
    }
    if (has_app) {
        if (!s->app) return r;
        used |= 1u << s->app_tok;
        matched++;
    }
    if (has_game && s->game >= 0) {
        used |= s->game_toks;
        matched++;
    }
    for (int j = 0; j < p.n; j++) {
        if (p.w[j][0] == '{') continue;
        for (int i = 0; i < in->n; i++)
            if (!(used & (1u << i)) && strcmp(p.w[j], in->w[i]) == 0) {
                used |= 1u << i;
                matched++;
                r.literal++;
                break;
            }
    }
    if (has_game && s->game < 0) {
        // no known game: the leftover words could be one we can't find
        int left = 0;
        for (int i = 0; i < in->n; i++)
            if (!(used & (1u << i))) { left++; used |= 1u << i; }
        if (left == 0 || r.literal == 0) return r;
        r.nogame = 1;              // counts as half a match, below
    }
    int in_used = 0;
    for (int i = 0; i < in->n; i++)
        if (used & (1u << i)) in_used++;
    r.score = (1200 * matched + 600 * r.nogame) / (2 * p.n) + 400 * in_used / in->n;
    return r;
}

static void title_case(char *out, int n, const char *s)
{
    int i = 0, start = 1;
    for (; s[i] && i < n - 1; i++) {
        char c = s[i];
        out[i] = start ? (char)toupper((unsigned char)c) : (char)tolower((unsigned char)c);
        start = (c == ' ');
    }
    out[i] = 0;
}

// Copy src into out, filling in {app}, {game}, {time}, {date}.
static void fill(char *out, int n, const char *src, const Slots *s)
{
    int o = 0;
    while (*src && o < n - 1) {
        if (*src == '{') {
            const char *e = strchr(src, '}');
            if (e) {
                char name[16] = "", val[PP_LINE_MAX] = "";
                int nl = (int)(e - src - 1);
                if (nl > 0 && nl < (int)sizeof(name)) {
                    memcpy(name, src + 1, nl);
                    name[nl] = 0;
                }
                if (strcmp(name, "app") == 0 && s->app)
                    title_case(val, sizeof(val), s->app);
                else if (strcmp(name, "game") == 0 && s->game >= 0 && host)
                    snprintf(val, sizeof(val), "%s", host->game_name(s->game));
                else if (!(host && host->var && host->var(name, val, sizeof(val))))
                    snprintf(val, sizeof(val), "?");
                for (const char *v = val; *v && o < n - 1; v++) out[o++] = *v;
                src = e + 1;
                continue;
            }
        }
        out[o++] = *src++;
    }
    out[o] = 0;
}

static void upper_copy(char *out, int n, const char *s)
{
    int i = 0;
    for (; s[i] && i < n - 1; i++) out[i] = (char)toupper((unsigned char)s[i]);
    out[i] = 0;
}

// A tappable phrase for an entry: its first ask, with slots filled if we can.
static int suggestion_for(const Entry *e, const Slots *s, char *out, int n)
{
    for (int k = 0; k < e->nask; k++) {
        const char *a = asks[e->ask0 + k];
        if (strstr(a, "{game}") && s->game < 0) continue;
        if (strstr(a, "{app}") && !s->app) continue;
        char tmp[PP_LINE_MAX];
        fill(tmp, sizeof(tmp), a, s);
        upper_copy(out, n, tmp);
        return 1;
    }
    return 0;
}

static void do_action(const Entry *e, const Slots *s, pp_reply_t *r)
{
    char d[PP_LINE_MAX];
    snprintf(d, sizeof(d), "%s", e->doo);
    normalize(d);
    r->act = PP_DO_NONE;
    if (strncmp(d, "open ", 5) == 0) {
        const char *what = d + 5;
        if (strcmp(what, "{app}") == 0) {
            if (s->app) snprintf(r->arg, sizeof(r->arg), "%s", s->app);
        } else {
            for (int a = 0; a < NAPPS; a++)
                if (strcmp(what, apps[a].word) == 0)
                    snprintf(r->arg, sizeof(r->arg), "%s", apps[a].title);
        }
        if (r->arg[0]) r->act = PP_DO_OPEN;
    } else if (strcmp(d, "play {game}") == 0 && s->game >= 0) {
        r->act = PP_DO_PLAY;
        r->game = s->game;
    } else if (strcmp(d, "music toggle") == 0) {
        r->act = PP_DO_MUSIC_TOGGLE;
    } else if (strcmp(d, "music next") == 0) {
        r->act = PP_DO_MUSIC_NEXT;
    } else if (strcmp(d, "new note") == 0) {
        r->act = PP_DO_NEW_NOTE;
    }
}

#define SURE   PP_SURE_SCORE   // act or answer at or above this score
#define MAYBE  300     // offer suggestions at or above this

// The answer for one entry: its action (to confirm) or one of its say: lines.
// Returns 0 if the entry has nothing to give for this question.
static int answer_entry(const Entry *e, const Slots *s, int nogame, const char *question,
                        pp_reply_t *r)
{
    if (nogame) {
        r->kind = PP_SAY;
        snprintf(r->text, sizeof(r->text),
                 "I can't find that game in Arcade. Put its .nds in roms/nds, then press REFRESH in Arcade.");
        return 1;
    }
    if (e->doo) {
        do_action(e, s, r);
        if (r->act != PP_DO_NONE) {
            r->kind = PP_ACT;
            fill(r->text, sizeof(r->text), e->confirm ? e->confirm : "Do it?", s);
            return 1;
        }
    }
    if (e->say) {
        static unsigned pick_seed = 12345;
        pick_seed = pick_seed * 1103515245u + 12345u + (unsigned)strlen(question);
        const char *say = e->says[(pick_seed >> 16) % (unsigned)e->nsay];
        r->kind = PP_SAY;
        fill(r->text, sizeof(r->text), say, s);
        return 1;
    }
    return 0;
}

int pp_answer_id(const char *question, const char *id, pp_reply_t *r)
{
    const Entry *e = NULL;
    for (int i = 0; i < nentries && !e; i++)
        if (strcmp(entries[i].id, id) == 0) e = &entries[i];
    if (!e) return 0;
    char q[PP_TEXT_MAX];
    snprintf(q, sizeof(q), "%s", question);
    pp_fix_typos(q);
    Toks in;
    tokenize(q, &in, 1);
    Slots s;
    find_slots(&in, &s);
    // a {game} entry with no game named can't do anything useful
    int wants_game = e->doo && strstr(e->doo, "{game}") != NULL;
    if (wants_game && s.game < 0) return 0;
    if (e->doo && strstr(e->doo, "{app}") && !s.app) return 0;
    pp_reply_t t;
    memset(&t, 0, sizeof(t));
    t.game = -1;
    if (!answer_entry(e, &s, 0, question, &t)) return 0;
    snprintf(t.id, sizeof(t.id), "%s", e->id);
    t.score = r->score;
    *r = t;
    return 1;
}

void pp_ask(const char *question, pp_reply_t *r)
{
    memset(r, 0, sizeof(*r));
    r->game = -1;

    char q[PP_TEXT_MAX];
    snprintf(q, sizeof(q), "%s", question);
    pp_fix_typos(q);
    Toks in;
    tokenize(q, &in, 1);
    Slots s;
    find_slots(&in, &s);

    // best score for each entry
    int best_e[PP_NSUGGEST + 1] = { -1, -1, -1, -1 };
    Score best_s[PP_NSUGGEST + 1];
    memset(best_s, 0, sizeof(best_s));
    for (int i = 0; i < nentries; i++) {
        Score es = { 0, 0, 0 };
        for (int k = 0; k < entries[i].nask; k++) {
            Score sc = score_ask(asks[entries[i].ask0 + k], &in, &s);
            if (sc.score > es.score || (sc.score == es.score && sc.literal > es.literal))
                es = sc;
        }
        if (es.score == 0) continue;
        // insert into the top list
        for (int t = 0; t <= PP_NSUGGEST; t++) {
            if (best_e[t] < 0 || es.score > best_s[t].score ||
                (es.score == best_s[t].score && es.literal > best_s[t].literal)) {
                for (int u = PP_NSUGGEST; u > t; u--) {
                    best_e[u] = best_e[u - 1];
                    best_s[u] = best_s[u - 1];
                }
                best_e[t] = i;
                best_s[t] = es;
                break;
            }
        }
    }

    if (best_e[0] >= 0) {
        snprintf(r->id, sizeof(r->id), "%s", entries[best_e[0]].id);
        r->score = best_s[0].score;
    }
    if (best_e[0] >= 0 && best_s[0].score >= SURE &&
        answer_entry(&entries[best_e[0]], &s, best_s[0].nogame, question, r))
        return;

    r->kind = PP_UNSURE;
    if (best_e[0] >= 0 && best_s[0].score >= MAYBE) {
        snprintf(r->text, sizeof(r->text), "Not sure I got that. Did you mean one of these?");
        for (int t = 0; t <= PP_NSUGGEST && r->nsuggest < PP_NSUGGEST; t++) {
            if (best_e[t] < 0 || best_s[t].score < MAYBE) break;
            if (suggestion_for(&entries[best_e[t]], &s, r->suggest[r->nsuggest], PP_LINE_MAX))
                r->nsuggest++;
        }
    }
    if (r->nsuggest == 0) {
        snprintf(r->text, sizeof(r->text), "I don't know that one yet. Try one of these.");
        for (int i = 0; i < PP_NSUGGEST; i++)
            snprintf(r->suggest[i], PP_LINE_MAX, "%s", pp_start_suggestions[i]);
        r->nsuggest = PP_NSUGGEST;
    }
}
