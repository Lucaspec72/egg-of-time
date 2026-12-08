#ifndef SYS_UN_STUB
#define SYS_UN_STUB
#include <sys/socket.h>
#define htons(x) __builtin_bswap16(x)
#define htonl(x) __builtin_bswap32(x)
#define AF_UNIX 1
struct sockaddr_un { unsigned short sun_family; char sun_path[108]; };
#endif
