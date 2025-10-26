#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include <assert.h>
#include <ctype.h>

#include <unistd.h>
#include <termios.h>

#define VL_SIZE     1024

static char vl_line_buffer[VL_SIZE]; // input
static char  vl_out_buffer[VL_SIZE];

static const char *vl_prompt = NULL;

static int vl_out_end       = 0;
static int vl_end           = 0;
static int vl_prompt_length = 0;
static int vl_point         = 0; // logical cursor position

const char *vl_cursor_bar   = "\033[6 q";
const char *vl_cursor_block = "\033[2 q";

// XXX: Maybe function should take paramaters (int, int)
typedef void (*vl_motion_func)(int);

typedef struct {
    char key;
    vl_motion_func func;
} MotionMap;

typedef enum {
    INSERT = 0,
    NORMAL,
} vl_mode_t;

typedef enum {
    LEFT  = -1,
    RIGHT = 1,
} vl_direction;

vl_mode_t vl_mode = INSERT;

char vl_getc(void);
void vl_show(void);
void vl_init(const char *prompt);
void vl_flush(void);
void vl_deinit(void);
void vl_putc(const char c);
void vl_puts(const char *s);
void vl_handle_insert(char c);
void vl_handle_normal(char c);
void vl_do_movement(int count, char key);

// Search: 'f' and 'F'
static char         _vl_last_searched_char = '\0';
static void         _vl_find_next_char(int direction, char c);
static vl_direction _vl_last_searched_direction = 0;
static void         vl_char_search(int key);

// Forward and backward movement ('w', 'W', 'b', 'e', 'E')
// TODO: maybe return value:
//       for example: "cw" -> pos = _vl_move_fword();
//       delete from vl_point to pos
static void _vl_move_fWORD(int ignore);
static void _vl_move_fword(int ignore);
static void _vl_move_bword(int ignore);
static void _vl_move_bWORD(int ignore);
static void _vl_move_eword(int ignore);
static void _vl_move_eWORD(int ignore);

static void vl_backward_char(int ignore);
static void vl_forward_char(int ignore);
static void vl_beg_of_line(int ignore);
static void vl_end_of_line(int ignore);
static void vl_beg_non_space(int ignore);

static void vl_insert_mode(int ignore);
static void vl_append_mode(int ignore);

// Delete operations
// TODO: maybe we should have one unifying function:
//       vl_kill_text(from, to) which would based on
//       range call different functions??
static void _vl_delete_one_char(int step);
static void _vl_delete_under_cursor(int step);

// TODO: should be 127/128 characters, so instead of
//       iterating through it, we can just call
//       vl_motion_table[key].func() in vl_do_movement.
//       But what about CTRL_w and other CTRL movements.
// Motion table:
MotionMap vl_motion_table[] = {
    { 'w', _vl_move_fword },
    { 'W', _vl_move_fWORD },
    { 'b', _vl_move_bword },
    { 'B', _vl_move_bWORD },
    { 'e', _vl_move_eword },
    { 'E', _vl_move_eWORD },

    { 'X', _vl_delete_one_char },
    { 'x', _vl_delete_under_cursor },

    { 'f', vl_char_search },
    { 'F', vl_char_search },
    { ';', vl_char_search },
    { ',', vl_char_search },

    { 'h', vl_backward_char },
    { 'l', vl_forward_char  },
    { '0', vl_beg_of_line   },
    { '$', vl_end_of_line   },
    { '_', vl_beg_non_space },

    { 'a', vl_append_mode },
    { 'i', vl_insert_mode },
};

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
    if (vl_out_end < VL_SIZE)
        vl_out_buffer[vl_out_end++] = c;
}

void vl_puts(const char *s)
{
    while (*s)
        vl_putc(*s++);
}

void vl_flush(void)
{
    if (vl_out_end > 0) {
        write(STDOUT_FILENO, vl_out_buffer, vl_out_end);
        vl_out_end = 0;
    }
}

void vl_show(void)
{
    vl_out_end = 0;

    vl_puts("\r");
    vl_puts(vl_prompt);
    // TODO: maybe memcpy or vl_puts
    for (int i = 0; i < vl_end; i++) vl_putc(vl_line_buffer[i]);
    vl_puts("\x1b[K"); // clear to right

    // move cursor
    char seq[32];
    const char *cursor = vl_mode == INSERT ? vl_cursor_bar : vl_cursor_block;
    snprintf(seq, sizeof(seq), "\r\x1b[%dC%s", vl_point+vl_prompt_length, cursor);
    vl_puts(seq);

    vl_flush();
}

void vl_init(const char *prompt)
{
    enable_raw();

    vl_prompt_length = strlen(prompt);
    vl_prompt = prompt;
    vl_end = vl_point = 0;

    vl_show();
}

void vl_deinit(void)
{
    disable_raw();
    vl_line_buffer[vl_end] = '\0';
}

