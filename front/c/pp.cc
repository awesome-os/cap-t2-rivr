// rivr - C preprocessor (C11 5.1.1.2 and 6.10)
// Copyright (C) 2026 René Rebe <rene@exactco.de>
// SPDX-License-Identifier: GPL-2.0-only
#include "c.h"
#include "codegen/target.h"
#include "comp/compile.h"
#include <sys/stat.h>
#include <unistd.h>

void cError(const Loc& l, const char* fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  verrorAt(l, fmt, ap);
  va_end(ap);
  exitOnErrors();
  fatal("internal: error not counted");
}

namespace {

struct Punct {
  const char* s;
  u16 k;
};
// the longest first
const Punct puncts[] = {
    {"...", T_ELLIPSIS}, {"<<=", T_SHLEQ}, {">>=", T_SHREQ}, {"->", C_ARROW}, {"++", C_INC}, {"--", C_DEC}, {"<<", T_SHL}, {">>", T_SHR}, {"<=", T_LE}, {">=", T_GE}, {"==", T_EQ}, {"!=", T_NE}, {"&&", T_ANDAND}, {"||", T_OROR}, {"*=", T_STAREQ}, {"/=", T_SLASHEQ}, {"%=", T_PERCENTEQ}, {"+=", T_PLUSEQ}, {"-=", T_MINUSEQ}, {"&=", T_AMPEQ}, {"^=", T_CARETEQ}, {"|=", T_PIPEEQ}, {"##", C_PASTE}, {"[", T_LBRACK}, {"]", T_RBRACK}, {"(", T_LPAREN}, {")", T_RPAREN}, {"{", T_LBRACE}, {"}", T_RBRACE}, {".", T_DOT}, {"&", T_AMP}, {"*", T_STAR}, {"+", T_PLUS}, {"-", T_MINUS}, {"~", T_TILDE}, {"!", T_BANG}, {"/", T_SLASH}, {"%", T_PERCENT}, {"<", T_LT}, {">", T_GT}, {"^", T_CARET}, {"|", T_PIPE}, {"?", C_QUEST}, {":", T_COLON}, {";", T_SEMI}, {"=", T_ASSIGN}, {",", T_COMMA}, {"#", C_HASH}};

bool idStart(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c == '$' || (u8)c >= 0x80; }
bool isDigit(char c) { return c >= '0' && c <= '9'; }

// the tokens of a text; lines joined by a backslash count as one
struct Lexer {
  const char* p;
  const char* end;
  Loc loc;
  const char* line;
  StrBuf buf;

