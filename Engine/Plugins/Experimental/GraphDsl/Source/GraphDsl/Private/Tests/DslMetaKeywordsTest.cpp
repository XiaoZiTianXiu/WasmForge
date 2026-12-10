// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "GraphDsl/DslMetaKeywords.h"
#include "Tests/GraphDslTestFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace UE::GraphDsl;

namespace
{
	// A dialect's table: one semantic name keyword, one that refuses where unsupported.
	const Meta::FDslMetaKeywordDesc TestKeywords[] =
	{
		{ TEXT("flavor"), TEXT(":!flavor"), Meta::EDslMetaValueShape::Name, /*bAdvisory*/ false, /*bServiceOwned*/ false, /*bRefuse*/ false, TEXT("a flavor name") },
		{ TEXT("shape"),  TEXT(":!shape"),  Meta::EDslMetaValueShape::Name, /*bAdvisory*/ false, /*bServiceOwned*/ false, /*bRefuse*/ true,  TEXT("a shape name") },
	};
	// Another dialect's table owning the same name with a different meaning.
	const Meta::FDslMetaKeywordDesc OtherKeywords[] =
	{
		{ TEXT("flavor"), TEXT(":!flavor"), Meta::EDslMetaValueShape::Bool, /*bAdvisory*/ true, /*bServiceOwned*/ false, /*bRefuse*/ false, TEXT("true or false") },
	};
}

BEGIN_DEFINE_SPEC(FGraphDslMetaKeywordsSpec, "GraphDsl.Core.MetaKeywords", GraphDslTest::Flags)
	Meta::EDslMetaExtract Extract(const TCHAR* MetaName, const FDslForm& Value,
		Meta::FDslMetaValue& OutValue, FString& OutIssue,
		const TArray<FString>& Supported = { TEXT("pos"), TEXT("pinned"), TEXT("flavor") })
	{
		return Meta::ExtractPair(MetaName, Value, TestKeywords, Supported, OutValue, OutIssue);
	}
END_DEFINE_SPEC(FGraphDslMetaKeywordsSpec)

