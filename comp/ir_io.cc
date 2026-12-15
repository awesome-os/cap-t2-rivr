// rivr - binary SSA IR serialization and loading (.rvir)
// Copyright (C) 2026 René Rebe <rene@exactco.de>
// SPDX-License-Identifier: GPL-2.0-only
#include "comp/ir_io.h"
#include "comp/compile.h"
#include "codegen/target.h"
#include <cstdio>

namespace {

constexpr u8 RVIR_MAGIC[4] = {'R', 'V', 'I', 'R'};
constexpr u32 RVIR_VERSION = 1;

enum InstFlag : u8 {
  IF_SIGN = 1u << 0,
  IF_VOL = 1u << 1,
  IF_PTR = 1u << 2,
  IF_AUX = 1u << 3,
  IF_IMM = 1u << 4,
  IF_LOC = 1u << 5,
  IF_TC = 1u << 6,
  IF_SIZE = 1u << 7,
};

struct Writer {
  Vec<u8> buf;
  Vec<u32> symMap;
  Vec<Sym> syms;

  void u8b(u8 v) { buf.push(v); }
  RIVR_NOINLINE void bytes(const void* p, u32 n) {
    if (!n)
      return;
    u32 o = buf.n;
    buf.resize(o + n);
    memcpy(buf.p + o, p, n);
  }
  RIVR_NOINLINE void uvar(u64 v) {
    do {
      u8 b = (u8)(v & 0x7f);
      v >>= 7;
      if (v)
        b |= 0x80;
      buf.push(b);
    } while (v);
  }
  RIVR_NOINLINE void svar(i64 v) { uvar(((u64)v << 1) ^ (u64)(v >> 63)); }
  RIVR_NOINLINE void str(std::string_view s) {
    uvar(s.size());
    bytes(s.data(), (u32)s.size());
  }
  RIVR_NOINLINE u32 addSym(Sym s) {
    if (!s)
      return 0;
    if (symMap.n <= s)
      symMap.resize(s + 1);
    if (!symMap[s]) {
      syms.push(s);
      symMap[s] = syms.n;
    }
    return symMap[s];
  }
  RIVR_NOINLINE void sym(Sym s) { uvar(addSym(s)); }
  RIVR_NOINLINE void loc(const Loc& l) {
    uvar(l.file);
    uvar(l.line);
    uvar(l.col);
    uvar(l.site);
  }
  RIVR_NOINLINE void sig(const CallSig& s) {
    uvar(s.argStack);
    uvar(s.pop);
    auto wrLocs = [&](const Vec<ArgLoc>& v) {
      uvar(v.n);
      for (const ArgLoc& a : v) {
        u8 fl = (a.stack ? 1 : 0) | (a.fp ? 2 : 0) | (a.single ? 4 : 0) | (a.ptr ? 8 : 0) | (a.byte ? 16 : 0);
        u8b(fl);
        if (a.stack)
          svar(a.off);
        else
          uvar(a.reg);
      }
    };
    wrLocs(s.locs);
    wrLocs(s.rets);
    uvar(s.locFirst.n);
    for (u32 x : s.locFirst)
      uvar(x);
    uvar(s.retTy.n);
    for (u8 t : s.retTy)
      u8b(t);
  }
};

struct Reader {
  const char* path;
  const u8* p;
  u32 pos = 0, len;
  Vec<Sym> syms;