  Lexer(const char* t, u32 n, u32 file) : p(t), end(t + n), line(t) {
    loc.file = (u16)file;
    loc.line = 1;
  }
  void splice() {
    while (p + 1 < end && *p == '\\' && (p[1] == '\n' || (p[1] == '\r' && p + 2 < end && p[2] == '\n'))) {
      p += p[1] == '\n' ? 2 : 3;
      loc.line++;
      line = p;
    }
  }
  char cur() {
    splice();
    return p < end ? *p : 0;
  }
  void take() { buf.put(*p++); }
  bool starts(const char* s) {
    const char* q = p;
    for (; *s; s++, q++)
      if (q >= end || *q != *s)
        return false;
    return true;
  }
  void quoted(char q) {
    take();
    while (cur() && *p != q && *p != '\n') {
      if (*p == '\\' && p + 1 < end) {
        take();
        cur();
      }
      take();
    }
    if (cur() == q)
      take();
  }
  bool next(CTok& t) {
    t = CTok();
    t.nl = p == line && loc.line == 1;
    for (;;) {
      char c = cur();
      if (!c && p >= end)
        return false;
      if (c == '\n') {
        p++;
        loc.line++;
        line = p;
        t.nl = true;
      } else if (c == ' ' || (c >= '\t' && c <= '\r')) {
        p++;
        t.sp = true;
      } else if (starts("//")) {
        while (cur() && *p != '\n')
          p++;
      } else if (starts("/*")) {
        for (p += 2; p < end && !starts("*/"); p++)
          if (*p == '\n') {
            loc.line++;
            line = p + 1;
          }
        p += p < end ? 2 : 0;
        t.sp = true;
      } else {
        break;
      }
    }
    loc.col = (u32)(p - line) + 1;
    t.loc = loc;
    buf.clear();
    char c = *p;
    // a string's or character's prefix
    u32 pre = c == 'L' || c == 'U' || c == 'u' ? (starts("u8") ? 2 : 1) : 0;
    if (pre && p + pre < end && (p[pre] == '"' || (p[pre] == '\'' && pre == 1)))
      while (pre--)
        take();
    c = *p;
    if (c == '"' || c == '\'') {
      quoted(c);
      t.k = buf.size() > 1 && buf.back() == c ? (c == '"' ? (u16)T_STR : (u16)C_CHAR) : (u16)C_OTHER;
    } else if (idStart(c)) {
      while (idStart(cur()) || isDigit(*p))
        take();
      t.k = T_IDENT;
    } else if (isDigit(c) || (c == '.' && p + 1 < end && isDigit(p[1]))) {
      while (idStart(cur()) || isDigit(*p) || *p == '.') {
        bool e = *p == 'e' || *p == 'E' || *p == 'p' || *p == 'P';
        take();
        if (e && (cur() == '+' || *p == '-'))
          take();
      }
      t.k = C_NUM;
    } else {
      t.k = C_OTHER;
      for (const Punct& x : puncts)
        if (starts(x.s)) {
          t.k = x.k;
          buf.put(x.s);
          p += buf.size();
          break;
        }
      if (t.k == C_OTHER)
        take();
    }
    t.s = buf.intern();
    return true;
  }
};

enum Special : u8 { SP_NONE,
                    SP_FILE,
                    SP_LINE,
                    SP_COUNTER,
                    SP_DATE,
                    SP_TIME };

struct Macro {
  bool func = false, dots = false, busy = false;
  u8 special = SP_NONE;
  Vec<Sym> params;  // the last one takes the variable arguments (dots)
  Vec<CTok> body;
};

struct File {
  const char* path;
  Vec<CTok> toks;
  struct Cond {
    bool taken, els;
  };
  Vec<Cond> conds;
};

struct PP {
  const Vec<const char*>& dirs;
  Vec<Macro*> macros;  // by name
  Arena A;
  // where tokens come from, innermost last: files, macro expansions and
  // tokens put back; a barrier's end is the end of the input
  struct Src {
    static constexpr bool relocatable = true;
    const CTok* p = nullptr;
    u32 n = 0, at = 0;
    Macro* m = nullptr;
    File* f = nullptr;
    bool barrier = false;
  };
  Vec<Src> srcs;
  Vec<Sym> once;
  u32 counter = 0, depth = 0;
  Sym sDefined, sVaArgs, sVaOpt, sHasInclude, sHasNext;

  explicit PP(const Vec<const char*>& d) : dirs(d) {
    sDefined = strtab.intern("defined");
    sVaArgs = strtab.intern("__VA_ARGS__");
    sVaOpt = strtab.intern("__VA_OPT__");
    sHasInclude = strtab.intern("__has_include");
    sHasNext = strtab.intern("__has_include_next");
    special("__FILE__", SP_FILE);
    special("__LINE__", SP_LINE);
    special("__COUNTER__", SP_COUNTER);
    special("__DATE__", SP_DATE);
    special("__TIME__", SP_TIME);
  }
  void special(const char* n, u8 k) {
    Macro* m = A.make<Macro>();
    m->special = k;
    define(strtab.intern(n), m);
  }
  void define(Sym s, Macro* m) {
    if (macros.n <= s)
      macros.resize(s + 1);
    macros[s] = m;
  }
  Macro* macro(Sym s) { return s < macros.n ? macros[s] : nullptr; }
  static bool is(const CTok& t, const char* s) { return t.k == T_IDENT && std::string_view(S(t.s)) == s; }

  // --- input ---
  void push(Vec<CTok>& v, Macro* m, bool barrier = false) {
    Src& s = srcs.add();
    Slice<CTok> k = A.slice(v);
    s.p = k.p;
    s.n = k.n;
    s.m = m;
    s.barrier = barrier;
    if (m)
      m->busy = true;
  }
  void back(const CTok& t) {
    Vec<CTok> v;
    v.push(t);
    push(v, nullptr);
  }
  CTok raw() {
    while (srcs.n) {
      Src& s = srcs.back();
      if (s.at < s.n)
        return s.p[s.at++];
      if (s.barrier)
        break;
      if (s.f) {
        if (s.f->conds.n)
          cError(s.n ? s.p[s.n - 1].loc : Loc(), "unterminated #if");
        depth--;
      }
      if (s.m)
        s.m->busy = false;
      srcs.pop();
    }
    return CTok();
  }
  // the rest of a directive's line
  void restOfLine(Vec<CTok>& out) {
    Src& s = srcs.back();
    while (s.at < s.n && !s.p[s.at].nl)
      out.push(s.p[s.at++]);
  }