void vl_do_movement(int count, char key)
{
    int size = sizeof(vl_motion_table)/sizeof(MotionMap);
    for (int i = 0; i < size; i++) {
        if (vl_motion_table[i].key == key) {
            for (int j = 0; j < count; j++)
                vl_motion_table[i].func(key);
        }

    }
}

static void vl_char_search(int key)
{
    // foo, bar, tool, small!
    // ^  ^    ^     ^       l
    //               p
    //               s      ^
    // find: ',' -> '!'
    int c;
    if (key == 'f') {
        c = vl_getc();
        _vl_last_searched_char = c;
        _vl_last_searched_direction = RIGHT;

        _vl_find_next_char(RIGHT, c);
    } else if (key == 'F') {
        c = vl_getc();
        _vl_last_searched_char = c;
        _vl_last_searched_direction = LEFT;

        _vl_find_next_char(LEFT, c);
    } else if (key == ';' || key == ',') {
        if (_vl_last_searched_direction != '\0') {
            vl_direction dir = (key == ';') ?  _vl_last_searched_direction
                : -_vl_last_searched_direction;
            _vl_find_next_char(dir, _vl_last_searched_char);
        }
    }
}

static void vl_insert_mode(int ignore)
{
    vl_mode = INSERT;
}

static void vl_append_mode(int ignore)
{
    if (/*vl_point >= 0 &&*/ vl_point < vl_end)
        vl_point++;

    vl_insert_mode(ignore);
}

void vl_handle_insert(char c)
{
   if (c == '\033') {
       vl_mode = NORMAL;
       if (vl_point > 0)
           vl_point--;
   } else if (c == '\b' || c == 127) {
       _vl_delete_one_char(1);
   } else {
       memmove(&vl_line_buffer[vl_point+1],
               &vl_line_buffer[vl_point],
               vl_end - vl_point);
       vl_line_buffer[vl_point++] = c;
       vl_end++;
   }
}

static void vl_backward_char(int ignore)
{
    if (vl_point > 0)
        vl_point--;
}

static void vl_forward_char(int ignore)
{
    vl_point++;
    if (vl_point >= vl_end)
        vl_point = vl_end-1;
}

static void vl_beg_of_line(int ignore)
{
    vl_point = 0;
}

static void vl_beg_non_space(int ignore)
{
    vl_point = 0;
    while (isspace(vl_line_buffer[vl_point])) vl_point++;
}

static void vl_end_of_line(int ignore)
{
    vl_point = vl_end-1;
}

static void _vl_delete_one_char(int step)
{
    if (vl_point > 0) {
        memmove(/*dest=*/&vl_line_buffer[vl_point-1],
                /* src=*/&vl_line_buffer[vl_point],
                /*   n=*/vl_end - vl_point);
        vl_end--;
        vl_point--;
    }
}

static void _vl_delete_under_cursor(int step)
{
    // should work like this
    // abcde$ -> abcd$ -> abc$
    //     ^        ^       ^
    if (vl_point >= 0 && vl_point < vl_end) {
        memmove(/*dest=*/&vl_line_buffer[vl_point],
                /* src=*/&vl_line_buffer[vl_point+1],
                /*   n=*/vl_end - vl_point);
        vl_end--;
        if (vl_point == vl_end)
            vl_point--;
        if (vl_point < 0)
            vl_point = 0;
    }
}

static void _vl_find_next_char(int direction, char c)
/* direction: -1 for F, 1 for f */
{
    int pos   = vl_point;
    int saved = vl_point;
    bool matched = false;
    pos += direction; // skip char under the cursor

    if (vl_point > 0 || vl_point < vl_end-1) {
        while (pos >= 0 && pos < vl_end) {
            if (c == vl_line_buffer[pos]) {
                matched = true;
                break;
            }
            pos += direction;
        }
    }


    if (matched)
        vl_point = pos;
    else
        vl_point = saved;
}

static void _vl_move_fWORD(int ignore)
{
    // abcde abcde
    // ^.....^...^
    while (vl_point < vl_end-1 && !isspace(vl_line_buffer[vl_point])) vl_point++;
    while (vl_point < vl_end-1 &&  isspace(vl_line_buffer[vl_point])) vl_point++;
}

static void _vl_move_fword(int ignore)
{
    // w_oord; w_w_98
    // ^.....^.^
    // TODO: can this part be fixed, so that it doesn't require `vl_end-1
    if (vl_point < vl_end-1) {
        if (is_word_ch(vl_line_buffer[vl_point]))
            while (is_word_ch(vl_line_buffer[vl_point]) && vl_point < vl_end-1)
                vl_point++;
        else
            while (!is_word_ch(vl_line_buffer[vl_point]) &&
                    !isspace(vl_line_buffer[vl_point]) && vl_point < vl_end-1)
                vl_point++;

        while (isspace(vl_line_buffer[vl_point]) && vl_point < vl_end-1)
            vl_point++;
    }
}

