// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "GraphDsl/DslOperatorTokens.h"
#include "GraphDsl/DslReservedHeads.h"
#include "Tests/GraphDslTestFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace UE::GraphDsl;

BEGIN_DEFINE_SPEC(FGraphDslOperatorTokensSpec, "GraphDsl.Core.OperatorTokens", GraphDslTest::Flags)
END_DEFINE_SPEC(FGraphDslOperatorTokensSpec)

void FGraphDslOperatorTokensSpec::Define()
{
	Describe(TEXT("OperatorTokenTable"), [this]()
	{
		It(TEXT("holds unique tokens"), [this]()
		{
			TSet<FString> Seen;
			for (const FDslOperatorToken& Op : GetOperatorTokenTable())
			{
				bool bAlready = false;
				Seen.Add(Op.Token, &bAlready);
				TestFalse(FString::Printf(TEXT("token '%s' is unique"), Op.Token), bAlready);
			}
		});

		It(TEXT("keeps the documented operator order"), [this]()
		{
			// Dialect docs derive their operator listing from table order.
			TConstArrayView<FDslOperatorToken> Table = GetOperatorTokenTable();
			TestEqual(TEXT("first token"), FString(Table[0].Token), FString(TEXT("+")));
			TestEqual(TEXT("last token"), FString(Table[Table.Num() - 1].Token), FString(TEXT("not")));
		});

		It(TEXT("finds tokens case-sensitively"), [this]()
		{
			const FDslOperatorToken* Mod = FindOperatorToken(TEXT("mod"));
			TestTrue(TEXT("mod found"), Mod != nullptr && Mod->IsBinary() && !Mod->IsUnary());
			TestTrue(TEXT("MOD is not a token"), FindOperatorToken(TEXT("MOD")) == nullptr);
			const FDslOperatorToken* Minus = FindOperatorToken(TEXT("-"));
			TestTrue(TEXT("minus is binary and unary"), Minus != nullptr && Minus->IsBinary() && Minus->IsUnary());
		});

		It(TEXT("never collides with a reserved head"), [this]()
		{
			// Reserved statement heads and expression operators must not overlap.
			for (const FDslOperatorToken& Op : GetOperatorTokenTable())
			{
				TestTrue(FString::Printf(TEXT("'%s' is not reserved"), Op.Token),
					FindReservedHead(Op.Token) == nullptr);
			}
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
