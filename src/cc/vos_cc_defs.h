/* Predefined compile-time constants for V OS on-device C compiler */

static const struct define_grp stdio_defines[] = {
    {"TRUE", 1},
    {"true", 1},
    {"FALSE", 0},
    {"false", 0},
    {"O_RDONLY", O_RDONLY},
    {"O_WRONLY", O_WRONLY},
    {"O_RDWR", O_RDWR},
    {"O_CREAT", O_CREAT},
    {"O_EXCL", O_EXCL},
    {"O_TRUNC", O_TRUNC},
    {"O_APPEND", O_APPEND},
    {"SEEK_SET", LFS_SEEK_SET},
    {"SEEK_CUR", LFS_SEEK_CUR},
    {"SEEK_END", LFS_SEEK_END},
    {0, 0}
};

static const struct define_grp vos_defines[] = {
    /* Standard RGB565 colors */
    {"VOS_BLACK",   0x0000},
    {"VOS_WHITE",   0xFFFF},
    {"VOS_RED",     0xF800},
    {"VOS_GREEN",   0x07E0},
    {"VOS_BLUE",    0x001F},
    {"VOS_YELLOW",  0xFFE0},
    {"VOS_CYAN",    0x07FF},
    {"VOS_MAGENTA", 0xF81F},
    {"VOS_GRAY",    0x8410},
    {"VOS_DARK",    0x18E3},
    /* Key codes matching hal.h */
    {"VOS_KEY_UP",        0xB5},
    {"VOS_KEY_DOWN",      0xB6},
    {"VOS_KEY_LEFT",      0xB4},
    {"VOS_KEY_RIGHT",     0xB7},
    {"VOS_KEY_ENTER",     0x0A},
    {"VOS_KEY_ESC",       0xB1},
    {"VOS_KEY_BACKSPACE", 0x08},
    {"VOS_KEY_TAB",       0x09},
    {0, 0}
};

static const struct define_grp math_defines[]   = {{0, 0}};
static const struct define_grp stdlib_defines[] = {{0, 0}};
static const struct define_grp string_defines[] = {{0, 0}};
static const struct define_grp time_defines[]   = {{0, 0}};
