/* what the C tests print with: tests/c/rt.rv, or rt.c for the system's compiler */
void puti(long long v);
void putu(unsigned long long v);
void putd(double v);
void putstr(const char* s);
#define I(x) puti((long long)(x))
#define U(x) putu((unsigned long long)(x))
#define NL putstr("\n")
