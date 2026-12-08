extern const unsigned long egg_rt_game __attribute__((weak));
const unsigned long *probe(void) { return &egg_rt_game; }