static void _vl_move_bword(int ignore)
{
    if (vl_point > 0) {
        while (isspace(vl_line_buffer[vl_point-1]))
            vl_point--;

        if (is_word_ch(vl_line_buffer[vl_point-1]))
            while (vl_point > 0 && is_word_ch(vl_line_buffer[vl_point-1]))
                vl_point--;
        else
            while (vl_point > 0 && !is_word_ch(vl_line_buffer[vl_point-1])
                    && !isspace(vl_line_buffer[vl_point-1]))
                vl_point--;
    }
}

static void _vl_move_eword(int ignore)
{
    // abcdef -> abcdef
    // ^              ^
    if (vl_point < vl_end-1) {
        while (vl_point < vl_end-1 && isspace(vl_line_buffer[vl_point+1]))
            vl_point++;

        if (is_word_ch(vl_line_buffer[vl_point+1]))
            while (vl_point < vl_end-1 && is_word_ch(vl_line_buffer[vl_point+1]))
                vl_point++;
        else
            while (vl_point < vl_end-1 && !is_word_ch(vl_line_buffer[vl_point+1])
                    && !isspace(vl_line_buffer[vl_point+1]))
                vl_point++;
    }
}

static void _vl_move_eWORD(int ignore)
{
    // abcde abcde beef
    // ^...^  or  ^...^
    while (vl_point < vl_end-1 &&  isspace(vl_line_buffer[vl_point+1])) vl_point++;
    while (vl_point < vl_end-1 && !isspace(vl_line_buffer[vl_point+1])) vl_point++;
}

static void _vl_move_bWORD(int ignore)
{
    // abcde abcde
    //      .^
    while (vl_point > 0 &&  isspace(vl_line_buffer[vl_point-1])) vl_point--;
    while (vl_point > 0 && !isspace(vl_line_buffer[vl_point-1])) vl_point--;
}

void vl_handle_normal(char c)
{
    switch (c) {
        case '1': case '2': case '3':
        case '4': case '5': case '6':
        case '7': case '8': case '9': {
            int count = c - '0';
            char ch = '\0';
            while (isdigit(ch = vl_getc()))
                count = count*10 + (ch - '0');

            vl_do_movement(count, ch);

        } break;

        case 'd': {
            char motion = vl_getc();
            int start = vl_point;
            int end = -1;

            switch (motion) {
                // TODO: support for numbers: d2w
                // XXX: won't delete last character
                case 'w':
                    _vl_move_fword(c);
                    end = vl_point;
                    vl_point = start;
                    break;
                case 'W':
                    _vl_move_fWORD(c); // TODO: end = _vl_move_fWORD(c);
                    end = vl_point;
                    vl_point = start;
                    break;
            }

            if (end != -1) {
                memmove(/*dest=*/&vl_line_buffer[start],
                        /* src=*/&vl_line_buffer[end],
                        /*   n=*/end - start);
                vl_end -= (end-start);
            }

        } break;

        case 'C': {
            char ignore = 'C';
            int curr = vl_point;
            vl_end_of_line(ignore); // it moves vl_point to the end of the line
            //vl_kill_text(/*from=*/curr, /*to=*/vl_point);
            memmove(/*dest=*/&vl_line_buffer[curr],
                    /* src=*/&vl_line_buffer[vl_point],
                    /*   n=*/vl_point - curr + 1);
            vl_point = vl_end = curr;
            vl_insert_mode(ignore);
        } break;

        case 'D': {
            //     c    e
            // 0123456789$
            // abcdefghij$
            //     ^
            char ignore = 'D';
            int curr = vl_point;
            vl_end_of_line(ignore); // it moves vl_point to the end of the line
            //vl_kill_text(/*from=*/curr, /*to=*/vl_point);
            memmove(/*dest=*/&vl_line_buffer[curr],
                    /* src=*/&vl_line_buffer[vl_point],
                    /*   n=*/vl_point - curr + 1);
            vl_point = curr-1;
            vl_end = curr;

        } break;

        default: {
            vl_do_movement(1, c);
            break;
        }
    }
}

char *readline(const char *prompt)
{
    vl_init(prompt);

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

    vl_deinit();
    return vl_line_buffer;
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
 * TODO: Make vl_line_buffer and vl_out_buffer size not fixed,
 *       use malloc, and realloc.
 *
 * TODO: Replace command 'r' and 'R'
 *
 * TODO: Delete command, 'd' and "d$"
 *
 * TODO: Undo buffer
 *
 * TODO: Support for '.'
 *
 * TODO: Add support for utf8
 *
 * TODO: Support for numbers
 *
 * TODO: Motions: 'a', 'i', '$' etc. for 'd', 'c' etc.
 *
 * TODO: Tab is not wokring correctly in insert mode.
 */