  [[noreturn]] RIVR_NOINLINE void bad(const char* why = "corrupt or truncated") {
    fatal("invalid IR file '%s': %s", path, why);
  }
  RIVR_NOINLINE u8 u8b() {
    if (pos >= len)
      bad();
    return p[pos++];
  }
  RIVR_NOINLINE void bytes(void* dst, u32 n) {
    if (n > len - pos)
      bad();
    if (n)
      memcpy(dst, p + pos, n);
    pos += n;
  }
  RIVR_NOINLINE u64 uvar() {
    u64 v = 0;
    u32 sh = 0;
    for (;;) {
      u8 b = u8b();
      v |= (u64)(b & 0x7f) << sh;
      if (!(b & 0x80))
        return v;
      sh += 7;
      if (sh >= 64)
        bad("varint overflow");
    }
  }
  RIVR_NOINLINE u32 u32v() {
    u64 v = uvar();
    if (v > 0xffffffffu)
      bad("u32 overflow");
    return (u32)v;
  }
  RIVR_NOINLINE i64 svar() {
    u64 v = uvar();
    return (i64)((v >> 1) ^ -(i64)(v & 1));
  }
  RIVR_NOINLINE std::string_view sv() {
    u32 n = u32v();
    if (n > len - pos)
      bad();
    std::string_view r((const char*)(p + pos), n);
    pos += n;
    return r;
  }
  RIVR_NOINLINE Sym sym() {
    u32 id = u32v();
    if (!id)
      return 0;
    if (id > syms.n)
      bad("symbol index out of range");
    return syms[id - 1];
  }
  RIVR_NOINLINE Loc loc() {
    Loc l;
    l.file = (u16)u32v();
    l.line = u32v();
    l.col = u32v();
    l.site = (u16)u32v();
    return l;
  }
  RIVR_NOINLINE void sig(CallSig& s) {
    s.argStack = u32v();
    s.pop = u32v();
    auto rdLocs = [&](Vec<ArgLoc>& v) {
      u32 n = u32v();
      v.resize(n);
      for (u32 k = 0; k < n; k++) {
        u8 fl = u8b();
        ArgLoc& a = v[k];
        a.stack = (fl & 1) != 0;
        a.fp = (fl & 2) != 0;
        a.single = (fl & 4) != 0;
        a.ptr = (fl & 8) != 0;
        a.byte = (fl & 16) != 0;
        if (a.stack)
          a.off = (i32)svar();
        else
          a.reg = (u16)u32v();
      }
    };
    rdLocs(s.locs);
    rdLocs(s.rets);
    u32 n = u32v();
    s.locFirst.resize(n);
    for (u32 k = 0; k < n; k++)
      s.locFirst[k] = u32v();
    n = u32v();
    s.retTy.resize(n);
    for (u32 k = 0; k < n; k++)
      s.retTy[k] = u8b();
  }
};

}  // namespace

bool isIRFile(const char* path) {
  FILE* f = fopen(path, "rb");
  if (!f)
    return false;
  u8 hdr[4];
  size_t n = fread(hdr, 1, sizeof hdr, f);
  fclose(f);
  return n == sizeof hdr && std::string_view((const char*)hdr, sizeof hdr) == "RVIR";
}

