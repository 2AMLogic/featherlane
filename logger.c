#include <stdint.h>

#include "stdbridge.h"
#include "logger.h"

static uint64_t log_start_time = 0;
uint8_t verbose_logging = 1;

void log_reset_time(void) {
    log_start_time = b_time();
}

void log_print_timestamp() {
    uint64_t diff = b_time() - log_start_time;
    uint64_t hours = diff / 60 / 60;
    uint64_t mins = (diff - hours * 60 * 60) / 60;
    uint64_t secs = diff - hours * 60 * 60 - mins * 60;
    printf("%lu:", hours);
    putchar('0' + mins / 10);
    putchar('0' + mins % 10);
    putchar(':');
    putchar('0' + secs / 10);
    putchar('0' + secs % 10);
}

void log_info_line_start(void) {
    putchar('[');
    printf(ANSI_COLOR_BLUE);
    printf("INFO");
    printf(ANSI_COLOR_RESET);
    putchar(' ');
    log_print_timestamp();
    putchar(']');
    putchar(' ');
}

void log_warning_line_start(void) {
    printf(ANSI_COLOR_YELLOW);
    printf("[WARN ");
    log_print_timestamp();
    putchar(']');
    putchar(' ');
}

void log_error_line_start(void) {
    printf(ANSI_COLOR_RED);
    printf("[ERROR ");
    log_print_timestamp();
    putchar(']');
    putchar(' ');
}

void log_debug_line_start(void) {
    printf(ANSI_COLOR_CYAN);
    printf("[DEBUG ");
    log_print_timestamp();
    putchar(']');
    putchar(' ');
}

void log_line_end(void) {
    printf(ANSI_COLOR_RESET);
    putchar(13);
    putchar(10);
}
