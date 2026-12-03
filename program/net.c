#define _GNU_SOURCE
#include <errno.h>
#include <netdb.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <netinet/in.h>
#include <unistd.h>

#include "game.h"
#include "net.h"
#include "ui.h"

#define NH ((ROWS + 1) * COLS)
#define NV (ROWS * (COLS + 1))
#define NBOX (ROWS * COLS)

typedef struct {
    Game game;
    char turn;
    int fd[2];
    int over;
    pthread_mutex_t lock;
    pthread_cond_t over_cond;
} Shared;

typedef struct { Shared *s; int idx; } Worker;

static int send_line(int fd, const char *fmt, ...)
{
    char buf[256];
    va_list ap;
    int n;
    size_t off = 0;

    if (fd < 0) return -1;
    va_start(ap, fmt);
    n = vsnprintf(buf, sizeof buf - 1, fmt, ap);
    va_end(ap);
    if (n < 0 || n >= (int)sizeof buf - 1) return -1;
    buf[n++] = '\n';
    while (off < (size_t)n) {
        ssize_t k = send(fd, buf + off, (size_t)n - off, MSG_NOSIGNAL);
        if (k <= 0) { if (k < 0 && errno == EINTR) continue; return -1; }
        off += (size_t)k;
    }
    return 0;
}

static int recv_line(int fd, char *buf, size_t size)
{
    size_t len = 0;
    while (len + 1 < size) {
        char ch;
        ssize_t k = recv(fd, &ch, 1, 0);
        if (k == 0) return -1;
        if (k < 0) { if (errno == EINTR) continue; return -1; }
        if (ch == '\n') break;
        if (ch != '\r') buf[len++] = ch;
    }
    buf[len] = '\0';
    return (int)len;
}

static void encode_state(const Game *g, char turn, char *out, size_t size)
{
    char h[NH + 1], v[NV + 1], b[NBOX + 1];
    int r, c, i = 0;
    for (r = 0; r <= ROWS; ++r) for (c = 0; c < COLS; ++c) h[i++] = g->horizontal[r][c] ? '1' : '0';
    h[i] = '\0'; i = 0;
    for (r = 0; r < ROWS; ++r) for (c = 0; c <= COLS; ++c) v[i++] = g->vertical[r][c] ? '1' : '0';
    v[i] = '\0'; i = 0;
    for (r = 0; r < ROWS; ++r) for (c = 0; c < COLS; ++c) b[i++] = (g->boxes[r][c] == ' ') ? '.' : g->boxes[r][c];
    b[i] = '\0';
    snprintf(out, size, "STATE %c %d %d %s %s %s", turn, g->score_a, g->score_b, h, v, b);
}

static int decode_state(const char *line, Game *g, char *turn)
{
    char t, h[64], v[64], b[64];
    int sa, sb, r, c, i = 0;
    if (sscanf(line, "STATE %c %d %d %63s %63s %63s", &t, &sa, &sb, h, v, b) != 6) return -1;
    if (strlen(h) != NH || strlen(v) != NV || strlen(b) != NBOX) return -1;
    initialize_game(g);
    for (r = 0; r <= ROWS; ++r) for (c = 0; c < COLS; ++c, ++i) { g->horizontal[r][c] = (h[i] == '1'); g->moves += (h[i] == '1'); }
    i = 0;
    for (r = 0; r < ROWS; ++r) for (c = 0; c <= COLS; ++c, ++i) { g->vertical[r][c] = (v[i] == '1'); g->moves += (v[i] == '1'); }
    i = 0;
    for (r = 0; r < ROWS; ++r) for (c = 0; c < COLS; ++c, ++i) g->boxes[r][c] = (b[i] == '.') ? ' ' : b[i];
    g->score_a = sa; g->score_b = sb;
    *turn = t;
    return 0;
}

static void broadcast_locked(Shared *s)
{
    char msg[256];
    int i;
    encode_state(&s->game, s->turn, msg, sizeof msg);
    for (i = 0; i < 2; ++i) send_line(s->fd[i], "%s", msg);
    if (game_is_over(&s->game)) {
        const char *w = s->game.score_a > s->game.score_b ? "A" :
                        s->game.score_b > s->game.score_a ? "B" : "DRAW";
        for (i = 0; i < 2; ++i) send_line(s->fd[i], "GAMEOVER %s", w);
        s->over = 1;
        pthread_cond_signal(&s->over_cond);
    } else {
        send_line(s->fd[s->turn == 'A' ? 0 : 1], "YOURTURN");
    }
}

static void *worker(void *arg)
{
    Worker *w = (Worker *)arg;
    Shared *s = w->s;
    int me = w->idx;
    char me_c = (char)('A' + me);
    char line[128];

    while (recv_line(s->fd[me], line, sizeof line) >= 0) {
        int r1, c1, r2, c2, res;
        if (strncmp(line, "QUIT", 4) == 0) break;

        pthread_mutex_lock(&s->lock);
        if (s->over) { pthread_mutex_unlock(&s->lock); break; }
        if (sscanf(line, "MOVE %d %d %d %d", &r1, &c1, &r2, &c2) != 4) {
            send_line(s->fd[me], "ERR malformed message");
            if (s->turn == me_c) send_line(s->fd[me], "YOURTURN");
        } else if (s->turn != me_c) {
            send_line(s->fd[me], "ERR not your turn");
        } else {
            res = make_move(&s->game, r1, c1, r2, c2, me_c);
            if (res < 0) {
                send_line(s->fd[me], "ERR invalid move");
                send_line(s->fd[me], "YOURTURN");
            } else {
                printf("[server] Player %c: %d %d %d %d (+%d)\n", me_c, r1, c1, r2, c2, res);
                if (res == 0) s->turn = (me_c == 'A') ? 'B' : 'A';
                broadcast_locked(s);
            }
        }
        pthread_mutex_unlock(&s->lock);
    }

    /* connection closed or QUIT: tell the opponent and end the game (once) */
    pthread_mutex_lock(&s->lock);
    if (!s->over) {
        printf("[server] Player %c disconnected\n", me_c);
        send_line(s->fd[1 - me], "OPPONENT_LEFT");
        s->over = 1;
        pthread_cond_signal(&s->over_cond);
    }
    pthread_mutex_unlock(&s->lock);
    return NULL;
}

