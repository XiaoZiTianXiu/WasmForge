// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TextLayoutTestCommon.h"
#include "Framework/Text/SlateTextLayout.h"

#if WITH_DEV_AUTOMATION_TESTS

BEGIN_DEFINE_SPEC(FTextLayoutTextEditing, "Slate.Core.Text.TextLayout.TextEditing", EAutomationTestFlags::EngineFilter | EAutomationTestFlags_ApplicationContextMask)
	TSharedPtr<SBox> ParentWidget;
	TSharedPtr<FSlateTextLayout> SlateTextLayout;

	TArray<float> CollectBlockYsForModel(const TArray<FTextLayout::FLineView>& Views, int32 ModelIndex);
END_DEFINE_SPEC(FTextLayoutTextEditing)

TArray<float> FTextLayoutTextEditing::CollectBlockYsForModel(const TArray<FTextLayout::FLineView>& Views, int32 ModelIndex)
{
	TArray<float> Result;
	for (const FTextLayout::FLineView& View : Views)
	{
		if (View.ModelIndex == ModelIndex)
		{
			for (const TSharedRef<ILayoutBlock>& Block : View.Blocks)
			{
				Result.Add(Block->GetLocation().Y);
			}
		}
	}
	return Result;
}

// Tests for the text editing API of FTextLayout: AddLines, AddLine, InsertAt, RemoveAt,
// RemoveLine, SplitLineAt, JoinLineWithNextLine. Each mutation is exercised in two layout
// modes (NoWrap: one LineView per LineModel; Wrapping: multiple LineViews per LineModel),
// plus a Dirty test that batches all mutations on a dirtied layout and verifies a single
// UpdateLayout at the end converges to a consistent layout. Additional Describes target
// positional checks (lines shifting up or down after a structural change) and
// regressions for crashes when a model has no generated views.
void FTextLayoutTextEditing::Define()
{
	using namespace UE::SlateCore::Tests::Private;

	BeforeEach([this]()
	{
		ParentWidget    = SNew(SBox);
		SlateTextLayout = FSlateTextLayout::Create(ParentWidget.Get(), FTextBlockStyle(), false /* bLazyViewGeneration */);
	});

	AfterEach([this]()
	{
		SlateTextLayout.Reset();
		ParentWidget.Reset();
	});

	// Each LineModel produces exactly one LineView. Verifies model count, view count, and
	// text content after each mutation.
	Describe("NoWrap", [this]()
	{
		BeforeEach([this]()
		{
			ResetTextLayout(*this, *SlateTextLayout);
		});

		// AddLines on an empty layout: creates one model and one view per added text.
		It("AddLines", [this]()
		{
			FTextLayout& TextLayout = *SlateTextLayout;
			TestEqual(TEXT("LineModels.Num() before AddLines"), TextLayout.GetLineModels().Num(), 0);

			TextLayout.AddLines({
				CreateBasicNewLineData(MakeShared<FString>(Text1)),
				CreateBasicNewLineData(MakeShared<FString>(Text2)),
				CreateBasicNewLineData(MakeShared<FString>(Text3)),
			});

			TestEqual(TEXT("LineModels.Num() after AddLines"), TextLayout.GetLineModels().Num(), 3);
			if (EnsureNumberOfLinesMatch(*this, TextLayout))
			{
				EnsureAllLineViewsAreGenerated(*this, TextLayout);
			}
		});

		// AddLine appends a single model and view at the end of an existing layout.
		It("AddLine", [this]()
		{
			FTextLayout& TextLayout = *SlateTextLayout;
			TextLayout.AddLines({
				CreateBasicNewLineData(MakeShared<FString>(Text1)),
				CreateBasicNewLineData(MakeShared<FString>(Text2)),
				CreateBasicNewLineData(MakeShared<FString>(Text3)),
			});
			TestEqual(TEXT("LineModels.Num() before AddLine"), TextLayout.GetLineModels().Num(), 3);

			TextLayout.AddLine(CreateBasicNewLineData(MakeShared<FString>(Text4)));

			TestEqual(TEXT("LineModels.Num() after AddLine"), TextLayout.GetLineModels().Num(), 4);
			if (EnsureNumberOfLinesMatch(*this, TextLayout))
			{
				EnsureAllLineViewsAreGenerated(*this, TextLayout);
			}
		});

		// AddLine with a larger font: the new model's height must account for the larger size.
		It("AddLine_BigFont", [this]()
		{
			FTextLayout& TextLayout = *SlateTextLayout;
			TextLayout.AddLines({
				CreateBasicNewLineData(MakeShared<FString>(Text1)),
				CreateBasicNewLineData(MakeShared<FString>(Text2)),
				CreateBasicNewLineData(MakeShared<FString>(Text3)),
				CreateBasicNewLineData(MakeShared<FString>(Text4)),
			});
			TestEqual(TEXT("LineModels.Num() before AddLine"), TextLayout.GetLineModels().Num(), 4);

			FTextBlockStyle BigFontStyle;
			BigFontStyle.SetFontSize(BigFontStyle.Font.Size + 10.f);
			TextLayout.AddLine(CreateBasicNewLineData(MakeShared<FString>(Text5), &BigFontStyle));

			TestEqual(TEXT("LineModels.Num() after AddLine"), TextLayout.GetLineModels().Num(), 5);
			if (EnsureNumberOfLinesMatch(*this, TextLayout))
			{
				EnsureAllLineViewsAreGenerated(*this, TextLayout);
			}
		});

		// Inserting a single character at the start of line 0 shifts the existing text right.
		It("InsertAt_Char", [this]()
		{
			FTextLayout& TextLayout = *SlateTextLayout;
			TextLayout.AddLine(CreateBasicNewLineData(MakeShared<FString>(Text1)));

			const FTextLocation Loc(0, 0);
			const TCHAR AddedChar = TEXT('0');
			TextLayout.InsertAt(Loc, AddedChar);
			const FString ExpectedText = FString().AppendChar(AddedChar).Append(Text1);

			if (EnsureLineModelTextIs(*this, TextLayout, Loc.GetLineIndex(), ExpectedText)
				&& EnsureNumberOfLinesMatch(*this, TextLayout))
			{
				EnsureAllLineViewsAreGenerated(*this, TextLayout);
			}
		});

		// Inserting a string mid-line: characters before and after the insertion offset are preserved.
		It("InsertAt_FString", [this]()
		{
			FTextLayout& TextLayout = *SlateTextLayout;
			TextLayout.AddLines({
				CreateBasicNewLineData(MakeShared<FString>(Text1)),
				CreateBasicNewLineData(MakeShared<FString>(Text2)),
				CreateBasicNewLineData(MakeShared<FString>(Text3)),
			});

			const FTextLocation Loc(2, 10);
			const FString AddedString = TEXT("0123456789");
			TextLayout.InsertAt(Loc, AddedString);
			const FString ExpectedText = Text3.Left(Loc.GetOffset()) + AddedString + Text3.Mid(Loc.GetOffset());

			if (EnsureLineModelTextIs(*this, TextLayout, Loc.GetLineIndex(), ExpectedText)
				&& EnsureNumberOfLinesMatch(*this, TextLayout))
			{
				EnsureAllLineViewsAreGenerated(*this, TextLayout);
			}
		});

		// Inserting an FSlateTextRun at the end of a line: the run text is appended with its own style.
		It("InsertAt_Run", [this]()
		{
			FTextLayout& TextLayout = *SlateTextLayout;
			TextLayout.AddLines({
				CreateBasicNewLineData(MakeShared<FString>(Text1)),
				CreateBasicNewLineData(MakeShared<FString>(Text2)),
				CreateBasicNewLineData(MakeShared<FString>(Text3)),
				CreateBasicNewLineData(MakeShared<FString>(Text4)),
				CreateBasicNewLineData(MakeShared<FString>(Text5)),
				CreateBasicNewLineData(MakeShared<FString>(Text6)),
			});

			FTextBlockStyle BigFontStyle;
			BigFontStyle.SetFontSize(BigFontStyle.Font.Size + 10.f);

			const FTextLocation Loc(5, Text6.Len());
			const FString AddedString = TEXT("?!?!");
			const TSharedRef<FSlateTextRun> AddedRun = FSlateTextRun::Create(FRunInfo(), MakeShared<FString>(AddedString), BigFontStyle);
			TextLayout.InsertAt(Loc, AddedRun);
			const FString ExpectedText = Text6 + AddedString;

			if (EnsureLineModelTextIs(*this, TextLayout, Loc.GetLineIndex(), ExpectedText)
				&& EnsureNumberOfLinesMatch(*this, TextLayout))
			{
				EnsureAllLineViewsAreGenerated(*this, TextLayout);
			}
		});

		// RemoveAt deletes a count of characters at a location: the line returns to its original text.
		It("RemoveAt", [this]()
		{
			FTextLayout& TextLayout = *SlateTextLayout;
			TextLayout.AddLines({
				CreateBasicNewLineData(MakeShared<FString>(Text1)),
				CreateBasicNewLineData(MakeShared<FString>(Text2)),
				CreateBasicNewLineData(MakeShared<FString>(Text3)),
				CreateBasicNewLineData(MakeShared<FString>(Text4)),
				CreateBasicNewLineData(MakeShared<FString>(Text5)),
				CreateBasicNewLineData(MakeShared<FString>(Text6)),
			});

			// Append, then remove the appended characters: line 5 must return to Text6.
			const FTextLocation Loc(5, Text6.Len());
			const FString Appended = TEXT("?!?!");
			TextLayout.InsertAt(Loc, Appended);
			TextLayout.RemoveAt(Loc, Appended.Len());

			if (EnsureLineModelTextIs(*this, TextLayout, Loc.GetLineIndex(), Text6)
				&& EnsureNumberOfLinesMatch(*this, TextLayout))
			{
				EnsureAllLineViewsAreGenerated(*this, TextLayout);
			}
		});

		// RemoveLine removes a model and its view: the lines that followed shift up to fill the gap.
		It("RemoveLine", [this]()
		{
			FTextLayout& TextLayout = *SlateTextLayout;
			TextLayout.AddLines({
				CreateBasicNewLineData(MakeShared<FString>(Text1)),
				CreateBasicNewLineData(MakeShared<FString>(Text2)),
				CreateBasicNewLineData(MakeShared<FString>(Text3)),
				CreateBasicNewLineData(MakeShared<FString>(Text4)),
				CreateBasicNewLineData(MakeShared<FString>(Text5)),
				CreateBasicNewLineData(MakeShared<FString>(Text6)),
			});
			TestEqual(TEXT("LineModels.Num() before RemoveLine"), TextLayout.GetLineModels().Num(), 6);

			TextLayout.RemoveLine(4);

			TestEqual(TEXT("LineModels.Num() after RemoveLine"), TextLayout.GetLineModels().Num(), 5);
			// Line 4 (formerly Text5) is gone; what was at line 5 (Text6) is now at line 4.
			if (EnsureLineModelTextIs(*this, TextLayout, 4, Text6)
				&& EnsureNumberOfLinesMatch(*this, TextLayout))
			{
				EnsureAllLineViewsAreGenerated(*this, TextLayout);
			}
		});

		// SplitLineAt splits a model into two at the given offset: the left and right halves
		// of the original text end up in adjacent models.
		It("SplitLineAt", [this]()
		{
			FTextLayout& TextLayout = *SlateTextLayout;
			TextLayout.AddLines({
				CreateBasicNewLineData(MakeShared<FString>(Text1)),
				CreateBasicNewLineData(MakeShared<FString>(Text2)),
				CreateBasicNewLineData(MakeShared<FString>(Text3)),
				CreateBasicNewLineData(MakeShared<FString>(Text4)),
			});
			TestEqual(TEXT("LineModels.Num() before SplitLineAt"), TextLayout.GetLineModels().Num(), 4);

			const FTextLocation Loc(3, 20);
			TextLayout.SplitLineAt(Loc);
			const FString ExpectedLeftText  = Text4.Left(Loc.GetOffset());
			const FString ExpectedRightText = Text4.Mid(Loc.GetOffset());

			TestEqual(TEXT("LineModels.Num() after SplitLineAt"), TextLayout.GetLineModels().Num(), 5);
			if (EnsureLineModelTextIs(*this, TextLayout, Loc.GetLineIndex(), ExpectedLeftText)
				&& EnsureLineModelTextIs(*this, TextLayout, Loc.GetLineIndex() + 1, ExpectedRightText)
				&& EnsureNumberOfLinesMatch(*this, TextLayout))
			{
				EnsureAllLineViewsAreGenerated(*this, TextLayout);
			}
		});

		// JoinLineWithNextLine concatenates the next line's text into the given line and
		// removes the next line. The total model count decreases by one.
		It("JoinLineWithNextLine", [this]()
		{
			FTextLayout& TextLayout = *SlateTextLayout;
			TextLayout.AddLines({
				CreateBasicNewLineData(MakeShared<FString>(Text1)),
				CreateBasicNewLineData(MakeShared<FString>(Text2)),
				CreateBasicNewLineData(MakeShared<FString>(Text3)),
				CreateBasicNewLineData(MakeShared<FString>(Text4)),
				CreateBasicNewLineData(MakeShared<FString>(Text5)),
			});
			TestEqual(TEXT("LineModels.Num() before JoinLineWithNextLine"), TextLayout.GetLineModels().Num(), 5);

			const int32 JoinedLineIndex = 3;
			TextLayout.JoinLineWithNextLine(JoinedLineIndex);

			TestEqual(TEXT("LineModels.Num() after JoinLineWithNextLine"), TextLayout.GetLineModels().Num(), 4);
			if (EnsureLineModelTextIs(*this, TextLayout, JoinedLineIndex, Text4 + Text5)
				&& EnsureNumberOfLinesMatch(*this, TextLayout))
			{
				EnsureAllLineViewsAreGenerated(*this, TextLayout);
			}
		});

		// Runs the full sequence of mutations against a dirtied layout without intermediate
		// UpdateLayout calls. A single UpdateLayout at the end must converge to a consistent layout.
		It("Dirty", [this]()
		{
			FTextLayout& TextLayout = *SlateTextLayout;
			TextLayout.DirtyLayout();
			TestEqual(TEXT("LineModels.Num() before chain"), TextLayout.GetLineModels().Num(), 0);

			FTextBlockStyle BigFontStyle;
			BigFontStyle.SetFontSize(BigFontStyle.Font.Size + 10.f);

			TextLayout.AddLines({
				CreateBasicNewLineData(MakeShared<FString>(Text1)),
				CreateBasicNewLineData(MakeShared<FString>(Text2)),
				CreateBasicNewLineData(MakeShared<FString>(Text3)),
			});
			TextLayout.AddLine(CreateBasicNewLineData(MakeShared<FString>(Text4)));
			TextLayout.AddLine(CreateBasicNewLineData(MakeShared<FString>(Text5), &BigFontStyle));
			TextLayout.AddLine(CreateBasicNewLineData(MakeShared<FString>(Text6)));

			TextLayout.InsertAt(FTextLocation(0, 0), TEXT('0'));
			TextLayout.InsertAt(FTextLocation(2, 10), FString(TEXT("0123456789")));
			{
				const FString AddedString = TEXT("?!?!");
				const TSharedRef<FSlateTextRun> AddedRun = FSlateTextRun::Create(FRunInfo(), MakeShared<FString>(AddedString), BigFontStyle);
				TextLayout.InsertAt(FTextLocation(5, Text6.Len()), AddedRun);
			}

			const TArray<FTextLayout::FLineModel>& LineModels = TextLayout.GetLineModels();
			TextLayout.RemoveAt(FTextLocation(5, Text6.Len()), LineModels[5].Text->Len() - Text6.Len());
			TextLayout.RemoveLine(4);
			TextLayout.SplitLineAt(FTextLocation(3, 20));
			TextLayout.JoinLineWithNextLine(3);

			TextLayout.UpdateLayout();
			// Sequence: AddLines(3) + 3 AddLine = 6 -> RemoveLine = 5 -> SplitLineAt = 6 -> JoinLineWithNextLine = 5.
			TestEqual(TEXT("LineModels.Num() after chain"), TextLayout.GetLineModels().Num(), 5);
			if (EnsureNumberOfLinesMatch(*this, TextLayout))
			{
				EnsureAllLineViewsAreGenerated(*this, TextLayout);
			}
		});
	});

	// Word-wrap is on (wrapping width = 1 forces wrapping at every word) so each LineModel
	// produces multiple LineViews. NumberOfLinesMatch does NOT hold here; only full layout
	// consistency is verified.
	Describe("Wrapping", [this]()
	{
		BeforeEach([this]()
		{
			FTextLayout& TextLayout = *SlateTextLayout;
			ResetTextLayout(*this, TextLayout);
			TextLayout.SetWrappingWidth(1.0f);
			TextLayout.UpdateLayout();
		});

		// AddLines on an empty wrapped layout: each model fans out to multiple views.
		It("AddLines", [this]()
		{
			FTextLayout& TextLayout = *SlateTextLayout;
			TestEqual(TEXT("LineModels.Num() before AddLines"), TextLayout.GetLineModels().Num(), 0);

			TextLayout.AddLines({
				CreateBasicNewLineData(MakeShared<FString>(Text1)),
				CreateBasicNewLineData(MakeShared<FString>(Text2)),
				CreateBasicNewLineData(MakeShared<FString>(Text3)),
			});

			TestEqual(TEXT("LineModels.Num() after AddLines"), TextLayout.GetLineModels().Num(), 3);
			EnsureAllLineViewsAreGenerated(*this, TextLayout);
		});

		// AddLine appends a model whose views come after the existing ones in LineViews.
		It("AddLine", [this]()
		{
			FTextLayout& TextLayout = *SlateTextLayout;
			TextLayout.AddLines({
				CreateBasicNewLineData(MakeShared<FString>(Text1)),
				CreateBasicNewLineData(MakeShared<FString>(Text2)),
				CreateBasicNewLineData(MakeShared<FString>(Text3)),
			});
			TestEqual(TEXT("LineModels.Num() before AddLine"), TextLayout.GetLineModels().Num(), 3);

			TextLayout.AddLine(CreateBasicNewLineData(MakeShared<FString>(Text4)));

			TestEqual(TEXT("LineModels.Num() after AddLine"), TextLayout.GetLineModels().Num(), 4);
			EnsureAllLineViewsAreGenerated(*this, TextLayout);
		});

		// AddLine with a larger font under word-wrap: the appended model's view heights reflect the larger size.
		It("AddLine_BigFont", [this]()
		{
			FTextLayout& TextLayout = *SlateTextLayout;
			TextLayout.AddLines({
				CreateBasicNewLineData(MakeShared<FString>(Text1)),
				CreateBasicNewLineData(MakeShared<FString>(Text2)),
				CreateBasicNewLineData(MakeShared<FString>(Text3)),
				CreateBasicNewLineData(MakeShared<FString>(Text4)),
			});
			TestEqual(TEXT("LineModels.Num() before AddLine"), TextLayout.GetLineModels().Num(), 4);

			FTextBlockStyle BigFontStyle;
			BigFontStyle.SetFontSize(BigFontStyle.Font.Size + 10.f);
			TextLayout.AddLine(CreateBasicNewLineData(MakeShared<FString>(Text5), &BigFontStyle));

			TestEqual(TEXT("LineModels.Num() after AddLine"), TextLayout.GetLineModels().Num(), 5);
			EnsureAllLineViewsAreGenerated(*this, TextLayout);
		});

		// Inserting a single character at the start of line 0 under word-wrap: the line text and the LineViews array stay consistent.
		It("InsertAt_Char", [this]()
		{
			FTextLayout& TextLayout = *SlateTextLayout;
			TextLayout.AddLine(CreateBasicNewLineData(MakeShared<FString>(Text1)));

			const FTextLocation Loc(0, 0);
			const TCHAR AddedChar = TEXT('0');
			TextLayout.InsertAt(Loc, AddedChar);
			const FString ExpectedText = FString().AppendChar(AddedChar).Append(Text1);

			if (EnsureLineModelTextIs(*this, TextLayout, Loc.GetLineIndex(), ExpectedText))
			{
				EnsureAllLineViewsAreGenerated(*this, TextLayout);
			}
		});

		// Inserting a string mid-line under word-wrap: text content updates and views re-flow.
		It("InsertAt_FString", [this]()
		{
			FTextLayout& TextLayout = *SlateTextLayout;
			TextLayout.AddLines({
				CreateBasicNewLineData(MakeShared<FString>(Text1)),
				CreateBasicNewLineData(MakeShared<FString>(Text2)),
				CreateBasicNewLineData(MakeShared<FString>(Text3)),
			});

			const FTextLocation Loc(2, 10);
			const FString AddedString = TEXT("0123456789");
			TextLayout.InsertAt(Loc, AddedString);
			const FString ExpectedText = Text3.Left(Loc.GetOffset()) + AddedString + Text3.Mid(Loc.GetOffset());

			if (EnsureLineModelTextIs(*this, TextLayout, Loc.GetLineIndex(), ExpectedText))
			{
				EnsureAllLineViewsAreGenerated(*this, TextLayout);
			}
		});

		// Inserting an FSlateTextRun under word-wrap: the run text appends with its style and re-flows.
		It("InsertAt_Run", [this]()
		{
			FTextLayout& TextLayout = *SlateTextLayout;
			TextLayout.AddLines({
				CreateBasicNewLineData(MakeShared<FString>(Text1)),
				CreateBasicNewLineData(MakeShared<FString>(Text2)),
				CreateBasicNewLineData(MakeShared<FString>(Text3)),
				CreateBasicNewLineData(MakeShared<FString>(Text4)),
				CreateBasicNewLineData(MakeShared<FString>(Text5)),
				CreateBasicNewLineData(MakeShared<FString>(Text6)),
			});

			FTextBlockStyle BigFontStyle;
			BigFontStyle.SetFontSize(BigFontStyle.Font.Size + 10.f);

			const FTextLocation Loc(5, Text6.Len());
			const FString AddedString = TEXT("?!?!");
			const TSharedRef<FSlateTextRun> AddedRun = FSlateTextRun::Create(FRunInfo(), MakeShared<FString>(AddedString), BigFontStyle);
			TextLayout.InsertAt(Loc, AddedRun);
			const FString ExpectedText = Text6 + AddedString;

			if (EnsureLineModelTextIs(*this, TextLayout, Loc.GetLineIndex(), ExpectedText))
			{
				EnsureAllLineViewsAreGenerated(*this, TextLayout);
			}
		});

		// RemoveAt under word-wrap: removing previously inserted characters returns the line to its original text.
		It("RemoveAt", [this]()
		{
			FTextLayout& TextLayout = *SlateTextLayout;
			TextLayout.AddLines({
				CreateBasicNewLineData(MakeShared<FString>(Text1)),
				CreateBasicNewLineData(MakeShared<FString>(Text2)),
				CreateBasicNewLineData(MakeShared<FString>(Text3)),
				CreateBasicNewLineData(MakeShared<FString>(Text4)),
				CreateBasicNewLineData(MakeShared<FString>(Text5)),
				CreateBasicNewLineData(MakeShared<FString>(Text6)),
			});

			// Append, then remove the appended characters: line 5 must return to Text6.
			const FTextLocation Loc(5, Text6.Len());
			const FString Appended = TEXT("?!?!");
			TextLayout.InsertAt(Loc, Appended);
			TextLayout.RemoveAt(Loc, Appended.Len());

			if (EnsureLineModelTextIs(*this, TextLayout, Loc.GetLineIndex(), Text6))
			{
				EnsureAllLineViewsAreGenerated(*this, TextLayout);
			}
		});

		// RemoveLine under word-wrap: all views of the removed model are dropped and following models shift up.
		It("RemoveLine", [this]()
		{
			FTextLayout& TextLayout = *SlateTextLayout;
			TextLayout.AddLines({
				CreateBasicNewLineData(MakeShared<FString>(Text1)),
				CreateBasicNewLineData(MakeShared<FString>(Text2)),
				CreateBasicNewLineData(MakeShared<FString>(Text3)),
				CreateBasicNewLineData(MakeShared<FString>(Text4)),
				CreateBasicNewLineData(MakeShared<FString>(Text5)),
				CreateBasicNewLineData(MakeShared<FString>(Text6)),
			});
			TestEqual(TEXT("LineModels.Num() before RemoveLine"), TextLayout.GetLineModels().Num(), 6);

			TextLayout.RemoveLine(4);

			TestEqual(TEXT("LineModels.Num() after RemoveLine"), TextLayout.GetLineModels().Num(), 5);
			if (EnsureLineModelTextIs(*this, TextLayout, 4, Text6))
			{
				EnsureAllLineViewsAreGenerated(*this, TextLayout);
			}
		});

		// SplitLineAt under word-wrap: each side of the split produces its own set of wrapped views.
		It("SplitLineAt", [this]()
		{
			FTextLayout& TextLayout = *SlateTextLayout;
			TextLayout.AddLines({
				CreateBasicNewLineData(MakeShared<FString>(Text1)),
				CreateBasicNewLineData(MakeShared<FString>(Text2)),
				CreateBasicNewLineData(MakeShared<FString>(Text3)),
				CreateBasicNewLineData(MakeShared<FString>(Text4)),
			});
			TestEqual(TEXT("LineModels.Num() before SplitLineAt"), TextLayout.GetLineModels().Num(), 4);

			const FTextLocation Loc(3, 20);
			TextLayout.SplitLineAt(Loc);
			const FString ExpectedLeftText  = Text4.Left(Loc.GetOffset());
			const FString ExpectedRightText = Text4.Mid(Loc.GetOffset());

			TestEqual(TEXT("LineModels.Num() after SplitLineAt"), TextLayout.GetLineModels().Num(), 5);
			if (EnsureLineModelTextIs(*this, TextLayout, Loc.GetLineIndex(), ExpectedLeftText)
				&& EnsureLineModelTextIs(*this, TextLayout, Loc.GetLineIndex() + 1, ExpectedRightText))
			{
				EnsureAllLineViewsAreGenerated(*this, TextLayout);
			}
		});

		// JoinLineWithNextLine under word-wrap: views from both models merge and re-flow under the wrap width.
		It("JoinLineWithNextLine", [this]()
		{
			FTextLayout& TextLayout = *SlateTextLayout;
			TextLayout.AddLines({
				CreateBasicNewLineData(MakeShared<FString>(Text1)),
				CreateBasicNewLineData(MakeShared<FString>(Text2)),
				CreateBasicNewLineData(MakeShared<FString>(Text3)),
				CreateBasicNewLineData(MakeShared<FString>(Text4)),
				CreateBasicNewLineData(MakeShared<FString>(Text5)),
			});
			TestEqual(TEXT("LineModels.Num() before JoinLineWithNextLine"), TextLayout.GetLineModels().Num(), 5);

			const int32 JoinedLineIndex = 3;
			TextLayout.JoinLineWithNextLine(JoinedLineIndex);

			TestEqual(TEXT("LineModels.Num() after JoinLineWithNextLine"), TextLayout.GetLineModels().Num(), 4);
			if (EnsureLineModelTextIs(*this, TextLayout, JoinedLineIndex, Text4 + Text5))
			{
				EnsureAllLineViewsAreGenerated(*this, TextLayout);
			}
		});

		// Same as NoWrap.Dirty but with word-wrap enabled.
		It("Dirty", [this]()
		{
			FTextLayout& TextLayout = *SlateTextLayout;
			TextLayout.DirtyLayout();
			TestEqual(TEXT("LineModels.Num() before chain"), TextLayout.GetLineModels().Num(), 0);

			FTextBlockStyle BigFontStyle;
			BigFontStyle.SetFontSize(BigFontStyle.Font.Size + 10.f);

			TextLayout.AddLines({
				CreateBasicNewLineData(MakeShared<FString>(Text1)),
				CreateBasicNewLineData(MakeShared<FString>(Text2)),
				CreateBasicNewLineData(MakeShared<FString>(Text3)),
			});
			TextLayout.AddLine(CreateBasicNewLineData(MakeShared<FString>(Text4)));
			TextLayout.AddLine(CreateBasicNewLineData(MakeShared<FString>(Text5), &BigFontStyle));
			TextLayout.AddLine(CreateBasicNewLineData(MakeShared<FString>(Text6)));

			TextLayout.InsertAt(FTextLocation(0, 0), TEXT('0'));
			TextLayout.InsertAt(FTextLocation(2, 10), FString(TEXT("0123456789")));
			{
				const FString AddedString = TEXT("?!?!");
				const TSharedRef<FSlateTextRun> AddedRun = FSlateTextRun::Create(FRunInfo(), MakeShared<FString>(AddedString), BigFontStyle);
				TextLayout.InsertAt(FTextLocation(5, Text6.Len()), AddedRun);
			}

			const TArray<FTextLayout::FLineModel>& LineModels = TextLayout.GetLineModels();
			TextLayout.RemoveAt(FTextLocation(5, Text6.Len()), LineModels[5].Text->Len() - Text6.Len());
			TextLayout.RemoveLine(4);
			TextLayout.SplitLineAt(FTextLocation(3, 20));
			TextLayout.JoinLineWithNextLine(3);

			TextLayout.UpdateLayout();
			// Sequence: AddLines(3) + 3 AddLine = 6 -> RemoveLine = 5 -> SplitLineAt = 6 -> JoinLineWithNextLine = 5.
			TestEqual(TEXT("LineModels.Num() after chain"), TextLayout.GetLineModels().Num(), 5);
			EnsureAllLineViewsAreGenerated(*this, TextLayout);
		});
	});

	// Lazy view generation: AddLines, AddLine, and mutations do NOT generate views.
	// Views are generated on demand by FLineViewIterator. This section covers three
	// regimes specific to lazy mode:
	//   - PureLazy: mutations on a layout with no views generated; verifies model
	//     state is correct and LineViews stays empty.
	//   - PartialGeneration: views generated for a subset of models, then mutate.
	//     Verifies that the view-side shifting helpers handle a sparse views array.
	//   - PostMutationIteration: after a mutation, walking the iterator through
	//     every model must produce a fully consistent layout.
	Describe("Lazy", [this]()
	{
		BeforeEach([this]()
		{
			SlateTextLayout = FSlateTextLayout::Create(ParentWidget.Get(), FTextBlockStyle(), true /* bLazyViewGeneration */);
		});

		// Mutations on a lazy layout without any iterator use: LineModels must update
		// correctly and LineViews must remain empty.
		Describe("PureLazy", [this]()
		{
			BeforeEach([this]()
			{
				ResetTextLayout(*this, *SlateTextLayout);
			});

			// AddLines on a lazy layout creates models but no views.
			It("AddLines", [this]()
			{
				FTextLayout& TextLayout = *SlateTextLayout;
				TestEqual(TEXT("LineModels.Num() before AddLines"), TextLayout.GetLineModels().Num(), 0);

				TextLayout.AddLines({
					CreateBasicNewLineData(MakeShared<FString>(Text1)),
					CreateBasicNewLineData(MakeShared<FString>(Text2)),
					CreateBasicNewLineData(MakeShared<FString>(Text3)),
				});

				TestEqual(TEXT("LineModels.Num() after AddLines"), TextLayout.GetLineModels().Num(), 3);
				TestEqual(TEXT("LineViews.Num() should be 0 in lazy mode"), TextLayout.GetLineViews().Num(), 0);
			});

			// AddLine on a lazy layout appends a model but no view.
			It("AddLine", [this]()
			{
				FTextLayout& TextLayout = *SlateTextLayout;
				TextLayout.AddLines({
					CreateBasicNewLineData(MakeShared<FString>(Text1)),
					CreateBasicNewLineData(MakeShared<FString>(Text2)),
				});
				TestEqual(TEXT("LineModels.Num() before AddLine"), TextLayout.GetLineModels().Num(), 2);

				TextLayout.AddLine(CreateBasicNewLineData(MakeShared<FString>(Text3)));

				TestEqual(TEXT("LineModels.Num() after AddLine"), TextLayout.GetLineModels().Num(), 3);
				EnsureLineModelTextIs(*this, TextLayout, 2, Text3);
				TestEqual(TEXT("LineViews.Num() should remain 0"), TextLayout.GetLineViews().Num(), 0);
			});

			// InsertAt on a lazy layout updates model text but does not generate a view.
			It("InsertAt", [this]()
			{
				FTextLayout& TextLayout = *SlateTextLayout;
				TextLayout.AddLines({
					CreateBasicNewLineData(MakeShared<FString>(Text1)),
					CreateBasicNewLineData(MakeShared<FString>(Text2)),
				});

				TextLayout.InsertAt(FTextLocation(0, 0), TEXT('X'));

				EnsureLineModelTextIs(*this, TextLayout, 0, FString().AppendChar(TEXT('X')).Append(Text1));
				EnsureLineModelTextIs(*this, TextLayout, 1, Text2);
				TestEqual(TEXT("LineViews.Num() should remain 0"), TextLayout.GetLineViews().Num(), 0);
			});

			// RemoveAt on a lazy layout updates model text but does not generate a view.
			It("RemoveAt", [this]()
			{
				FTextLayout& TextLayout = *SlateTextLayout;
				TextLayout.AddLines({
					CreateBasicNewLineData(MakeShared<FString>(Text1)),
					CreateBasicNewLineData(MakeShared<FString>(Text2)),
				});

				TextLayout.RemoveAt(FTextLocation(0, 0), 5);

				EnsureLineModelTextIs(*this, TextLayout, 0, Text1.Mid(5));
				TestEqual(TEXT("LineViews.Num() should remain 0"), TextLayout.GetLineViews().Num(), 0);
			});

			// RemoveLine on a lazy layout decreases model count without touching views.
			It("RemoveLine", [this]()
			{
				FTextLayout& TextLayout = *SlateTextLayout;
				TextLayout.AddLines({
					CreateBasicNewLineData(MakeShared<FString>(Text1)),
					CreateBasicNewLineData(MakeShared<FString>(Text2)),
					CreateBasicNewLineData(MakeShared<FString>(Text3)),
				});
				TestEqual(TEXT("LineModels.Num() before RemoveLine"), TextLayout.GetLineModels().Num(), 3);

				TextLayout.RemoveLine(1);

				TestEqual(TEXT("LineModels.Num() after RemoveLine"), TextLayout.GetLineModels().Num(), 2);
				EnsureLineModelTextIs(*this, TextLayout, 0, Text1);
				EnsureLineModelTextIs(*this, TextLayout, 1, Text3);
				TestEqual(TEXT("LineViews.Num() should remain 0"), TextLayout.GetLineViews().Num(), 0);
			});

			// SplitLineAt on a lazy layout splits a model into two without generating views.
			It("SplitLineAt", [this]()
			{
				FTextLayout& TextLayout = *SlateTextLayout;
				TextLayout.AddLines({
					CreateBasicNewLineData(MakeShared<FString>(Text1)),
					CreateBasicNewLineData(MakeShared<FString>(Text2)),
				});
				TestEqual(TEXT("LineModels.Num() before SplitLineAt"), TextLayout.GetLineModels().Num(), 2);

				TextLayout.SplitLineAt(FTextLocation(0, 5));

				TestEqual(TEXT("LineModels.Num() after SplitLineAt"), TextLayout.GetLineModels().Num(), 3);
				EnsureLineModelTextIs(*this, TextLayout, 0, Text1.Left(5));
				EnsureLineModelTextIs(*this, TextLayout, 1, Text1.Mid(5));
				EnsureLineModelTextIs(*this, TextLayout, 2, Text2);
				TestEqual(TEXT("LineViews.Num() should remain 0"), TextLayout.GetLineViews().Num(), 0);
			});

			// JoinLineWithNextLine on a lazy layout merges two models without generating views.
			It("JoinLineWithNextLine", [this]()
			{
				FTextLayout& TextLayout = *SlateTextLayout;
				TextLayout.AddLines({
					CreateBasicNewLineData(MakeShared<FString>(Text1)),
					CreateBasicNewLineData(MakeShared<FString>(Text2)),
				});
				TestEqual(TEXT("LineModels.Num() before JoinLineWithNextLine"), TextLayout.GetLineModels().Num(), 2);

				TextLayout.JoinLineWithNextLine(0);

				TestEqual(TEXT("LineModels.Num() after JoinLineWithNextLine"), TextLayout.GetLineModels().Num(), 1);
				EnsureLineModelTextIs(*this, TextLayout, 0, Text1 + Text2);
				TestEqual(TEXT("LineViews.Num() should remain 0"), TextLayout.GetLineViews().Num(), 0);
			});
		});

		// Iterator generated views for models 0 and 1 only (out of 5). Mutating either
		// inside or outside that subset must keep surviving views correctly indexed.
		Describe("PartialGeneration", [this]()
		{
			BeforeEach([this]()
			{
				FTextLayout& TextLayout = *SlateTextLayout;
				ResetTextLayout(*this, TextLayout);
				TextLayout.AddLines({
					CreateBasicNewLineData(MakeShared<FString>(Text1)),
					CreateBasicNewLineData(MakeShared<FString>(Text2)),
					CreateBasicNewLineData(MakeShared<FString>(Text3)),
					CreateBasicNewLineData(MakeShared<FString>(Text4)),
					CreateBasicNewLineData(MakeShared<FString>(Text5)),
				});
				// Generate views for models 0 and 1 only.
				FTextLayout::FLineViewIterator It = FTextLayout::FLineViewIterator::FromFirstViewOfLineModelIndex(TextLayout, 0);
				++It; // increment generates the view for model 1
				TestEqual(TEXT("Setup: exactly 2 views generated"), TextLayout.GetLineViews().Num(), 2);
			});

			// RemoveLine on a generated model: its view is removed and surviving views' ModelIndices shift down.
			It("RemoveLine_Generated", [this]()
			{
				FTextLayout& TextLayout = *SlateTextLayout;
				TestEqual(TEXT("LineModels.Num() before RemoveLine"), TextLayout.GetLineModels().Num(), 5);

				TextLayout.RemoveLine(0);

				TestEqual(TEXT("LineModels.Num() after RemoveLine"), TextLayout.GetLineModels().Num(), 4);
				EnsureLineModelTextIs(*this, TextLayout, 0, Text2);
				const TArray<FTextLayout::FLineView>& Views = TextLayout.GetLineViews();
				TestEqual(TEXT("Views remaining"), Views.Num(), 1);
				TestEqual(TEXT("Surviving view ModelIndex shifted to 0"), Views[0].ModelIndex, 0);
				EnsureLineViewOffsetsMatch(*this, TextLayout);
				TestTrue(TEXT("ValidateLineLayout"), TextLayout.ValidateLineLayout());
			});

			// RemoveLine on an ungenerated model: generated views are untouched.
			It("RemoveLine_Ungenerated", [this]()
			{
				FTextLayout& TextLayout = *SlateTextLayout;
				TestEqual(TEXT("LineModels.Num() before RemoveLine"), TextLayout.GetLineModels().Num(), 5);

				TextLayout.RemoveLine(3);

				TestEqual(TEXT("LineModels.Num() after RemoveLine"), TextLayout.GetLineModels().Num(), 4);
				EnsureLineModelTextIs(*this, TextLayout, 3, Text5);
				const TArray<FTextLayout::FLineView>& Views = TextLayout.GetLineViews();
				TestEqual(TEXT("Views untouched"), Views.Num(), 2);
				TestEqual(TEXT("View[0] ModelIndex"), Views[0].ModelIndex, 0);
				TestEqual(TEXT("View[1] ModelIndex"), Views[1].ModelIndex, 1);
				EnsureLineViewOffsetsMatch(*this, TextLayout);
				TestTrue(TEXT("ValidateLineLayout"), TextLayout.ValidateLineLayout());
			});

			// SplitLineAt on a generated model: its view is removed; surviving view's
			// ModelIndex shifts up by one to account for the inserted right-hand model.
			It("SplitLineAt_Generated", [this]()
			{
				FTextLayout& TextLayout = *SlateTextLayout;
				TestEqual(TEXT("LineModels.Num() before SplitLineAt"), TextLayout.GetLineModels().Num(), 5);

				TextLayout.SplitLineAt(FTextLocation(0, 5));

				TestEqual(TEXT("LineModels.Num() after SplitLineAt"), TextLayout.GetLineModels().Num(), 6);
				EnsureLineModelTextIs(*this, TextLayout, 0, Text1.Left(5));
				EnsureLineModelTextIs(*this, TextLayout, 1, Text1.Mid(5));
				const TArray<FTextLayout::FLineView>& Views = TextLayout.GetLineViews();
				TestEqual(TEXT("Views remaining"), Views.Num(), 1);
				TestEqual(TEXT("Surviving view ModelIndex shifted to 2"), Views[0].ModelIndex, 2);
				EnsureLineViewOffsetsMatch(*this, TextLayout);
				TestTrue(TEXT("ValidateLineLayout"), TextLayout.ValidateLineLayout());
			});

			// SplitLineAt on an ungenerated model: generated views are untouched.
			It("SplitLineAt_Ungenerated", [this]()
			{
				FTextLayout& TextLayout = *SlateTextLayout;
				TestEqual(TEXT("LineModels.Num() before SplitLineAt"), TextLayout.GetLineModels().Num(), 5);

				TextLayout.SplitLineAt(FTextLocation(3, 5));

				TestEqual(TEXT("LineModels.Num() after SplitLineAt"), TextLayout.GetLineModels().Num(), 6);
				EnsureLineModelTextIs(*this, TextLayout, 3, Text4.Left(5));
				EnsureLineModelTextIs(*this, TextLayout, 4, Text4.Mid(5));
				const TArray<FTextLayout::FLineView>& Views = TextLayout.GetLineViews();
				TestEqual(TEXT("Views untouched"), Views.Num(), 2);
				TestEqual(TEXT("View[0] ModelIndex"), Views[0].ModelIndex, 0);
				TestEqual(TEXT("View[1] ModelIndex"), Views[1].ModelIndex, 1);
				EnsureLineViewOffsetsMatch(*this, TextLayout);
				TestTrue(TEXT("ValidateLineLayout"), TextLayout.ValidateLineLayout());
			});

			// InsertAt on a generated model: its view is removed, regen is skipped in lazy.
			// Surviving view's ModelIndex is unchanged because the model count did not change.
			It("InsertAt_Generated", [this]()
			{
				FTextLayout& TextLayout = *SlateTextLayout;
				TextLayout.InsertAt(FTextLocation(0, 0), TEXT('X'));

				EnsureLineModelTextIs(*this, TextLayout, 0, FString().AppendChar(TEXT('X')).Append(Text1));
				const TArray<FTextLayout::FLineView>& Views = TextLayout.GetLineViews();
				TestEqual(TEXT("Views remaining"), Views.Num(), 1);
				TestEqual(TEXT("Surviving view ModelIndex unchanged"), Views[0].ModelIndex, 1);
				EnsureLineViewOffsetsMatch(*this, TextLayout);
				TestTrue(TEXT("ValidateLineLayout"), TextLayout.ValidateLineLayout());
			});

			// InsertAt on an ungenerated model: generated views are untouched.
			It("InsertAt_Ungenerated", [this]()
			{
				FTextLayout& TextLayout = *SlateTextLayout;
				const FString Inserted = TEXT("XYZ");
				TextLayout.InsertAt(FTextLocation(2, 5), Inserted);

				EnsureLineModelTextIs(*this, TextLayout, 2, Text3.Left(5) + Inserted + Text3.Mid(5));
				const TArray<FTextLayout::FLineView>& Views = TextLayout.GetLineViews();
				TestEqual(TEXT("Views untouched"), Views.Num(), 2);
				TestEqual(TEXT("View[0] ModelIndex"), Views[0].ModelIndex, 0);
				TestEqual(TEXT("View[1] ModelIndex"), Views[1].ModelIndex, 1);
				EnsureLineViewOffsetsMatch(*this, TextLayout);
				TestTrue(TEXT("ValidateLineLayout"), TextLayout.ValidateLineLayout());
			});

			// JoinLineWithNextLine where the kept model is generated and the merged-in next
			// model is ungenerated: the kept model's view is removed (regen skipped).
			It("JoinLineWithNextLine_GeneratedWithUngenerated", [this]()
			{
				FTextLayout& TextLayout = *SlateTextLayout;
				TestEqual(TEXT("LineModels.Num() before JoinLineWithNextLine"), TextLayout.GetLineModels().Num(), 5);

				TextLayout.JoinLineWithNextLine(1); // model 1 (generated) + model 2 (ungenerated)

				TestEqual(TEXT("LineModels.Num() after JoinLineWithNextLine"), TextLayout.GetLineModels().Num(), 4);
				EnsureLineModelTextIs(*this, TextLayout, 1, Text2 + Text3);
				const TArray<FTextLayout::FLineView>& Views = TextLayout.GetLineViews();
				TestEqual(TEXT("Views remaining"), Views.Num(), 1);
				TestEqual(TEXT("Surviving view ModelIndex unchanged"), Views[0].ModelIndex, 0);
				EnsureLineViewOffsetsMatch(*this, TextLayout);
				TestTrue(TEXT("ValidateLineLayout"), TextLayout.ValidateLineLayout());
			});

			// JoinLineWithNextLine where both models are ungenerated: generated views are untouched.
			It("JoinLineWithNextLine_UngeneratedWithUngenerated", [this]()
			{
				FTextLayout& TextLayout = *SlateTextLayout;
				TestEqual(TEXT("LineModels.Num() before JoinLineWithNextLine"), TextLayout.GetLineModels().Num(), 5);

				TextLayout.JoinLineWithNextLine(3); // model 3 (ungenerated) + model 4 (ungenerated)

				TestEqual(TEXT("LineModels.Num() after JoinLineWithNextLine"), TextLayout.GetLineModels().Num(), 4);
				EnsureLineModelTextIs(*this, TextLayout, 3, Text4 + Text5);
				const TArray<FTextLayout::FLineView>& Views = TextLayout.GetLineViews();
				TestEqual(TEXT("Views untouched"), Views.Num(), 2);
				TestEqual(TEXT("View[0] ModelIndex"), Views[0].ModelIndex, 0);
				TestEqual(TEXT("View[1] ModelIndex"), Views[1].ModelIndex, 1);
				EnsureLineViewOffsetsMatch(*this, TextLayout);
				TestTrue(TEXT("ValidateLineLayout"), TextLayout.ValidateLineLayout());
			});
		});

		// After a mutation, walking the iterator end-to-end must generate all missing views and
		// produce a fully consistent layout: every model has a view and every view's OffsetY
		// equals the previous view's GetBottomOffset().
		Describe("PostMutationIteration", [this]()
		{
			BeforeEach([this]()
			{
				ResetTextLayout(*this, *SlateTextLayout);
			});

			It("AfterAddLines", [this]()
			{
				FTextLayout& TextLayout = *SlateTextLayout;
				TestEqual(TEXT("LineModels.Num() before AddLines"), TextLayout.GetLineModels().Num(), 0);

				TextLayout.AddLines({
					CreateBasicNewLineData(MakeShared<FString>(Text1)),
					CreateBasicNewLineData(MakeShared<FString>(Text2)),
					CreateBasicNewLineData(MakeShared<FString>(Text3)),
				});

				TestEqual(TEXT("LineModels.Num() after AddLines"), TextLayout.GetLineModels().Num(), 3);
				for (FTextLayout::FLineViewIterator It = FTextLayout::FLineViewIterator::FromFirstViewOfLineModelIndex(TextLayout, 0); It; ++It) {}
				EnsureAllLineViewsAreGenerated(*this, TextLayout);
			});

			It("AfterAddLine", [this]()
			{
				FTextLayout& TextLayout = *SlateTextLayout;
				TextLayout.AddLines({
					CreateBasicNewLineData(MakeShared<FString>(Text1)),
					CreateBasicNewLineData(MakeShared<FString>(Text2)),
				});
				TestEqual(TEXT("LineModels.Num() before AddLine"), TextLayout.GetLineModels().Num(), 2);

				TextLayout.AddLine(CreateBasicNewLineData(MakeShared<FString>(Text3)));

				TestEqual(TEXT("LineModels.Num() after AddLine"), TextLayout.GetLineModels().Num(), 3);
				for (FTextLayout::FLineViewIterator It = FTextLayout::FLineViewIterator::FromFirstViewOfLineModelIndex(TextLayout, 0); It; ++It) {}
				EnsureAllLineViewsAreGenerated(*this, TextLayout);
			});

			It("AfterInsertAt", [this]()
			{
				FTextLayout& TextLayout = *SlateTextLayout;
				TextLayout.AddLines({
					CreateBasicNewLineData(MakeShared<FString>(Text1)),
					CreateBasicNewLineData(MakeShared<FString>(Text2)),
					CreateBasicNewLineData(MakeShared<FString>(Text3)),
				});
				TextLayout.InsertAt(FTextLocation(1, 5), FString(TEXT("XYZ")));
				for (FTextLayout::FLineViewIterator It = FTextLayout::FLineViewIterator::FromFirstViewOfLineModelIndex(TextLayout, 0); It; ++It) {}
				EnsureAllLineViewsAreGenerated(*this, TextLayout);
			});

			It("AfterRemoveAt", [this]()
			{
				FTextLayout& TextLayout = *SlateTextLayout;
				TextLayout.AddLines({
					CreateBasicNewLineData(MakeShared<FString>(Text1)),
					CreateBasicNewLineData(MakeShared<FString>(Text2)),
				});
				TextLayout.RemoveAt(FTextLocation(0, 0), 5);
				for (FTextLayout::FLineViewIterator It = FTextLayout::FLineViewIterator::FromFirstViewOfLineModelIndex(TextLayout, 0); It; ++It) {}
				EnsureAllLineViewsAreGenerated(*this, TextLayout);
			});

			It("AfterRemoveLine", [this]()
			{
				FTextLayout& TextLayout = *SlateTextLayout;
				TextLayout.AddLines({
					CreateBasicNewLineData(MakeShared<FString>(Text1)),
					CreateBasicNewLineData(MakeShared<FString>(Text2)),
					CreateBasicNewLineData(MakeShared<FString>(Text3)),
				});
				TestEqual(TEXT("LineModels.Num() before RemoveLine"), TextLayout.GetLineModels().Num(), 3);

				TextLayout.RemoveLine(1);

				TestEqual(TEXT("LineModels.Num() after RemoveLine"), TextLayout.GetLineModels().Num(), 2);
				for (FTextLayout::FLineViewIterator It = FTextLayout::FLineViewIterator::FromFirstViewOfLineModelIndex(TextLayout, 0); It; ++It) {}
				EnsureAllLineViewsAreGenerated(*this, TextLayout);
			});

			It("AfterSplitLineAt", [this]()
			{
				FTextLayout& TextLayout = *SlateTextLayout;
				TextLayout.AddLines({
					CreateBasicNewLineData(MakeShared<FString>(Text1)),
					CreateBasicNewLineData(MakeShared<FString>(Text2)),
				});
				TestEqual(TEXT("LineModels.Num() before SplitLineAt"), TextLayout.GetLineModels().Num(), 2);

				TextLayout.SplitLineAt(FTextLocation(0, 5));

				TestEqual(TEXT("LineModels.Num() after SplitLineAt"), TextLayout.GetLineModels().Num(), 3);
				for (FTextLayout::FLineViewIterator It = FTextLayout::FLineViewIterator::FromFirstViewOfLineModelIndex(TextLayout, 0); It; ++It) {}
				EnsureAllLineViewsAreGenerated(*this, TextLayout);
			});

			It("AfterJoinLineWithNextLine", [this]()
			{
				FTextLayout& TextLayout = *SlateTextLayout;
				TextLayout.AddLines({
					CreateBasicNewLineData(MakeShared<FString>(Text1)),
					CreateBasicNewLineData(MakeShared<FString>(Text2)),
					CreateBasicNewLineData(MakeShared<FString>(Text3)),
				});
				TestEqual(TEXT("LineModels.Num() before JoinLineWithNextLine"), TextLayout.GetLineModels().Num(), 3);

				TextLayout.JoinLineWithNextLine(0);

				TestEqual(TEXT("LineModels.Num() after JoinLineWithNextLine"), TextLayout.GetLineModels().Num(), 2);
				for (FTextLayout::FLineViewIterator It = FTextLayout::FLineViewIterator::FromFirstViewOfLineModelIndex(TextLayout, 0); It; ++It) {}
				EnsureAllLineViewsAreGenerated(*this, TextLayout);
			});

			// Mutation interleaved with iteration: iterate partway, mutate, then continue iterating.
			// The remaining iterations must still produce consistent views.
			It("AfterPartialIterationThenMutation", [this]()
			{
				FTextLayout& TextLayout = *SlateTextLayout;
				TextLayout.AddLines({
					CreateBasicNewLineData(MakeShared<FString>(Text1)),
					CreateBasicNewLineData(MakeShared<FString>(Text2)),
					CreateBasicNewLineData(MakeShared<FString>(Text3)),
					CreateBasicNewLineData(MakeShared<FString>(Text4)),
					CreateBasicNewLineData(MakeShared<FString>(Text5)),
				});
				TestEqual(TEXT("LineModels.Num() before RemoveLine"), TextLayout.GetLineModels().Num(), 5);

				// Generate views for models 0 and 1, then mutate at an ungenerated model.
				{
					FTextLayout::FLineViewIterator It = FTextLayout::FLineViewIterator::FromFirstViewOfLineModelIndex(TextLayout, 0);
					++It;
				}
				TextLayout.RemoveLine(3); // model 3 is ungenerated

				TestEqual(TEXT("LineModels.Num() after RemoveLine"), TextLayout.GetLineModels().Num(), 4);
				// Finish iterating to generate the remaining views.
				for (FTextLayout::FLineViewIterator It = FTextLayout::FLineViewIterator::FromFirstViewOfLineModelIndex(TextLayout, 0); It; ++It) {}
				EnsureAllLineViewsAreGenerated(*this, TextLayout);
				EnsureLineModelTextIs(*this, TextLayout, 3, Text5);
			});
		});
	});

	// Splitting a line inserts new content above the lines that follow it: those lines
	// must shift downward to make room.
	Describe("SplitLineAt", [this]()
	{
		BeforeEach([this]()
		{
			FTextLayout& TextLayout = *SlateTextLayout;
			ResetTextLayout(*this, TextLayout);
			TextLayout.SetWrappingWidth(1.0f);
			TextLayout.UpdateLayout();
			TextLayout.AddLines({
				CreateBasicNewLineData(MakeShared<FString>(Text1)),
				CreateBasicNewLineData(MakeShared<FString>(Text2)),
				CreateBasicNewLineData(MakeShared<FString>(Text3)),
			});
		});

		It("ShiftsDown", [this]()
		{
			FTextLayout& TextLayout = *SlateTextLayout;
			const TArray<float> YsBefore = CollectBlockYsForModel(TextLayout.GetLineViews(), 2);
			if (!TestTrue(TEXT("No blocks for model 2 before split"), YsBefore.Num() > 0))
			{
				return;
			}
			TestEqual(TEXT("LineModels.Num() before SplitLineAt"), TextLayout.GetLineModels().Num(), 3);

			TextLayout.SplitLineAt(FTextLocation(0, 5));

			TestEqual(TEXT("LineModels.Num() after SplitLineAt"), TextLayout.GetLineModels().Num(), 4);
			const TArray<float> YsAfter = CollectBlockYsForModel(TextLayout.GetLineViews(), 3);
			if (!TestEqual(TEXT("Block count changed after split"), YsAfter.Num(), YsBefore.Num()))
			{
				return;
			}
			for (int32 i = 0; i < YsBefore.Num(); ++i)
			{
				TestTrue(FString::Printf(TEXT("Block[%d] did not shift down: %f -> %f"), i, YsBefore[i], YsAfter[i]),
					YsAfter[i] > YsBefore[i]);
			}
			EnsureAllLineViewsAreGenerated(*this, TextLayout);
		});
	});

	// Removing a line closes the gap it occupied: the lines that followed it must
	// shift upward to fill the space.
	Describe("RemoveLine", [this]()
	{
		BeforeEach([this]()
		{
			FTextLayout& TextLayout = *SlateTextLayout;
			ResetTextLayout(*this, TextLayout);
			TextLayout.SetWrappingWidth(1.0f);
			TextLayout.UpdateLayout();
			TextLayout.AddLines({
				CreateBasicNewLineData(MakeShared<FString>(Text1)),
				CreateBasicNewLineData(MakeShared<FString>(Text2)),
			});
		});

		It("ShiftsUp", [this]()
		{
			FTextLayout& TextLayout = *SlateTextLayout;
			const TArray<float> YsBefore = CollectBlockYsForModel(TextLayout.GetLineViews(), 1);
			if (!TestTrue(TEXT("No blocks for model 1 before removal"), YsBefore.Num() > 0))
			{
				return;
			}
			TestEqual(TEXT("LineModels.Num() before RemoveLine"), TextLayout.GetLineModels().Num(), 2);

			TextLayout.RemoveLine(0);

			TestEqual(TEXT("LineModels.Num() after RemoveLine"), TextLayout.GetLineModels().Num(), 1);
			const TArray<float> YsAfter = CollectBlockYsForModel(TextLayout.GetLineViews(), 0);
			if (!TestEqual(TEXT("Block count changed after removal"), YsAfter.Num(), YsBefore.Num()))
			{
				return;
			}
			for (int32 i = 0; i < YsBefore.Num(); ++i)
			{
				TestTrue(FString::Printf(TEXT("Block[%d] did not shift up: %f -> %f"), i, YsBefore[i], YsAfter[i]),
					YsAfter[i] < YsBefore[i]);
			}
			EnsureAllLineViewsAreGenerated(*this, TextLayout);
		});
	});

	// Regression: RemoveLineViewsForLineModel returns INDEX_NONE when the model has no
	// generated views. ShiftLineViewModelIndices and ShiftLinesVertically previously
	// crashed on that value.
	Describe("RemoveLine_NoViews", [this]()
	{
		BeforeEach([this]()
		{
			FTextLayout& TextLayout = *SlateTextLayout;
			ResetTextLayout(*this, TextLayout);
			// Dirty the layout before adding lines so CreateLineViewForLineModel is skipped,
			// leaving models with no associated views.
			TextLayout.DirtyLayout();
			TextLayout.AddLines({
				CreateBasicNewLineData(MakeShared<FString>(Text1)),
				CreateBasicNewLineData(MakeShared<FString>(Text2)),
				CreateBasicNewLineData(MakeShared<FString>(Text3)),
			});
		});

		It("DoesNotCrash", [this]()
		{
			FTextLayout& TextLayout = *SlateTextLayout;
			if (!TestEqual(TEXT("No views before removal"), TextLayout.GetLineViews().Num(), 0))
			{
				return;
			}
			TestEqual(TEXT("LineModels.Num() before RemoveLine"), TextLayout.GetLineModels().Num(), 3);

			TextLayout.RemoveLine(1); // remove middle line (no views exist for any model)

			TextLayout.UpdateLayout();
			if (!TestEqual(TEXT("LineModels.Num() after RemoveLine"), TextLayout.GetLineModels().Num(), 2))
			{
				return;
			}
			EnsureLineModelTextIs(*this, TextLayout, 0, Text1);
			EnsureLineModelTextIs(*this, TextLayout, 1, Text3);
			EnsureAllLineViewsAreGenerated(*this, TextLayout);
		});
	});

	// Regression: same INDEX_NONE crash path as RemoveLine_NoViews, but via SplitLineAt.
	Describe("SplitLineAt_NoViews", [this]()
	{
		BeforeEach([this]()
		{
			FTextLayout& TextLayout = *SlateTextLayout;
			ResetTextLayout(*this, TextLayout);
			TextLayout.DirtyLayout();
			TextLayout.AddLines({
				CreateBasicNewLineData(MakeShared<FString>(Text1)),
				CreateBasicNewLineData(MakeShared<FString>(Text2)),
			});
		});

		It("DoesNotCrash", [this]()
		{
			FTextLayout& TextLayout = *SlateTextLayout;
			if (!TestEqual(TEXT("No views before split"), TextLayout.GetLineViews().Num(), 0))
			{
				return;
			}
			TestEqual(TEXT("LineModels.Num() before SplitLineAt"), TextLayout.GetLineModels().Num(), 2);

			TextLayout.SplitLineAt(FTextLocation(0, 5)); // splits Text1 into "First" | " line of ..."

			TextLayout.UpdateLayout();
			if (!TestEqual(TEXT("LineModels.Num() after SplitLineAt"), TextLayout.GetLineModels().Num(), 3))
			{
				return;
			}
			EnsureLineModelTextIs(*this, TextLayout, 0, Text1.Left(5));
			EnsureLineModelTextIs(*this, TextLayout, 1, Text1.Mid(5));
			EnsureLineModelTextIs(*this, TextLayout, 2, Text2);
			EnsureAllLineViewsAreGenerated(*this, TextLayout);
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS