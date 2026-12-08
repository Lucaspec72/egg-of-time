#include <fcntl.h>
#include <stdio.h>
const char *tcc_data_prefix = "";
int tcc_open_with_prefix(const char *filename) {
    int fd = open(filename, O_RDONLY);
    if (fd < 0 && filename[0] != '/') {
        char p[1024];
        snprintf(p, sizeof p, "%s%s", tcc_data_prefix, filename);
        fd = open(p, O_RDONLY);
    }
    return fd;
}