  void readFileToks(const char* path, File* f) {
    SrcFile sf;
    sf.name = path;
    u32 len;
    sf.text = readFile(path, len);
    sf.len = len;
    sf.owned = true;
    sf.imported = srcFiles.n > 0;
    srcFiles.push(sf);
    f->path = path;
    Lexer lx(sf.text, sf.len, srcFiles.n - 1);
    CTok t;
    while (lx.next(t))
      f->toks.push(t);
  }
  void include(const char* path, const Loc& l) {
    // a header of mutually including files without guards
    const u32 maxDepth = 200;
    if (++depth > maxDepth)
      cError(l, "#include nested too deeply");
    File* f = A.make<File>();
    readFileToks(path, f);
    Src& s = srcs.add();
    s.p = f->toks.p;
    s.n = f->toks.n;
    s.f = f;
  }
  static bool exists(const char* p) {
    struct stat st;
    return stat(p, &st) == 0 && !S_ISDIR(st.st_mode);
  }
  // the header's path: the includer's directory for "name", then the search
  // path; after: the directories behind the includer's (#include_next)
  const char* find(std::string_view name, bool quote, const char* from, bool after) {
    StrBuf b;
    if (name.size() && name[0] == '/') {
      b.put(name);
      return exists(b.c_str()) ? S(b.intern()) : nullptr;
    }
    std::string_view dir(from);
    size_t cut = dir.rfind('/');
    dir = cut == std::string_view::npos ? std::string_view(".") : dir.substr(0, cut);
    if (quote && !after) {
      b.put(dir).put('/').put(name);
      if (exists(b.c_str()))
        return S(b.intern());
    }
    u32 k = 0;
    if (after)
      while (k < dirs.n && std::string_view(dirs[k++]) != dir)
        ;
    for (; k < dirs.n; k++) {
      b.clear();
      b.put(dirs[k]).put('/').put(name);
      if (exists(b.c_str()))
        return S(b.intern());
    }
    return nullptr;
  }
  File* curFile() {
    for (u32 k = srcs.n; k-- > 0;)
      if (srcs[k].f)
        return srcs[k].f;
    return nullptr;
  }
  // a header's name: "x", <x> or a macro giving one
  bool headerName(Vec<CTok>& v, StrBuf& name, bool& quote) {
    if (v.n && v[0].k != T_STR && v[0].k != T_LT) {
      Vec<CTok> e;
      expandAll(v, e);
      v = std::move(e);
    }
    if (!v.n)
      return false;
    quote = v[0].k == T_STR;
    if (quote) {
      std::string_view s = S(v[0].s);
      name.put(s.substr(1, s.size() - 2));
      return true;
    }
    if (v[0].k != T_LT)
      return false;
    u32 k = 1;
    for (; k < v.n && v[k].k != T_GT; k++) {
      if (k > 1 && v[k].sp)
        name.put(' ');
      name.put(S(v[k].s));
    }
    return k < v.n;
  }

