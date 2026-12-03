#include <stdio.h>
#include <string.h>
#include "ui.h"

int ui_read_move(const char *prompt, int *r1, int *c1, int *r2, int *c2)
{
    char line[128];
    int first;

    printf("%s", prompt);
    fflush(stdout);
    if (!fgets(line, sizeof line, stdin))
        return -1;
    if (sscanf(line, "%d", &first) == 1 && first == -1)
        return -1;
    if (sscanf(line, "%d %d %d %d", r1, c1, r2, c2) != 4) {
        printf("Invalid input. Please enter four integers: row1 col1 row2 col2.\n");
        return 0;
    }
    return 1;
}