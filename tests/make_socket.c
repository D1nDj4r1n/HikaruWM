/* make_socket PATH: leaves a unix socket there that nobody listens on, as a
 * compositor that crashed does. */
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>

int main(int argc, char **argv) {
    struct sockaddr_un address = { .sun_family = AF_UNIX };
    if (argc != 2 || strlen(argv[1]) >= sizeof(address.sun_path)) {
        fprintf(stderr, "usage: make_socket PATH\n");
        return 1;
    }
    memcpy(address.sun_path, argv[1], strlen(argv[1]) + 1);
    const int descriptor = socket(AF_UNIX, SOCK_STREAM, 0);
    if (descriptor < 0 || bind(descriptor, (const struct sockaddr *)&address, sizeof(address)) != 0) {
        perror("make_socket");
        return 1;
    }
    return 0;
}
