// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "GraphDsl/DslNames.h"
#include "Misc/Guid.h"
#include "Tests/GraphDslTestFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace UE::GraphDsl;

BEGIN_DEFINE_SPEC(FGraphDslNamesSpec, "GraphDsl.Core.Names", GraphDslTest::Flags)
END_DEFINE_SPEC(FGraphDslNamesSpec)

void FGraphDslNamesSpec::Define()
{
	Describe(TEXT("UniquifyName"), [this]()
	{
		It(TEXT("returns the base when it is free"), [this]()
		{
			const FString Unique = Names::UniquifyName(TEXT("Alpha"),
				[](const FString&) { return false; }, /*bClampToNameSize=*/false);
			TestEqual(TEXT("base returned"), Unique, FString(TEXT("Alpha")));
		});

		It(TEXT("suffixes from _2 upward"), [this]()
		{
			TSet<FString> Taken = { TEXT("Alpha"), TEXT("Alpha_2") };
			const FString Unique = Names::UniquifyName(TEXT("Alpha"),
				[&Taken](const FString& Candidate) { return Taken.Contains(Candidate); },
				/*bClampToNameSize=*/false);
			TestEqual(TEXT("first free suffix"), Unique, FString(TEXT("Alpha_3")));
		});

		It(TEXT("leaves case handling to the callback"), [this]()
		{
			// FName keys fold case because object names collide case-insensitively.
			TSet<FName> FoldingTaken = { FName(TEXT("alpha")) };
			const FString Folded = Names::UniquifyName(TEXT("Alpha"),
				[&FoldingTaken](const FString& Candidate) { return FoldingTaken.Contains(FName(*Candidate)); },
				/*bClampToNameSize=*/true);
			TestEqual(TEXT("case-variant collides through FName"), Folded, FString(TEXT("Alpha_2")));

			// FDslName keys are exact, so a case-only variant remains available.
			TSet<FDslName> ExactTaken = { FDslName(TEXT("alpha")) };
			const FString Exact = Names::UniquifyName(TEXT("Alpha"),
				[&ExactTaken](const FString& Candidate) { return ExactTaken.Contains(FDslName(Candidate)); },
				/*bClampToNameSize=*/false);
			TestEqual(TEXT("exact set keeps the base"), Exact, FString(TEXT("Alpha")));
		});

		It(TEXT("clamps every candidate to fit in an FName"), [this]()
		{
			/** A base at or past NAME_SIZE truncates before the callback ever sees it (an
			 * FName-keyed taken-set would assert on the raw base), and a suffixed candidate
			 * truncates the base to make room for the suffix. */
			const FString Base = FString::ChrN(NAME_SIZE + 100, TEXT('a'));
			int32 Calls = 0;
			const FString Unique = Names::UniquifyName(Base,
				[&Calls](const FString& Candidate)
				{
					// Constructing the FName is the point: it must never assert under the clamp.
					const FName AsName(*Candidate);
					return ++Calls <= 1; // the truncated base is "taken", the first suffix is free
				},
				/*bClampToNameSize=*/true);
			TestEqual(TEXT("suffixed result fits"), Unique.Len(), NAME_SIZE - 1);
			TestTrue(TEXT("suffix appended"), Unique.EndsWith(TEXT("_2")));
			TestEqual(TEXT("base truncated for the suffix"), Unique, Base.Left(NAME_SIZE - 3) + TEXT("_2"));
		});

		It(TEXT("keeps the full base without the clamp"), [this]()
		{
			const FString Base = FString::ChrN(NAME_SIZE + 100, TEXT('a'));
			const FString Unique = Names::UniquifyName(Base,
				[](const FString&) { return false; }, /*bClampToNameSize=*/false);
			TestEqual(TEXT("untouched"), Unique, Base);
		});
	});

	Describe(TEXT("EqualsNoCase"), [this]()
	{
		It(TEXT("folds case and nothing else"), [this]()
		{
			TestTrue(TEXT("case variants match"), Names::EqualsNoCase(TEXT("My Graph"), TEXT("my graph")));
			TestFalse(TEXT("different names differ"), Names::EqualsNoCase(TEXT("Alpha"), TEXT("Alpha2")));
			TestFalse(TEXT("whitespace is significant"), Names::EqualsNoCase(TEXT("Alpha"), TEXT("Alpha ")));
			TestTrue(TEXT("empty equals empty"), Names::EqualsNoCase(FString(), FString()));
		});
	});

	Describe(TEXT("NameArena"), [this]()
	{
		It(TEXT("claims the base then suffixes, folding case like object names"), [this]()
		{
			Names::FNameArena Arena;
			Arena.Add(FName(TEXT("taken")));
			TestTrue(TEXT("case-folded contains"), Arena.Contains(TEXT("Taken")));
			TestEqual(TEXT("free base claims itself"), Arena.Claim(TEXT("Alpha")), FString(TEXT("Alpha")));
			TestEqual(TEXT("case-variant collides"), Arena.Claim(TEXT("ALPHA")), FString(TEXT("ALPHA_2")));
			TestEqual(TEXT("claims record"), Arena.Claim(TEXT("Alpha")), FString(TEXT("Alpha_3")));
		});

		It(TEXT("clamps claims to NAME_SIZE"), [this]()
		{
			Names::FNameArena Arena;
			const FString Long = FString::ChrN(NAME_SIZE + 16, TEXT('a'));
			const FString First = Arena.Claim(Long);
			TestTrue(TEXT("clamped"), First.Len() < NAME_SIZE);
			const FString Second = Arena.Claim(Long);
			TestTrue(TEXT("suffix fits too"), Second.Len() < NAME_SIZE && Second.EndsWith(TEXT("_2")));
			// A string past NAME_SIZE cannot be an object name: seeding skips it, membership is false.
			Arena.Add(Long);
			TestFalse(TEXT("overlong never taken"), Arena.Contains(Long));
		});
	});

	Describe(TEXT("ScopeSegments"), [this]()
	{
		It(TEXT("segment encoding round-trips a name holding characters a path cannot carry bare"), [this]()
		{
			const FString Original = TEXT("My Var (odd) ; 50%");
			const FString Encoded = Names::EncodeSegment(Original);
			TestTrue(TEXT("backtick-quoted"), Encoded.StartsWith(TEXT("`")) && Encoded.EndsWith(TEXT("`")));
			// '%' is an ordinary character and needs no escaping.
			TestEqual(TEXT("quoted verbatim"), Encoded, FString(TEXT("`My Var (odd) ; 50%`")));
			TestEqual(TEXT("decoded equals original"), Names::DecodeSegment(Encoded), Original);
			// '|' is an ordinary path character (Blueprint type ids), never quoted for it alone.
			TestEqual(TEXT("pipe passes through bare"),
				Names::EncodeSegment(TEXT("Development|PrintString")), TEXT("Development|PrintString"));
		});

		It(TEXT("quotes and unescapes a backtick or backslash inside a segment"), [this]()
		{
			const FString Original = TEXT("A`B\\C");
			const FString Encoded = Names::EncodeSegment(Original);
			TestEqual(TEXT("delimiter and escape both escaped"), Encoded, FString(TEXT("`A\\`B\\\\C`")));
			TestEqual(TEXT("decoded equals original"), Names::DecodeSegment(Encoded), Original);
		});

		It(TEXT("decodes segments so names containing '/' are addressable"), [this]()
		{
			const TArray<FString> Segments = Names::SplitScopeSegments(TEXT("`Cache Pawn/Controller Link`/Custom|X"));
			TestEqual(TEXT("two segments"), Segments.Num(), 2);
			if (Segments.Num() == 2)
			{
				TestEqualSensitive(TEXT("slash-named graph"), Segments[0], TEXT("Cache Pawn/Controller Link"));
				TestEqualSensitive(TEXT("plain entry"), Segments[1], TEXT("Custom|X"));
			}
			TestEqualSensitive(TEXT("scope encoding covers '/'"),
				Names::EncodeScopeSegment(TEXT("Cache Pawn/Controller Link")), TEXT("`Cache Pawn/Controller Link`"));
		});

		It(TEXT("preserves empty segments and a segment quoted as an empty name"), [this]()
		{
			const TArray<FString> Segments = Names::SplitScopeSegments(TEXT("A//``/B"));
			TestEqual(TEXT("four segments"), Segments.Num(), 4);
			if (Segments.Num() == 4)
			{
				TestEqualSensitive(TEXT("first"), Segments[0], TEXT("A"));
				TestEqualSensitive(TEXT("middle empty"), Segments[1], TEXT(""));
				TestEqualSensitive(TEXT("quoted empty"), Segments[2], TEXT(""));
				TestEqualSensitive(TEXT("last"), Segments[3], TEXT("B"));
			}
		});

		It(TEXT("leaves an unterminated quote unchanged rather than failing"), [this]()
		{
			const TArray<FString> Segments = Names::SplitScopeSegments(TEXT("`Foo/Bar"));
			TestEqual(TEXT("one segment"), Segments.Num(), 1);
			if (Segments.Num() == 1)
			{
				TestEqualSensitive(TEXT("malformed spelling kept verbatim"), Segments[0], TEXT("`Foo/Bar"));
			}
		});

		It(TEXT("canonicalizes a scope to the quoted spelling"), [this]()
		{
			const FString Canonical = Names::CanonicalScope(TEXT("My Graph/Custom|X"));
			TestEqualSensitive(TEXT("plain spelling quotes"), Canonical, TEXT("`My Graph`/Custom|X"));
			TestEqualSensitive(TEXT("canonical form is a fixed point"), Names::CanonicalScope(Canonical), Canonical);
			TestEqualSensitive(TEXT("empty scope stays empty"), Names::CanonicalScope(FString()), FString());
		});
	});

	Describe(TEXT("FindExistingName"), [this]()
	{
		It(TEXT("finds a numbered name only when its base is a name"), [this]()
		{
			const FName Numbered(TEXT("None_7"));
			TestEqual(TEXT("None_7 finds None_7"), Names::FindExistingName(TEXT("None_7")), Numbered);
			const FName AlphaNumbered(TEXT("Alpha_7"));
			TestEqual(TEXT("a numbered name with an existing base is found"), Names::FindExistingName(TEXT("Alpha_7")), AlphaNumbered);
			// A fresh base per run, so no earlier test or run can have made it a name.
			const FString Missing = FString::Printf(TEXT("Missing%s_7"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
			TestTrue(TEXT("a numbered name whose base is not a name is not found"), Names::FindExistingName(Missing).IsNone());
			TestTrue(TEXT("a name too long for an FName is not found"), Names::FindExistingName(FString::ChrN(1100, TEXT('L'))).IsNone());
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
