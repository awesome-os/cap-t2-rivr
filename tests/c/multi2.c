#include "rt.h"
int shared[4] = {1, 2, 3};
const char* label = "label ";
extern int common_;
static int hidden = 100;
static int helper(void) { return hidden += 7; }
int called(int);
int (*hook)(int) = called;
int other(int v) {
  common_ *= 2;
  return helper() + v;
}
struct Pair {
  long long a;
  double b;
};
struct Pair swap(struct Pair p) {
  struct Pair r = {(long long)p.b, (double)p.a};
  return r;
}
