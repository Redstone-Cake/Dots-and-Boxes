#ifndef BOT_H
#define BOT_H

#include "game.h"

enum { BOT_CAPTURE = 0, BOT_SAFE = 1, BOT_SACRIFICE = 2, BOT_EXACT = 3 };

typedef struct {
    int mode;
    unsigned long nodes;
    int value;
} BotInfo;

int bot_choose_move(const Game *game, int *r1, int *c1, int *r2, int *c2, BotInfo *info);
const char *bot_mode_name(int mode);

#endif
