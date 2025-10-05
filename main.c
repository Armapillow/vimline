#include <stdio.h>
#include <string.h>
#include <stdbool.h>

#include <unistd.h>
#include <termios.h>

#define VL_SIZE     1024

static char   line_buffer[VL_SIZE]; // prompt + input
static char output_buffer[VL_SIZE];

static int out_len    = 0;
static int line_len   = 0;
static int prompt_len = 0;
static int cursor_pos = 0;

const char *cursor_bar   = "\033[6 q";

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
    // TODO: maybe memcpy or vl_puts
    for (int i = 0; i < line_len; i++) vl_putc(line_buffer[i]);
    vl_puts("\x1b[K"); // clear to right

    // move cursor
    char seq[32];
    snprintf(seq, sizeof(seq), "\r\x1b[%dC%s", cursor_pos, cursor_bar);
    vl_puts(seq);

    vl_flush();
}

char *readline(const char *prompt)
{
    enable_raw();

    prompt_len = strlen(prompt);
    memcpy(line_buffer, prompt, prompt_len);
    line_len = prompt_len;
    cursor_pos = prompt_len;

    vl_show();

    while (true) {
        char c = vl_getc();
        if (c == '\n' || c == '\r') {
            vl_putc('\n');
            vl_flush();
            break;
        } else if (c == '\b' || c == 127) {
            if (cursor_pos > prompt_len) {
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

        vl_show();
    }

    disable_raw();
    line_buffer[line_len] = '\0';
    return &line_buffer[prompt_len]; // skip prompt
}

int main(void)
{
    char *line = readline("$> ");
    printf("typed: '%s'\n", line);

    return 0;
}
/*
 * TODO: ....
 */