bool writeIR(const char* path, const IRModule& M, const Vec<u8>* keep) {
  Writer body;
  // Write module body first so body.syms collects every referenced Sym.
  body.uvar(M.imports.n);
  for (Sym s : M.imports)
    body.sym(s);
  body.uvar(M.sigs.n);
  for (const CallSig& s : M.sigs)
    body.sig(s);
  body.uvar(M.asms.n);
  for (const AsmBlob& a : M.asms) {
    body.uvar(a.bytes.n);
    body.bytes(a.bytes.p, a.bytes.n);
    auto wrU32s = [&](const Vec<u32>& v) {
      body.uvar(v.n);
      for (u32 x : v)
        body.uvar(x);
    };
    wrU32s(a.outRegs);
    wrU32s(a.inRegs);
    wrU32s(a.clobRegs);
    body.uvar(a.outTys.n);
    body.bytes(a.outTys.p, a.outTys.n);
    body.u8b((a.vol ? 1 : 0) | (a.clobMem ? 2 : 0) | (a.clobCC ? 4 : 0));
  }
  body.uvar(M.globals.n);
  for (const Global& g : M.globals) {
    body.sym(g.name);
    body.u8b(g.sect);
    body.u8b(g.exported ? 1 : 0);
    body.uvar(g.align);
    body.uvar(g.size);
    body.uvar(g.data.n);
    body.bytes(g.data.p, g.data.n);
    body.uvar(g.refs.n);
    for (const GlobalRef& r : g.refs) {
      body.uvar(r.off);
      body.u8b(r.func ? 1 : 0);
      body.uvar(r.index);
      body.svar(r.addend);
    }
  }
  if (M.debug) {
    body.uvar(M.dbgTypes.n);
    for (const DbgType& t : M.dbgTypes) {
      body.u8b((u8)t.kind);
      body.u8b(t.encoding);
      body.uvar(t.size);
      body.sym(t.name);
      body.uvar(t.elem);
      body.uvar(t.count);
      body.uvar(t.members.n);
      for (const DbgMember& m : t.members) {
        body.sym(m.name);
        body.uvar(m.type);
        body.uvar(m.off);
      }
    }
    body.uvar(M.dbgGlobals.n);
    for (const DbgGlobal& g : M.dbgGlobals) {
      body.sym(g.name);
      body.uvar(g.type);
      body.loc(g.loc);
      body.uvar(g.global);
      body.u8b(g.constSize);
      if (g.constSize)
        body.uvar(g.value);
    }
  }

  Vec<u32> blkIdx, instIdx;
  body.uvar(M.funcs.n);
  for (const IRFunc* f : M.funcs) {
    body.sym(f->name);
    body.loc(f->loc);
    body.uvar(f->index);
    body.uvar(f->nparams);
    body.u8b(f->retTy);
    u8 ffl = (f->retVal ? 1 : 0) | (f->inlineHint ? 2 : 0) | (f->exported ? 4 : 0) |
             (f->cConv ? 8 : 0) | (f->sret ? 16 : 0);
    body.u8b(ffl);
    body.svar(f->dbgRet);
    body.uvar(f->paramTy.n);
    body.bytes(f->paramTy.p, f->paramTy.n);
    body.sig(f->abi);
    body.uvar(f->slots.n);
    for (const Slot& s : f->slots) {
      body.uvar(s.size);
      body.uvar(s.align);
    }
    if (M.debug) {
      body.uvar(f->dbgVars.n);
      for (const DbgVar& v : f->dbgVars) {
        body.sym(v.name);
        body.uvar(v.type);
        body.loc(v.loc);
        body.u8b(v.param ? 1 : 0);
        body.svar(v.slot);
        body.uvar(v.site);
      }
      body.uvar(f->sites.n);
      for (const InlineSite& s : f->sites) {
        body.uvar(s.callee);
        body.loc(s.call);
        body.uvar(s.parent);
      }
    }
    bool emitBody = f->blocks.n && (!keep || f->index >= keep->n || (*keep)[f->index]);
    if (!emitBody) {
      body.uvar(0);
      continue;
    }
    u32 maxB = 0;
    for (const Block* b : f->blocks)
      if (b->id >= maxB)
        maxB = b->id + 1;
    blkIdx.assign(maxB, ~0u);
    for (u32 k = 0; k < f->blocks.n; k++)
      blkIdx[f->blocks[k]->id] = k;

    instIdx.assign(f->nextId, ~0u);
    u32 totalInsts = 0;
    for (const Block* b : f->blocks)
      for (const Inst* i : b->insts)
        if (!i->dead)
          instIdx[i->id] = totalInsts++;

    body.uvar(f->blocks.n);
    body.uvar(totalInsts);
    for (const Block* b : f->blocks) {
      body.u8b(b->rem ? 1 : 0);
      body.uvar(b->preds.n);
      for (const Block* p : b->preds)
        body.uvar(blkIdx[p->id]);
      body.uvar(b->succs.n);
      for (const Block* s : b->succs)
        body.uvar(blkIdx[s->id]);
      u32 liveN = 0;
      for (const Inst* i : b->insts)
        liveN += !i->dead;
      body.uvar(liveN);
      for (const Inst* i : b->insts) {
        if (i->dead)
          continue;
        bool tgt = hasTgt(i->op);
        bool berr = i->op == Op::BuildError;
        bool hasLoc = i->loc.line || i->loc.col || i->loc.file || i->loc.site;
        u8 fl = (i->sign ? IF_SIGN : 0) | (i->vol ? IF_VOL : 0) | (i->ptr ? IF_PTR : 0) |
                (i->aux ? IF_AUX : 0) | (!tgt && !berr && i->imm ? IF_IMM : 0) |
                (hasLoc ? IF_LOC : 0) | (i->tc != TC_ANY ? IF_TC : 0) | (i->size ? IF_SIZE : 0);
        body.u8b((u8)i->op);
        body.u8b(i->ty);
        body.u8b(fl);
        if (fl & IF_SIZE)
          body.u8b(i->size);
        if (fl & IF_TC)
          body.u8b(i->tc);
        if (fl & IF_AUX)
          body.uvar(i->aux);
        if (fl & IF_LOC)
          body.loc(i->loc);
        if (tgt) {
          body.uvar(i->tgt[0] ? blkIdx[i->tgt[0]->id] + 1 : 0);
          body.uvar(i->tgt[1] ? blkIdx[i->tgt[1]->id] + 1 : 0);
        } else if (berr) {
          body.sym((Sym)i->imm);
        } else if (fl & IF_IMM) {
          body.svar(i->imm);
        }
        body.uvar(i->args.n);
        for (const Inst* a : i->args) {
          u32 id = a->id < instIdx.n ? instIdx[a->id] : ~0u;
          if (id == ~0u)
            fatal("internal: IR serializer encountered unindexed operand");
          body.uvar(id);
        }
      }
    }
  }

  // Assemble header + string table + srcFiles + body.
  Writer hdr;
  hdr.bytes(RVIR_MAGIC, sizeof RVIR_MAGIC);
  hdr.uvar(RVIR_VERSION);
  hdr.u8b((u8)M.wordBits);
  hdr.u8b(M.bigEndian ? 1 : 0);
  hdr.u8b(M.cc);
  hdr.u8b(M.abiExt);
  hdr.u8b(M.pe ? 1 : 0);
  hdr.u8b(M.regStack ? 1 : 0);
  hdr.u8b(M.ownHelpers ? 1 : 0);
  hdr.u8b(M.hasMain ? 1 : 0);
  hdr.u8b(M.debug ? 1 : 0);
  hdr.uvar(M.mainIdx);
  hdr.svar(M.ehFrame);
  hdr.uvar(body.syms.n);
  for (Sym s : body.syms)
    hdr.str(S(s));
  hdr.uvar(srcFiles.n);
  for (const SrcFile& sf : srcFiles)
    hdr.str(sf.name ? std::string_view(sf.name) : std::string_view());

  FILE* out = fopen(path, "wb");
  if (!out)
    return false;
  bool ok = fwrite(hdr.buf.p, 1, hdr.buf.n, out) == hdr.buf.n &&
            fwrite(body.buf.p, 1, body.buf.n, out) == body.buf.n &&
            fclose(out) == 0;
  return ok;
}

