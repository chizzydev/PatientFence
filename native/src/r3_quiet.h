#ifdef PF5A_R3_QUIET
static int r3_quiet_printf(const char *format,...) {(void)format;return 0;}
static int r3_quiet_flush(FILE *stream) {(void)stream;return 0;}
#define printf r3_quiet_printf
#define fflush r3_quiet_flush
#endif