  // --- macro expansion ---
  CTok mkTok(const CTok& at, u16 k, std::string_view s) {
    CTok t = at;
    t.k = k;
    t.s = strtab.intern(s);
    t.noexp = false;
    return t;
  }
  void spell(const Vec<CTok>& v, StrBuf& b) {
    for (u32 k = 0; k < v.n; k++) {
      if (k && (v[k].sp || v[k].nl))
        b.put(' ');
      b.put(S(v[k].s));
    }
  }
  static void quoteTo(std::string_view s, StrBuf& b) {
    for (char c : s) {
      if (c == '"' || c == '\\')
        b.put('\\');
      b.put(c);
    }
  }
  CTok stringize(const Vec<CTok>& v, const CTok& at) {
    StrBuf b;
    b.put('"');
    for (u32 k = 0; k < v.n; k++) {
      if (k && (v[k].sp || v[k].nl))
        b.put(' ');
      if (v[k].k == T_STR || v[k].k == C_CHAR)
        quoteTo(S(v[k].s), b);
      else
        b.put(S(v[k].s));
    }
    b.put('"');
    return mkTok(at, T_STR, b.sv());
  }
  void paste(CTok& a, const CTok& b) {
    StrBuf s;
    s.put(S(a.s)).put(S(b.s));
    const char* text = S(s.intern());
    Lexer lx(text, s.size(), a.loc.file);
    CTok t, more;
    if (!lx.next(t) || lx.next(more))
      cError(a.loc, "pasting \"%s\" and \"%s\" does not give a token", S(a.s), S(b.s));
    t.loc = a.loc;
    t.sp = a.sp;
    t.nl = a.nl;
    a = t;
  }
  // v with all its macros replaced, as if it were the rest of the input
  void expandAll(Vec<CTok>& v, Vec<CTok>& out) {
    push(v, nullptr, true);
    u32 base = srcs.n;
    for (CTok t = next(); t.k != T_EOF; t = next())
      out.push(t);
    while (srcs.n >= base) {
      if (srcs.back().m)
        srcs.back().m->busy = false;
      srcs.pop();
    }
  }
  void args(Macro* m, const CTok& name, Vec<Vec<CTok>>& out) {
    out.add();
    u32 nest = 0;
    for (;;) {
      CTok t = raw();
      if (t.k == T_EOF)
        cError(name.loc, "unterminated call of macro '%s'", S(name.s));
      if (t.k == T_RPAREN && !nest)
        break;
      if (t.k == T_COMMA && !nest && !(m->dots && out.n == m->params.n)) {
        out.add();
        continue;
      }
      nest += t.k == T_LPAREN;
      nest -= t.k == T_RPAREN;
      out.back().push(t);
    }
    if (!m->params.n && out.n == 1 && !out[0].n)
      out.clear();
    if (m->dots && out.n + 1 == m->params.n)
      out.add();
    if (out.n != m->params.n)
      cError(name.loc, "macro '%s' needs %u arguments, %u given", S(name.s), m->params.n, out.n);
  }
  i32 param(Macro* m, const CTok& t) {
    if (t.k == T_IDENT)
      for (u32 k = 0; k < m->params.n; k++)
        if (m->params[k] == t.s)
          return (i32)k;
    return -1;
  }
  // the body [from, to) with the arguments in place (6.10.3)
  void subst(Macro* m, u32 from, u32 to, Vec<Vec<CTok>>& av, Vec<CTok>& out) {
    const Vec<CTok>& b = m->body;
    bool glue = false;     // the next token joins the last one
    bool nothing = false;  // ... which was an empty argument
    auto add = [&](const CTok& t) {
      if (glue && out.n && !nothing)
        paste(out.back(), t);
      else
        out.push(t);
      glue = nothing = false;
    };
    for (u32 k = from; k < to; k++) {
      const CTok& t = b[k];
      if (t.k == C_HASH && m->func && k + 1 < to && param(m, b[k + 1]) >= 0) {
        add(stringize(av[(u32)param(m, b[++k])], t));
        continue;
      }
      if (t.k == C_PASTE && k > from) {
        glue = true;
        // GNU: ", ## args" drops the comma without arguments
        i32 p = k + 1 < to ? param(m, b[k + 1]) : -1;
        if (m->dots && p == (i32)m->params.n - 1 && out.n && out.back().k == T_COMMA) {
          k++;
          glue = false;
          if (!av[(u32)p].n)
            out.pop();
          else
            for (const CTok& x : av[(u32)p])
              out.push(x);
        }
        continue;
      }
      if (m->dots && t.k == T_IDENT && t.s == sVaOpt && k + 1 < to && b[k + 1].k == T_LPAREN) {
        u32 nest = 0, e = k + 1;
        for (; e < to; e++) {
          nest += b[e].k == T_LPAREN;
          if (b[e].k == T_RPAREN && !--nest)
            break;
        }
        if (av.back().n)
          subst(m, k + 2, e, av, out);
        k = e;
        continue;
      }
      i32 p = param(m, t);
      if (p < 0) {
        add(t);
        continue;
      }
      Vec<CTok>& a = av[(u32)p];
      bool joined = glue || (k + 1 < to && b[k + 1].k == C_PASTE);
      Vec<CTok> e;
      if (!joined)
        expandAll(a, e);
      const Vec<CTok>& v = joined ? a : e;
      if (!v.n) {
        // an empty operand of ##: the other one stays as it is
        nothing = k + 1 < to && b[k + 1].k == C_PASTE && !(glue && out.n && !nothing);
        glue = false;
        continue;
      }
      for (u32 j = 0; j < v.n; j++) {
        CTok x = v[j];
        if (!j) {
          x.sp = t.sp;
          add(x);
        } else {
          out.push(x);
        }
      }
    }
  }
  bool expand(const CTok& t, Macro* m) {
    Vec<CTok> out;
    if (m->special) {
      StrBuf b;
      u16 k = T_STR;
      switch (m->special) {
      case SP_FILE:
        b.put('"');
        quoteTo(srcFiles[t.loc.file].name, b);
        b.put('"');
        break;
      case SP_LINE:
        b.putU64(t.loc.line);
        k = C_NUM;
        break;
      case SP_COUNTER:
        b.putU64(counter++);
        k = C_NUM;
        break;
      // builds stay reproducible
      case SP_DATE: b.put("\"Jan  1 1970\""); break;
      default: b.put("\"00:00:00\""); break;
      }
      out.push(mkTok(t, k, b.sv()));
      push(out, nullptr);
      return true;
    }
    Vec<Vec<CTok>> av;
    if (m->func) {
      CTok n = raw();
      if (n.k != T_LPAREN) {
        if (n.k != T_EOF)
          back(n);
        return false;
      }
      args(m, t, av);
    }
    subst(m, 0, m->body.n, av, out);
    for (CTok& x : out) {
      x.loc = t.loc;
      x.nl = false;
    }
    if (out.n)
      out[0].sp = t.sp, out[0].nl = t.nl;
    push(out, m);
    return true;
  }
  CTok next() {
    for (;;) {
      CTok t = raw();
      if (t.k == C_HASH && t.nl && srcs.n && srcs.back().f) {
        directive();
        continue;
      }
      Macro* m = t.k == T_IDENT && !t.noexp ? macro(t.s) : nullptr;
      if (!m)
        return t;
      if (m->busy) {
        t.noexp = true;
        return t;
      }
      if (!expand(t, m))
        return t;
    }
  }

