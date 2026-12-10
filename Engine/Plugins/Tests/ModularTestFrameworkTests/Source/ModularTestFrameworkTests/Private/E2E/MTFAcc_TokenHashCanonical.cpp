// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MTFAcc_TokenHashCanonical.h"

#include "E2E/MTFOpDispatcher.h"
#include "Hash/Fnv.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MTFAcc_TokenHashCanonical)

void UMTFAcc_TokenHashCanonical::RunTest_E2E_Implementation(UMTFEnv* /*Env*/, UMTFServerRole* /*Server*/, UMTFClientRole* /*Client*/)
{
	const uint64 RuntimeHash = UE::MTF::HashOpName(FName(TEXT("MyPlugin.Op")));
	const uint64 MixedCaseHash = UE::MTF::HashOpName(FName(TEXT("MYPLUGIN.OP")));
	const uint64 Expected = UE::HashStringFNV1a64(FAnsiStringView("myplugin.op"));

	TEST_ASSERT_TRUE(TEXT("token HashOpName matches engine hash of the lowercased name"), RuntimeHash == Expected);
	TEST_ASSERT_TRUE(TEXT("token HashOpName is case-insensitive"), RuntimeHash == MixedCaseHash);

	const uint64 NameA = UE::MTF::HashOpName(FName(TEXT("Plugin.A")));
	const uint64 NameB = UE::MTF::HashOpName(FName(TEXT("Plugin.B")));
	TEST_ASSERT_TRUE(TEXT("token HashOpName distinguishes distinct names"), NameA != NameB);
}
