// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TextLayoutTestCommon.h"
#include "Framework/Text/SlateTextLayout.h"

#if WITH_DEV_AUTOMATION_TESTS

BEGIN_DEFINE_SPEC(FTextLayoutLazyGeneration, "Slate.Core.Text.TextLayout.LazyGeneration", EAutomationTestFlags::EngineFilter | EAutomationTestFlags_ApplicationContextMask)
	TSharedPtr<SBox> ParentWidget;
	TSharedPtr<FSlateTextLayout> SlateGreedyTextLayout;
	TSharedPtr<FSlateTextLayout> SlateLazyTextLayout;
END_DEFINE_SPEC(FTextLayoutLazyGeneration)

// Tests for lazy LineView generation in FSlateTextLayout.
// Verifies that UpdateLayout() computes estimates without generating views, that
// UpdateIfNeeded() materialises views on demand as the visible region changes,
// and that ValidateLineLayout() correctly detects corrupted layouts.
void FTextLayoutLazyGeneration::Define()
{
	using namespace UE::SlateCore::Tests::Private;
	using FLineModel = FTextLayout::FLineModel;
	using FLineView  = FTextLayout::FLineView;

	BeforeEach([this]()
	{
		ParentWidget          = SNew(SBox);
		SlateGreedyTextLayout = FSlateTextLayout::Create(ParentWidget.Get(), FTextBlockStyle(), false /* bLazyViewGeneration */);
		SlateLazyTextLayout   = FSlateTextLayout::Create(ParentWidget.Get(), FTextBlockStyle(), true /* bLazyViewGeneration */);
	});

	AfterEach([this]()
	{
		SlateGreedyTextLayout.Reset();
		SlateLazyTextLayout.Reset();
		ParentWidget.Reset();
	});

	// Verifies that UpdateLayout() fills estimates and generates views correctly for both modes.
	Describe("UpdateLayout", [this]()
	{
		// An empty layout must not be dirty after UpdateLayout and must have no models or views.
		Describe("Empty", [this]()
		{
			BeforeEach([this]()
			{
				ResetTextLayout(*this, *SlateGreedyTextLayout);
				ResetTextLayout(*this, *SlateLazyTextLayout);
			});

			It("Greedy", [this]()
			{
				FTextLayout& TextLayout = *SlateGreedyTextLayout;
				TestFalse(TEXT("Layout should not be dirty after UpdateLayout on empty layout"), TextLayout.IsLayoutDirty());
				TestEqual(TEXT("Empty greedy layout must have 0 line models"), TextLayout.GetLineModels().Num(), 0);
				TestEqual(TEXT("Empty greedy layout must have 0 line views"), TextLayout.GetLineViews().Num(), 0);
			});

			It("Lazy", [this]()
			{
				FTextLayout& TextLayout = *SlateLazyTextLayout;
				TestFalse(TEXT("Layout should not be dirty after UpdateLayout on empty layout"), TextLayout.IsLayoutDirty());
				TestEqual(TEXT("Empty lazy layout must have 0 line models"), TextLayout.GetLineModels().Num(), 0);
				TestEqual(TEXT("Empty lazy layout must have 0 line views"), TextLayout.GetLineViews().Num(), 0);
			});
		});

		// Greedy mode: UpdateLayout generates all LineViews immediately.
		Describe("Greedy", [this]()
		{
			// No-wrap: one LineView per LineModel generated immediately by UpdateLayout.
			Describe("NoWrap", [this]()
			{
				BeforeEach([this]()
				{
					FTextLayout& TextLayout = *SlateGreedyTextLayout;
					ResetTextLayout(*this, TextLayout);
					TextLayout.AddLines({
						CreateBasicNewLineData(MakeShared<FString>(Text1)),
						CreateBasicNewLineData(MakeShared<FString>(Text2)),
						CreateBasicNewLineData(MakeShared<FString>(Text3)),
					});
					TextLayout.UpdateLayout();
				});

				// Greedy UpdateLayout generates exactly one view per model, clears all dirty flags,
				// and the result passes the full consistency check.
				It("GeneratesAllViewsImmediately", [this]()
				{
					FTextLayout& TextLayout = *SlateGreedyTextLayout;
					const TArray<FLineModel>& LineModels = TextLayout.GetLineModels();
					const TArray<FLineView>&  LineViews  = TextLayout.GetLineViews();

					TestFalse(TEXT("Layout should not be dirty after UpdateLayout"), TextLayout.IsLayoutDirty());
					TestEqual(TEXT("Expected 3 line models"), LineModels.Num(), 3);
					TestEqual(TEXT("Greedy UpdateLayout must generate one view per model in NoWrap mode"), LineViews.Num(), 3);

					for (int32 i = 0; i < LineModels.Num(); ++i)
					{
						TestFalse(FString::Printf(TEXT("LineModel[%d] must not have LineView dirty flag after greedy UpdateLayout"), i),
							!!(LineModels[i].DirtyFlags & FTextLayout::ELineModelDirtyState::LineView));
					}
					EnsureAllLineViewsAreGenerated(*this, TextLayout);
				});
			});

			// Wrapping: each LineModel generates multiple LineViews; all are produced immediately by UpdateLayout.
			Describe("Wrapping", [this]()
			{
				BeforeEach([this]()
				{
					FTextLayout& TextLayout = *SlateGreedyTextLayout;
					ResetTextLayout(*this, TextLayout);
					TextLayout.SetWrappingWidth(1.0f);
					TextLayout.UpdateLayout();
					TextLayout.AddLines({
						CreateBasicNewLineData(MakeShared<FString>(Text1)),
						CreateBasicNewLineData(MakeShared<FString>(Text2)),
						CreateBasicNewLineData(MakeShared<FString>(Text3)),
					});
				});

				// Greedy UpdateLayout generates multiple views per model when wrapping,
				// clears all dirty flags, and the result passes the full consistency check.
				It("GeneratesAllViewsImmediately", [this]()
				{
					FTextLayout& TextLayout = *SlateGreedyTextLayout;
					const TArray<FLineModel>& LineModels = TextLayout.GetLineModels();
					const TArray<FLineView>&  LineViews  = TextLayout.GetLineViews();

					TestFalse(TEXT("Layout should not be dirty after greedy UpdateLayout with wrapping"), TextLayout.IsLayoutDirty());
					TestEqual(TEXT("Expected 3 line models"), LineModels.Num(), 3);
					TestGreaterThan(TEXT("Greedy UpdateLayout must generate more than 3 views in Wrapping mode"), LineViews.Num(), 3);

					for (int32 i = 0; i < LineModels.Num(); ++i)
					{
						TestFalse(FString::Printf(TEXT("LineModel[%d] must not have LineView dirty flag after greedy UpdateLayout"), i),
							!!(LineModels[i].DirtyFlags & FTextLayout::ELineModelDirtyState::LineView));
					}
					EnsureAllLineViewsAreGenerated(*this, TextLayout);
				});
			});
		});

		// Lazy mode: UpdateLayout computes EstimatedVerticalOffset for every model
		// without generating any LineViews.
		Describe("Lazy", [this]()
		{
			// No-wrap: estimates computed for all models, no views generated, all dirty flags remain.
			Describe("NoWrap", [this]()
			{
				BeforeEach([this]()
				{
					FTextLayout& TextLayout = *SlateLazyTextLayout;
					ResetTextLayout(*this, TextLayout);
					TextLayout.AddLines({
						CreateBasicNewLineData(MakeShared<FString>(Text1)),
						CreateBasicNewLineData(MakeShared<FString>(Text2)),
						CreateBasicNewLineData(MakeShared<FString>(Text3)),
						CreateBasicNewLineData(MakeShared<FString>(Text4)),
						CreateBasicNewLineData(MakeShared<FString>(Text5)),
						CreateBasicNewLineData(MakeShared<FString>(Text6)),
					});
					TextLayout.UpdateLayout();
				});

				// In lazy mode, UpdateLayout() computes EstimatedVerticalOffset for every model via
				// FillLineModelEstimatedData but does not generate any LineViews. All models retain
				// their LineView dirty flag because no view has been materialized yet.
				It("EstimatesOnly", [this]()
				{
					FTextLayout& TextLayout = *SlateLazyTextLayout;
					const TArray<FLineModel>& LineModels = TextLayout.GetLineModels();
					const TArray<FLineView>&  LineViews  = TextLayout.GetLineViews();

					TestFalse(TEXT("Layout should not be dirty after UpdateLayout"), TextLayout.IsLayoutDirty());
					TestEqual(TEXT("Expected 6 line models"), LineModels.Num(), 6);
					TestEqual(TEXT("Lazy UpdateLayout must not generate any LineViews"), LineViews.Num(), 0);

					// First model starts at content offset 0
					TestEqual(TEXT("LineModel[0] EstimatedVerticalOffset should be 0"), LineModels[0].EstimatedVerticalOffset, 0.f);

					for (int32 i = 0; i < LineModels.Num(); ++i)
					{
						// Every model must still carry its LineView dirty flag - no view has been generated yet
						TestTrue(FString::Printf(TEXT("LineModel[%d] should still have LineView dirty flag after lazy UpdateLayout"), i),
							!!(LineModels[i].DirtyFlags & FTextLayout::ELineModelDirtyState::LineView));
					}
					for (int32 i = 1; i < LineModels.Num(); ++i)
					{
						// Offsets must be strictly increasing (each line has positive height)
						TestGreaterThan(FString::Printf(TEXT("LineModel[%d] EstimatedVerticalOffset should be greater than LineModel[%d]"), i, i - 1),
							LineModels[i].EstimatedVerticalOffset, LineModels[i-1].EstimatedVerticalOffset);
						// Each model's offset must equal the bottom of the previous model
						TestEqual(FString::Printf(TEXT("LineModel[%d] EstimatedVerticalOffset should match LineModel[%d] bottom offset"), i, i - 1),
							LineModels[i].EstimatedVerticalOffset, LineModels[i-1].GetEstimatedBottomOffset());
					}
				});
			});

			// Wrapping: estimates are computed for wrapped models but no views are generated.
			// EstimatedVerticalOffset values must be strictly increasing, with each one equal to the previous model's bottom.
			Describe("Wrapping", [this]()
			{
				BeforeEach([this]()
				{
					FTextLayout& TextLayout = *SlateLazyTextLayout;
					ResetTextLayout(*this, TextLayout);
					TextLayout.SetWrappingWidth(1.0f);
					TextLayout.AddLines({
						CreateBasicNewLineData(MakeShared<FString>(Text1)),
						CreateBasicNewLineData(MakeShared<FString>(Text2)),
						CreateBasicNewLineData(MakeShared<FString>(Text3)),
					});
					TextLayout.UpdateLayout();
				});

				It("EstimatesOnly", [this]()
				{
					FTextLayout& TextLayout = *SlateLazyTextLayout;
					const TArray<FLineModel>& LineModels = TextLayout.GetLineModels();
					const TArray<FLineView>&  LineViews  = TextLayout.GetLineViews();

					TestFalse(TEXT("Layout should not be dirty after lazy UpdateLayout with wrapping"), TextLayout.IsLayoutDirty());
					TestEqual(TEXT("Expected 3 line models"), LineModels.Num(), 3);
					TestEqual(TEXT("Lazy UpdateLayout must not generate any LineViews even with wrapping"), LineViews.Num(), 0);

					for (int32 i = 0; i < LineModels.Num(); ++i)
					{
						TestTrue(FString::Printf(TEXT("LineModel[%d] should still have LineView dirty flag after lazy UpdateLayout"), i),
							!!(LineModels[i].DirtyFlags & FTextLayout::ELineModelDirtyState::LineView));
					}
					for (int32 i = 1; i < LineModels.Num(); ++i)
					{
						TestGreaterThan(FString::Printf(TEXT("LineModel[%d] EstimatedVerticalOffset should be greater than LineModel[%d]"), i, i - 1),
							LineModels[i].EstimatedVerticalOffset, LineModels[i-1].EstimatedVerticalOffset);
						TestEqual(FString::Printf(TEXT("LineModel[%d] EstimatedVerticalOffset should match LineModel[%d] bottom offset"), i, i - 1),
							LineModels[i].EstimatedVerticalOffset, LineModels[i-1].GetEstimatedBottomOffset());
					}
				});
			});
		});
	});

	// Verifies that UpdateIfNeeded() generates LineViews on demand as the visible region changes.
	Describe("UpdateIfNeeded", [this]()
	{
		// An empty layout must remain clean and have no views after UpdateIfNeeded.
		Describe("Empty", [this]()
		{
			BeforeEach([this]()
			{
				ResetTextLayout(*this, *SlateGreedyTextLayout);
				ResetTextLayout(*this, *SlateLazyTextLayout);
			});

			It("Greedy", [this]()
			{
				FTextLayout& TextLayout = *SlateGreedyTextLayout;
				TextLayout.UpdateIfNeeded();
				TestFalse(TEXT("Greedy empty layout must not be dirty after UpdateIfNeeded"), TextLayout.IsLayoutDirty());
				TestEqual(TEXT("Greedy empty layout must have 0 views after UpdateIfNeeded"), TextLayout.GetLineViews().Num(), 0);
			});

			It("Lazy", [this]()
			{
				FTextLayout& TextLayout = *SlateLazyTextLayout;
				TextLayout.UpdateIfNeeded();
				TestFalse(TEXT("Lazy empty layout must not be dirty after UpdateIfNeeded"), TextLayout.IsLayoutDirty());
				TestEqual(TEXT("Lazy empty layout must have 0 views after UpdateIfNeeded"), TextLayout.GetLineViews().Num(), 0);
			});
		});

		// Greedy mode: UpdateIfNeeded is a no-op when clean and delegates to UpdateLayout when dirty.
		Describe("Greedy", [this]()
		{
			BeforeEach([this]()
			{
				FTextLayout& TextLayout = *SlateGreedyTextLayout;
				ResetTextLayout(*this, TextLayout);
				TextLayout.AddLines({
					CreateBasicNewLineData(MakeShared<FString>(Text1)),
					CreateBasicNewLineData(MakeShared<FString>(Text2)),
					CreateBasicNewLineData(MakeShared<FString>(Text3)),
				});
				TextLayout.UpdateLayout();
			});

			// After a clean UpdateLayout, UpdateIfNeeded must not alter the view count or set the dirty flag.
			It("NoOp_WhenClean", [this]()
			{
				FTextLayout& TextLayout = *SlateGreedyTextLayout;
				const int32 ViewsBefore = TextLayout.GetLineViews().Num();
				TestFalse(TEXT("Layout should be clean before UpdateIfNeeded"), TextLayout.IsLayoutDirty());
				TextLayout.UpdateIfNeeded();
				TestFalse(TEXT("Layout should remain clean after UpdateIfNeeded on a clean greedy layout"), TextLayout.IsLayoutDirty());
				TestEqual(TEXT("View count must not change after UpdateIfNeeded on a clean greedy layout"), TextLayout.GetLineViews().Num(), ViewsBefore);
			});

			// When the layout is dirty, UpdateIfNeeded must generate all views and clear the dirty flag.
			It("GeneratesAll_WhenDirty", [this]()
			{
				FTextLayout& TextLayout = *SlateGreedyTextLayout;
				// ResetTextLayout ends with a clean layout. ClearLines re-dirtied it so that the
				// subsequent AddLines defers view generation instead of generating immediately.
				ResetTextLayout(*this, TextLayout);
				TextLayout.ClearLines(); // Dirties the layout
				TextLayout.AddLines({
					CreateBasicNewLineData(MakeShared<FString>(Text1)),
					CreateBasicNewLineData(MakeShared<FString>(Text2)),
				});
				TestTrue(TEXT("Layout should be dirty after ClearLines+AddLines without UpdateLayout"), TextLayout.IsLayoutDirty());
				TextLayout.UpdateIfNeeded();
				TestFalse(TEXT("Layout should not be dirty after UpdateIfNeeded"), TextLayout.IsLayoutDirty());
				TestEqual(TEXT("Expected 2 views after UpdateIfNeeded"), TextLayout.GetLineViews().Num(), 2);
				EnsureAllLineViewsAreGenerated(*this, TextLayout);
			});
		});

		// Lazy mode: views are generated on demand for the visible window only.
		Describe("Lazy", [this]()
		{
			// No-wrap: a single LineView per LineModel, generated as the window scrolls.
			Describe("NoWrap", [this]()
			{
				BeforeEach([this]()
				{
					FTextLayout& TextLayout = *SlateLazyTextLayout;
					ResetTextLayout(*this, TextLayout);
					TextLayout.AddLines({
						CreateBasicNewLineData(MakeShared<FString>(Text1)),
						CreateBasicNewLineData(MakeShared<FString>(Text2)),
						CreateBasicNewLineData(MakeShared<FString>(Text3)),
						CreateBasicNewLineData(MakeShared<FString>(Text4)),
						CreateBasicNewLineData(MakeShared<FString>(Text5)),
						CreateBasicNewLineData(MakeShared<FString>(Text6)),
					});
					TextLayout.UpdateLayout();
				});

				// Three sequential phases share a single lazy layout to demonstrate that views accumulate
				// across UpdateIfNeeded calls:
				//   FirstWindow  - generates views for models 1 and 2
				//   SecondWindow - generates views for models 4 and 5 (model 3 remains a gap)
				//   GapFill      - generates view for model 3, inserting it between the two windows
				//                  so that LineViews becomes ordered [1, 2, 3, 4, 5]
				It("WindowedGeneration_FirstSecondGapFill", [this]()
				{
					FTextLayout& TextLayout = *SlateLazyTextLayout;
					const TArray<FLineModel>& LineModels = TextLayout.GetLineModels();
					const TArray<FLineView>&  LineViews  = TextLayout.GetLineViews();

					if (!TestEqual(TEXT("Setup: Expected 6 line models"), LineModels.Num(), 6))
					{
						return;
					}
					TestEqual(TEXT("Setup: Expected 0 views after lazy UpdateLayout"), LineViews.Num(), 0);

					const float Height          = LineModels[0].GetEstimatedFullHeight();
					const float MarginTopScaled = TextLayout.GetMargin().Top * TextLayout.GetScale();

					// Window height = 1.5 models in content space. Height is pre-scaled, hence the / Scale.
					const float TwoLineWindowY = 1.5f * Height / TextLayout.GetScale();

					// Each scroll places its target model at the top of the visible region
					const float ScrollA   = LineModels[1].EstimatedVerticalOffset + MarginTopScaled; // window A starts at model 1
					const float ScrollB   = LineModels[4].EstimatedVerticalOffset + MarginTopScaled; // window B starts at model 4
					const float ScrollGap = LineModels[3].EstimatedVerticalOffset + MarginTopScaled; // gap window starts at model 3

					// Window A covers models 1 and 2. After UpdateIfNeeded only their views must exist; the rest stay ungenerated.
					{
						TextLayout.SetVisibleSize(FVector2f(200.f, TwoLineWindowY));
						TextLayout.SetScaledScrollOffset(FVector2f(0.f, ScrollA));
						TextLayout.UpdateIfNeeded();

						TestEqual(TEXT("FirstWindow: Expected exactly 2 views generated (models 1 and 2)"), LineViews.Num(), 2);
						if (LineViews.Num() >= 2)
						{
							TestEqual(TEXT("FirstWindow: LineViews[0] should belong to model 1"), LineViews[0].ModelIndex, 1);
							TestEqual(TEXT("FirstWindow: LineViews[1] should belong to model 2"), LineViews[1].ModelIndex, 2);
						}
						// Models outside the window must still carry their LineView dirty flag
						TestTrue(TEXT("FirstWindow: Model 0 (outside window) should still have LineView dirty flag"), !!(LineModels[0].DirtyFlags & FTextLayout::ELineModelDirtyState::LineView));
						TestTrue(TEXT("FirstWindow: Model 3 (outside window) should still have LineView dirty flag"), !!(LineModels[3].DirtyFlags & FTextLayout::ELineModelDirtyState::LineView));
						// Models 1 and 2 had their views generated, so their dirty flag must be cleared
						TestFalse(TEXT("FirstWindow: Model 1 should not have LineView dirty flag after view generation"), !!(LineModels[1].DirtyFlags & FTextLayout::ELineModelDirtyState::LineView));
						TestFalse(TEXT("FirstWindow: Model 2 should not have LineView dirty flag after view generation"), !!(LineModels[2].DirtyFlags & FTextLayout::ELineModelDirtyState::LineView));
						// Only models 1 and 2 have views; models 0, 3, 4, and 5 remain ungenerated.
						EnsureLineViewOffsetsMatch(*this, TextLayout);
					}

					// Window B is positioned over models 4 and 5. The earlier views (models 1 and 2) must remain;
					// model 3 stays a gap.
					{
						TextLayout.SetVisibleSize(FVector2f(200.f, TwoLineWindowY));
						TextLayout.SetScaledScrollOffset(FVector2f(0.f, ScrollB));
						TextLayout.UpdateIfNeeded();

						TestEqual(TEXT("SecondWindow: Expected 4 views (models 1, 2, 4, 5)"), LineViews.Num(), 4);
						if (LineViews.Num() >= 4)
						{
							// First window views must still be present (views accumulate, not evicted)
							TestEqual(TEXT("SecondWindow: LineViews[0] should be model 1"), LineViews[0].ModelIndex, 1);
							TestEqual(TEXT("SecondWindow: LineViews[1] should be model 2"), LineViews[1].ModelIndex, 2);
							// Second window views follow the gap
							TestEqual(TEXT("SecondWindow: LineViews[2] should be model 4"), LineViews[2].ModelIndex, 4);
							TestEqual(TEXT("SecondWindow: LineViews[3] should be model 5"), LineViews[3].ModelIndex, 5);
						}
						// Model 3 is the gap - it must still have its dirty flag
						TestTrue(TEXT("SecondWindow: Model 3 (gap) should still have LineView dirty flag"), !!(LineModels[3].DirtyFlags & FTextLayout::ELineModelDirtyState::LineView));
						TestFalse(TEXT("SecondWindow: Model 4 should not have LineView dirty flag after view generation"), !!(LineModels[4].DirtyFlags & FTextLayout::ELineModelDirtyState::LineView));
						// Models 1-2, 4-5 have views. Model 3 remains ungenerated (the gap).
						EnsureLineViewOffsetsMatch(*this, TextLayout);
					}

					// Now scroll to model 3 (the gap). UpdateIfNeeded generates that view and inserts it between
					// the two existing windows, so LineViews becomes [1, 2, 3, 4, 5].
					{
						// Use ViewSize.Y = 1 to generate only model 3 and then immediately break
						TextLayout.SetVisibleSize(FVector2f(200.f, 1.f));
						TextLayout.SetScaledScrollOffset(FVector2f(0.f, ScrollGap));
						TextLayout.UpdateIfNeeded();

						TestEqual(TEXT("GapFill: Expected 5 views after gap fill (models 1..5)"), LineViews.Num(), 5);
						if (LineViews.Num() >= 5)
						{
							// LineViews must be ordered [1, 2, 3, 4, 5] - the gap-fill inserts mid-array
							for (int32 i = 0; i < LineViews.Num(); ++i)
							{
								TestEqual(FString::Printf(TEXT("GapFill: LineViews[%d].ModelIndex should be %d"), i, i + 1), LineViews[i].ModelIndex, i + 1);
							}
						}
						TestFalse(TEXT("GapFill: Model 3 should not have LineView dirty flag after gap fill"), !!(LineModels[3].DirtyFlags & FTextLayout::ELineModelDirtyState::LineView));
						// Models 1..5 have views; model 0 remains ungenerated.
						EnsureLineViewOffsetsMatch(*this, TextLayout);
					}
				});

				// After generating a forward window (only model 2), scrolling backward changes the scroll
				// offset and shifts all existing views via SetScaledScrollOffset. A subsequent UpdateIfNeeded
				// then generates models 0 and 1, inserting them before the already-existing model 2 view.
				// The final LineViews must be ordered [0, 1, 2] with all positions consistent.
				It("BackwardScroll", [this]()
				{
					FTextLayout& TextLayout = *SlateLazyTextLayout;
					const TArray<FLineModel>& LineModels = TextLayout.GetLineModels();
					const TArray<FLineView>&  LineViews  = TextLayout.GetLineViews();

					TestEqual(TEXT("Expected 0 views after lazy UpdateLayout"), LineViews.Num(), 0);

					const float H               = LineModels[0].GetEstimatedFullHeight();
					const float MarginTopScaled = TextLayout.GetMargin().Top * TextLayout.GetScale();
					const float TwoLineWindowY  = 1.5f * H / TextLayout.GetScale();
					const float ScrollForward   = LineModels[2].EstimatedVerticalOffset + MarginTopScaled;

					// First, generate only model 2 by sizing the visible window to one line and parking it at model 2.
					TextLayout.SetVisibleSize(FVector2f(200.f, 1.f));
					TextLayout.SetScaledScrollOffset(FVector2f(0.f, ScrollForward));
					TextLayout.UpdateIfNeeded();

					TestEqual(TEXT("Expected 1 view (model 2) after forward window"), LineViews.Num(), 1);
					if (LineViews.Num() >= 1)
					{
						TestEqual(TEXT("The sole view should belong to model 2"), LineViews[0].ModelIndex, 2);
					}
					TestTrue(TEXT("Model 0 should still have LineView dirty flag before backward scroll"), !!(LineModels[0].DirtyFlags & FTextLayout::ELineModelDirtyState::LineView));

					// Then scroll back to the top of the document so the next UpdateIfNeeded must generate models 0 and 1.
					TextLayout.SetVisibleSize(FVector2f(200.f, TwoLineWindowY));
					TextLayout.SetUnscaledScrollOffset(FVector2f(0.f, TextLayout.GetMargin().Top));
					TextLayout.UpdateIfNeeded();

					TestEqual(TEXT("Expected 3 views after backward scroll + UpdateIfNeeded"), LineViews.Num(), 3);
					if (LineViews.Num() >= 3)
					{
						// Models 0 and 1 were prepended before model 2
						TestEqual(TEXT("LineViews[0] should be model 0"), LineViews[0].ModelIndex, 0);
						TestEqual(TEXT("LineViews[1] should be model 1"), LineViews[1].ModelIndex, 1);
						TestEqual(TEXT("LineViews[2] should be model 2"), LineViews[2].ModelIndex, 2);
					}
					// Models 0..2 have views; models 3, 4, and 5 remain ungenerated.
					EnsureLineViewOffsetsMatch(*this, TextLayout);
				});

				// When the visible window is positioned entirely past all content, UpdateIfNeeded
				// must not crash. The closest model (last) is generated as a side effect of the
				// iterator construction, but no further views are produced.
				It("WindowPastEnd", [this]()
				{
					FTextLayout& TextLayout = *SlateLazyTextLayout;
					const TArray<FLineModel>& LineModels = TextLayout.GetLineModels();
					const TArray<FLineView>&  LineViews  = TextLayout.GetLineViews();

					if (!TestEqual(TEXT("Expected 6 line models"), LineModels.Num(), 6))
					{
						return;
					}

					// Scroll far past the last model's bottom; ContentSpaceViewTop > LastModelBottom.
					const float MarginTopScaled = TextLayout.GetMargin().Top * TextLayout.GetScale();
					const float ScrollPastEnd   = LineModels.Last().GetEstimatedBottomOffset() + MarginTopScaled + 1000.f;
					TextLayout.SetVisibleSize(FVector2f(200.f, 100.f));
					TextLayout.SetScaledScrollOffset(FVector2f(0.f, ScrollPastEnd));
					TextLayout.UpdateIfNeeded();

					TestFalse(TEXT("Layout must not be dirty after UpdateIfNeeded with window past end"), TextLayout.IsLayoutDirty());
					TestEqual(TEXT("At most the closest model is generated when the window is past all content"), LineViews.Num(), 1);
				});

				// When the visible window is positioned entirely before all content (large negative scroll),
				// UpdateIfNeeded must not crash. The closest model (first) is generated as a side effect
				// of the iterator construction, but no further views are produced.
				It("WindowBeforeStart", [this]()
				{
					FTextLayout& TextLayout = *SlateLazyTextLayout;
					const TArray<FLineView>& LineViews = TextLayout.GetLineViews();

					// A large negative scroll puts the window entirely above all content (content starts at Estimated Vertical Offset=0).
					TextLayout.SetVisibleSize(FVector2f(200.f, 100.f));
					TextLayout.SetScaledScrollOffset(FVector2f(0.f, -1000000.f));
					TextLayout.UpdateIfNeeded();

					TestFalse(TEXT("Layout must not be dirty after UpdateIfNeeded with window before start"), TextLayout.IsLayoutDirty());
					TestEqual(TEXT("At most the closest model is generated when the window is before all content"), LineViews.Num(), 1);
				});

				// When LineModels contain empty text, UpdateIfNeeded must still generate views for them without crashing.
				It("EmptyLineModels", [this]()
				{
					FTextLayout& TextLayout = *SlateLazyTextLayout;
					ResetTextLayout(*this, TextLayout);
					TextLayout.AddLines({
						CreateBasicNewLineData(MakeShared<FString>(TEXT(""))),
						CreateBasicNewLineData(MakeShared<FString>(TEXT(""))),
						CreateBasicNewLineData(MakeShared<FString>(TEXT(""))),
					});
					TextLayout.UpdateLayout();

					const TArray<FLineModel>& LineModels = TextLayout.GetLineModels();
					const TArray<FLineView>&  LineViews  = TextLayout.GetLineViews();

					if (!TestEqual(TEXT("Expected 3 empty line models"), LineModels.Num(), 3))
					{
						return;
					}
					TestEqual(TEXT("Expected 0 views after lazy UpdateLayout for empty line models"), LineViews.Num(), 0);

					// Generate all views via a wide viewport.
					TextLayout.SetVisibleSize(FVector2f(200.f, 999999.f));
					TextLayout.SetScaledScrollOffset(FVector2f::ZeroVector);
					TextLayout.UpdateIfNeeded();

					TestFalse(TEXT("Layout must not be dirty after UpdateIfNeeded for empty line models"), TextLayout.IsLayoutDirty());
					TestEqual(TEXT("Expected 3 views - one per empty line model"), LineViews.Num(), 3);
					EnsureAllLineViewsAreGenerated(*this, TextLayout);
				});
			});

			// Wrapping: a single LineModel generates multiple LineViews when word-wrap is active.
			Describe("Wrapping", [this]()
			{
				BeforeEach([this]()
				{
					FTextLayout& TextLayout = *SlateLazyTextLayout;
					ResetTextLayout(*this, TextLayout);
					TextLayout.SetWrappingWidth(1.0f);
					TextLayout.AddLines({
						CreateBasicNewLineData(MakeShared<FString>(Text1)),
						CreateBasicNewLineData(MakeShared<FString>(Text2)),
						CreateBasicNewLineData(MakeShared<FString>(Text3)),
					});
					TextLayout.UpdateLayout();
				});

				// UpdateIfNeeded generates every wrapped view for a visible model. A window sized to just past model 0
				// must produce all of model 0's views and no views for other models.
				It("GeneratesViewsForVisibleModel", [this]()
				{
					FTextLayout& TextLayout = *SlateLazyTextLayout;
					const TArray<FLineModel>& LineModels = TextLayout.GetLineModels();
					const TArray<FLineView>&  LineViews  = TextLayout.GetLineViews();

					TestEqual(TEXT("Expected 0 views after lazy UpdateLayout with wrapping"), LineViews.Num(), 0);

					const float Height      = LineModels[0].GetEstimatedFullHeight();
					const float Scale       = TextLayout.GetScale();
					// iterator breaks within model 0's views (which are generated atomically) and never reaches model 1.
					const float WrapWindowY = (Height * 0.5f) / Scale;
					TextLayout.SetVisibleSize(FVector2f(200.f, WrapWindowY));
					TextLayout.SetUnscaledScrollOffset(FVector2f(0.f, TextLayout.GetMargin().Top));
					TextLayout.UpdateIfNeeded();

					// Count views belonging to model 0 - must be more than one (wrapping splits the line)
					int32 NumViewsForModel0 = 0;
					for (const FLineView& View : LineViews)
					{
						if (View.ModelIndex == 0)
						{
							++NumViewsForModel0;
						}
					}
					TestGreaterThan(TEXT("Expected multiple views for wrapped model 0"), NumViewsForModel0, 1);
					TestEqual(TEXT("All generated views should belong to model 0"), NumViewsForModel0, LineViews.Num());

					// All wrapped views of model 0 were generated, so its dirty flag must be cleared
					TestFalse(TEXT("Model 0 should not have LineView dirty flag after all wrapped views are generated"), !!(LineModels[0].DirtyFlags & FTextLayout::ELineModelDirtyState::LineView));
					// Model 1 was not reached - its dirty flag must still be set
					TestTrue(TEXT("Model 1 (outside window) should still have LineView dirty flag"), !!(LineModels[1].DirtyFlags & FTextLayout::ELineModelDirtyState::LineView));

					// Only model 0 has views; models 1 and 2 remain ungenerated.
					// EnsureLineViewOffsetsMatch tolerates this partial state.
					EnsureLineViewOffsetsMatch(*this, TextLayout);
				});

				// After generating a forward window, scrolling backward with
				// wrapping active must correctly insert new views before already-generated views
				// and must not bleed into models past the backward window.
				It("BackwardScroll", [this]()
				{
					FTextLayout& TextLayout = *SlateLazyTextLayout;
					const TArray<FLineModel>& LineModels = TextLayout.GetLineModels();
					const TArray<FLineView>&  LineViews  = TextLayout.GetLineViews();

					TestEqual(TEXT("Expected 0 views after lazy UpdateLayout"), LineViews.Num(), 0);

					const float MarginTopScaled = TextLayout.GetMargin().Top * TextLayout.GetScale();
					// Generate only model 1 using a tiny window positioned at model 1.
					const float ScrollToModel1 = LineModels[1].EstimatedVerticalOffset + MarginTopScaled;
					TextLayout.SetVisibleSize(FVector2f(200.f, 1.f));
					TextLayout.SetScaledScrollOffset(FVector2f(0.f, ScrollToModel1));
					TextLayout.UpdateIfNeeded();

					const int32 ViewsForModel1 = LineViews.Num();
					TestGreaterThan(TEXT("Model 1 should produce multiple views with wrapping"), ViewsForModel1, 1);
					if (!TestEqual(TEXT("All initial views should belong to model 1"), LineViews[0].ModelIndex, 1))
					{
						return;
					}
					TestTrue(TEXT("Model 0 should still have LineView dirty flag before backward scroll"), !!(LineModels[0].DirtyFlags & FTextLayout::ELineModelDirtyState::LineView));
					TestTrue(TEXT("Model 2 should still have LineView dirty flag before backward scroll"), !!(LineModels[2].DirtyFlags & FTextLayout::ELineModelDirtyState::LineView));

					// Scroll backward with a window that covers models 0 and 1 but stops before model 2.
					const float Scale       = TextLayout.GetScale();
					const float WrapWindowY = LineModels[1].EstimatedVerticalOffset / Scale;
					TextLayout.SetVisibleSize(FVector2f(200.f, WrapWindowY));
					TextLayout.SetUnscaledScrollOffset(FVector2f(0.f, TextLayout.GetMargin().Top));
					TextLayout.UpdateIfNeeded();

					TestFalse(TEXT("Layout must not be dirty after backward scroll UpdateIfNeeded"), TextLayout.IsLayoutDirty());
					TestFalse(TEXT("Model 0 should not have LineView dirty flag after backward scroll"), !!(LineModels[0].DirtyFlags & FTextLayout::ELineModelDirtyState::LineView));
					TestFalse(TEXT("Model 1 should not have LineView dirty flag (generated in forward window)"), !!(LineModels[1].DirtyFlags & FTextLayout::ELineModelDirtyState::LineView));
					TestTrue(TEXT("Model 2 should still have LineView dirty flag (outside backward window)"), !!(LineModels[2].DirtyFlags & FTextLayout::ELineModelDirtyState::LineView));

					// Models 0 and 1 are generated; model 2 remains intentionally ungenerated.
					EnsureLineViewOffsetsMatch(*this, TextLayout);
				});

				// When the visible window is positioned entirely past all content (wrapping mode),
				// UpdateIfNeeded must not crash. Only the closest model's views are generated as a
				// side effect of iterator construction; no views from other models are produced.
				It("WindowPastEnd", [this]()
				{
					FTextLayout& TextLayout = *SlateLazyTextLayout;
					const TArray<FLineModel>& LineModels = TextLayout.GetLineModels();
					const TArray<FLineView>&  LineViews  = TextLayout.GetLineViews();

					const float MarginTopScaled = TextLayout.GetMargin().Top * TextLayout.GetScale();
					const float ScrollPastEnd   = LineModels.Last().GetEstimatedBottomOffset() + MarginTopScaled + 1000.f;
					TextLayout.SetVisibleSize(FVector2f(200.f, 100.f));
					TextLayout.SetScaledScrollOffset(FVector2f(0.f, ScrollPastEnd));
					TextLayout.UpdateIfNeeded();

					TestFalse(TEXT("Layout must not be dirty after UpdateIfNeeded with window past end (wrapping)"), TextLayout.IsLayoutDirty());
					TestGreaterThan(TEXT("At least the closest model is generated when window is past all content (wrapping)"), LineViews.Num(), 0);
					for (const FLineView& V : LineViews)
					{
						TestEqual(TEXT("Only the last model's views should be generated when window is past all content (wrapping)"), V.ModelIndex, LineModels.Num() - 1);
					}
				});

				// When the visible window is above all content (wrapping mode), UpdateIfNeeded
				// must not crash. Only the closest model's views are generated as a side effect
				// of iterator construction; no views from other models are produced.
				It("WindowBeforeStart", [this]()
				{
					FTextLayout& TextLayout = *SlateLazyTextLayout;
					const TArray<FLineView>& LineViews = TextLayout.GetLineViews();

					TextLayout.SetVisibleSize(FVector2f(200.f, 100.f));
					TextLayout.SetScaledScrollOffset(FVector2f(0.f, -1000000.f));
					TextLayout.UpdateIfNeeded();

					TestFalse(TEXT("Layout must not be dirty after UpdateIfNeeded with window before start (wrapping)"), TextLayout.IsLayoutDirty());
					TestGreaterThan(TEXT("At least the closest model is generated when window is before all content (wrapping)"), LineViews.Num(), 0);
					for (const FLineView& V : LineViews)
					{
						TestEqual(TEXT("Only the first model's views should be generated when window is before all content (wrapping)"), V.ModelIndex, 0);
					}
				});
			});
		});
	});

	// Verifies that ValidateLineLayout() correctly distinguishes valid from corrupted layouts.
	Describe("ValidateLineLayout", [this]()
	{
		// An empty layout must report as valid.
		Describe("Empty", [this]()
		{
			BeforeEach([this]()
			{
				ResetTextLayout(*this, *SlateGreedyTextLayout);
				ResetTextLayout(*this, *SlateLazyTextLayout);
			});

			It("Greedy", [this]()
			{
				TestTrue(TEXT("ValidateLineLayout() must return true for an empty greedy layout"), SlateGreedyTextLayout->ValidateLineLayout());
			});

			It("Lazy", [this]()
			{
				TestTrue(TEXT("ValidateLineLayout() must return true for an empty lazy layout"), SlateLazyTextLayout->ValidateLineLayout());
			});
		});

		// Lazy mode oracle tests: corrupt one specific value at a time and verify detection.
		// Restoring each value must bring ValidateLineLayout() back to true.
		Describe("Lazy", [this]()
		{
			// No-wrap: one view per model. Corrupt an EstimatedVerticalOffset value or a view OffsetY.
			Describe("NoWrap", [this]()
			{
				BeforeEach([this]()
				{
					FTextLayout& TextLayout = *SlateLazyTextLayout;
					ResetTextLayout(*this, TextLayout);
					TextLayout.AddLines({
						CreateBasicNewLineData(MakeShared<FString>(Text1)),
						CreateBasicNewLineData(MakeShared<FString>(Text2)),
						CreateBasicNewLineData(MakeShared<FString>(Text3)),
					});
					// Generate all views via a wide viewport.
					TextLayout.SetVisibleSize(FVector2f(200.f, 999999.f));
					TextLayout.SetScaledScrollOffset(FVector2f::ZeroVector);
					TextLayout.UpdateIfNeeded();
				});

				// A cleanly built layout must return true. Breaking one value at a time must return false,
				// and restoring it must return true again.
				It("Oracle", [this]()
				{
					FTextLayout& TextLayout = *SlateLazyTextLayout;
					const TArray<FLineModel>& LineModels = TextLayout.GetLineModels();
					const TArray<FLineView>&  LineViews  = TextLayout.GetLineViews();

					if (!TestEqual(TEXT("Expected 3 views as oracle precondition"), LineViews.Num(), 3))
					{
						return;
					}

					// A freshly built layout must pass
					TestTrue(TEXT("ValidateLineLayout() must return true for a clean layout"), TextLayout.ValidateLineLayout());

					// Corrupt LineModel[1].EstimatedVerticalOffset: breaks the running offset of the layout.
					{
						FLineModel& MutableModel1 = const_cast<FLineModel&>(LineModels[1]);
						const float OriginalEstimatedVerticalOffset = MutableModel1.EstimatedVerticalOffset;
						MutableModel1.EstimatedVerticalOffset += 999.f;

						AddExpectedError(TEXT("ValidateLineLayout"), EAutomationExpectedErrorFlags::Contains);
						TestFalse(TEXT("ValidateLineLayout() must return false when LineModel[1].EstimatedVerticalOffset is corrupted"), TextLayout.ValidateLineLayout());

						MutableModel1.EstimatedVerticalOffset = OriginalEstimatedVerticalOffset;
						TestTrue(TEXT("ValidateLineLayout() must return true after restoring LineModel[1].EstimatedVerticalOffset"), TextLayout.ValidateLineLayout());
					}

					// Corrupt LineViews[0].OffsetY: the first view should sit at its model's EstimatedVerticalOffset.
					{
						FLineView& MutableView0 = const_cast<FLineView&>(LineViews[0]);
						const float OriginalOffsetY = MutableView0.OffsetY;
						MutableView0.OffsetY += 999.f;

						AddExpectedError(TEXT("ValidateLineLayout"), EAutomationExpectedErrorFlags::Contains);
						TestFalse(TEXT("ValidateLineLayout() must return false when LineViews[0].OffsetY is corrupted"), TextLayout.ValidateLineLayout());

						MutableView0.OffsetY = OriginalOffsetY;
						TestTrue(TEXT("ValidateLineLayout() must return true after restoring LineViews[0].OffsetY"), TextLayout.ValidateLineLayout());
					}
				});
			});

			// Wrapping: multiple views per model. Corrupt an EstimatedVerticalOffset value, the OffsetY of a
			// model's first view, or the OffsetY of a continuation view inside the same model.
			Describe("Wrapping", [this]()
			{
				BeforeEach([this]()
				{
					FTextLayout& TextLayout = *SlateLazyTextLayout;
					ResetTextLayout(*this, TextLayout);
					TextLayout.SetWrappingWidth(1.0f);
					TextLayout.AddLines({
						CreateBasicNewLineData(MakeShared<FString>(Text1)),
						CreateBasicNewLineData(MakeShared<FString>(Text2)),
						CreateBasicNewLineData(MakeShared<FString>(Text3)),
					});
					// Generate all views via a wide viewport.
					TextLayout.SetVisibleSize(FVector2f(200.f, 999999.f));
					TextLayout.SetScaledScrollOffset(FVector2f::ZeroVector);
					TextLayout.UpdateIfNeeded();
				});

				// A cleanly built wrapped layout must return true. Corrupting an EstimatedVerticalOffset value,
				// a first view's OffsetY, or a continuation view's OffsetY must each return false,
				// and restoring each must return true.
				It("Oracle", [this]()
				{
					FTextLayout& TextLayout = *SlateLazyTextLayout;
					const TArray<FLineModel>& LineModels = TextLayout.GetLineModels();
					const TArray<FLineView>&  LineViews  = TextLayout.GetLineViews();

					TestGreaterThan(TEXT("Expected more than 3 views with wrapping as oracle precondition"), LineViews.Num(), 3);

					// A freshly built layout must pass
					TestTrue(TEXT("ValidateLineLayout() must return true for a clean wrapped layout"), TextLayout.ValidateLineLayout());

					// Corrupt LineModel[1].EstimatedVerticalOffset: breaks the running offset of the layout.
					{
						FLineModel& MutableModel1 = const_cast<FLineModel&>(LineModels[1]);
						const float OriginalEstimatedVerticalOffset = MutableModel1.EstimatedVerticalOffset;
						MutableModel1.EstimatedVerticalOffset += 999.f;

						AddExpectedError(TEXT("ValidateLineLayout"), EAutomationExpectedErrorFlags::Contains);
						TestFalse(TEXT("ValidateLineLayout() must return false when LineModel[1].EstimatedVerticalOffset is corrupted (wrapping)"), TextLayout.ValidateLineLayout());

						MutableModel1.EstimatedVerticalOffset = OriginalEstimatedVerticalOffset;
						TestTrue(TEXT("ValidateLineLayout() must return true after restoring LineModel[1].EstimatedVerticalOffset (wrapping)"), TextLayout.ValidateLineLayout());
					}

					// Corrupt LineViews[0].OffsetY: the first view should sit at its model's EstimatedVerticalOffset.
					{
						FLineView& MutableView0 = const_cast<FLineView&>(LineViews[0]);
						const float OriginalOffsetY = MutableView0.OffsetY;
						MutableView0.OffsetY += 999.f;

						AddExpectedError(TEXT("ValidateLineLayout"), EAutomationExpectedErrorFlags::Contains);
						TestFalse(TEXT("ValidateLineLayout() must return false when LineViews[0].OffsetY is corrupted (wrapping)"), TextLayout.ValidateLineLayout());

						MutableView0.OffsetY = OriginalOffsetY;
						TestTrue(TEXT("ValidateLineLayout() must return true after restoring LineViews[0].OffsetY (wrapping)"), TextLayout.ValidateLineLayout());
					}

					// Corrupt a continuation view (one that is not the first view of its model) to confirm the
					// validator covers within-model offsets as well.
					int32 WrappedViewIndex = INDEX_NONE;
					for (int32 i = 1; i < LineViews.Num(); ++i)
					{
						if (LineViews[i].ModelIndex == LineViews[i-1].ModelIndex)
						{
							WrappedViewIndex = i;
							break;
						}
					}
					if (TestNotEqual(TEXT("Expected at least one continuation view within a model"), WrappedViewIndex, (int32)INDEX_NONE))
					{
						FLineView& MutableView = const_cast<FLineView&>(LineViews[WrappedViewIndex]);
						const float OriginalOffsetY = MutableView.OffsetY;
						MutableView.OffsetY += 999.f;

						AddExpectedError(TEXT("ValidateLineLayout"), EAutomationExpectedErrorFlags::Contains);
						TestFalse(FString::Printf(TEXT("ValidateLineLayout() must return false when continuation LineView[%d].OffsetY is corrupted"), WrappedViewIndex), TextLayout.ValidateLineLayout());

						MutableView.OffsetY = OriginalOffsetY;
						TestTrue(FString::Printf(TEXT("ValidateLineLayout() must return true after restoring continuation LineView[%d].OffsetY"), WrappedViewIndex), TextLayout.ValidateLineLayout());
					}
				});
			});
		});

		// Regression: ValidateLineLayout() previously returned false negatives when LineHeightPercentage < 1,
		// because of float-precision drift in the EstimatedVerticalOffset values.
		Describe("SmallLineHeightPercentage", [this]()
		{
			It("Greedy", [this]()
			{
				FTextLayout& TextLayout = *SlateGreedyTextLayout;
				ResetTextLayout(*this, TextLayout);
				TextLayout.SetScale(1.5f);
				TextLayout.SetLineHeightPercentage(0.05f);
				TextLayout.AddLines({
					CreateBasicNewLineData(MakeShared<FString>(Text1)),
					CreateBasicNewLineData(MakeShared<FString>(Text2)),
					CreateBasicNewLineData(MakeShared<FString>(Text3)),
				});
				TextLayout.UpdateLayout();
				TestTrue(TEXT("ValidateLineLayout() must return true for a greedy layout with LineHeightPercentage=0.05f"), TextLayout.ValidateLineLayout());
				EnsureAllLineViewsAreGenerated(*this, TextLayout);
			});

			It("Lazy", [this]()
			{
				FTextLayout& TextLayout = *SlateLazyTextLayout;
				ResetTextLayout(*this, TextLayout);
				TextLayout.SetScale(1.5f);
				TextLayout.SetLineHeightPercentage(0.05f);
				TextLayout.AddLines({
					CreateBasicNewLineData(MakeShared<FString>(Text1)),
					CreateBasicNewLineData(MakeShared<FString>(Text2)),
					CreateBasicNewLineData(MakeShared<FString>(Text3)),
				});
				TextLayout.UpdateLayout();
				TextLayout.SetVisibleSize(FVector2f(200.f, 999999.f));
				TextLayout.SetScaledScrollOffset(FVector2f::ZeroVector);
				TextLayout.UpdateIfNeeded();
				TestTrue(TEXT("ValidateLineLayout() must return true for a lazy layout with LineHeightPercentage=0.05f"), TextLayout.ValidateLineLayout());
				EnsureAllLineViewsAreGenerated(*this, TextLayout);
			});
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS