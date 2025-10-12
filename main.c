#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include <assert.h>
#include <ctype.h>

#include <unistd.h>
#include <termios.h>

#define VL_SIZE     1024

static char   line_buffer[VL_SIZE]; // input
static char output_buffer[VL_SIZE];

static const char *vl_prompt = NULL;

static int out_len    = 0;
static int line_len   = 0; // TODO: rename: rl_end
static int prompt_len = 0; // TODO: rename: vl_prompt_length
static int cursor_pos = 0; // TODO: rename: vl_point

const char *vl_cursor_bar   = "\033[6 q";
const char *vl_cursor_block = "\033[2 q";

typedef enum {
    INSERT = 0,
    NORMAL,
} vl_mode_t;

vl_mode_t vl_mode = INSERT;

void vl_handle_insert(char c);
void vl_handle_normal(char c);

bool is_word_ch(char c)
{
    return isalpha(c) || isdigit(c) || (c == '_');
}

static struct termios orig_term;
void enable_raw(void)
{
    struct termios raw;
    tcgetattr(STDIN_FILENO, &orig_term);

    raw = orig_term;
    raw.c_lflag &= ~(ICANON | ECHO);
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw);
}

void disable_raw(void)
{
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &orig_term);
}

char vl_getc(void)
{
    char c;
    // TODO: handle error
    read(0, &c, 1);
    return c;
}

void vl_putc(const char c)
{
    if (out_len < VL_SIZE)
        output_buffer[out_len++] = c;
}

void vl_puts(const char *s)
{
    while (*s)
        vl_putc(*s++);
}

void vl_flush(void)
{
    if (out_len > 0) {
        write(STDOUT_FILENO, output_buffer, out_len);
        out_len = 0;
    }
}

void vl_show(void)
{
    out_len = 0;

    vl_puts("\r");
    vl_puts(vl_prompt);
    // TODO: maybe memcpy or vl_puts
    for (int i = 0; i < line_len; i++) vl_putc(line_buffer[i]);
    vl_puts("\x1b[K"); // clear to right

    // move cursor
    char seq[32];
    const char *cursor = vl_mode == INSERT ? vl_cursor_bar : vl_cursor_block;
    snprintf(seq, sizeof(seq), "\r\x1b[%dC%s", cursor_pos+prompt_len, cursor);
    vl_puts(seq);

    vl_flush();
}

void vl_handle_insert(char c)
{
   if (c == '\033') {
       vl_mode = NORMAL;
       if (cursor_pos > 0)
           cursor_pos--;
   } else if (c == '\b' || c == 127) {
       if (cursor_pos > 0) {
           memmove(/*dest=*/&line_buffer[cursor_pos-1],
                   /* src=*/&line_buffer[cursor_pos],
                   /*   n=*/line_len - cursor_pos);
           line_len--;
           cursor_pos--;
       }
   } else {
       memmove(&line_buffer[cursor_pos+1],
               &line_buffer[cursor_pos],
               line_len - cursor_pos);
       line_buffer[cursor_pos++] = c;
       line_len++;
   }
}