  // --- #if expressions (6.10.1) ---
  struct Val {
    u64 v = 0;
    bool uns = false;
  };
  struct Cond {
    const Vec<CTok>& t;
    u32 at = 0;
    Loc loc;
    u16 k() { return at < t.n ? t[at].k : (u16)T_EOF; }
    Val prim() {
      Val r;
      if (at >= t.n)
        cError(loc, "#if without an expression");
      const CTok& x = t[at++];
      switch (x.k) {
      case T_LPAREN:
        r = tern();
        if (k() != T_RPAREN)
          cError(x.loc, "expected ')' in #if");
        at++;
        return r;
      case T_MINUS:
        r = prim();
        r.v = 0 - r.v;
        return r;
      case T_PLUS: return prim();
      case T_TILDE:
        r = prim();
        r.v = ~r.v;
        return r;
      case T_BANG:
        r.v = !prim().v;
        return r;
      case T_IDENT: return r;  // not a macro: 0
      case C_NUM: {
        char* e;
        r.v = strtoull(S(x.s), &e, 0);
        for (; *e; e++) {
          r.uns |= *e == 'u' || *e == 'U';
          if (*e != 'u' && *e != 'U' && *e != 'l' && *e != 'L')
            cError(x.loc, "'%s' is no integer constant", S(x.s));
        }
        r.uns |= (i64)r.v < 0;
        return r;
      }
      case C_CHAR: {
        const char* s = S(x.s);
        while (*s != '\'')
          s++;
        s++;
        r.v = (u64)(i64)(*s == '\\' ? cEscape(s) : *s);
        return r;
      }
      default: cError(x.loc, "'%s' is not valid in #if", S(x.s));
      }
    }
    Val bin(int min) {
      Val a = prim();
      for (;;) {
        u16 op = k();
        int p = op >= T_COUNT ? 0 : cPrec(op);
        if (!p || p < min)
          return a;
        at++;
        Val b = bin(p + 1);
        bool u = a.uns || b.uns;
        i64 x = (i64)a.v, y = (i64)b.v;
        if ((op == T_SLASH || op == T_PERCENT) && !y) {
          // in a part not evaluated it is no error
          a.v = 0;
          continue;
        }
        switch (op) {
        case T_STAR: a.v *= b.v; break;
        case T_SLASH:
          a.v = u ? a.v / b.v : y == -1 ? 0 - a.v
                                        : (u64)(x / y);
          break;
        case T_PERCENT:
          a.v = u ? a.v % b.v : y == -1 ? 0
                                        : (u64)(x % y);
          break;
        case T_PLUS: a.v += b.v; break;
        case T_MINUS: a.v -= b.v; break;
        case T_SHL: a.v <<= b.v & 63; break;
        case T_SHR: a.v = a.uns ? a.v >> (b.v & 63) : (u64)(x >> (b.v & 63)); break;
        case T_LT: a.v = u ? a.v < b.v : x < y; break;
        case T_LE: a.v = u ? a.v <= b.v : x <= y; break;
        case T_GT: a.v = u ? a.v > b.v : x > y; break;
        case T_GE: a.v = u ? a.v >= b.v : x >= y; break;
        case T_EQ: a.v = a.v == b.v; break;
        case T_NE: a.v = a.v != b.v; break;
        case T_AMP: a.v &= b.v; break;
        case T_CARET: a.v ^= b.v; break;
        case T_PIPE: a.v |= b.v; break;
        case T_ANDAND: a.v = a.v && b.v; break;
        default: a.v = a.v || b.v; break;
        }
        a.uns = u && p != cPrec(T_EQ) && p != cPrec(T_LT) && op != T_ANDAND && op != T_OROR;
      }
    }
    Val tern() {
      Val c = bin(1);
      if (k() != C_QUEST)
        return c;
      at++;
      Val a = tern();
      if (k() != T_COLON)
        cError(loc, "expected ':' in #if");
      at++;
      Val b = tern();
      a.uns = b.uns = a.uns || b.uns;
      return c.v ? a : b;
    }
  };
  bool condition(const Loc& l) {
    Vec<CTok> v, w, e;
    restOfLine(v);
    for (u32 k = 0; k < v.n; k++) {
      bool def = v[k].k == T_IDENT && v[k].s == sDefined, after = v[k].k == T_IDENT && v[k].s == sHasNext,
           inc = after || (v[k].k == T_IDENT && v[k].s == sHasInclude);
      if (!def && !inc) {
        w.push(v[k]);
        continue;
      }
      CTok at = v[k];
      bool paren = k + 1 < v.n && v[k + 1].k == T_LPAREN, yes;
      k += 1 + paren;
      if (def) {
        if (k >= v.n || v[k].k != T_IDENT)
          cError(at.loc, "expected a name after 'defined'");
        yes = macro(v[k].s) || v[k].s == sHasInclude || v[k].s == sHasNext;
        k += paren;
      } else {
        Vec<CTok> h;
        for (u32 nest = 0; k < v.n && (v[k].k != T_RPAREN || nest); k++) {
          nest += v[k].k == T_LPAREN;
          nest -= v[k].k == T_RPAREN;
          h.push(v[k]);
        }
        StrBuf name;
        bool quote = false;
        yes = headerName(h, name, quote) && find(name.sv(), quote, curFile()->path, after);
      }
      w.push(mkTok(at, C_NUM, yes ? "1" : "0"));
    }
    expandAll(w, e);
    Cond c{e, 0, l};
    Val r = c.tern();
    if (c.at < e.n)
      cError(e[c.at].loc, "'%s' is not valid in #if", S(e[c.at].s));
    return r.v != 0;
  }
  // skips to the branch of the conditional that is taken, or its end
  void skip() {
    Src& s = srcs.back();
    u32 nest = 0;
    while (s.at < s.n) {
      const CTok& h = s.p[s.at++];
      if (h.k != C_HASH || !h.nl || s.at >= s.n || s.p[s.at].nl)
        continue;
      const CTok& d = s.p[s.at];
      if (is(d, "if") || is(d, "ifdef") || is(d, "ifndef")) {
        nest++;
      } else if (is(d, "endif")) {
        if (!nest--) {
          s.at++;
          s.f->conds.pop();
          return;
        }
      } else if (!nest && (is(d, "elif") || is(d, "else"))) {
        s.at++;
        File* f = s.f;
        if (is(d, "else")) {
          f->conds.back().els = true;
          if (!f->conds.back().taken) {
            f->conds.back().taken = true;
            return;
          }
        } else if (!f->conds.back().taken && condition(d.loc)) {
          f->conds.back().taken = true;
          return;
        }
      }
    }
  }

