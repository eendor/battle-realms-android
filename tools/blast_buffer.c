#include <string.h>
#include "vendor/blast/blast.h"

typedef struct { unsigned char *pos; unsigned remaining; } Output;

static unsigned no_more_input(void *unused, unsigned char **data) {
    (void)unused;
    (void)data;
    return 0;
}

static int append(void *context, unsigned char *data, unsigned size) {
    Output *out = context;
    if (size > out->remaining) return 1;
    memcpy(out->pos, data, size);
    out->pos += size;
    out->remaining -= size;
    return 0;
}

int expand_member(unsigned char *src, unsigned size, unsigned char *dst, unsigned capacity) {
    Output out = {dst, capacity};
    int status = blast(no_more_input, NULL, append, &out, &size, &src);
    return status == 0 && out.remaining == 0 && size == 0;
}