void vl_handle_normal(char c)
{
    switch (c) {
        case 'a':
            if (cursor_pos > 0 && cursor_pos < line_len)
                cursor_pos++;
            // fallthrough
        case 'i':
            vl_mode = INSERT;
            break;
        case 'h':
            if (cursor_pos > 0) cursor_pos--;
            break;
        case 'l':
            if (cursor_pos < line_len-1) cursor_pos++;
            break;
        case '0':
            cursor_pos = 0;
            break;
        case '_':
            cursor_pos = 0;
            while (isspace(line_buffer[cursor_pos])) cursor_pos++;
            break;
        case '$':
            cursor_pos = line_len-1;
            break;
        case 'W':
            // abcde abcde
            // ^.....^...^
            while (cursor_pos < line_len-1 && !isspace(line_buffer[cursor_pos])) cursor_pos++;
            while (cursor_pos < line_len-1 &&  isspace(line_buffer[cursor_pos])) cursor_pos++;
            break;
        case 'w':
            // w_oord; w_w_98
            // ^.....^.^
            // TODO: can this part be fixed, so that it doesn't require `line_len-1
            if (cursor_pos < line_len-1) {
                if (is_word_ch(line_buffer[cursor_pos]))
                    while (is_word_ch(line_buffer[cursor_pos]) && cursor_pos < line_len-1)
                        cursor_pos++;
                else
                    while (!is_word_ch(line_buffer[cursor_pos]) &&
                           !isspace(line_buffer[cursor_pos]) && cursor_pos < line_len-1)
                        cursor_pos++;

                while (isspace(line_buffer[cursor_pos]) && cursor_pos < line_len-1)
                    cursor_pos++;
            }
            break;
        case 'b':
            if (cursor_pos > 0) {
                while (isspace(line_buffer[cursor_pos-1]))
                    cursor_pos--;

                if (is_word_ch(line_buffer[cursor_pos-1]))
                    while (cursor_pos > 0 && is_word_ch(line_buffer[cursor_pos-1]))
                        cursor_pos--;
                else
                    while (cursor_pos > 0 && !is_word_ch(line_buffer[cursor_pos-1])
                            && !isspace(line_buffer[cursor_pos-1]))
                        cursor_pos--;
            }
            break;
        case 'B':
            // abcde abcde
            //      .^
            while (cursor_pos > 0 &&  isspace(line_buffer[cursor_pos-1])) cursor_pos--;
            while (cursor_pos > 0 && !isspace(line_buffer[cursor_pos-1])) cursor_pos--;
            break;
        case 'e':
            // abcdef -> abcdef
            // ^              ^
            if (cursor_pos < line_len-1) {
                while (cursor_pos < line_len-1 && isspace(line_buffer[cursor_pos+1]))
                    cursor_pos++;

                if (is_word_ch(line_buffer[cursor_pos+1]))
                    while (cursor_pos < line_len-1 && is_word_ch(line_buffer[cursor_pos+1]))
                        cursor_pos++;
                else
                    while (cursor_pos < line_len-1 && !is_word_ch(line_buffer[cursor_pos+1])
                            && !isspace(line_buffer[cursor_pos+1]))
                        cursor_pos++;
            }
            break;
        case 'E':
            // abcde abcde beef
            // ^...^  or  ^...^
            while (cursor_pos < line_len-1 &&  isspace(line_buffer[cursor_pos+1])) cursor_pos++;
            while (cursor_pos < line_len-1 && !isspace(line_buffer[cursor_pos+1])) cursor_pos++;
            break;
        case 'f':
            c = vl_getc();

            if (cursor_pos < line_len-1) {
                // foo, bar, tool, small!
                // ^  ^    ^     ^       l
                //               p
                //               s      ^
                // find: ',' -> '!'
                int pos   = cursor_pos;
                int saved = cursor_pos;
                bool matched = false;
                pos += 1; // skip char under the cursor
                while (pos < line_len) {
                    if (c == line_buffer[pos]) {
                        matched = true;
                        break;
                    }
                    pos++;
                }

                if (matched)
                    cursor_pos = pos;
                else
                    cursor_pos = saved;
            }
            break;
        case 'F':
            c = vl_getc();
            if (cursor_pos > 0) {
                int saved = cursor_pos;
                int pos = cursor_pos-1; // skip character under the cursor
                bool matched = false;
                while (pos >= 0) {
                    if (line_buffer[pos] == c) {
                        matched = true;
                        break;
                    }
                    pos--;
                }
                if (matched)
                    cursor_pos = pos;
                else
                    cursor_pos = saved;
            }
            break;
        case 'X': {
            if (cursor_pos > 0) {
                memmove(/*dest=*/&line_buffer[cursor_pos-1],
                        /* src=*/&line_buffer[cursor_pos],
                        /*   n=*/line_len - cursor_pos);
                line_len--;
                cursor_pos--;
            }
        }
            break;
        case 'x':
            // should work like this
            // abcde$ -> abcd$ -> abc$
            //     ^        ^       ^
            if (cursor_pos >= 0 && cursor_pos < line_len) {
                memmove(/*dest=*/&line_buffer[cursor_pos],
                        /* src=*/&line_buffer[cursor_pos+1],
                        /*   n=*/line_len - cursor_pos);
                line_len--;
                if (cursor_pos == line_len)
                    cursor_pos--;
                if (cursor_pos < 0)
                    cursor_pos = 0;
            }
            break;
    }
}

char *readline(const char *prompt)
{
    enable_raw();

    prompt_len = strlen(prompt);
    vl_prompt = prompt;
    line_len = cursor_pos = 0;

    vl_show();

    while (true) {
        char c = vl_getc();
        if (c == '\n' || c == '\r') {
            vl_putc('\n');
            vl_flush();
            break;
        }

        switch (vl_mode) {
            case INSERT: vl_handle_insert(c);
                break;
            case NORMAL: vl_handle_normal(c);
                break;
            default:
                assert(0 && "Unreachable");
        }

        vl_show();
    }

    disable_raw();
    line_buffer[line_len] = '\0';
    return line_buffer;
}

int main(void)
{
    char *line = readline("$> ");
    printf("typed: '%s'\n", line);

    return 0;
}
/*
 * TODO: There is a lot of the same code for 'w', 'W', 'E', 'B',
 *       'b' refactor it out, sample: next_word, prev_word etc.
 *
 * TODO: Support for ';' and '.'
 *
 * TODO: Add support for utf8
 */
