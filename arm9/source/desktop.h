// SPDX-License-Identifier: MIT
//
// Everything the desktop's own files share. Each app has its own header; this
// one brings them all in, in an order that works.

#ifndef DESKTOP_H__
#define DESKTOP_H__

#include <nds.h>
#include <fat.h>
#include <dirent.h>
#include <unistd.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <malloc.h>
#include <sys/stat.h>
#include <time.h>
#include <math.h>
#include <ctype.h>
#include "icons.h"
#include "launch.h"             // .nds staging and hand-off
#include "sound.h"              // made-up sounds
#include "music.h"              // Listen's player
#include "net.h"                // Wi-Fi, page loading, internet time
#include "web.h"                // page reading
#include "poppol.h"             // PopPol: fact file and rules
#include "xfer.h"               // File Transfer web server
#include "tips.h"               // PopPol tips and usage counters
#include "safefile.h"           // power-cut-safe saves
#include "ppm.h"                // PopPol's brain: the engine
#include "poppol_brain_bin.h"   // and the built-in model

#include "ui.h"
#include "desk.h"
#include "windows.h"
#include "app.h"
#include "messages.h"
#include "notebook.h"
#include "drives.h"
#include "trash.h"
#include "leave.h"
#include "arcade.h"
#include "listen.h"
#include "keyboard.h"
#include "utilities.h"
#include "memos.h"
#include "transfer.h"
#include "calculator.h"
#include "paint.h"
#include "settings.h"
#include "profile.h"
#include "clock.h"
#include "web_app.h"
#include "menus.h"
#include "dialogs.h"
#include "about.h"
#include "crash.h"
#include "poppol_app.h"
#include "wallpaper.h"
#include "camera.h"
#include "spaces.h"
#include "deskicons.h"

#endif // DESKTOP_H__
