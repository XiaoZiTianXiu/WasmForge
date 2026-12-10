// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreTypes.h"
#include "Containers/UnrealString.h"
#include "Internationalization/Regex.h"

// The engines behind FRegexPattern: ICU, and on Wasm (built without ICU) the browser's. Other builds without ICU have none.
#if WITH_TESTS && (UE_ENABLE_ICU || PLATFORM_WASM)

#include "Tests/TestHarnessAdapter.h"

namespace UE::Core::RegexTest::Private
{
	/** Every match of Pattern in Input, joined with "|" */
	FString FindAll(const TCHAR* Pattern, const FString& Input, ERegexPatternFlags Flags = ERegexPatternFlags::None)
	{
		FRegexMatcher Matcher(FRegexPattern(Pattern, Flags), Input);
		TArray<FString> Matches;
		while (Matcher.FindNext())
		{
			Matches.Add(Input.Mid(Matcher.GetMatchBeginning(), Matcher.GetMatchEnding() - Matcher.GetMatchBeginning()));
		}
		return FString::Join(Matches, TEXT("|"));
	}

	void Expect(const TCHAR* What, const FString& Actual, const FString& Expected)
	{
		if (!Actual.Equals(Expected, ESearchCase::CaseSensitive))
		{
			FAIL_CHECK(FString::Printf(TEXT("%s: got \"%s\", expected \"%s\""), What, *Actual, *Expected));
		}
	}

	void Expect(const TCHAR* What, int32 Actual, int32 Expected)
	{
		if (Actual != Expected)
		{
			FAIL_CHECK(FString::Printf(TEXT("%s: got %d, expected %d"), What, Actual, Expected));
		}
	}
}

