#ifndef NEON_PROGRAMS_H
#define NEON_PROGRAMS_H

typedef void (*program_main_t)(void);

struct program {
    const char *name;
    const char *description;
    program_main_t main;
};

const struct program *program_find(const char *name);
void program_list(void);

#endif