  void defineLine(Vec<CTok>& v, const Loc& l) {
    if (!v.n || v[0].k != T_IDENT)
      cError(l, "#define needs a name");
    Macro* m = A.make<Macro>();
    u32 k = 1;
    if (k < v.n && v[k].k == T_LPAREN && !v[k].sp) {
      m->func = true;
      for (k++; k < v.n && v[k].k != T_RPAREN; k++) {
        if (v[k].k == T_COMMA)
          continue;
        if (v[k].k == T_ELLIPSIS) {
          m->dots = true;
          // GNU: "args..." names them
          if (k && v[k - 1].k == T_IDENT && m->params.n)
            continue;
          m->params.push(sVaArgs);
        } else if (v[k].k == T_IDENT) {
          m->params.push(v[k].s);
        } else {
          cError(v[k].loc, "expected a parameter name");
        }
      }
      if (k++ >= v.n)
        cError(l, "expected ')' after the parameters of macro '%s'", S(v[0].s));
    }
    for (; k < v.n; k++)
      m->body.push(v[k]);
    define(v[0].s, m);
  }

  void directive() {
    Src& s = srcs.back();
    File* f = s.f;
    if (s.at >= s.n || s.p[s.at].nl)
      return;
    CTok d = s.p[s.at++];
    Vec<CTok> v;
    if (is(d, "if") || is(d, "ifdef") || is(d, "ifndef")) {
      bool yes;
      if (is(d, "if")) {
        yes = condition(d.loc);
      } else {
        restOfLine(v);
        if (!v.n || v[0].k != T_IDENT)
          cError(d.loc, "#%s needs a name", S(d.s));
        yes = (macro(v[0].s) || v[0].s == sHasInclude || v[0].s == sHasNext) == is(d, "ifdef");
      }
      f->conds.push(File::Cond{yes, false});
      if (!yes)
        skip();
    } else if (is(d, "elif") || is(d, "else")) {
      if (!f->conds.n || f->conds.back().els)
        cError(d.loc, "#%s without #if", S(d.s));
      skip();
    } else if (is(d, "endif")) {
      if (!f->conds.n)
        cError(d.loc, "#endif without #if");
      f->conds.pop();
      restOfLine(v);
    } else if (is(d, "include") || is(d, "include_next") || is(d, "import")) {
      restOfLine(v);
      StrBuf name;
      bool quote = false;
      if (!headerName(v, name, quote))
        cError(d.loc, "#include needs \"FILE\" or <FILE>");
      const char* path = find(name.sv(), quote, f->path, is(d, "include_next"));
      if (!path)
        cError(d.loc, "'%s' not found", name.c_str());
      Sym p = strtab.intern(path);
      for (Sym o : once)
        if (o == p)
          return;
      include(path, d.loc);
    } else if (is(d, "define")) {
      restOfLine(v);
      defineLine(v, d.loc);
    } else if (is(d, "undef")) {
      restOfLine(v);
      if (v.n && v[0].s < macros.n)
        macros[v[0].s] = nullptr;
    } else if (is(d, "pragma")) {
      restOfLine(v);
      if (v.n && is(v[0], "once"))
        once.push(strtab.intern(f->path));
    } else if (is(d, "error")) {
      restOfLine(v);
      StrBuf b;
      spell(v, b);
      cError(d.loc, "#error %s", b.c_str());
    } else if (is(d, "warning") || is(d, "line") || is(d, "ident") || d.k == C_NUM) {
      restOfLine(v);
    } else {
      cError(d.loc, "unknown directive #%s", S(d.s));
    }
  }
};

}  // namespace