void FGraphDslMetaKeywordsSpec::Define()
{
	Describe(TEXT("Table"), [this]()
	{
		It(TEXT("finds keywords case-insensitively, like every core meta comparison"), [this]()
		{
			const Meta::FDslMetaKeywordDesc* Pos = Meta::FindMetaKeyword(TEXT("POS"), {});
			if (TestNotNull(TEXT("POS found"), Pos))
			{
				TestTrue(TEXT("it is pos"), Pos->Shape == Meta::EDslMetaValueShape::Pos);
				TestTrue(TEXT("advisory"), Pos->bAdvisory);
			}
			const Meta::FDslMetaKeywordDesc* Id = Meta::FindMetaKeyword(TEXT("id"), {});
			if (TestNotNull(TEXT("id found"), Id))
			{
				TestTrue(TEXT("service-owned"), Id->bServiceOwned);
			}
			TestNull(TEXT("unknown keyword is null"), Meta::FindMetaKeyword(TEXT("bogus"), {}));
			TestNull(TEXT("note left the table (notes are trailing ';' comments)"), Meta::FindMetaKeyword(TEXT("note"), {}));
		});

		It(TEXT("finds a dialect's keyword only through that dialect's table"), [this]()
		{
			const Meta::FDslMetaKeywordDesc* Flavor = Meta::FindMetaKeyword(TEXT("Flavor"), TestKeywords);
			if (TestNotNull(TEXT("flavor found"), Flavor))
			{
				TestFalse(TEXT("semantic, not advisory"), Flavor->bAdvisory);
			}
			const Meta::FDslMetaKeywordDesc* Other = Meta::FindMetaKeyword(TEXT("flavor"), OtherKeywords);
			TestTrue(TEXT("another dialect's flavor keeps its own meaning"), Other && Other->Shape == Meta::EDslMetaValueShape::Bool);
			TestNull(TEXT("no table, no dialect keyword"), Meta::FindMetaKeyword(TEXT("flavor"), {}));
		});
	});

	Describe(TEXT("ExtractPair"), [this]()
	{
		It(TEXT("applies a well-formed :!pos and drops a malformed one with the canonical warning"), [this]()
		{
			Meta::FDslMetaValue Value;
			FString Issue;
			const FDslForm Good = FDslForm::MakeArray({ FDslForm::MakeInt(3), FDslForm::MakeInt(-7) });
			TestTrue(TEXT("applied"), Extract(TEXT("pos"), Good, Value, Issue) == Meta::EDslMetaExtract::Applied);
			TestTrue(TEXT("value set"), Value.Is(Meta::PosToken) && Value.Pos == FIntPoint(3, -7));

			Meta::FDslMetaValue Dropped;
			const FDslForm Bad = FDslForm::MakeArray({ FDslForm::MakeInt(3) });
			TestTrue(TEXT("ignored"), Extract(TEXT("pos"), Bad, Dropped, Issue) == Meta::EDslMetaExtract::Ignored);
			TestFalse(TEXT("nothing half-applied"), Dropped.Is(Meta::PosToken));
			TestTrue(TEXT("canonical text"), Issue.Contains(TEXT(":!pos expects [x y] with two numbers")));
		});

		It(TEXT("takes :!pinned as a real bool only"), [this]()
		{
			Meta::FDslMetaValue Value;
			FString Issue;
			TestTrue(TEXT("bool applies"),
				Extract(TEXT("pinned"), FDslForm::MakeBool(true), Value, Issue) == Meta::EDslMetaExtract::Applied);
			TestTrue(TEXT("pinned set"), Value.Is(Meta::PinnedToken) && Value.bFlag);

			Meta::FDslMetaValue Dropped;
			TestTrue(TEXT("a typo symbol drops"),
				Extract(TEXT("pinned"), FDslForm::MakeSymbol(TEXT("ture")), Dropped, Issue) == Meta::EDslMetaExtract::Ignored);
			TestTrue(TEXT("canonical text"), Issue.Contains(TEXT(":!pinned expects true or false")));
		});

		It(TEXT("hard-errors a malformed semantic value"), [this]()
		{
			Meta::FDslMetaValue Value;
			FString Issue;
			TestTrue(TEXT("name applies"),
				Extract(TEXT("flavor"), FDslForm::MakeSymbol(TEXT("Custom|Evt")), Value, Issue) == Meta::EDslMetaExtract::Applied);
			TestTrue(TEXT("name set"), Value.Is(TEXT(":!flavor")) && Value.Name == TEXT("Custom|Evt"));

			Meta::FDslMetaValue Dropped;
			TestTrue(TEXT("a literal errors"),
				Extract(TEXT("flavor"), FDslForm::MakeInt(42), Dropped, Issue) == Meta::EDslMetaExtract::Error);
			TestTrue(TEXT("canonical text"), Issue.Contains(TEXT(":!flavor expects a flavor name")));
		});

		It(TEXT("refuses a refuse-where-unsupported keyword instead of dropping it"), [this]()
		{
			Meta::FDslMetaValue Value;
			FString Issue;
			TestTrue(TEXT("errors rather than ignoring"),
				Extract(TEXT("shape"), FDslForm::MakeSymbol(TEXT("round")), Value, Issue) == Meta::EDslMetaExtract::Error);
			TestFalse(TEXT("nothing applied"), Value.Is(TEXT(":!shape")));
			TestTrue(TEXT("canonical text"), Issue.Contains(TEXT(":!shape does not belong here")));
		});

		It(TEXT("drops an unsupported keyword with a warning, valid value or not"), [this]()
		{
			Meta::FDslMetaValue Value;
			FString Issue;
			const TArray<FString> PosOnly = { TEXT("pos") };
			TestTrue(TEXT("ignored"),
				Extract(TEXT("pinned"), FDslForm::MakeBool(true), Value, Issue, PosOnly) == Meta::EDslMetaExtract::Ignored);
			TestFalse(TEXT("not applied"), Value.Is(Meta::PinnedToken));
			TestTrue(TEXT("canonical text"), Issue.Contains(TEXT(":!pinned is not supported here")));
		});

		It(TEXT("drops an unknown keyword with a warning"), [this]()
		{
			Meta::FDslMetaValue Value;
			FString Issue;
			TestTrue(TEXT("ignored"),
				Extract(TEXT("bogus"), FDslForm::MakeBool(true), Value, Issue) == Meta::EDslMetaExtract::Ignored);
			TestTrue(TEXT("canonical text"), Issue.Contains(TEXT("unknown metadata keyword ':!bogus'")));
		});

		It(TEXT("drops a direct :!id (the service strips it before any domain)"), [this]()
		{
			Meta::FDslMetaValue Value;
			FString Issue;
			TestTrue(TEXT("ignored"),
				Extract(TEXT("id"), FDslForm::MakeString(TEXT("/Some/Path")), Value, Issue) == Meta::EDslMetaExtract::Ignored);
			TestTrue(TEXT("names :!id"), Issue.Contains(TEXT(":!id")));
		});
	});

	Describe(TEXT("Append"), [this]()
	{
		It(TEXT("emits the pair shapes ExtractPair reads back"), [this]()
		{
			TArray<FDslForm> Items;
			Meta::AppendPos(Items, FIntPoint(3, -7));
			Meta::AppendPinned(Items);
			if (!TestEqual(TEXT("four items (pos, pinned)"), Items.Num(), 4))
			{
				return;
			}
			TestTrue(TEXT("pos keyword"), Items[0].StringValue == Meta::PosToken);
			TestTrue(TEXT("pos array"), Items[1].Kind == EDslFormKind::Array && Items[1].Items.Num() == 2
				&& Items[1].Items[0].IntValue == 3 && Items[1].Items[1].IntValue == -7);
			TestTrue(TEXT("pinned pair"), Items[2].StringValue == Meta::PinnedToken
				&& Items[3].Kind == EDslFormKind::Bool && Items[3].bBoolValue);
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
