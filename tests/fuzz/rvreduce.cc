// rivr - test harness: reduces a rivr program while a test command still
// succeeds on it (exit 0: the program still shows the failure). It removes
// blocks, whole and their braces alone, and runs of lines of halving
// lengths until nothing more can go, as delta debugging's ddmin (Zeller,
// Hildebrandt, "Simplifying and Isolating Failure-Inducing Input", IEEE
// TSE 28(2), 2002), with the candidates following the block structure.
// Copyright (C) 2026 René Rebe <rene@exactco.de>
// SPDX-License-Identifier: GPL-2.0-only
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

static std::vector<std::string> lines;
static std::vector<bool> gone;
static const char* file;
static std::string cmd;
static int tests;

static void write() {
  FILE* f = fopen(file, "w");
  if (!f) {
    perror(file);
    exit(1);
  }
  for (size_t i = 0; i < lines.size(); i++)
    if (!gone[i])
      fprintf(f, "%s\n", lines[i].c_str());
  fclose(f);
}

static int braces(const std::string& s) {
  int n = 0;
  bool str = false;
  for (size_t i = 0; i < s.size(); i++)
    if (s[i] == '\\')
      i++;
    else if (s[i] == '"')
      str = !str;
    else if (!str)
      n += s[i] == '{' ? 1 : s[i] == '}' ? -1
                                         : 0;
  return n;
}

// a for, while, if or else whose statement is the next line
static bool header(const std::string& s) {
  size_t a = s.find_first_not_of(" \t"), e = s.find_last_not_of(" \t");
  if (a == std::string::npos)
    return false;
  std::string t = s.substr(a, e - a + 1);
  if (t == "else" || (t.size() > 5 && t.compare(t.size() - 5, 5, " else") == 0))
    return true;
  size_t colon = t.find(": ");  // a label
  if (colon != std::string::npos && t.find_first_of(" (") > colon)
    t = t.substr(colon + 2);
  bool kw = t.compare(0, 5, "for (") == 0 || t.compare(0, 4, "if (") == 0 || t.compare(0, 7, "while (") == 0 ||
            t.compare(0, 9, "else if (") == 0 || t.compare(0, 12, "inline for (") == 0;
  return kw && t.back() == ')';
}

// whether the lines [a, b) are whole statements: their braces nest, and
// they neither end with a header nor follow one (it would take the next
// statement as its own, a program that means something else)
static bool whole(size_t a, size_t b) {
  int depth = 0;
  size_t last = lines.size();
  for (size_t i = a; i < b; i++) {
    if (gone[i])
      continue;
    depth += braces(lines[i]);
    if (depth < 0)
      return false;
    last = i;
  }
  if (depth || last == lines.size() || header(lines[last]))
    return false;
  for (size_t i = a; i-- > 0;)
    if (!gone[i])
      return !header(lines[i]);
  return true;
}

// the lines [a, b) and optionally line c removed: kept if the test still succeeds
static bool tryRemove(size_t a, size_t b, size_t c) {
  std::vector<bool> old = gone;
  bool any = false;
  for (size_t i = a; i < b; i++)
    any |= !gone[i], gone[i] = true;
  if (c < lines.size())
    any |= !gone[c], gone[c] = true;
  if (!any)
    return false;
  write();
  tests++;
  if (system(cmd.c_str()) == 0)
    return true;
  gone = old;
  return false;
}

int main(int argc, char** argv) {
  if (argc != 3) {
    fprintf(stderr, "usage: rvreduce FILE.rv COMMAND\nreduces FILE.rv in place while COMMAND (a shell command) exits with 0\n");
    return 2;
  }
  file = argv[1];
  cmd = argv[2];
  FILE* f = fopen(file, "r");
  if (!f) {
    perror(file);
    return 1;
  }
  std::string l;
  for (int c; (c = fgetc(f)) != EOF;)
    if (c == '\n')
      lines.push_back(l), l.clear();
    else if (c != '\r')
      l += (char)c;
  if (!l.empty())
    lines.push_back(l);
  fclose(f);
  gone.assign(lines.size(), false);
  if (system(cmd.c_str()) != 0) {
    fprintf(stderr, "rvreduce: the command fails on the unreduced file\n");
    return 1;
  }
  // the line that closes the block a line opens
  size_t n = lines.size();
  std::vector<size_t> close(n, n), depth(n, 0), open;
  size_t deepest = 0;
  for (size_t i = 0; i < n; i++) {
    int b = braces(lines[i]);
    if (b > 0) {
      depth[i] = open.size();
      deepest = depth[i] > deepest ? depth[i] : deepest;
      open.push_back(i);
    }
    if (b < 0 && !open.empty())
      close[open.back()] = i, open.pop_back();
  }
  for (bool changed = true; changed;) {
    changed = false;
    // blocks whole, the outer ones first and of those the last (the callers
    // come last: once they go, what they called can)
    for (size_t d = 0; d <= deepest; d++)
      for (size_t i = n; i-- > 0;)
        if (close[i] < n && depth[i] == d && !gone[i] && whole(i, close[i] + 1))
          changed |= tryRemove(i, close[i] + 1, n);
    // runs of lines from the end (the callers come last), the longest first
    for (size_t len = n / 2 ? n / 2 : 1; len >= 1; len /= 2)
      for (size_t e = n; e > 0; e -= e < len ? e : len)
        if (whole(e < len ? 0 : e - len, e))
          changed |= tryRemove(e < len ? 0 : e - len, e, n);
    // the braces of a block alone
    for (size_t i = 0; i < n; i++)
      if (close[i] < n && !gone[i] && whole(i, close[i] + 1))
        changed |= tryRemove(i, i + 1, close[i]);
    size_t left = 0;
    for (size_t i = 0; i < n; i++)
      left += !gone[i];
    fprintf(stderr, "rvreduce: %zu of %zu lines, %d tests\n", left, n, tests);
  }
  write();
  return 0;
}
