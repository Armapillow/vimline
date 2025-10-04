#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
#include <stdbool.h>
#include <string.h>
#include <assert.h>

#include <unistd.h>
#include <termios.h>


//-- Raw mode
struct termios original_term;
void disable_raw_mode(void)
{
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &original_term);
}

void enable_raw_mode(void)
{
    tcgetattr(STDIN_FILENO, &original_term);

    struct termios raw_term = original_term;
    raw_term.c_lflag &= ~(ECHO | ICANON | ISIG);

    tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw_term);
}
//--

int read_one_key(void)
{
    char ch;
    if (read(STDIN_FILENO, &ch, 1) != 1) {
        fprintf(stderr, "ERROR: read failed\n");
        exit(1);
    }

    return ch;
}

int main(void)
{
    enable_raw_mode(); atexit(disable_raw_mode);
    char *line = malloc(1024*sizeof(line));
    int len = 0;
    int pos = 0; // logical position
    const char *prompt = "$> ";
    const char *cursor_bar   = "\033[6 q";
    const char *cursor_block = "\033[2 q";
    const char *move_right_by_one = "\033[1C";
    const char *move_left_by_one = "\033[1D";

    typedef enum {
        INSERT = 0,
        NORMAL,
    } mode_t;

    mode_t mode = INSERT;

    write(STDIN_FILENO, prompt, strlen(prompt));
    write(STDIN_FILENO, cursor_bar, strlen(cursor_bar));
    while (true) {

        int ch;
        if (read(STDIN_FILENO, &ch, 1) != 1) {
            fprintf(stderr, "ERROR: read failed\n");
            exit(1);
        }

        if (ch == '\033' && mode == INSERT) {
            mode = NORMAL;
            write(STDIN_FILENO, cursor_block, strlen(cursor_block));

            if (pos > 0) {
                pos--;
                write(STDIN_FILENO, move_left_by_one, strlen(move_left_by_one));
            }

            continue;
        } else if (mode == NORMAL && ch == 'a') {
            if (pos < len) {
                pos++;
            }
            write(STDIN_FILENO, move_right_by_one, strlen(move_right_by_one));
            write(STDIN_FILENO, cursor_bar, strlen(cursor_bar));
            mode = INSERT;

            continue;

        } else if (mode == NORMAL && ch == 'h' && pos > 0) {
            // move left
            pos--;
            write(STDIN_FILENO, move_left_by_one, strlen(move_left_by_one));

            continue;
        } else if (mode == NORMAL && ch == 'l' && pos < len-1) {
            // move right
            pos++;
            write(STDIN_FILENO, move_right_by_one, strlen(move_right_by_one));
            continue;
        } else if (mode == NORMAL && ch == '0') {
            // 0123456789
            // word word 
            //       ^
            // move six places to the right; FIXME: sprintf(buf, fmt, pos);
            // moze bez while petlje
            while (pos != 0) {
                write(STDIN_FILENO, move_left_by_one, strlen(move_left_by_one));
                pos--;
            }
            assert(pos == 0);
            continue;
        } else if (mode == NORMAL && ch == '_') {
            while (pos != 0) {
                pos--;
                write(STDIN_FILENO, move_left_by_one, strlen(move_left_by_one));
            }
            while (isspace(line[pos])) {
                pos++;
                write(STDIN_FILENO, move_right_by_one, strlen(move_right_by_one));
            }

            continue;

        } else if (mode == NORMAL && ch == '$') {
            // move to the end: FIXME: sprintf
            // moze li bez while petlje?
            if (len != 0) {
                while (pos != (len-1)) {
                    write(STDIN_FILENO, move_right_by_one, strlen(move_right_by_one));
                    pos++;
                }
            }
        } else if (mode == NORMAL && ch == 'i') {
            write(STDIN_FILENO, cursor_bar, strlen(cursor_bar));
            mode = INSERT;

            continue;
        } else if (mode == NORMAL && ch == 'w') {
            //   0123456
            //   word1 word2 word3
            // s:^      
            //    .....^
            int s = pos;
            while (pos < len && !isspace(line[pos])) pos++; // must be first
            while (pos < len &&  isspace(line[pos])) pos++;

            if (pos == len) pos -=1; // we hit the last word, put it at the end

            int count = pos - s;
            if (count > 0) {
                char buff[5];
                sprintf(buff, "\033[%dC", count);
                write(STDIN_FILENO, buff, strlen(buff));
            }

            continue;
        } else if (mode == NORMAL && ch == 'b') {
            // word1 word2 word3
            // ^...^
            //     p
            int s = pos;
            // we check character before current position (left of the cursor)
            while (pos > 0 &&  isspace(line[pos-1])) pos--;
            while (pos > 0 && !isspace(line[pos-1])) pos--;

            int count = s - pos;
            if (count > 0) {
                char buff[5];
                sprintf(buff, "\033[%dD", count);
                write(STDIN_FILENO, buff, strlen(buff));
            }

            continue;

        } else if (mode == NORMAL && ch == '\n') {
            //putchar('\n'); // XXX
        } else if (mode == INSERT && (isprint(ch) || isspace(ch))) {
            // FIXME: flicker, find better way
            if (ch != '\n') {
                //line[len++] = ch;
                //pos++;

                // FIXME: how to work properly
                if (len < 1024) { // FIXME: malloc/realloc

                    // shift to the right
                    memmove(&line[pos+1], &line[pos], len-pos);
                    line[pos++] = ch; len++;

                    write(STDOUT_FILENO, &line[pos - 1], len - (pos - 1));
                    write(STDOUT_FILENO, " ", 1);
                    char buff[32];
                    snprintf(buff, sizeof(buff), "\033[%dD", len - pos);
                    write(STDOUT_FILENO, buff, strlen(buff));
                    /*
                    //line[len] = '\0';

                    // Redisplay
                    const char *r = "\r\033[K";
                    write(STDOUT_FILENO, r, strlen(r));
                    write(STDOUT_FILENO, prompt, strlen(prompt));
                    write(STDOUT_FILENO, line, len);

                    char move[32];
                    snprintf(move, sizeof(move), "\033[%dG", (int)(strlen(prompt) + pos + 1));
                    write(STDOUT_FILENO, move, strlen(move));
                    */

                    //write(STDOUT_FILENO, &line[pos-1], len-pos+1);  // +1 to include newly inserted char
                    // move cursor left
                    //char buff[55];
                    //snprintf(buff, sizeof(buff), "\033[%dD", len - pos+1);
                    //write(STDOUT_FILENO, buff, strlen(buff));
                }

            }


        } else if (mode == INSERT && ch == 127 && pos > 0) {
            // 0123456789
            // foo, bar!
            //      p   l -> 9-5 = 4 pomeramo
            //     p   l
            // "foo,"+"bar!" = "foo,bar!"
            // pomeramo na prethodno mesto, trenutnu poziciju, 4 karaktera
            memmove(/*dest=*/&line[pos-1], /*src=*/&line[pos], /*size=*/len-pos);
            pos--; len--;

            // Step 1: Move cursor one left
            write(STDOUT_FILENO, "\b", 1);
            // Redraw shifted line
            write(STDOUT_FILENO, &line[pos], len - pos);
                            
            // Erase leftover char
            write(STDOUT_FILENO, " ", 1);
                            
            // Move cursor back to original position
            char buff[35];
            snprintf(buff, sizeof(buff), "\033[%dD", len - pos + 1);
            write(STDOUT_FILENO, buff, strlen(buff));
            /*
            write(STDOUT_FILENO, "\b \b", 3);
            write(STDOUT_FILENO, " ", 1); // Erase leftover char
            write(STDOUT_FILENO, &line[pos], len-pos);
               // Move cursor back to original position
            char buff[32];
            snprintf(buff, sizeof(buff), "\033[%dD", len - pos + 1);
            write(STDOUT_FILENO, buff, strlen(buff));
            */
            continue;
        } else if (iscntrl(ch)) {
            //puts("process control");
        }
       //if (ch == EOF) puts("EOF"); // iskljucio sam gore ctrl-d
       if (ch == '\n') {
           write(STDOUT_FILENO, "\n", 1);
           break;
       }

    }
    write(STDIN_FILENO, cursor_bar, strlen(cursor_bar));
    line[len] = '\0';

    printf("line '%s'\n", line); 
    free(line);


    return 0;
}
/*
 * TODO: too much calls to write, it just be one, buffer needs to change
 * TODO: ....
 */
