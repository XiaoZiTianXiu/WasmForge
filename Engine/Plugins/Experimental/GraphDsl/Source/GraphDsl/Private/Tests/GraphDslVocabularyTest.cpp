// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "GraphDsl/GraphDslDomain.h"
#include "GraphDsl/GraphDslVocabulary.h"
#include "Tests/GraphDslTestFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace UE::GraphDsl;

namespace VocabularyTest
{
	FGraphDslDomainInfo MakeInfo(const TCHAR* DomainName, TArray<FString> Vocabulary = TArray<FString>())
	{
		FGraphDslDomainInfo Info;
		Info.DomainName = FName(DomainName);
		Info.Vocabulary = MoveTemp(Vocabulary);
		return Info;
	}
}

BEGIN_DEFINE_SPEC(FGraphDslVocabularySpec, "GraphDsl.Vocabulary", GraphDslTest::Flags)
END_DEFINE_SPEC(FGraphDslVocabularySpec)

void FGraphDslVocabularySpec::Define()
{
	Describe(TEXT("ValidateDomainVocabulary"), [this]()
	{
		It(TEXT("rejects a domain declaring a core-reserved head"), [this]()
		{
			const FGraphDslDomainInfo Info = VocabularyTest::MakeInfo(TEXT("BadReserved"), { TEXT("if") });
			FString Error;
			const bool bOk = ValidateDomainVocabulary(Info, Error);
			TestFalse(TEXT("rejected"), bOk);
			TestTrue(TEXT("names the reserved head"), Error.Contains(TEXT("if")));
		});

		It(TEXT("compares vocabulary case-sensitively against the reserved heads"), [this]()
		{
			const FGraphDslDomainInfo Info = VocabularyTest::MakeInfo(TEXT("TitleCase"), { TEXT("If"), TEXT("Bind") });
			FString Error;
			TestTrue(TEXT("Title Case beside a reserved head validates"), ValidateDomainVocabulary(Info, Error));
		});

		It(TEXT("rejects a container head that is a core-reserved head"), [this]()
		{
			FGraphDslDomainInfo Info = VocabularyTest::MakeInfo(TEXT("ReservedContainer"));
			Info.ContainerHeads = { TEXT("bind") };
			FString Error;
			TestFalse(TEXT("rejected"), ValidateDomainVocabulary(Info, Error));
			TestTrue(TEXT("names the container head"), Error.Contains(TEXT("container head 'bind'")));
		});

		It(TEXT("rejects structural-head drift"), [this]()
		{
			FString Error;

			FGraphDslDomainInfo StrayStatement = VocabularyTest::MakeInfo(TEXT("StrayStatement"), { TEXT("alpha") });
			StrayStatement.StatementHeads = { TEXT("output") };
			TestFalse(TEXT("statement head outside Vocabulary rejected"), ValidateDomainVocabulary(StrayStatement, Error));
			TestTrue(TEXT("names the head"), Error.Contains(TEXT("output")));

			FGraphDslDomainInfo CaseDrift = VocabularyTest::MakeInfo(TEXT("CaseDrift"), { TEXT("Struct") });
			CaseDrift.ValueFormHeads = { TEXT("struct") };
			TestFalse(TEXT("case-variant value-form head rejected (heads match case-sensitively)"), ValidateDomainVocabulary(CaseDrift, Error));

			FGraphDslDomainInfo DoubleClaim = VocabularyTest::MakeInfo(TEXT("DoubleClaim"), { TEXT("output") });
			DoubleClaim.ContainerHeads = { TEXT("output") };
			DoubleClaim.StatementHeads = { TEXT("output") };
			TestFalse(TEXT("container+statement double claim rejected"), ValidateDomainVocabulary(DoubleClaim, Error));

			FGraphDslDomainInfo PrefixOk = VocabularyTest::MakeInfo(TEXT("PrefixOk"), { TEXT("struct") });
			PrefixOk.ValueFormHeads = { TEXT("struct"), TEXT("class:") };
			TestTrue(TEXT("a ':'-terminated prefix entry needs no Vocabulary counterpart"), ValidateDomainVocabulary(PrefixOk, Error));

			FGraphDslDomainInfo StrayDisplay = VocabularyTest::MakeInfo(TEXT("StrayDisplay"), { TEXT("alpha") });
			StrayDisplay.DisplayBlockHeads = { TEXT("stage") };
			TestFalse(TEXT("display-block head outside Vocabulary rejected"), ValidateDomainVocabulary(StrayDisplay, Error));
			TestTrue(TEXT("names the display head"), Error.Contains(TEXT("stage")));
		});

		It(TEXT("rejects an empty value-form prefix"), [this]()
		{
			FGraphDslDomainInfo EmptyPrefix = VocabularyTest::MakeInfo(TEXT("EmptyPrefix"));
			EmptyPrefix.ValueFormHeads = { TEXT(":") };
			FString Error;
			TestFalse(TEXT("bare ':' rejected"), ValidateDomainVocabulary(EmptyPrefix, Error));
			TestTrue(TEXT("names the empty prefix"), Error.Contains(TEXT("empty value-form prefix")));
		});

		It(TEXT("checks a domain's metadata keywords against the core table and itself"), [this]()
		{
			static const Meta::FDslMetaKeywordDesc Colliding[] =
			{
				{ TEXT("pinned"), TEXT(":!pinned"), Meta::EDslMetaValueShape::Bool, true, false, false, TEXT("a second pinned") },
			};
			static const Meta::FDslMetaKeywordDesc Twice[] =
			{
				{ TEXT("flavor"), TEXT(":!flavor"), Meta::EDslMetaValueShape::Name, false, false, false, TEXT("a flavor name") },
				{ TEXT("Flavor"), TEXT(":!Flavor"), Meta::EDslMetaValueShape::Name, false, false, false, TEXT("a flavor name") },
			};
			FString Error;

			FGraphDslDomainInfo Collides = VocabularyTest::MakeInfo(TEXT("MetaCollides"));
			Collides.MetaKeywords = Colliding;
			TestFalse(TEXT("a core name is refused"), ValidateDomainVocabulary(Collides, Error));
			TestTrue(TEXT("names the keyword"), Error.Contains(TEXT(":!pinned")));

			FGraphDslDomainInfo Repeats = VocabularyTest::MakeInfo(TEXT("MetaRepeats"));
			Repeats.MetaKeywords = Twice;
			TestFalse(TEXT("a repeated name is refused"), ValidateDomainVocabulary(Repeats, Error));

			FGraphDslDomainInfo Accepts = VocabularyTest::MakeInfo(TEXT("MetaAccepts"));
			Accepts.AcceptedCoreMetaKeywords = { TEXT("pos"), TEXT("id") };
			TestFalse(TEXT("a service-owned keyword cannot be accepted"), ValidateDomainVocabulary(Accepts, Error));
			Accepts.AcceptedCoreMetaKeywords = { TEXT("pos"), TEXT("pinned") };
			TestTrue(TEXT("pos and pinned can be accepted"), ValidateDomainVocabulary(Accepts, Error));
		});

		It(TEXT("lets two domains own the same metadata keyword"), [this]()
		{
			static const Meta::FDslMetaKeywordDesc First[] =
			{
				{ TEXT("flavor"), TEXT(":!flavor"), Meta::EDslMetaValueShape::Name, false, false, false, TEXT("a flavor name") },
			};
			static const Meta::FDslMetaKeywordDesc Second[] =
			{
				{ TEXT("flavor"), TEXT(":!flavor"), Meta::EDslMetaValueShape::Bool, true, false, false, TEXT("true or false") },
			};
			FString Error;
			FGraphDslDomainInfo A = VocabularyTest::MakeInfo(TEXT("MetaFirst"));
			A.MetaKeywords = First;
			FGraphDslDomainInfo B = VocabularyTest::MakeInfo(TEXT("MetaSecond"));
			B.MetaKeywords = Second;
			TestTrue(TEXT("the first validates"), ValidateDomainVocabulary(A, Error));
			TestTrue(TEXT("the second validates too"), ValidateDomainVocabulary(B, Error));
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