void readIR(const char* path, IRModule& M, const Target& T, bool& own) {
  u32 len = 0;
  char* raw = readFile(path, len);
  Reader r{path, (const u8*)raw, 0, len, {}};
  u8 magic[4];
  r.bytes(magic, sizeof magic);
  if (std::string_view((const char*)magic, sizeof magic) != "RVIR")
    r.bad("bad magic");
  if (r.u32v() != RVIR_VERSION)
    r.bad("unsupported version");

  u8 wordBits = r.u8b();
  bool bigEndian = r.u8b() != 0;
  u8 cc = r.u8b();
  u8 abiExt = r.u8b();
  bool pe = r.u8b() != 0;
  bool regStack = r.u8b() != 0;
  own = r.u8b() != 0;
  M.hasMain = r.u8b() != 0;
  bool hasDbg = r.u8b() != 0;
  M.mainIdx = r.u32v();
  M.ehFrame = (i32)r.svar();

  if (wordBits != T.wordBits() || bigEndian != T.bigEndian || cc != T.cc ||
      abiExt != T.abiExt || pe != T.pe || regStack != T.regStack)
    fatal("IR file '%s' was compiled for a different target/ABI", path);

  u32 nsyms = r.u32v();
  r.syms.resize(nsyms);
  for (u32 k = 0; k < nsyms; k++)
    r.syms[k] = strtab.intern(r.sv());

  srcFiles.clear();
  u32 nfiles = r.u32v();
  for (u32 k = 0; k < nfiles; k++) {
    Sym nm = strtab.intern(r.sv());
    srcFiles.push(SrcFile{S(nm), "", 0, false, false});
  }

  u32 nimp = r.u32v();
  M.imports.resize(nimp);
  for (u32 k = 0; k < nimp; k++)
    M.imports[k] = r.sym();

  u32 nsigs = r.u32v();
  M.sigs.resize(nsigs);
  for (u32 k = 0; k < nsigs; k++)
    r.sig(M.sigs[k]);

  u32 nasms = r.u32v();
  M.asms.resize(nasms);
  for (u32 k = 0; k < nasms; k++) {
    AsmBlob& a = M.asms[k];
    u32 nb = r.u32v();
    a.bytes.resize(nb);
    r.bytes(a.bytes.p, nb);
    auto rdU32s = [&](Vec<u32>& v) {
      u32 n = r.u32v();
      v.resize(n);
      for (u32 j = 0; j < n; j++)
        v[j] = r.u32v();
    };
    rdU32s(a.outRegs);
    rdU32s(a.inRegs);
    rdU32s(a.clobRegs);
    u32 nt = r.u32v();
    a.outTys.resize(nt);
    r.bytes(a.outTys.p, nt);
    u8 fl = r.u8b();
    a.vol = (fl & 1) != 0;
    a.clobMem = (fl & 2) != 0;
    a.clobCC = (fl & 4) != 0;
  }

  u32 nglob = r.u32v();
  M.globals.resize(nglob);
  for (u32 k = 0; k < nglob; k++) {
    Global& g = M.globals[k];
    g.name = r.sym();
    g.sect = r.u8b();
    g.exported = r.u8b() != 0;
    g.align = r.u32v();
    g.size = r.uvar();
    u32 nd = r.u32v();
    g.data.resize(nd);
    r.bytes(g.data.p, nd);
    u32 nr = r.u32v();
    g.refs.resize(nr);
    for (u32 j = 0; j < nr; j++) {
      g.refs[j].off = r.u32v();
      g.refs[j].func = r.u8b() != 0;
      g.refs[j].index = r.u32v();
      g.refs[j].addend = r.svar();
    }
  }

  if (hasDbg) {
    u32 nt = r.u32v();
    M.dbgTypes.resize(nt);
    for (u32 k = 0; k < nt; k++) {
      DbgType& t = M.dbgTypes[k];
      t.kind = (DbgType::Kind)r.u8b();
      t.encoding = r.u8b();
      t.size = r.u32v();
      t.name = r.sym();
      t.elem = r.u32v();
      t.count = r.uvar();
      u32 nm = r.u32v();
      t.members.resize(nm);
      for (u32 j = 0; j < nm; j++) {
        t.members[j].name = r.sym();
        t.members[j].type = r.u32v();
        t.members[j].off = r.uvar();
      }
    }
    u32 ng = r.u32v();
    M.dbgGlobals.resize(ng);
    for (u32 k = 0; k < ng; k++) {
      DbgGlobal& g = M.dbgGlobals[k];
      g.name = r.sym();
      g.type = r.u32v();
      g.loc = r.loc();
      g.global = r.u32v();
      g.constSize = r.u8b();
      g.value = g.constSize ? r.uvar() : 0;
    }
  }

  Vec<Inst*> allInsts;
  Vec<u32> argIds, argCounts;
  u32 nfuncs = r.u32v();
  M.funcs.reserve(nfuncs);
  for (u32 fi = 0; fi < nfuncs; fi++) {
    IRFunc* f = M.A.make<IRFunc>();
    M.funcs.push(f);
    f->name = r.sym();
    f->loc = r.loc();
    f->index = r.u32v();
    f->nparams = r.u32v();
    f->retTy = r.u8b();
    u8 ffl = r.u8b();
    f->retVal = (ffl & 1) != 0;
    f->inlineHint = (ffl & 2) != 0;
    f->exported = (ffl & 4) != 0;
    f->cConv = (ffl & 8) != 0;
    f->sret = (ffl & 16) != 0;
    f->dbgRet = (i32)r.svar();
    u32 np = r.u32v();
    f->paramTy.resize(np);
    r.bytes(f->paramTy.p, np);
    r.sig(f->abi);
    u32 nsl = r.u32v();
    f->slots.resize(nsl);
    for (u32 k = 0; k < nsl; k++) {
      f->slots[k].size = r.u32v();
      f->slots[k].align = r.u32v();
    }
    if (hasDbg) {
      u32 nv = r.u32v();
      f->dbgVars.resize(nv);
      for (u32 k = 0; k < nv; k++) {
        DbgVar& v = f->dbgVars[k];
        v.name = r.sym();
        v.type = r.u32v();
        v.loc = r.loc();
        v.param = r.u8b() != 0;
        v.slot = (i32)r.svar();
        v.site = r.u32v();
      }
      u32 ns = r.u32v();
      f->sites.resize(ns);
      for (u32 k = 0; k < ns; k++) {
        f->sites[k].callee = r.u32v();
        f->sites[k].call = r.loc();
        f->sites[k].parent = r.u32v();
      }
    }
    u32 nblks = r.u32v();
    if (!nblks)
      continue;
    u32 totalInsts = r.u32v();
    f->blocks.reserve(nblks);
    for (u32 bi = 0; bi < nblks; bi++)
      f->newBlock(true, true);
    allInsts.clear();
    allInsts.reserve(totalInsts);
    argIds.clear();
    argCounts.clear();
    argCounts.reserve(totalInsts);

    for (u32 bi = 0; bi < nblks; bi++) {
      Block* b = f->blocks[bi];
      b->rem = r.u8b() != 0;
      u32 npred = r.u32v();
      for (u32 k = 0; k < npred; k++) {
        u32 idx = r.u32v();
        if (idx >= nblks)
          r.bad("pred block index out of range");
        b->preds.push(f->blocks[idx]);
      }
      u32 nsucc = r.u32v();
      for (u32 k = 0; k < nsucc; k++) {
        u32 idx = r.u32v();
        if (idx >= nblks)
          r.bad("succ block index out of range");
        b->succs.push(f->blocks[idx]);
      }
      u32 ninst = r.u32v();
      b->insts.reserve(ninst);
      for (u32 k = 0; k < ninst; k++) {
        u8 opb = r.u8b();
        if (opb >= (u8)Op::COUNT)
          r.bad("opcode out of range");
        Op op = (Op)opb;
        u8 ty = r.u8b();
        u8 fl = r.u8b();
        u8 sz = (fl & IF_SIZE) ? r.u8b() : 0;
        u8 tc = (fl & IF_TC) ? r.u8b() : (u8)TC_ANY;
        u32 aux = (fl & IF_AUX) ? r.u32v() : 0;
        Loc loc = (fl & IF_LOC) ? r.loc() : Loc{};
        Inst* i = f->emitEnd(b, op, ty, loc);
        i->size = sz;
        i->sign = (fl & IF_SIGN) != 0;
        i->vol = (fl & IF_VOL) != 0;
        i->ptr = (fl & IF_PTR) != 0;
        i->tc = tc;
        i->aux = aux;
        if (hasTgt(op)) {
          u32 t0 = r.u32v(), t1 = r.u32v();
          if (t0 > nblks || t1 > nblks)
            r.bad("target block index out of range");
          i->tgt[0] = t0 ? f->blocks[t0 - 1] : nullptr;
          i->tgt[1] = t1 ? f->blocks[t1 - 1] : nullptr;
        } else if (op == Op::BuildError) {
          i->imm = (i64)r.sym();
        } else if (fl & IF_IMM) {
          i->imm = r.svar();
        }
        u32 na = r.u32v();
        argCounts.push(na);
        for (u32 j = 0; j < na; j++)
          argIds.push(r.u32v());
        allInsts.push(i);
      }
    }
    if (allInsts.n != totalInsts)
      r.bad("instruction count mismatch");
    u32 ap = 0;
    for (u32 k = 0; k < totalInsts; k++) {
      u32 na = argCounts[k];
      for (u32 j = 0; j < na; j++) {
        u32 aid = argIds[ap++];
        if (aid >= totalInsts)
          r.bad("operand index out of range");
        addArg(allInsts[k], allInsts[aid]);
      }
    }
  }
  if (r.pos != len)
    r.bad("trailing bytes");
  free(raw);
}
