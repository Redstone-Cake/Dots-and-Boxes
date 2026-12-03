#include <stdint.h>
#include <string.h>
#include "bot.h"

#define NH ((ROWS + 1) * COLS)
#define NE (NH + ROWS * (COLS + 1))
#define NB (ROWS * COLS)
#define BIT(e) (1ULL << (e))
#define POP(x) __builtin_popcountll(x)

#define ENDGAME_FREE 24 
#define NODE_BUDGET  4000000UL
#define TT_BITS 20
#define TT_SIZE (1u << TT_BITS)

typedef uint64_t Mask;
enum { TT_EMPTY = 0, TT_EXACT, TT_LOWER, TT_UPPER };

typedef struct { Mask key; int8_t value; uint8_t flag; } TTEntry;

static TTEntry tt[TT_SIZE];
static Mask box_mask[NB];
static int edge_box[NE][2];
static int edge_nbox[NE];
static Mask full_mask;
static int tables_ready;
static unsigned long nodes;
static int aborted;

static int h_idx(int r, int c) { return r * COLS + c; }
static int v_idx(int r, int c) { return NH + r * (COLS + 1) + c; }

static void init_tables(void)
{
    int r, c, b, e;
    full_mask = (NE == 64) ? ~0ULL : (BIT(NE) - 1);
    for (e = 0; e < NE; ++e) edge_nbox[e] = 0;
    for (r = 0; r < ROWS; ++r) {
        for (c = 0; c < COLS; ++c) {
            b = r * COLS + c;
            box_mask[b] = BIT(h_idx(r, c)) | BIT(h_idx(r + 1, c)) |
                          BIT(v_idx(r, c)) | BIT(v_idx(r, c + 1));
        }
    }
    for (e = 0; e < NE; ++e)
        for (b = 0; b < NB; ++b)
            if (box_mask[b] & BIT(e))
                edge_box[e][edge_nbox[e]++] = b;
    tables_ready = 1;
}

static Mask game_to_mask(const Game *g)
{
    Mask m = 0;
    int r, c;
    for (r = 0; r <= ROWS; ++r)
        for (c = 0; c < COLS; ++c)
            if (g->horizontal[r][c]) m |= BIT(h_idx(r, c));
    for (r = 0; r < ROWS; ++r)
        for (c = 0; c <= COLS; ++c)
            if (g->vertical[r][c]) m |= BIT(v_idx(r, c));
    return m;
}

static void edge_to_dots(int e, int *r1, int *c1, int *r2, int *c2)
{
    if (e < NH) { *r1 = e / COLS; *c1 = e % COLS; *r2 = *r1; *c2 = *c1 + 1; }
    else { int k = e - NH; *r1 = k / (COLS + 1); *c1 = k % (COLS + 1); *r2 = *r1 + 1; *c2 = *c1; }
}

static int gain_of(Mask m, int e)
{
    int i, g = 0;
    for (i = 0; i < edge_nbox[e]; ++i)
        if (POP(m & box_mask[edge_box[e][i]]) == 4) ++g;
    return g;
}

static int is_capture(Mask m, int e)
{
    int i;
    for (i = 0; i < edge_nbox[e]; ++i)
        if (POP(m & box_mask[edge_box[e][i]]) == 3) return 1;
    return 0;
}

static int is_safe(Mask m, int e)
{
    int i;
    for (i = 0; i < edge_nbox[e]; ++i)
        if (POP(m & box_mask[edge_box[e][i]]) == 2) return 0;
    return 1;
}

static int order_moves(Mask m, int *out)
{
    int e, n = 0, pass;
    for (pass = 0; pass < 3; ++pass)
        for (e = 0; e < NE; ++e) {
            int cls;
            if (m & BIT(e)) continue;
            cls = is_capture(m, e) ? 0 : (is_safe(m, e) ? 1 : 2);
            if (cls == pass) out[n++] = e;
        }
    return n;
}

