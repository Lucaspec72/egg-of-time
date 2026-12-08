#ifndef SYS_UCONTEXT_STUB
#define SYS_UCONTEXT_STUB
#include <stdint.h>
typedef struct { uint64_t pc; uint64_t sp; uint64_t regs[31]; } mcontext_t;
typedef struct { mcontext_t uc_mcontext; uint64_t extra[32]; } ucontext_t;
int getcontext(ucontext_t *uc);
int setcontext(const ucontext_t *uc);
void makecontext(ucontext_t *uc, void (*fn)(void), int argc, ...);
#define FPE_INTDIV 1
#define FPE_FLTDIV 2
#define sa_sigaction sa_handler
#endif
