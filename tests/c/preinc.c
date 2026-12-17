// flags: -include tests/c/rt.h -D PRE=7 -D DROP=1 -U DROP -std=gnu11 -fno-inline -fno-tree-vectorize -fno-tree-slp-vectorize -fno-asynchronous-unwind-tables
/* -include, -D/-U ordering, -std= and -fno-* driver options */
#ifdef DROP
#error DROP should be undefined
#endif
static int add(int a, int b) { return a + b; }
int main(void) {
  I(add(PRE, 5));
  NL;
  return 0;
}