static int solve(Mask m, int alpha, int beta)
{
    int moves[NE], n, i, best = -127, orig_alpha = alpha;
    TTEntry *slot;

    if (m == full_mask) return 0;
    if (++nodes > NODE_BUDGET) { aborted = 1; return 0; }

    slot = &tt[(m * 0x9E3779B97F4A7C15ULL) >> (64 - TT_BITS)];
    if (slot->flag != TT_EMPTY && slot->key == m) {
        if (slot->flag == TT_EXACT) return slot->value;
        if (slot->flag == TT_LOWER && slot->value >= beta) return slot->value;
        if (slot->flag == TT_UPPER && slot->value <= alpha) return slot->value;
    }

    n = order_moves(m, moves);
    for (i = 0; i < n; ++i) {
        Mask m2 = m | BIT(moves[i]);
        int g = gain_of(m2, moves[i]);
        int v;
        if (g > 0) v = g + solve(m2, alpha - g, beta - g);   /* capturing: same player moves again */
        else       v = -solve(m2, -beta, -alpha);
        if (aborted) return 0;
        if (v > best) best = v;
        if (best > alpha) alpha = best;
        if (alpha >= beta) break;
    }

    slot->key = m;
    slot->value = (int8_t)best;
    slot->flag = (best <= orig_alpha) ? TT_UPPER : (best >= beta ? TT_LOWER : TT_EXACT);
    return best;
}

static int exact_move(Mask m, int *value, unsigned long *used)
{
    int moves[NE], n, i, best_e = -1, best = -127;
    nodes = 0; aborted = 0;
    n = order_moves(m, moves);
    for (i = 0; i < n; ++i) {
        Mask m2 = m | BIT(moves[i]);
        int g = gain_of(m2, moves[i]);
        int v = (g > 0) ? g + solve(m2, best - g, 127 - g)
                        : -solve(m2, -127, -best);
        if (aborted) { *used = nodes; return -1; }
        if (v > best) { best = v; best_e = moves[i]; }
    }
    *value = best; *used = nodes;
    return best_e;
}

static int damage_after(Mask m, int e)
{
    int total = 0, found = 1, b;
    m |= BIT(e);
    while (found) {
        found = 0;
        for (b = 0; b < NB; ++b) {
            if (POP(m & box_mask[b]) == 3) {
                int miss = __builtin_ctzll(box_mask[b] & ~m);
                m |= BIT(miss);
                total += gain_of(m, miss);
                found = 1;
            }
        }
    }
    return total;
}

static int twos_after(Mask m, int e)
{
    int i, t = 0;
    m |= BIT(e);
    for (i = 0; i < edge_nbox[e]; ++i)
        if (POP(m & box_mask[edge_box[e][i]]) == 2) ++t;
    return t;
}

const char *bot_mode_name(int mode)
{
    switch (mode) {
    case BOT_CAPTURE:   return "capture";
    case BOT_SAFE:      return "safe line";
    case BOT_SACRIFICE: return "smallest sacrifice";
    default:            return "exact search";
    }
}

int bot_choose_move(const Game *game, int *r1, int *c1, int *r2, int *c2, BotInfo *info)
{
    Mask m;
    int e, free_edges, has_capture = 0, has_safe = 0, pick = -1;
    BotInfo local = { BOT_SAFE, 0, 0 };

    if (!tables_ready) init_tables();
    m = game_to_mask(game);
    free_edges = NE - POP(m);
    if (free_edges == 0) return -1;

    for (e = 0; e < NE; ++e) {
        if (m & BIT(e)) continue;
        if (is_capture(m, e)) has_capture = 1;
        else if (is_safe(m, e)) has_safe = 1;
    }

    if (free_edges <= ENDGAME_FREE || !has_safe) {
        int value = 0;
        unsigned long used = 0;
        pick = exact_move(m, &value, &used);
        if (pick >= 0) { local.mode = BOT_EXACT; local.nodes = used; local.value = value; }
        else local.nodes = used;
    }

    if (pick < 0) {
        int best_score = -1000;
        if (has_capture) {
            local.mode = BOT_CAPTURE;
            for (e = 0; e < NE; ++e)
                if (!(m & BIT(e)) && is_capture(m, e)) {
                    int s = gain_of(m | BIT(e), e) * 10 - twos_after(m, e);
                    if (s > best_score) { best_score = s; pick = e; }
                }
        } else if (has_safe) {
            local.mode = BOT_SAFE;
            for (e = 0; e < NE; ++e)
                if (!(m & BIT(e)) && is_safe(m, e)) {
                    int s = -twos_after(m, e);
                    if (s > best_score) { best_score = s; pick = e; }
                }
        } else {
            local.mode = BOT_SACRIFICE;
            for (e = 0; e < NE; ++e)
                if (!(m & BIT(e))) {
                    int s = -damage_after(m, e);
                    if (s > best_score) { best_score = s; pick = e; }
                }
        }
    }

    edge_to_dots(pick, r1, c1, r2, c2);
    if (info) *info = local;
    return 0;
}