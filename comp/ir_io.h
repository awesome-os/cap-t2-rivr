// rivr - binary SSA IR serialization and loading (.rvir)
// Copyright (C) 2026 René Rebe <rene@exactco.de>
// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "comp/ir.h"

struct Target;

// true when path starts with the RVIR binary IR magic header
bool isIRFile(const char* path);

// serialize an IRModule (after lowering) to a binary .rvir file; when keep is
// non-null, functions with !(*keep)[f->index] are written with empty bodies
bool writeIR(const char* path, const IRModule& M, bool lib, const Vec<u8>* keep = nullptr);

// load a binary .rvir file into M and validate target/ABI/feature compatibility
void readIR(const char* path, IRModule& M, const Target& T, bool lib, u64 features, bool wantDbg, bool& own,
            bool& hasDbg);