int run_server(int port)
{
    Shared s;
    Worker w[2];
    pthread_t th[2];
    int lfd, i, opt = 1;
    struct sockaddr_in addr;

    memset(&s, 0, sizeof s);
    s.fd[0] = s.fd[1] = -1;
    pthread_mutex_init(&s.lock, NULL);
    pthread_cond_init(&s.over_cond, NULL);

    lfd = socket(AF_INET, SOCK_STREAM, 0);
    if (lfd < 0) { perror("socket"); return 1; }
    setsockopt(lfd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof opt);
    memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons((unsigned short)port);
    if (bind(lfd, (struct sockaddr *)&addr, sizeof addr) < 0 || listen(lfd, 2) < 0) {
        perror("bind/listen"); close(lfd); return 1;
    }
    printf("[server] listening on port %d, waiting for 2 players...\n", port);

    for (i = 0; i < 2; ++i) {
        s.fd[i] = accept(lfd, NULL, NULL);
        if (s.fd[i] < 0) { perror("accept"); close(lfd); return 1; }
        printf("[server] Player %c connected\n", 'A' + i);
        send_line(s.fd[i], "WELCOME %c", 'A' + i);
        if (i == 0) send_line(s.fd[0], "WAITING");
    }
    close(lfd);

    initialize_game(&s.game);
    s.turn = 'A';
    for (i = 0; i < 2; ++i) {
        w[i].s = &s; w[i].idx = i;
        if (pthread_create(&th[i], NULL, worker, &w[i]) != 0) { perror("pthread_create"); return 1; }
    }

    pthread_mutex_lock(&s.lock);
    broadcast_locked(&s);                       /* first board + YOURTURN for A */
    while (!s.over) pthread_cond_wait(&s.over_cond, &s.lock);
    pthread_mutex_unlock(&s.lock);

    for (i = 0; i < 2; ++i) shutdown(s.fd[i], SHUT_RDWR);   /* wakes any blocked recv() */
    for (i = 0; i < 2; ++i) { pthread_join(th[i], NULL); close(s.fd[i]); }
    pthread_mutex_destroy(&s.lock);
    pthread_cond_destroy(&s.over_cond);
    printf("[server] game finished\n");
    return 0;
}

int run_client(const char *host, int port)
{
    struct addrinfo hints, *res, *p;
    char portstr[16], line[256], role = '?';
    int fd = -1, finished = 0;
    Game g;

    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    snprintf(portstr, sizeof portstr, "%d", port);
    if (getaddrinfo(host, portstr, &hints, &res) != 0) { fprintf(stderr, "Cannot resolve %s\n", host); return 1; }
    for (p = res; p; p = p->ai_next) {
        fd = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
        if (fd < 0) continue;
        if (connect(fd, p->ai_addr, p->ai_addrlen) == 0) break;
        close(fd); fd = -1;
    }
    freeaddrinfo(res);
    if (fd < 0) { fprintf(stderr, "Could not connect to %s:%d\n", host, port); return 1; }

    while (!finished && recv_line(fd, line, sizeof line) >= 0) {
        if (strncmp(line, "WELCOME", 7) == 0) {
            role = line[8];
            printf("Connected. You are Player %c.\n", role);
        } else if (strncmp(line, "WAITING", 7) == 0) {
            printf("Waiting for the second player to join...\n");
        } else if (strncmp(line, "STATE", 5) == 0) {
            char turn;
            if (decode_state(line, &g, &turn) == 0) {
                display_board(&g);
                display_scores(&g);
                if (turn != role && !game_is_over(&g)) printf("Waiting for Player %c...\n", turn);
            }
        } else if (strncmp(line, "YOURTURN", 8) == 0) {
            int r1, c1, r2, c2, st;
            char prompt[64];
            snprintf(prompt, sizeof prompt, "Player %c, enter row1 col1 row2 col2: ", role);
            do { st = ui_read_move(prompt, &r1, &c1, &r2, &c2); } while (st == 0);
            if (st < 0) { send_line(fd, "QUIT"); printf("You left the game.\n"); finished = 1; }
            else send_line(fd, "MOVE %d %d %d %d", r1, c1, r2, c2);
        } else if (strncmp(line, "ERR", 3) == 0) {
            printf("Server: %s\n", line + 4);
        } else if (strncmp(line, "GAMEOVER", 8) == 0) {
            if (strstr(line, "DRAW")) printf("Game over: it's a draw!\n");
            else printf("Game over: Player %c wins%s\n", line[9], line[9] == role ? " (that's you!)" : ".");
            finished = 1;
        } else if (strncmp(line, "OPPONENT_LEFT", 13) == 0) {
            printf("Your opponent disconnected. Game over.\n");
            finished = 1;
        }
    }
    if (!finished) printf("Connection to the server was lost.\n");
    close(fd);
    return finished ? 0 : 1;
}