int cPrec(u16 k) {
  switch (k) {
  case T_OROR: return 1;
  case T_ANDAND: return 2;
  case T_PIPE: return 3;
  case T_CARET: return 4;
  case T_AMP: return 5;
  case T_EQ:
  case T_NE: return 6;
  case T_LT:
  case T_LE:
  case T_GT:
  case T_GE: return 7;
  case T_SHL:
  case T_SHR: return 8;
  case T_PLUS:
  case T_MINUS: return 9;
  case T_STAR:
  case T_SLASH:
  case T_PERCENT: return 10;
  default: return 0;
  }
}

u32 cEscape(const char*& p) {
  p++;
  char c = *p++;
  auto hex = [](char c) { return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10
                                                                                                     : -1; };
  u32 v = 0;
  switch (c) {
  case 'n': return '\n';
  case 't': return '\t';
  case 'r': return '\r';
  case 'a': return 7;
  case 'b': return 8;
  case 'f': return 12;
  case 'v': return 11;
  case 'e': return 27;
  case 'x':
    for (; hex(*p) >= 0; p++)
      v = v * 16 + (u32)hex(*p);
    return v;
  case 'u':
  case 'U':
    for (u32 k = c == 'u' ? 4 : 8; k && hex(*p) >= 0; k--, p++)
      v = v * 16 + (u32)hex(*p);
    return v;
  default: break;
  }
  if (c < '0' || c > '7')
    return (u8)c;
  v = (u32)(c - '0');
  for (u32 k = 0; k < 2 && *p >= '0' && *p <= '7'; k++)
    v = v * 8 + (u32)(*p++ - '0');
  return v;
}

