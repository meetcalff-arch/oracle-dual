#pragma once
#include <stdio.h>
#include <stdlib.h>
#include <sys/types.h>

static inline ssize_t oracle_getline(char **line, size_t *cap, FILE *f)
{
    if (!line || !cap || !f) return -1;
    if (!*line || *cap == 0) {
        *cap = 128;
        *line = (char *)malloc(*cap);
        if (!*line) return -1;
    }
    size_t len = 0;
    int c;
    while ((c = fgetc(f)) != EOF) {
        if (len + 2 > *cap) {
            char *p = (char *)realloc(*line, *cap * 2);
            if (!p) return -1;
            *line = p;
            *cap *= 2;
        }
        (*line)[len++] = (char)c;
        if (c == '\n') break;
    }
    if (len == 0) return -1;
    (*line)[len] = 0;
    return (ssize_t)len;
}

#define getline oracle_getline
