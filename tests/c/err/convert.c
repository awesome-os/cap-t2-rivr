// error: initializer: *i32 from i32 needs a cast
int main(void) {
  int* p = 5;
  return *p;
}
