// error: struct 'S' is too large
struct S { char a[0x3fffffff]; char b[0x3fffffff]; char c[3]; };
int main(void) { return (int)sizeof(struct S); }
