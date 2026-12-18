#pragma once

/* Prints "PANIC [file:line] msg" over UART and spins forever. */
void panic(const char *file, int line, const char *fmt, ...)
    __attribute__((noreturn));

#define KPANIC(...) panic(__FILE__, __LINE__, __VA_ARGS__)
