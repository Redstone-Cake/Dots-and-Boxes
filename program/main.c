#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <time.h>
#include <fcntl.h>
#include <sys/wait.h>
#include "game.h"
#include "bot.h"
#include "net.h"
#include "ui.h"

static void play_local(int vs_bot)
{
    Game game;
    char player = 'A';

    initialize_game(&game);
    printf("Enter two dot coordinates as: row1 col1 row2 col2\n");
    printf("Rows: 0-%d, columns: 0-%d. Enter -1 to quit.\n", ROWS, COLS);
    if (vs_bot) printf("You are Player A. The hard bot is Player B.\n");

    while (!game_is_over(&game)) {
        int r1, c1, r2, c2, result;

        display_board(&game);
        display_scores(&game);

        if (vs_bot && player == 'B') {
            BotInfo info;
            if (bot_choose_move(&game, &r1, &c1, &r2, &c2, &info) != 0) break;
            printf("\nBot plays: %d %d %d %d   [%s", r1, c1, r2, c2, bot_mode_name(info.mode));
            if (info.mode == BOT_EXACT)
                printf(", %lu nodes, expects final margin %+d", info.nodes, info.value);
            printf("]\n");
        } else {
            char prompt[64];
            int st;
            snprintf(prompt, sizeof prompt, "\nPlayer %c's turn. Enter row1 col1 row2 col2: ", player);
            st = ui_read_move(prompt, &r1, &c1, &r2, &c2);
            if (st < 0) { printf("Game ended early.\n"); display_scores(&game); return; }
            if (st == 0) continue;
        }

        result = make_move(&game, r1, c1, r2, c2, player);
        if (result < 0) {
            if (vs_bot && player == 'B') { fprintf(stderr, "Internal error: bot chose an invalid move.\n"); return; }
            printf("Invalid move. Choose two adjacent dots connected by an unused line.\n");
            continue;
        }
        if (result > 0)
            printf("Player %c completed %d box(es) and gets another turn.\n", player, result);
        else
            player = (player == 'A') ? 'B' : 'A';
    }

    display_board(&game);
    printf("\nGame over! All boxes have been claimed.\n");
    display_winner(&game);
}

static int ask_int(const char *prompt, int def)
{
    char line[64];
    int v;
    printf("%s [%d]: ", prompt, def);
    fflush(stdout);
    if (!fgets(line, sizeof line, stdin) || sscanf(line, "%d", &v) != 1) return def;
    return v;
}

static void ask_str(const char *prompt, const char *def, char *out, size_t size)
{
    char line[128];
    printf("%s [%s]: ", prompt, def);
    fflush(stdout);
    if (!fgets(line, sizeof line, stdin) || sscanf(line, "%63s", out) != 1) snprintf(out, size, "%s", def);
}


/* Host a game AND play as Player A from this same machine.
 * The server runs in a child process (its log output is silenced); this process
 * then joins it as a normal client. The other machine only has to "Join". */
static int host_and_play(int port)
{
    pid_t pid;
    int rc;

    printf("\nYour IP address(es) - tell the other player to join one of these:\n");
    fflush(stdout);
    if (system("ip -4 addr show scope global 2>/dev/null | grep inet") != 0)
        printf("  (run 'ip a' in another console to find it)\n");
    printf("Waiting for the other player to join on port %d ...\n", port);
    fflush(stdout);

    pid = fork();
    if (pid < 0) { perror("fork"); return 1; }
    if (pid == 0) {                              /* child: the server */
        int dn = open("/dev/null", O_WRONLY);
        if (dn >= 0) { dup2(dn, STDOUT_FILENO); dup2(dn, STDERR_FILENO); close(dn); }
        _exit(run_server(port));
    }
    { struct timespec ts = {0, 300000000L}; nanosleep(&ts, NULL); }   /* let the server start listening */
    rc = run_client("127.0.0.1", port);          /* we are Player A */
    kill(pid, SIGTERM);
    waitpid(pid, NULL, 0);
    return rc;
}

static int menu(void)
{
    for (;;) {
        char host[64];
        int choice;

        printf("\n=================================\n");
        printf("       DOTS AND BOXES (4 x 5)\n");
        printf("=================================\n");
        printf(" 1) Two players (same machine)\n");
        printf(" 2) Play against the hard bot\n");
        printf(" 3) Host a network game (you play too)\n");
        printf(" 4) Join a network game (client)\n");
        printf(" 0) Quit\n");
        choice = ask_int("Choose", 2);

        switch (choice) {
        case 1: play_local(0); break;
        case 2: play_local(1); break;
        case 3: host_and_play(ask_int("Port", DEFAULT_PORT)); break;
        case 4:
            ask_str("Server address", "127.0.0.1", host, sizeof host);
            run_client(host, ask_int("Port", DEFAULT_PORT));
            break;
        case 0: return 0;
        default: printf("Unknown option.\n");
        }
    }
}

int main(int argc, char **argv)
{
    if (argc >= 2 && strcmp(argv[1], "server") == 0)
        return run_server(argc >= 3 ? atoi(argv[2]) : DEFAULT_PORT);
    if (argc >= 3 && strcmp(argv[1], "client") == 0)
        return run_client(argv[2], argc >= 4 ? atoi(argv[3]) : DEFAULT_PORT);
    if (argc >= 2 && strcmp(argv[1], "bot") == 0) { play_local(1); return 0; }
    if (argc >= 2 && strcmp(argv[1], "2p") == 0) { play_local(0); return 0; }
    if (argc > 1) {
        fprintf(stderr, "Usage: %s [2p | bot | server [port] | client host [port]]\n", argv[0]);
        return 1;
    }
    return menu();
}
