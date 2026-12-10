// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "GraphDsl/DslCommentHeader.h"
#include "Tests/GraphDslTestFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace UE::GraphDsl;

BEGIN_DEFINE_SPEC(FGraphDslCommentHeaderSpec, "GraphDsl.Core.CommentHeader", GraphDslTest::Flags)
END_DEFINE_SPEC(FGraphDslCommentHeaderSpec)

void FGraphDslCommentHeaderSpec::Define()
{
	Describe(TEXT("MakeCommentHeaders"), [this]()
	{
		It(TEXT("segments a pooled group by depth transitions, tags at every depth"), [this]()
		{
			const TArray<FDslCommentHeader> Headers = MakeCommentHeaders(
				{ TEXT("outer"), TEXT("; [1 0 0] inner-a"), TEXT("; inner-b"), TEXT("tail") }, 7);
			TestEqual(TEXT("three segments"), Headers.Num(), 3);
			if (Headers.Num() == 3)
			{
				TestEqual(TEXT("outer depth"), Headers[0].Depth, 1);
				TestEqualSensitive(TEXT("outer label"), Headers[0].Text, FString(TEXT("outer")));
				TestFalse(TEXT("outer untagged"), Headers[0].bHasTag);
				TestEqual(TEXT("inner depth"), Headers[1].Depth, 2);
				TestEqualSensitive(TEXT("inner label"), Headers[1].Text, FString(TEXT("inner-a\ninner-b")));
				TestTrue(TEXT("inner tagged"), Headers[1].bHasTag);
				TestTrue(TEXT("inner color"), Headers[1].Color.Equals(FLinearColor(1.0f, 0.0f, 0.0f)));
				TestEqual(TEXT("tail back at depth 1"), Headers[2].Depth, 1);
				TestEqual(TEXT("line recorded"), Headers[0].Line, 7);
			}
		});

		It(TEXT("round-trips depth through BuildCommentHeaderLines"), [this]()
		{
			/** Depth 2 prefixes one ';' onto every payload line; the segmentation reads the
			 * same run back off the payload. The formatter renders that payload flush. */
			const TArray<FString> Lines = BuildCommentHeaderLines(
				TEXT("two\nlines"), FLinearColor::White, DefaultCommentFontSize, FLinearColor::White, 2);
			TestEqual(TEXT("payload lines"), Lines, TArray<FString>({ TEXT("; two"), TEXT("; lines") }));
			const TArray<FDslCommentHeader> Headers = MakeCommentHeaders(Lines, 1);
			if (TestEqual(TEXT("one segment"), Headers.Num(), 1))
			{
				TestEqual(TEXT("depth 2"), Headers[0].Depth, 2);
				TestEqualSensitive(TEXT("label"), Headers[0].Text, FString(TEXT("two\nlines")));
			}
		});
	});

	Describe(TEXT("ParseStrictTagNumber"), [this]()
	{
		It(TEXT("accepts the strict whole-token grammar"), [this]()
		{
			/** The accepted grammar: [+-]? (digits [. digits*] | . digits+)
			 * ([eE] [+-]? digits+)?. */
			struct { const TCHAR* Token; float Expected; } Accepted[] =
			{
				{ TEXT("+.5"), 0.5f },
				{ TEXT("1."), 1.0f },
				{ TEXT("1e+5"), 100000.0f },
				{ TEXT("-3.25"), -3.25f },
				{ TEXT("007"), 7.0f },
				{ TEXT("0.15"), 0.15f },
			};
			for (const auto& Case : Accepted)
			{
				float Value = 0.0f;
				TestTrue(FString::Printf(TEXT("accepts '%s'"), Case.Token), ParseStrictTagNumber(Case.Token, Value));
				TestTrue(FString::Printf(TEXT("value of '%s'"), Case.Token), Value == Case.Expected);
			}
		});

		It(TEXT("rejects every looser spelling"), [this]()
		{
			/** General-purpose float parsers accept these spellings, but the shared tag grammar
			 * rejects them so every dialect classifies tags consistently. */
			const TCHAR* Rejected[] =
			{
				TEXT("1e"), TEXT("."), TEXT("5f"), TEXT("e5"), TEXT("1_0"),
				TEXT(""), TEXT("nan"), TEXT("inf"), TEXT("1oops"), TEXT("+"), TEXT("--1"),
			};
			for (const TCHAR* Token : Rejected)
			{
				float Value = 0.0f;
				TestFalse(FString::Printf(TEXT("rejects '%s'"), Token), ParseStrictTagNumber(Token, Value));
			}
		});
	});

	Describe(TEXT("SplitCommentColorTag"), [this]()
	{
		auto Split = [this](const FString& Line, FLinearColor& OutColor, int32& OutFontSize, bool bExpectTag = true) -> FString
		{
			OutColor = FLinearColor::White;
			OutFontSize = DefaultCommentFontSize;
			FString Label;
			const bool bTag = SplitCommentColorTag(Line, OutColor, OutFontSize, Label);
			TestEqual(FString::Printf(TEXT("tag-present return for: %s"), *Line), bTag, bExpectTag);
			return Label;
		};

		It(TEXT("splits three-, four-, and five-slot tags"), [this, Split]()
		{
			FLinearColor Color;
			int32 FontSize = 0;
			TestEqualSensitive(TEXT("3-slot label"), Split(TEXT("[1 0 0] Alarm"), Color, FontSize), FString(TEXT("Alarm")));
			TestTrue(TEXT("3-slot color"), Color == FLinearColor(1, 0, 0, 1));
			TestEqual(TEXT("3-slot size"), FontSize, DefaultCommentFontSize);

			TestEqualSensitive(TEXT("4-slot label"), Split(TEXT("[0.15 0.15 0.15 0.5] Dim"), Color, FontSize), FString(TEXT("Dim")));
			TestTrue(TEXT("4-slot color"), Color == FLinearColor(0.15f, 0.15f, 0.15f, 0.5f));

			TestEqualSensitive(TEXT("5-slot label"), Split(TEXT("[1 1 1 1 48] Big"), Color, FontSize), FString(TEXT("Big")));
			TestTrue(TEXT("5-slot color"), Color == FLinearColor::White);
			TestEqual(TEXT("5-slot size"), FontSize, 48);
		});

		It(TEXT("rounds and clamps the size slot"), [this, Split]()
		{
			FLinearColor Color;
			int32 FontSize = 0;
			Split(TEXT("[1 1 1 1 47.6] x"), Color, FontSize);
			TestEqual(TEXT("47.6 rounds to 48"), FontSize, 48);
			Split(TEXT("[1 1 1 1 0.2] x"), Color, FontSize);
			TestEqual(TEXT("0.2 clamps to 1"), FontSize, 1);
		});

		It(TEXT("treats anything that is not a strict tag as label text"), [this, Split]()
		{
			FLinearColor Color;
			int32 FontSize = 0;
			const TCHAR* NotTags[] =
			{
				TEXT("no tag here"),
				TEXT("[1oops 0 0] label"),      // numeric prefix is not a number
				TEXT("[1 0] two slots"),        // too few
				TEXT("[1 0 0 1 48 9] six"),     // too many
				TEXT("[1 0 0 unclosed"),        // no closing bracket
			};
			for (const TCHAR* Line : NotTags)
			{
				TestEqual(FString::Printf(TEXT("whole line is the label: %s"), Line),
					Split(Line, Color, FontSize, /*bExpectTag*/ false), FString(Line));
				TestTrue(TEXT("color untouched"), Color == FLinearColor::White);
				TestEqual(TEXT("size untouched"), FontSize, DefaultCommentFontSize);
			}
		});
	});

	Describe(TEXT("MakeCommentHeader"), [this]()
	{
		It(TEXT("splits the tag off the first line and joins the label"), [this]()
		{
			const FDslCommentHeader Header = MakeCommentHeader({ TEXT("[0 0 1] Title"), TEXT("second line") }, 7);
			TestTrue(TEXT("color"), Header.Color == FLinearColor(0, 0, 1, 1));
			TestEqual(TEXT("size"), Header.FontSize, DefaultCommentFontSize);
			TestEqualSensitive(TEXT("text"), Header.Text, FString(TEXT("Title\nsecond line")));
			TestEqual(TEXT("line"), Header.Line, 7);
		});

		It(TEXT("only reads a tag on the FIRST line"), [this]()
		{
			const FDslCommentHeader Header = MakeCommentHeader({ TEXT("first"), TEXT("[1 0 0] second") }, 0);
			TestTrue(TEXT("color stays default"), Header.Color == FLinearColor::White);
			TestEqualSensitive(TEXT("text keeps the bracket"), Header.Text, FString(TEXT("first\n[1 0 0] second")));
		});
	});

	Describe(TEXT("BuildCommentHeaderLines"), [this]()
	{
		It(TEXT("emits no tag at the default color and size"), [this]()
		{
			const TArray<FString> Lines = BuildCommentHeaderLines(TEXT("Hello"), FLinearColor::White, DefaultCommentFontSize, FLinearColor::White);
			TestEqual(TEXT("one line"), Lines.Num(), 1);
			TestEqualSensitive(TEXT("no tag"), Lines[0], FString(TEXT("Hello")));
		});

		It(TEXT("emits 3, 4, or 5 slots by what departs from default"), [this]()
		{
			TArray<FString> Lines = BuildCommentHeaderLines(TEXT("Hello"), FLinearColor(1, 0, 0, 1), DefaultCommentFontSize, FLinearColor::White);
			TestEqualSensitive(TEXT("opaque color: 3 slots"), Lines[0], FString(TEXT("[1 0 0] Hello")));

			Lines = BuildCommentHeaderLines(TEXT("Hello"), FLinearColor(1, 0, 0, 0.5f), DefaultCommentFontSize, FLinearColor::White);
			TestEqualSensitive(TEXT("translucent color: 4 slots"), Lines[0], FString(TEXT("[1 0 0 0.5] Hello")));

			Lines = BuildCommentHeaderLines(TEXT("Hello"), FLinearColor::White, 48, FLinearColor::White);
			TestEqualSensitive(TEXT("sized: all 5 slots"), Lines[0], FString(TEXT("[1 1 1 1 48] Hello")));
		});

		It(TEXT("respects the caller's default color"), [this]()
		{
			/** A dialect whose boxes default to something other than White passes its own default;
			 * a box at that color emits no tag. */
			const FLinearColor BpDefault(0.15f, 0.15f, 0.15f, 0.5f);
			const TArray<FString> Lines = BuildCommentHeaderLines(TEXT("Hello"), BpDefault, DefaultCommentFontSize, BpDefault);
			TestEqualSensitive(TEXT("no tag at the dialect default"), Lines[0], FString(TEXT("Hello")));
		});

		It(TEXT("renders tag slots with %.4g"), [this]()
		{
			/** Tags cap at 4 significant digits, so a color like 1/3 nudges to 0.3333 on its
			 * first write. Values with 4 or fewer significant digits are byte-identical to
			 * exact emission. */
			const TArray<FString> Lines = BuildCommentHeaderLines(TEXT("x"), FLinearColor(1.0f / 3.0f, 0.15f, 1, 1), DefaultCommentFontSize, FLinearColor::White);
			TestEqualSensitive(TEXT("4 significant digits"), Lines[0], FString(TEXT("[0.3333 0.15 1] x")));
		});

		It(TEXT("splits, trims, and strips CR from multi-line text"), [this]()
		{
			const TArray<FString> Lines = BuildCommentHeaderLines(TEXT(" A \r\nB"), FLinearColor(1, 0, 0, 1), DefaultCommentFontSize, FLinearColor::White);
			TestEqual(TEXT("two lines"), Lines.Num(), 2);
			TestEqualSensitive(TEXT("tag prefixes the first"), Lines[0], FString(TEXT("[1 0 0] A")));
			TestEqualSensitive(TEXT("second line plain"), Lines[1], FString(TEXT("B")));
		});

		It(TEXT("emits a bare tag for an empty label"), [this]()
		{
			const TArray<FString> Lines = BuildCommentHeaderLines(FString(), FLinearColor(1, 0, 0, 1), DefaultCommentFontSize, FLinearColor::White);
			TestEqual(TEXT("one line"), Lines.Num(), 1);
			TestEqualSensitive(TEXT("tag alone"), Lines[0], FString(TEXT("[1 0 0]")));
		});

		It(TEXT("round-trips through MakeCommentHeader"), [this]()
		{
			/** Emit then parse: a 4-significant-digit color, a size, and a two-line label all
			 * survive, so the emit and parse halves agree on one grammar. */
			const FLinearColor Color(0.15f, 0.5f, 1, 0.5f);
			const TArray<FString> Lines = BuildCommentHeaderLines(TEXT("Title\ndetail"), Color, 48, FLinearColor::White);
			const FDslCommentHeader Header = MakeCommentHeader(Lines, 3);
			TestTrue(TEXT("color survives"), Header.Color == Color);
			TestEqual(TEXT("size survives"), Header.FontSize, 48);
			TestEqualSensitive(TEXT("text survives"), Header.Text, FString(TEXT("Title\ndetail")));
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