TEST_CASE_NAMED(FRegexTest, "System::Core::Internationalization::Regex", "[.][EditorContext][ClientContext][EngineFilter]")
{
	using namespace UE::Core::RegexTest::Private;

	// Validity
	Expect(TEXT("valid pattern"), FRegexPattern(TEXT("a(b)c")).IsValid() ? 1 : 0, 1);
	Expect(TEXT("unbalanced pattern"), FRegexPattern(TEXT("invalid regex }])([{")).IsValid() ? 1 : 0, 0);
	Expect(TEXT("unclosed set"), FRegexPattern(TEXT("[ab")).IsValid() ? 1 : 0, 0);
	Expect(TEXT("matcher of an invalid pattern"), FRegexMatcher(FRegexPattern(TEXT("(a")), TEXT("a")).FindNext() ? 1 : 0, 0);

	// Literals, classes, quantifiers, anchors and case
	Expect(TEXT("contains"), FindAll(TEXT("Expected Error"), TEXT("Some Expected Error here")), TEXT("Expected Error"));
	Expect(TEXT("exact"), FindAll(TEXT("^Expected$"), TEXT("Expected error")), TEXT(""));
	Expect(TEXT("case insensitive"), FindAll(TEXT("Expecte. Error"), TEXT("EXPECTED ERROR"), ERegexPatternFlags::CaseInsensitive), TEXT("EXPECTED ERROR"));
	Expect(TEXT("escapes"), FindAll(TEXT("Response \\(-?\\d+\\)"), TEXT("Response (-12) Response (7)")), TEXT("Response (-12)|Response (7)"));
	Expect(TEXT("sets"), FindAll(TEXT("[a-c]+|[^a-z ]+"), TEXT("xabc 12 cab")), TEXT("abc|12|cab"));
	Expect(TEXT("interval and lazy"), FindAll(TEXT("a{2,3}?"), TEXT("aaaaa")), TEXT("aa|aa"));
	Expect(TEXT("dot stops at line ends"), FindAll(TEXT("a.b"), TEXT("a\nb axb")), TEXT("axb"));
	Expect(TEXT("dollar before the final line end"), FindAll(TEXT("b$"), TEXT("ab\n")), TEXT("b"));
	Expect(TEXT("multiline"), FindAll(TEXT("(?m)^\\w"), TEXT("ab\ncd")), TEXT("a|c"));
	Expect(TEXT("inline case flag"), FindAll(TEXT("a(?i)b"), TEXT("aB AB ab")), TEXT("aB|ab"));
	Expect(TEXT("quoting"), FindAll(TEXT("\\Q(a+)\\E"), TEXT("x(a+)y")), TEXT("(a+)"));
	Expect(TEXT("back reference"), FindAll(TEXT("(\\w)\\1"), TEXT("abba")), TEXT("bb"));
	Expect(TEXT("atomic group"), FindAll(TEXT("(?>a+)a"), TEXT("aaa")), TEXT(""));
	Expect(TEXT("possessive quantifier"), FindAll(TEXT("a++b|x*+x"), TEXT("aab xx")), TEXT("aab"));
	Expect(TEXT("groups after an atomic group"), FindAll(TEXT("(?>(a))(b)\\2"), TEXT("abb")), TEXT("abb"));
	Expect(TEXT("escaped letter"), FindAll(TEXT("\\y"), TEXT("xyz")), TEXT("y"));

	// Unicode: letters and digits beyond ASCII, code points outside the BMP
	Expect(TEXT("unicode word"), FindAll(TEXT("\\w+"), TEXT("h\u00e9llo w\u00f6rld")), TEXT("h\u00e9llo|w\u00f6rld"));
	Expect(TEXT("unicode case"), FindAll(TEXT("\u00e9t\u00e9"), TEXT("\u00c9T\u00c9"), ERegexPatternFlags::CaseInsensitive), TEXT("\u00c9T\u00c9"));
	Expect(TEXT("unicode property"), FindAll(TEXT("\\p{Lu}+"), TEXT("abCDe")), TEXT("CD"));
	const FString Emoji = FString(TEXT("a")) + TEXT("\xD83D\xDE00") + TEXT("b");
	Expect(TEXT("dot takes a code point"), FindAll(TEXT("a.b"), Emoji), Emoji);

	// Empty matches step one character
	Expect(TEXT("empty matches"), FindAll(TEXT("a*"), TEXT("baab")), TEXT("|aa||"));

	// Capture groups
	{
		FRegexMatcher Matcher(FRegexPattern(TEXT("(a)(b)?(c)")), TEXT("xac"));
		Expect(TEXT("group before a match"), Matcher.GetCaptureGroupBeginning(1), INDEX_NONE);
		Expect(TEXT("find"), Matcher.FindNext() ? 1 : 0, 1);
		Expect(TEXT("match begin"), Matcher.GetMatchBeginning(), 1);
		Expect(TEXT("match end"), Matcher.GetMatchEnding(), 3);
		Expect(TEXT("group 1"), Matcher.GetCaptureGroup(1), TEXT("a"));
		Expect(TEXT("group 2 took no part"), Matcher.GetCaptureGroupBeginning(2), INDEX_NONE);
		Expect(TEXT("group 2 text"), Matcher.GetCaptureGroup(2), TEXT(""));
		Expect(TEXT("group 3 begin"), Matcher.GetCaptureGroupBeginning(3), 2);
		Expect(TEXT("group 3 end"), Matcher.GetCaptureGroupEnding(3), 3);
		Expect(TEXT("no group 4"), Matcher.GetCaptureGroupBeginning(4), INDEX_NONE);
		Expect(TEXT("no second match"), Matcher.FindNext() ? 1 : 0, 0);
		Expect(TEXT("still none"), Matcher.FindNext() ? 1 : 0, 0);
	}

	// Limits
	{
		FRegexMatcher Matcher(FRegexPattern(TEXT("^b+$")), TEXT("abbbc"));
		Expect(TEXT("default begin limit"), Matcher.GetBeginLimit(), 0);
		Expect(TEXT("default end limit"), Matcher.GetEndLimit(), 5);
		Expect(TEXT("anchored outside the limits"), Matcher.FindNext() ? 1 : 0, 0);
		Matcher.SetLimits(1, 4);
		Expect(TEXT("begin limit"), Matcher.GetBeginLimit(), 1);
		Expect(TEXT("end limit"), Matcher.GetEndLimit(), 4);
		Expect(TEXT("anchored inside the limits"), Matcher.FindNext() ? 1 : 0, 1);
		Expect(TEXT("limited match"), Matcher.GetCaptureGroup(0), TEXT("bbb"));
	}

	// Replacing
	{
		FRegexMatcher Matcher(FRegexPattern(TEXT("(\\d+)-(\\d+)")), TEXT("1-2, 30-40"));
		Expect(TEXT("replace all"), Matcher.ReplaceAll(TEXT("$2:$1")), TEXT("2:1, 40:30"));
		Expect(TEXT("replace first"), Matcher.ReplaceFirst(TEXT("[$0] \\$1")), TEXT("[1-2] $1, 30-40"));
		FRegexMatcher Named(FRegexPattern(TEXT("(?<key>\\w+)=(?<value>\\w+)")), TEXT("a=b"));
		Expect(TEXT("replace named"), Named.ReplaceAll(TEXT("${value}=${key}")), TEXT("b=a"));
	}
}

#endif // WITH_TESTS && (UE_ENABLE_ICU || PLATFORM_WASM)
