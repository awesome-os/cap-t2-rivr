// modes: obj jit
// with: tests/c/multi2.c
/* two files: external linkage between them, statics of the same names */
#include "rt.h"
extern int shared[];
extern const char* label;
int common_;
static int hidden = 1;
static int helper(void) { return hidden++; }
int other(int);
struct Pair {
  long long a;
  double b;
};
struct Pair swap(struct Pair p);
extern int (*hook)(int);
int called(int v) { return v + helper(); }
int main(void) {
  common_ = 3;
  I(other(4)); I(shared[2]); putstr(label); I(hidden); I(helper()); I(common_);
  struct Pair p = swap((struct Pair){2, 5.0});
  I(p.a); putd(p.b); I(hook(10)); I(hook == called); NL;
  return 0;
}
