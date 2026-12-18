// rivr - placement and relocation of compiled code
// Copyright (C) 2026 René Rebe <rene@exactco.de>
// SPDX-License-Identifier: GPL-2.0-only
#include "codegen/link.h"
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

Layout layoutAt(const Obj& o, u64 textVA, u64 page) {
  Layout L;
  u64 relroAl = sectAlign(o, Global::RELRO);
  u64 bssAl = sectAlign(o, Global::BSS, SECT_ALIGN);
  L.textVA = textVA;
  L.roVA = textVA + alignUp(o.text.n, page);
  L.relroVA = L.roVA + alignUp(o.rodata.n, relroAl);
  L.dataVA = L.roVA + alignUp(roBytes(o), page);
  u32 tlsAl = o.tlsAlign ? o.tlsAlign : 1;
  L.tdataVA = alignUp(L.dataVA + o.data.n, tlsAl > 16 ? tlsAl : 16);
  L.tbssVA = L.tdataVA + alignUp(o.tdata.n, tlsAl);
  L.bssVA = alignUp(o.tdata.n ? L.tdataVA + o.tdata.n : L.dataVA + o.data.n, bssAl);
  L.tlsMemsz = (o.tdata.n || o.tbss) ? (L.tbssVA - L.tdataVA) + o.tbss : 0;
  L.loadVA = L.roVA;
  return L;
}

Layout harvardLayout(const Obj& o, u64 textVA, u64 dataVA, u32 align) {
  Layout L;
  L.textVA = textVA;
  L.loadVA = textVA + alignUp(o.text.n, align);
  L.roVA = dataVA;
  L.relroVA = L.roVA + alignUp(o.rodata.n, align);
  L.dataVA = L.relroVA + alignUp(o.relro.n, align);
  L.bssVA = L.dataVA + alignUp(o.data.n, align);
  return L;
}

void link(Obj& o, ObjTarget& T, const Layout& L) {
  // a 32-bit target's addresses wrap: a displacement may point below its
  // symbol (an induction variable's bias) and is still an address
  u64 wrap = T.wordBits() == 32 ? 0xffffffffull : ~0ull;
  o.gpVA = layoutAddr(o, L, LS_GP);
  o.tdataVA = L.tdataVA;
  o.tlsMemsz = L.tlsMemsz;
  for (const Reloc& r : o.relocs) {
    u64 P = L.textVA + r.off;
    u64 S = (symAddr(o, L, r.skind, r.sym) + r.addend) & wrap;
    T.applyReloc(o, r, P, S);
  }
  for (const DataReloc& r : o.dataRelocs) {
    u64 S = symAddr(o, L, r.skind, r.sym) + r.addend;
    Vec<u8>& sec = r.sect == Global::RELRO ? o.relro : r.sect == Global::TDATA ? o.tdata
                                                                               : o.data;
    setN(sec.p + r.off, T.addrWord(S, r.skind), T.wordBits() / 8, T.bigEndian);
  }
}

bool emitPltStub(Vec<u8>& plt, const ObjTarget& T, u64 pltVA, u64 gotSlotVA) {
  if (T.elfMachine == 62) {
    i64 disp = (i64)gotSlotVA - (i64)(pltVA + 6);
    if (disp < INT32_MIN || disp > INT32_MAX)
      fatal("PLT relocation out of range");
    plt.push(0xff);
    plt.push(0x25);
    putN(plt, (u32)disp, 4, false);
    for (u32 k = 0; k < 10; k++)
      plt.push(0x90);
  } else if (T.elfMachine == 3) {
    plt.push(0xff);
    plt.push(0x25);
    putN(plt, (u32)gotSlotVA, 4, false);
    for (u32 k = 0; k < 10; k++)
      plt.push(0x90);
  } else if (T.elfMachine == 183) {
    i64 pg = (i64)(gotSlotVA >> 12) - (i64)(pltVA >> 12);
    if (pg < -(1 << 20) || pg >= (1 << 20))
      fatal("PLT relocation out of range");
    u32 lo = (u32)(gotSlotVA & 0xfff);
    putN(plt, 0x90000010u | ((u32)(pg & 3) << 29) | ((u32)((pg >> 2) & 0x7ffff) << 5), 4, T.bigEndian);
    putN(plt, 0xf9400211u | ((lo >> 3) << 10), 4, T.bigEndian);
    putN(plt, 0x91000210u | (lo << 10), 4, T.bigEndian);
    putN(plt, 0xd61f0220u, 4, T.bigEndian);
  } else if (T.elfMachine == 243) {
    i64 d = (i64)gotSlotVA - (i64)pltVA;
    if (d < INT32_MIN || d > INT32_MAX - 0x800)
      fatal("PLT relocation out of range");
    i64 hi = (d + 0x800) >> 12, lo = d - (hi << 12);
    putN(plt, 0x00000e17u | ((u32)(hi & 0xfffff) << 12), 4, false);
    putN(plt, 0x000e3e03u | ((u32)(lo & 0xfff) << 20), 4, false);
    putN(plt, 0x000e0067u, 4, false);
    putN(plt, 0x00000013u, 4, false);
  } else {
    return false;
  }
  return true;
}

bool writeFile(const char* path, const Vec<u8>& img, bool exec) {
  int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, exec ? 0777 : 0666);
  if (fd < 0)
    return false;
  FILE* fp = fdopen(fd, "wb");
  if (!fp) {
    close(fd);
    unlink(path);
    return false;
  }
  bool ok = fwrite(img.p, 1, img.n, fp) == img.n;
  ok &= fclose(fp) == 0;
  if (!ok)
    unlink(path);
  return ok;
}

void putWords(Vec<u8>& buf, const u32* w, u32 n, bool be) {
  for (u32 i = 0; i < n; i++)
    putN(buf, w[i], 4, be);
}

void putULEB(Vec<u8>& b, u64 v) {
  do {
    u8 x = (u8)(v & 0x7f);
    v >>= 7;
    if (v)
      x |= 0x80;
    b.push(x);
  } while (v);
}

void mergeRodata(const Obj& o, Vec<u8>& ro, u64 relroOff) {
  appendBytes(ro, o.rodata);
  if (o.relro.n)
    padTo(ro, relroOff);
  appendBytes(ro, o.relro);
}

u32 putSymName(Vec<u8>& tab, const ObjTarget& T, const char* s) {
  u32 o = tab.n;
  if (*s != '.' && *T.symPrefix)
    putStr(tab, T.symPrefix);
  putZStr(tab, s);
  return o;
}
