// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "E2E/MTFOpDispatcher.h"

namespace
{
	// Auto-scope identity = module | basename(file) | name; case-insensitive; basename-only; module-scoped.
	// Module and file are narrow (compiler-provided UE_MODULE_NAME / __FILE__); the name arrives as TEXT.
	static_assert(UE::MTF::HashName("Mod", "a/File.cpp", TEXT("Op")) == UE::MTF::HashName("MOD", "b/FILE.CPP", TEXT("OP")),
		"MTF auto-scope hash must be case-insensitive");

	static_assert(UE::MTF::HashName("M", "X.cpp", TEXT("a")) != UE::MTF::HashName("M", "X.cpp", TEXT("b")),
		"MTF auto-scope hash must distinguish distinct names");

	static_assert(UE::MTF::HashName("M", "a/X.cpp", TEXT("n")) == UE::MTF::HashName("M", "b/X.cpp", TEXT("n")),
		"MTF auto-scope hash uses basename only - directory prefix is ignored");

	static_assert(UE::MTF::HashName("A", "X.cpp", TEXT("n")) != UE::MTF::HashName("B", "X.cpp", TEXT("n")),
		"MTF auto-scope hash includes the module");

	static_assert(UE::MTF::HashName("M", "X.cpp", TEXT("n")) != UE::MTF::HashName("M", "Y.cpp", TEXT("n")),
		"MTF auto-scope hash distinguishes files - two files may safely reuse a short op name");

	static_assert(UE::MTF::HashName("M", "C:\\dev\\X.cpp", TEXT("n")) == UE::MTF::HashName("M", "src/X.cpp", TEXT("n")),
		"MTF auto-scope hash is path-separator agnostic - MSVC backslash and clang forward-slash __FILE__ agree");

	// 0 is the reserved "absent" sentinel; the identity hash must never produce it.
	static_assert(UE::MTF::HashName("M", "X.cpp", TEXT("Op")) != 0,
		"MTF auto-scope hash must never produce the reserved 0 absent-sentinel");
}
