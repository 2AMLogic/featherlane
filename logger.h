#ifndef LOGGER_H_
#define LOGGER_H_

#define ANSI_COLOR_RED     "\x1b[31m"
#define ANSI_COLOR_GREEN   "\x1b[32m"
#define ANSI_COLOR_YELLOW  "\x1b[33m"
#define ANSI_COLOR_BLUE    "\x1b[34m"
#define ANSI_COLOR_MAGENTA "\x1b[35m"
#define ANSI_COLOR_CYAN    "\x1b[36m"
#define ANSI_COLOR_RESET   "\x1b[0m"

extern uint8_t verbose_logging;

void log_reset_time(void);
void log_info_line_start(void);
void log_warning_line_start(void);
void log_error_line_start(void);
void log_debug_line_start(void);
void log_line_end(void);

#include <stdio.h>

#define LOG_INFO(...) {log_info_line_start();printf(__VA_ARGS__);log_line_end();}
#define LOG_WARNING(...) {log_warning_line_start();printf(__VA_ARGS__);log_line_end();}
#define LOG_ERROR(...) {log_error_line_start();printf(__VA_ARGS__);log_line_end();}
#define LOG_DEBUG(...) {if(verbose_logging) log_debug_line_start(); if(verbose_logging) printf(__VA_ARGS__); if(verbose_logging) log_line_end();}

#endif