void cPreprocess(const char* path, std::string_view defs, const Vec<const char*>& dirs,
                 const Vec<const char*>& includes, Vec<CTok>& out) {
  PP pp(dirs);
  Lexer lx(defs.data(), (u32)defs.size(), 0);
  Vec<CTok> line;
  CTok t;
  for (bool more = lx.next(t); more;) {
    line.clear();
    do {
      line.push(t);
      more = lx.next(t);
    } while (more && !t.nl);
    if (line[0].k == T_MINUS && line.n >= 2) {
      if (line[1].s < pp.macros.n)
        pp.macros[line[1].s] = nullptr;
    } else
      pp.defineLine(line, line[0].loc);
  }
  pp.include(path, Loc());
  // srcs is a stack: push -include headers in reverse so includes[0] runs first
  for (u32 k = includes.n; k-- > 0;) {
    const char* inc = includes[k];
    const char* found = pp.exists(inc) ? inc : pp.find(inc, true, path, false);
    if (!found)
      cError(Loc(), "cannot find header '%s'", inc);
    pp.include(found, Loc());
  }
  for (t = pp.next(); t.k != T_EOF; t = pp.next())
    out.push(t);
}

void cPredefine(const Target& T, StrBuf& out) {
  auto def = [&](const char* n, const char* v = "1") { out.put(n).put(' ').put(v).put('\n'); };
  std::string_view n = T.name;
  bool w64 = T.wordBits() == 64, l64 = w64 && !T.pe;
  for (const char* s : {"__STDC__", "__STDC_HOSTED__", "__STDC_NO_ATOMICS__", "__STDC_NO_COMPLEX__", "__STDC_NO_THREADS__", "__STDC_NO_VLA__", "__rivr__"})
    def(s);
  def("__STDC_VERSION__", "201112L");
  def("__CHAR_BIT__", "8");
  if (!T.pe)
    for (const char* s : {"__linux__", "__linux", "__unix__", "__unix", "__ELF__"})
      def(s);
  if (l64)
    def("__LP64__"), def("_LP64");
  def("__SIZEOF_SHORT__", "2");
  def("__SIZEOF_INT__", "4");
  def("__SIZEOF_LONG__", l64 ? "8" : "4");
  def("__SIZEOF_LONG_LONG__", "8");
  def("__SIZEOF_POINTER__", w64 ? "8" : "4");
  def("__SIZE_TYPE__", l64 ? "unsigned long" : w64 ? "unsigned long long"
                                                   : "unsigned int");
  def("__PTRDIFF_TYPE__", l64 ? "long" : w64 ? "long long"
                                             : "int");
  def("__WCHAR_TYPE__", "int");
  def("__ORDER_LITTLE_ENDIAN__", "1234");
  def("__ORDER_BIG_ENDIAN__", "4321");
  def("__BYTE_ORDER__", T.bigEndian ? "4321" : "1234");
  static const struct {
    const char *target, *macro;
  } arch[] = {{"x86-64", "__x86_64__"}, {"x86-64", "__x86_64"}, {"x86-64", "__amd64__"}, {"i386", "__i386__"}, {"i386", "__i386"}, {"arm64", "__aarch64__"}, {"arm64-macos", "__aarch64__"}, {"arm", "__arm__"}, {"arm", "__ARM_EABI__"}, {"arm", "__ARM_PCS_VFP"}, {"rv64", "__riscv"}, {"ppc", "__powerpc__"}, {"ppc", "__PPC__"}, {"ppc64", "__powerpc__"}, {"ppc64", "__powerpc64__"}, {"ppc64be", "__powerpc__"}, {"ppc64be", "__powerpc64__"}, {"mips", "__mips__"}, {"mipsel", "__mips__"}, {"mips64", "__mips__"}, {"mips64el", "__mips__"}, {"sparc", "__sparc__"}, {"sparc64", "__sparc__"}, {"sparc64", "__arch64__"}, {"alpha", "__alpha__"}, {"m68k", "__m68k__"}, {"hppa", "__hppa__"}, {"hppa64", "__hppa__"}, {"ia64", "__ia64__"}, {"sh4", "__sh__"}, {"i860", "__i860__"}};
  for (auto& a : arch)
    if (n == a.target)
      def(a.macro);
  if (n == "rv64")
    def("__riscv_xlen", "64"), def("__riscv_flen", "64"), def("__riscv_float_abi_double");
  if (n == "ppc64" || n == "ppc64be")
    def("_CALL_ELF", "2");
  if (cUnsignedChar(T))
    def("__CHAR_UNSIGNED__");
}

// char is unsigned in the ABIs of Arm, PowerPC and RISC-V
bool cUnsignedChar(const Target& T) {
  std::string_view n = T.name;
  return n == "arm" || n == "arm64" || n == "rv64" || n.substr(0, 3) == "ppc";
}
