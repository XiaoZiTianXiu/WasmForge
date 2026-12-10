// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TextLayoutTestCommon.h"
#include "Framework/Text/SlateTextLayout.h"

#if WITH_DEV_AUTOMATION_TESTS

BEGIN_DEFINE_SPEC(FTextLayoutIterator, "Slate.Core.Text.TextLayout.Iterator", EAutomationTestFlags::EngineFilter | EAutomationTestFlags_ApplicationContextMask)
	TSharedPtr<SBox> ParentWidget;
	TSharedPtr<FSlateTextLayout> SlateGreedyTextLayout;
	TSharedPtr<FSlateTextLayout> SlateLazyTextLayout;
END_DEFINE_SPEC(FTextLayoutIterator)

// Tests for FTextLayout::FLineViewIterator.
// Covers greedy and lazy layout modes, all factory methods, forward and backward iteration,
// word-wrap with multiple views per model, and iterator flags (DeferVerticalLineShift, PreserveStartingLinePosition).
void FTextLayoutIterator::Define()
{
	using namespace UE::SlateCore::Tests::Private;
	using FLineModel = FTextLayout::FLineModel;
	using FLineView  = FTextLayout::FLineView;
	using FLineViewIterator = FTextLayout::FLineViewIterator;

	BeforeEach([this]()
	{
		ParentWidget          = SNew(SBox);
		SlateGreedyTextLayout = FSlateTextLayout::Create(ParentWidget.Get(), FTextBlockStyle(), false /* bLazyViewGeneration */);
		SlateLazyTextLayout   = FSlateTextLayout::Create(ParentWidget.Get(), FTextBlockStyle(), true  /* bLazyViewGeneration */);
	});

	AfterEach([this]()
	{
		SlateGreedyTextLayout.Reset();
		SlateLazyTextLayout.Reset();
		ParentWidget.Reset();
	});

	// Greedy mode: all LineViews are generated upfront during UpdateLayout.
	Describe("Greedy", [this]()
	{
		// All factory methods on an empty layout must produce an immediately invalid iterator.
		// Incrementing or decrementing an invalid iterator must leave it invalid.
		Describe("Empty", [this]()
		{
			BeforeEach([this]()
			{
				ResetTextLayout(*this, *SlateGreedyTextLayout);
			});

			auto RunChecks = [this](FLineViewIterator&& Iterator)
			{
				TestFalse(TEXT("Iterator should be invalid when no line models exist"), (bool)Iterator);
				++Iterator;
				TestFalse(TEXT("An invalid iterator must remain invalid after incrementing"), (bool)Iterator);
				--Iterator;
				TestFalse(TEXT("An invalid iterator must remain invalid after decrementing"), (bool)Iterator);
				--Iterator;
				TestFalse(TEXT("An invalid iterator must remain invalid after decrementing"), (bool)Iterator);
			};

			It("FromFirstViewOfLineModelIndex", [this, RunChecks]()
			{
				RunChecks(FLineViewIterator::FromFirstViewOfLineModelIndex(*SlateGreedyTextLayout, 0));
			});

			It("FromLineViewIndex", [this, RunChecks]()
			{
				RunChecks(FLineViewIterator::FromLineViewIndex(*SlateGreedyTextLayout, 0));
			});

			It("FromLastViewOfLineModelIndex", [this, RunChecks]()
			{
				RunChecks(FLineViewIterator::FromLastViewOfLineModelIndex(*SlateGreedyTextLayout, 0));
			});
		});

		// Tests: No-wrap layout (one LineView per LineModel) - forward/backward iteration,
		// factory methods, post-increment and post-decrement.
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
			});

			auto RunChecks = [this](const FLineViewIterator& Iterator, int32 ExpectedModelIndex, int32 ExpectedLineViewIndex)
			{
				if (!TestTrue(TEXT("Iterator should be valid"), (bool)Iterator)) { return; }
				TestEqual(TEXT("ModelIndex"), Iterator->ModelIndex, ExpectedModelIndex);
				TestEqual(TEXT("LineViewIndex"), Iterator.GetLineViewIndex(), ExpectedLineViewIndex);
			};

			// Verifies FromLineViewIndex returns the correct view, and that out-of-bounds indices produce an invalid iterator.
			It("FromLineViewIndex", [this, RunChecks]()
			{
				FTextLayout& TextLayout = *SlateGreedyTextLayout;
				const int32 ExpectedLineViewIndex = 1;
				const int32 ExpectedModelIndex = ExpectedLineViewIndex; // One LineView per LineModel in NoWrap

				RunChecks(FLineViewIterator::FromLineViewIndex(TextLayout, ExpectedLineViewIndex), ExpectedModelIndex, ExpectedLineViewIndex);

				FLineViewIterator InvalidItOver = FLineViewIterator::FromLineViewIndex(TextLayout, 99);
				TestFalse(TEXT("Iterator at out-of-bounds index should be invalid"), (bool)InvalidItOver);
				FLineViewIterator InvalidItUnder = FLineViewIterator::FromLineViewIndex(TextLayout, -99);
				TestFalse(TEXT("Iterator at out-of-bounds index should be invalid"), (bool)InvalidItUnder);
			});

			// Verifies FromFirstViewOfLineModelIndex positions the iterator at the correct model and view index.
			It("FromFirstViewOfLineModelIndex", [this, RunChecks]()
			{
				FTextLayout& TextLayout = *SlateGreedyTextLayout;
				const int32 ExpectedModelIndex = 1;
				const int32 ExpectedViewIndex = ExpectedModelIndex; // One LineView per LineModel in NoWrap

				RunChecks(FLineViewIterator::FromFirstViewOfLineModelIndex(TextLayout, ExpectedModelIndex), ExpectedModelIndex, ExpectedViewIndex);
			});

			// Verifies FromLastViewOfLineModelIndex positions the iterator at the correct model and view index.
			It("FromLastViewOfLineModelIndex", [this, RunChecks]()
			{
				FTextLayout& TextLayout = *SlateGreedyTextLayout;
				const int32 ExpectedModelIndex = 1;
				const int32 ExpectedViewIndex = ExpectedModelIndex; // One LineView per LineModel in NoWrap

				RunChecks(FLineViewIterator::FromLastViewOfLineModelIndex(TextLayout, ExpectedModelIndex), ExpectedModelIndex, ExpectedViewIndex);
			});

			// Iterates forward from model 0 to end, verifying each model index is visited in order.
			It("Forward", [this, RunChecks]()
			{
				FTextLayout& TextLayout = *SlateGreedyTextLayout;

				int32 VisitCount = 0;
				int32 ExpectedModelIndex = 0;
				for (FLineViewIterator It = FLineViewIterator::FromFirstViewOfLineModelIndex(TextLayout, ExpectedModelIndex); It; ++It)
				{
					const int32 ExpectedViewIndex = ExpectedModelIndex; // One LineView per LineModel in NoWrap
					RunChecks(It, ExpectedModelIndex, ExpectedViewIndex);
					++ExpectedModelIndex;
					++VisitCount;
				}
				TestEqual(TEXT("VisitCount"), VisitCount, 3);
			});

			// Iterates backward from the last model to start, verifying each model index is visited in reverse order.
			It("Backward", [this, RunChecks]()
			{
				FTextLayout& TextLayout = *SlateGreedyTextLayout;

				int32 VisitCount = 0;
				int32 ExpectedModelIndex = 2;
				for (FLineViewIterator It = FLineViewIterator::FromLastViewOfLineModelIndex(TextLayout, ExpectedModelIndex); It; --It)
				{
					const int32 ExpectedViewIndex = ExpectedModelIndex; // One LineView per LineModel in NoWrap
					RunChecks(It, ExpectedModelIndex, ExpectedViewIndex);
					--ExpectedModelIndex;
					++VisitCount;
				}
				TestEqual(TEXT("VisitCount"), VisitCount, 3);
			});

			// Verifies post-increment: the returned copy holds the pre-increment position.
			It("PostIncrement", [this]()
			{
				FTextLayout& TextLayout = *SlateGreedyTextLayout;

				FLineViewIterator It = FLineViewIterator::FromFirstViewOfLineModelIndex(TextLayout, 0);
				FLineViewIterator OldIt = It++;

				TestEqual(TEXT("Post-increment copy ModelIndex"), OldIt->ModelIndex, 0);
				TestEqual(TEXT("After post-increment ModelIndex"), It->ModelIndex, 1);
			});

			// Verifies post-decrement: the returned copy holds the pre-decrement position.
			It("PostDecrement", [this]()
			{
				FTextLayout& TextLayout = *SlateGreedyTextLayout;

				FLineViewIterator It = FLineViewIterator::FromLastViewOfLineModelIndex(TextLayout, 2);
				FLineViewIterator OldIt = It--;

				TestEqual(TEXT("Post-decrement copy ModelIndex"), OldIt->ModelIndex, 2);
				TestEqual(TEXT("After post-decrement ModelIndex"), It->ModelIndex, 1);
			});
		});

		// Tests: Wrapping layout (multiple LineViews per LineModel) - forward/backward iteration,
		// FromLastViewOfLineModelIndex, and view-index correctness.
		Describe("Wrapping", [this]()
		{
			BeforeEach([this]()
			{
				FTextLayout& TextLayout = *SlateGreedyTextLayout;
				ResetTextLayout(*this, TextLayout);
				TextLayout.SetWrappingWidth(1.0f); // wraps at every word
				TextLayout.UpdateLayout();
				TextLayout.AddLines({
					CreateBasicNewLineData(MakeShared<FString>(Text1)),
					CreateBasicNewLineData(MakeShared<FString>(Text2)),
				});
			});

			// With word-wrap, FromLineViewIndex must return a valid iterator that matches the
			// LineView at that index for every view in the layout.
			It("FromLineViewIndex", [this]()
			{
				FTextLayout& TextLayout = *SlateGreedyTextLayout;
				const TArray<FLineView>& LineViews = TextLayout.GetLineViews();

				TestGreaterThan(TEXT("Expected more than 2 views with wrapping"), LineViews.Num(), 2);

				for (int32 i = 0; i < LineViews.Num(); ++i)
				{
					FLineViewIterator It = FLineViewIterator::FromLineViewIndex(TextLayout, i);
					if (!TestTrue(FString::Printf(TEXT("FromLineViewIndex(%d) should be valid"), i), (bool)It)) { continue; }
					TestEqual(*FString::Printf(TEXT("FromLineViewIndex(%d): LineViewIndex"), i), It.GetLineViewIndex(), i);
					TestEqual(*FString::Printf(TEXT("FromLineViewIndex(%d): ModelIndex"), i), It->ModelIndex, LineViews[i].ModelIndex);
				}
			});

			// With word-wrap, FromFirstViewOfLineModelIndex must return the exact LineView index
			// of the first view of the requested model.
			It("FromFirstViewOfLineModelIndex", [this]()
			{
				FTextLayout& TextLayout = *SlateGreedyTextLayout;
				const TArray<FLineView>& LineViews = TextLayout.GetLineViews();

				// Scan for ground-truth first and last view index of each model.
				int32 FirstViewModel0 = INDEX_NONE, LastViewModel0 = INDEX_NONE;
				int32 FirstViewModel1 = INDEX_NONE, LastViewModel1 = INDEX_NONE;
				for (int32 i = 0; i < LineViews.Num(); ++i)
				{
					if (LineViews[i].ModelIndex == 0)
					{
						if (FirstViewModel0 == INDEX_NONE) { FirstViewModel0 = i; }
						LastViewModel0 = i;
					}
					else if (LineViews[i].ModelIndex == 1)
					{
						if (FirstViewModel1 == INDEX_NONE) { FirstViewModel1 = i; }
						LastViewModel1 = i;
					}
				}
				if (!TestGreaterThan(TEXT("Expected multiple views for model 0 with wrapping"), LastViewModel0, FirstViewModel0) ||
					!TestGreaterThan(TEXT("Expected multiple views for model 1 with wrapping"), LastViewModel1, FirstViewModel1))
				{
					return;
				}

				{
					FLineViewIterator It = FLineViewIterator::FromFirstViewOfLineModelIndex(TextLayout, 0);
					if (!TestTrue(TEXT("FromFirstViewOfLineModelIndex(0) should be valid"), (bool)It)) { return; }
					TestEqual(TEXT("FromFirstViewOfLineModelIndex(0): LineViewIndex"), It.GetLineViewIndex(), FirstViewModel0);
					TestEqual(TEXT("FromFirstViewOfLineModelIndex(0): ModelIndex"), It->ModelIndex, 0);
				}
				{
					FLineViewIterator It = FLineViewIterator::FromFirstViewOfLineModelIndex(TextLayout, 1);
					if (!TestTrue(TEXT("FromFirstViewOfLineModelIndex(1) should be valid"), (bool)It)) { return; }
					TestEqual(TEXT("FromFirstViewOfLineModelIndex(1): LineViewIndex"), It.GetLineViewIndex(), FirstViewModel1);
					TestEqual(TEXT("FromFirstViewOfLineModelIndex(1): ModelIndex"), It->ModelIndex, 1);
				}
			});

			// With word-wrap, FromLastViewOfLineModelIndex must return the exact LineView index
			// of the last view of the requested model.
			It("FromLastViewOfLineModelIndex", [this]()
			{
				FTextLayout& TextLayout = *SlateGreedyTextLayout;
				const TArray<FLineView>& LineViews = TextLayout.GetLineViews();

				// Scan for ground-truth first and last view index of each model.
				int32 FirstViewModel0 = INDEX_NONE, LastViewModel0 = INDEX_NONE;
				int32 FirstViewModel1 = INDEX_NONE, LastViewModel1 = INDEX_NONE;
				for (int32 i = 0; i < LineViews.Num(); ++i)
				{
					if (LineViews[i].ModelIndex == 0)
					{
						if (FirstViewModel0 == INDEX_NONE) { FirstViewModel0 = i; }
						LastViewModel0 = i;
					}
					else if (LineViews[i].ModelIndex == 1)
					{
						if (FirstViewModel1 == INDEX_NONE) { FirstViewModel1 = i; }
						LastViewModel1 = i;
					}
				}
				if (!TestGreaterThan(TEXT("Expected multiple views for model 0 with wrapping"), LastViewModel0, FirstViewModel0) ||
					!TestGreaterThan(TEXT("Expected multiple views for model 1 with wrapping"), LastViewModel1, FirstViewModel1))
				{
					return;
				}

				{
					FLineViewIterator It = FLineViewIterator::FromLastViewOfLineModelIndex(TextLayout, 0);
					if (!TestTrue(TEXT("FromLastViewOfLineModelIndex(0) should be valid"), (bool)It)) { return; }
					TestEqual(TEXT("FromLastViewOfLineModelIndex(0): LineViewIndex"), It.GetLineViewIndex(), LastViewModel0);
					TestEqual(TEXT("FromLastViewOfLineModelIndex(0): ModelIndex"), It->ModelIndex, 0);
				}
				{
					FLineViewIterator It = FLineViewIterator::FromLastViewOfLineModelIndex(TextLayout, 1);
					if (!TestTrue(TEXT("FromLastViewOfLineModelIndex(1) should be valid"), (bool)It)) { return; }
					TestEqual(TEXT("FromLastViewOfLineModelIndex(1): LineViewIndex"), It.GetLineViewIndex(), LastViewModel1);
					TestEqual(TEXT("FromLastViewOfLineModelIndex(1): ModelIndex"), It->ModelIndex, 1);
				}
			});

			// Iterates forward through all views, verifying that ModelIndex never decreases or skips by more than 1.
			It("Forward", [this]()
			{
				FTextLayout& TextLayout = *SlateGreedyTextLayout;
				const TArray<FLineView>& LineViews = TextLayout.GetLineViews();

				const int32 TotalNumViews = LineViews.Num();
				TestGreaterThan(TEXT("Expected more than 2 views with wrapping"), TotalNumViews, 2);

				int32 VisitCount = 0;
				int32 PreviousModelIndex = INDEX_NONE;
				for (FLineViewIterator It = FLineViewIterator::FromFirstViewOfLineModelIndex(TextLayout, 0); It; ++It)
				{
					const int32 CurrentModelIndex = It->ModelIndex;
					TestTrue(FString::Printf(TEXT("ModelIndex went from %d to %d - must be same or +1"), PreviousModelIndex, CurrentModelIndex), PreviousModelIndex == INDEX_NONE || CurrentModelIndex == PreviousModelIndex || CurrentModelIndex == PreviousModelIndex + 1);
					PreviousModelIndex = CurrentModelIndex;
					++VisitCount;
				}
				TestEqual(TEXT("VisitCount"), VisitCount, TotalNumViews);
			});

			// Iterates backward through all views, verifying that ModelIndex never increases or skips by more than 1.
			It("Backward", [this]()
			{
				FTextLayout& TextLayout = *SlateGreedyTextLayout;
				const TArray<FLineModel>& LineModels = TextLayout.GetLineModels();
				const TArray<FLineView>& LineViews = TextLayout.GetLineViews();

				const int32 TotalNumViews = LineViews.Num();
				TestGreaterThan(TEXT("Expected more than 2 views with wrapping"), TotalNumViews, 2);

				int32 VisitCount = 0;
				int32 PreviousModelIndex = INDEX_NONE;
				for (FLineViewIterator It = FLineViewIterator::FromLastViewOfLineModelIndex(TextLayout, LineModels.Num()-1); It; --It)
				{
					const int32 CurrentModelIndex = It->ModelIndex;
					TestTrue(FString::Printf(TEXT("ModelIndex went from %d to %d - must be same or -1"), PreviousModelIndex, CurrentModelIndex), PreviousModelIndex == INDEX_NONE || CurrentModelIndex == PreviousModelIndex || CurrentModelIndex == PreviousModelIndex - 1);
					PreviousModelIndex = CurrentModelIndex;
					++VisitCount;
				}
				TestEqual(TEXT("VisitCount"), VisitCount, TotalNumViews);
			});
		});
	});

	// Lazy mode: LineViews are generated on demand as the iterator advances.
	Describe("Lazy", [this]()
	{
		// Precondition check: AddLines in lazy mode must not generate any LineViews.
		// If this fails, all subsequent lazy tests are invalid.
		It("ViewsNotGeneratedOnAddLines", [this]()
		{
			FTextLayout& TextLayout = *SlateLazyTextLayout;
			const TArray<FLineModel>& LineModels = TextLayout.GetLineModels();
			const TArray<FLineView>& LineViews = TextLayout.GetLineViews();

			ResetTextLayout(*this, TextLayout);
			TextLayout.AddLines({
				CreateBasicNewLineData(MakeShared<FString>(Text1)),
				CreateBasicNewLineData(MakeShared<FString>(Text2)),
				CreateBasicNewLineData(MakeShared<FString>(Text3)),
			});

			TestEqual(TEXT("LineModels.Num()"), LineModels.Num(), 3);
			TestEqual(TEXT("LineViews.Num() after AddLines"), LineViews.Num(), 0);
			for (int32 i = 0; i < LineModels.Num(); ++i)
			{
				TestTrue(FString::Printf(TEXT("LazyLineModel[%d] should have LineView dirty flag before iteration"), i),
					!!(LineModels[i].DirtyFlags & FTextLayout::ELineModelDirtyState::LineView));
			}
		});

		// All factory methods on an empty lazy layout must produce an immediately invalid iterator.
		// Incrementing or decrementing an invalid iterator must leave it invalid.
		Describe("Empty", [this]()
		{
			BeforeEach([this]()
			{
				ResetTextLayout(*this, *SlateLazyTextLayout);
			});

			auto RunChecks = [this](FLineViewIterator&& Iterator)
			{
				TestFalse(TEXT("Iterator should be invalid when no line models exist"), (bool)Iterator);
				++Iterator;
				TestFalse(TEXT("An invalid iterator must remain invalid after incrementing"), (bool)Iterator);
				--Iterator;
				TestFalse(TEXT("An invalid iterator must remain invalid after decrementing"), (bool)Iterator);
			};

			It("FromFirstViewOfLineModelIndex", [this, RunChecks]()
			{
				RunChecks(FLineViewIterator::FromFirstViewOfLineModelIndex(*SlateLazyTextLayout, 0));
			});

			It("FromLineViewIndex", [this, RunChecks]()
			{
				RunChecks(FLineViewIterator::FromLineViewIndex(*SlateLazyTextLayout, 0));
			});

			It("FromLastViewOfLineModelIndex", [this, RunChecks]()
			{
				RunChecks(FLineViewIterator::FromLastViewOfLineModelIndex(*SlateLazyTextLayout, 0));
			});
		});

		// Tests: No-wrap layout (one LineView per LineModel) in lazy mode - factory methods and
		// incremental view generation on demand.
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
				});
			});

			auto RunChecks = [this](const FLineViewIterator& Iterator, int32 ExpectedModelIndex, int32 ExpectedLineViewIndex)
			{
				if (!TestTrue(TEXT("Iterator should be valid"), (bool)Iterator)) { return; }
				TestEqual(TEXT("ModelIndex"), Iterator->ModelIndex, ExpectedModelIndex);
				TestEqual(TEXT("LineViewIndex"), Iterator.GetLineViewIndex(), ExpectedLineViewIndex);
			};

			// Constructing FromFirstViewOfLineModelIndex must generate exactly the requested model's view on demand.
			It("FromFirstViewOfLineModelIndex", [this, RunChecks]()
			{
				FTextLayout& TextLayout = *SlateLazyTextLayout;
				const TArray<FLineModel>& LineModels = TextLayout.GetLineModels();
				const TArray<FLineView>& LineViews = TextLayout.GetLineViews();

				TestEqual(TEXT("LineViews.Num() before generation"), LineViews.Num(), 0);

				const int32 ExpectedModelIndex = 1;
				const int32 ExpectedLineViewIndex = 0; // Model 1 is generated in isolation, so it lands at LineViews[0]

				RunChecks(FLineViewIterator::FromFirstViewOfLineModelIndex(TextLayout, ExpectedModelIndex), ExpectedModelIndex, ExpectedLineViewIndex);

				// Construction must have generated exactly the view for this model.
				TestEqual(TEXT("LineViews.Num() after generating model"), LineViews.Num(), 1);
				TestFalse(FString::Printf(TEXT("Model %d should not have LineView dirty flag after its view is generated"), ExpectedModelIndex),
					!!(LineModels[ExpectedModelIndex].DirtyFlags & FTextLayout::ELineModelDirtyState::LineView));
				EnsureLineViewOffsetsMatch(*this, TextLayout);
			});

			// Constructing FromLastViewOfLineModelIndex must generate exactly the requested model's view on demand.
			It("FromLastViewOfLineModelIndex", [this, RunChecks]()
			{
				FTextLayout& TextLayout = *SlateLazyTextLayout;
				const TArray<FLineModel>& LineModels = TextLayout.GetLineModels();
				const TArray<FLineView>& LineViews = TextLayout.GetLineViews();

				TestEqual(TEXT("LineViews.Num() before generation"), LineViews.Num(), 0);

				const int32 ExpectedModelIndex = 1;
				const int32 ExpectedLineViewIndex = 0; // Model 1 is generated in isolation, so it lands at LineViews[0]

				RunChecks(FLineViewIterator::FromLastViewOfLineModelIndex(TextLayout, ExpectedModelIndex), ExpectedModelIndex, ExpectedLineViewIndex);

				// Construction must have generated exactly the view for this model.
				TestEqual(TEXT("LineViews.Num() after generating model"), LineViews.Num(), 1);
				TestFalse(FString::Printf(TEXT("Model %d should not have LineView dirty flag after its view is generated"), ExpectedModelIndex),
					!!(LineModels[ExpectedModelIndex].DirtyFlags & FTextLayout::ELineModelDirtyState::LineView));
				EnsureLineViewOffsetsMatch(*this, TextLayout);
			});

			// Test: FromLineViewIndex is bounded by the current view count, not the total model
			// count. Invalid before generation, valid only for existing view indices.
			It("FromLineViewIndex", [this]()
			{
				FTextLayout& TextLayout = *SlateLazyTextLayout;
				const TArray<FLineView>& LineViews = TextLayout.GetLineViews();

				// No views generated yet: every index must be invalid.
				TestEqual(TEXT("LineViews.Num() before generation"), LineViews.Num(), 0);
				TestFalse(TEXT("FromLineViewIndex(0) should be invalid before any views are generated"),
					(bool)FLineViewIterator::FromLineViewIndex(TextLayout, 0));

				// Generate model 1 only -index 0 must resolve to it, index 1 must be invalid.
				{
					{
						FLineViewIterator It = FLineViewIterator::FromFirstViewOfLineModelIndex(TextLayout, 1);
						TestEqual(TEXT("LineViews.Num()"), LineViews.Num(), 1);
					}
					{
						const FLineViewIterator It = FLineViewIterator::FromLineViewIndex(TextLayout, 0);
						if (!TestTrue(TEXT("FromLineViewIndex(0) should be valid after generating model 1"), (bool)It)) { return; }
						TestEqual(TEXT("FromLineViewIndex(0): LineViewIndex"), It.GetLineViewIndex(), 0);
						TestEqual(TEXT("FromLineViewIndex(0): ModelIndex"), It->ModelIndex, 1);
					}
					{
						const FLineViewIterator It = FLineViewIterator::FromLineViewIndex(TextLayout, 1);
						TestFalse(TEXT("FromLineViewIndex(1) should be invalid when only one view exists"), (bool)It);
					}
					EnsureLineViewOffsetsMatch(*this, TextLayout);
				}

				// Generate all remaining views -every index must now be valid.
				{
					{
						FLineViewIterator It = FLineViewIterator::FromFirstViewOfLineModelIndex(TextLayout, 0);
						while (It) { ++It; }
					}
					for (int32 i = 0; i < LineViews.Num(); ++i)
					{
						FLineViewIterator It = FLineViewIterator::FromLineViewIndex(TextLayout, i);
						if (!TestTrue(FString::Printf(TEXT("FromLineViewIndex(%d) should be valid after full generation"), i), (bool)It)) { continue; }
						TestEqual(FString::Printf(TEXT("FromLineViewIndex(%d): LineViewIndex"), i), It.GetLineViewIndex(), i);
						TestEqual(FString::Printf(TEXT("FromLineViewIndex(%d): ModelIndex"), i), It->ModelIndex, i);
					}
					{
						const FLineViewIterator It = FLineViewIterator::FromLineViewIndex(TextLayout, 99);
						TestFalse(TEXT("FromLineViewIndex at out-of-bounds index should be invalid"), (bool)It);
					}
					EnsureAllLineViewsAreGenerated(*this, TextLayout);
				}
			});

			// Each ++ must generate exactly one new view on demand and clear that model's dirty flag.
			It("Forward", [this]()
			{
				FTextLayout& TextLayout = *SlateLazyTextLayout;
				const TArray<FLineModel>& LineModels = TextLayout.GetLineModels();
				const TArray<FLineView>& LineViews = TextLayout.GetLineViews();

				TestEqual(TEXT("LineViews.Num() after AddLines"), LineViews.Num(), 0);

				FLineViewIterator It = FLineViewIterator::FromFirstViewOfLineModelIndex(TextLayout, 0);
				TestTrue(TEXT("Iterator should be valid after construction"), (bool)It);
				TestEqual(TEXT("LineViews.Num() after constructing at model 0"), LineViews.Num(), 1);
				TestFalse(TEXT("Model 0 should not have LineView dirty flag after its view is generated"), !!(LineModels[0].DirtyFlags & FTextLayout::ELineModelDirtyState::LineView));
				EnsureLineViewOffsetsMatch(*this, TextLayout);

				++It;
				TestEqual(TEXT("LineViews.Num() after first ++"), LineViews.Num(), 2);
				TestFalse(TEXT("Model 1 should not have LineView dirty flag after its view is generated"), !!(LineModels[1].DirtyFlags & FTextLayout::ELineModelDirtyState::LineView));
				EnsureLineViewOffsetsMatch(*this, TextLayout);

				++It;
				TestEqual(TEXT("LineViews.Num() after second ++"), LineViews.Num(), 3);
				TestFalse(TEXT("Model 2 should not have LineView dirty flag after its view is generated"), !!(LineModels[2].DirtyFlags & FTextLayout::ELineModelDirtyState::LineView));
				EnsureLineViewOffsetsMatch(*this, TextLayout);

				++It;
				TestEqual(TEXT("LineViews.Num() after third ++"), LineViews.Num(), 4);
				TestFalse(TEXT("Model 3 should not have LineView dirty flag after its view is generated"), !!(LineModels[3].DirtyFlags & FTextLayout::ELineModelDirtyState::LineView));
				EnsureLineViewOffsetsMatch(*this, TextLayout);

				++It;
				TestEqual(TEXT("LineViews.Num() after fourth ++"), LineViews.Num(), 5);
				TestFalse(TEXT("Model 4 should not have LineView dirty flag after its view is generated"), !!(LineModels[4].DirtyFlags & FTextLayout::ELineModelDirtyState::LineView));
				EnsureLineViewOffsetsMatch(*this, TextLayout);

				++It;
				TestFalse(TEXT("Iterator should be invalid after advancing past the last view"), (bool)It);
				TestEqual(TEXT("LineViews.Num() after advancing past end"), LineViews.Num(), 5);

				EnsureAllLineViewsAreGenerated(*this, TextLayout);
			});

			// Each -- must generate exactly one new view on demand and clear that model's dirty flag.
			It("Backward", [this]()
			{
				FTextLayout& TextLayout = *SlateLazyTextLayout;
				const TArray<FLineModel>& LineModels = TextLayout.GetLineModels();
				const TArray<FLineView>& LineViews = TextLayout.GetLineViews();

				TestEqual(TEXT("LineViews.Num() after AddLines"), LineViews.Num(), 0);

				FLineViewIterator It = FLineViewIterator::FromLastViewOfLineModelIndex(TextLayout, LineModels.Num()-1);
				TestTrue(TEXT("Iterator should be valid after construction"), (bool)It);
				TestEqual(TEXT("LineViews.Num() after constructing at model 4"), LineViews.Num(), 1);
				TestFalse(TEXT("Model 4 should not have LineView dirty flag after its view is generated"), !!(LineModels[4].DirtyFlags & FTextLayout::ELineModelDirtyState::LineView));
				EnsureLineViewOffsetsMatch(*this, TextLayout);

				--It;
				TestEqual(TEXT("LineViews.Num() after first --"), LineViews.Num(), 2);
				TestFalse(TEXT("Model 3 should not have LineView dirty flag after its view is generated"), !!(LineModels[3].DirtyFlags & FTextLayout::ELineModelDirtyState::LineView));
				EnsureLineViewOffsetsMatch(*this, TextLayout);

				--It;
				TestEqual(TEXT("LineViews.Num() after second --"), LineViews.Num(), 3);
				TestFalse(TEXT("Model 2 should not have LineView dirty flag after its view is generated"), !!(LineModels[2].DirtyFlags & FTextLayout::ELineModelDirtyState::LineView));
				EnsureLineViewOffsetsMatch(*this, TextLayout);

				--It;
				TestEqual(TEXT("LineViews.Num() after third --"), LineViews.Num(), 4);
				TestFalse(TEXT("Model 1 should not have LineView dirty flag after its view is generated"), !!(LineModels[1].DirtyFlags & FTextLayout::ELineModelDirtyState::LineView));
				EnsureLineViewOffsetsMatch(*this, TextLayout);

				--It;
				TestEqual(TEXT("LineViews.Num() after fourth --"), LineViews.Num(), 5);
				TestFalse(TEXT("Model 0 should not have LineView dirty flag after its view is generated"), !!(LineModels[0].DirtyFlags & FTextLayout::ELineModelDirtyState::LineView));
				EnsureLineViewOffsetsMatch(*this, TextLayout);

				--It;
				TestFalse(TEXT("Iterator should be invalid after advancing past the first view"), (bool)It);
				TestEqual(TEXT("LineViews.Num() after advancing past start"), LineViews.Num(), 5);

				EnsureAllLineViewsAreGenerated(*this, TextLayout);
			});

			// Tests: mixing ++ and -- confirms that mid-sequence generation, view re-use, and
			// both past-start and past-end out-of-bounds states all behave correctly.
			It("MixedNavigation", [this]()
			{
				FTextLayout& TextLayout = *SlateLazyTextLayout;
				const TArray<FLineView>& LineViews = TextLayout.GetLineViews();

				TestEqual(TEXT("LineViews.Num() after AddLines"), LineViews.Num(), 0);

				// Start at model 2 (middle of the layout).
				FLineViewIterator It = FLineViewIterator::FromFirstViewOfLineModelIndex(TextLayout, 2);
				if (!TestTrue(TEXT("Initial iterator at model 2 should be valid"), (bool)It)) { return; }
				TestEqual(TEXT("Initial: ModelIndex"), It->ModelIndex, 2);
				TestEqual(TEXT("Initial: LineViewIndex"), It.GetLineViewIndex(), 0);
				TestEqual(TEXT("LineViews.Num() after construction at model 2"), LineViews.Num(), 1);
				EnsureLineViewOffsetsMatch(*this, TextLayout);

				// 1 up: model 2 -> model 1 (generates model 1, inserted before model 2).
				--It;
				if (!TestTrue(TEXT("After 1 up: iterator should be valid"), (bool)It)) { return; }
				TestEqual(TEXT("After 1 up: ModelIndex"), It->ModelIndex, 1);
				TestEqual(TEXT("After 1 up: LineViewIndex"), It.GetLineViewIndex(), 0);
				TestEqual(TEXT("LineViews.Num() after 1 up"), LineViews.Num(), 2);
				EnsureLineViewOffsetsMatch(*this, TextLayout);

				// 1st down: model 1 -> model 2 (already exists).
				++It;
				if (!TestTrue(TEXT("After 1st down: iterator should be valid"), (bool)It)) { return; }
				TestEqual(TEXT("After 1st down: ModelIndex"), It->ModelIndex, 2);
				TestEqual(TEXT("After 1st down: LineViewIndex"), It.GetLineViewIndex(), 1);
				TestEqual(TEXT("LineViews.Num() after 1st down"), LineViews.Num(), 2);
				EnsureLineViewOffsetsMatch(*this, TextLayout);

				// 2nd down: model 2 -> model 3 (generates model 3).
				++It;
				if (!TestTrue(TEXT("After 2nd down: iterator should be valid"), (bool)It)) { return; }
				TestEqual(TEXT("After 2nd down: ModelIndex"), It->ModelIndex, 3);
				TestEqual(TEXT("After 2nd down: LineViewIndex"), It.GetLineViewIndex(), 2);
				TestEqual(TEXT("LineViews.Num() after 2nd down"), LineViews.Num(), 3);
				EnsureLineViewOffsetsMatch(*this, TextLayout);

				// 4 ups: model 3 -> model 2 (already exists).
				--It;
				if (!TestTrue(TEXT("After 1st of 4 ups: iterator should be valid"), (bool)It)) { return; }
				TestEqual(TEXT("After 1st of 4 ups: ModelIndex"), It->ModelIndex, 2);
				TestEqual(TEXT("After 1st of 4 ups: LineViewIndex"), It.GetLineViewIndex(), 1);
				TestEqual(TEXT("LineViews.Num() after 1st of 4 ups"), LineViews.Num(), 3);
				EnsureLineViewOffsetsMatch(*this, TextLayout);

				// 4 ups: model 2 -> model 1 (already exists).
				--It;
				if (!TestTrue(TEXT("After 2nd of 4 ups: iterator should be valid"), (bool)It)) { return; }
				TestEqual(TEXT("After 2nd of 4 ups: ModelIndex"), It->ModelIndex, 1);
				TestEqual(TEXT("After 2nd of 4 ups: LineViewIndex"), It.GetLineViewIndex(), 0);
				TestEqual(TEXT("LineViews.Num() after 2nd of 4 ups"), LineViews.Num(), 3);
				EnsureLineViewOffsetsMatch(*this, TextLayout);

				// 4 ups: model 1 -> model 0 (generates model 0, inserted at front).
				--It;
				if (!TestTrue(TEXT("After 3rd of 4 ups: iterator should be valid"), (bool)It)) { return; }
				TestEqual(TEXT("After 3rd of 4 ups: ModelIndex"), It->ModelIndex, 0);
				TestEqual(TEXT("After 3rd of 4 ups: LineViewIndex"), It.GetLineViewIndex(), 0);
				TestEqual(TEXT("LineViews.Num() after 3rd of 4 ups"), LineViews.Num(), 4);
				EnsureLineViewOffsetsMatch(*this, TextLayout);

				// 4 ups: model 0 -> past start (iterator becomes invalid).
				--It;
				TestFalse(TEXT("After 4th of 4 ups: iterator should be invalid (past start)"), (bool)It);
				TestEqual(TEXT("LineViews.Num() after going past start"), LineViews.Num(), 4);

				// Model 4 is still ungenerated. Construct a fresh iterator there to cover the
				// past-end out-of-bounds case.
				FLineViewIterator ItEnd = FLineViewIterator::FromFirstViewOfLineModelIndex(TextLayout, 4);
				if (!TestTrue(TEXT("New iterator at model 4 should be valid"), (bool)ItEnd)) { return; }
				TestEqual(TEXT("Model 4 iterator: ModelIndex"), ItEnd->ModelIndex, 4);
				TestEqual(TEXT("Model 4 iterator: LineViewIndex"), ItEnd.GetLineViewIndex(), 4);
				TestEqual(TEXT("LineViews.Num() after generating model 4"), LineViews.Num(), 5);
				EnsureLineViewOffsetsMatch(*this, TextLayout);

				// Advance past model 4 -iterator becomes invalid.
				++ItEnd;
				TestFalse(TEXT("After advancing past model 4: iterator should be invalid (past end)"), (bool)ItEnd);
				TestEqual(TEXT("LineViews.Num() after going past end"), LineViews.Num(), 5);

				EnsureAllLineViewsAreGenerated(*this, TextLayout);
			});
		});

		// Tests: Lazy wrapping layout - forward/backward iteration and view-index correctness
		// with multiple LineViews per LineModel.
		Describe("Wrapping", [this]()
		{
			BeforeEach([this]()
			{
				FTextLayout& TextLayout = *SlateLazyTextLayout;
				ResetTextLayout(*this, TextLayout);
				TextLayout.SetWrappingWidth(1.0f); // wraps at every word
				TextLayout.UpdateLayout();
				TextLayout.AddLines({
					CreateBasicNewLineData(MakeShared<FString>(Text1)),
					CreateBasicNewLineData(MakeShared<FString>(Text2)),
					CreateBasicNewLineData(MakeShared<FString>(Text3)),
					CreateBasicNewLineData(MakeShared<FString>(Text4)),
					CreateBasicNewLineData(MakeShared<FString>(Text5)),
				});
			});

			// With word-wrap in lazy mode, FromFirstViewOfLineModelIndex must return the iterator
			// positioned at the first view of the requested model, even when models are generated
			// out-of-order. Odd indices first (1, 3) then even (0, 2, 4) exercises insert-before,
			// insert-between, and append cases relative to already-existing views.
			It("FromFirstViewOfLineModelIndex", [this]()
			{
				FTextLayout& TextLayout = *SlateLazyTextLayout;
				const TArray<FLineView>& LineViews = TextLayout.GetLineViews();

				TestEqual(TEXT("LineViews.Num() before generation"), LineViews.Num(), 0);

				// After generating a model, scan LineViews for the ground-truth first view of that model.
				auto FindFirstViewIndex = [&](int32 ModelIndex) -> int32
				{
					for (int32 i = 0; i < LineViews.Num(); ++i)
					{
						if (LineViews[i].ModelIndex == ModelIndex)
						{
							return i;
						}
					}
					return INDEX_NONE;
				};

				auto CheckModel = [&](int32 ModelIndex)
				{
					FLineViewIterator It = FLineViewIterator::FromFirstViewOfLineModelIndex(TextLayout, ModelIndex);
					if (!TestTrue(FString::Printf(TEXT("FromFirstViewOfLineModelIndex(%d) should be valid"), ModelIndex), (bool)It))
					{
						return;
					}
					TestEqual(FString::Printf(TEXT("FromFirstViewOfLineModelIndex(%d): ModelIndex"), ModelIndex), It->ModelIndex, ModelIndex);
					TestEqual(FString::Printf(TEXT("FromFirstViewOfLineModelIndex(%d): LineViewIndex"), ModelIndex), It.GetLineViewIndex(), FindFirstViewIndex(ModelIndex));
					EnsureLineViewOffsetsMatch(*this, TextLayout);
				};

				CheckModel(1); // inserts into empty array
				CheckModel(3); // appends after model 1 (gap for model 2 between them)
				CheckModel(0); // prepends before all existing views
				CheckModel(2); // fills the gap between models 1 and 3
				CheckModel(4); // appends after everything

				EnsureAllLineViewsAreGenerated(*this, TextLayout);
			});

			// With word-wrap in lazy mode, FromLastViewOfLineModelIndex must return the iterator
			// positioned at the last view of the requested model, even when models are generated
			// out-of-order. Same interleaving as FromFirstViewOfLineModelIndex.
			It("FromLastViewOfLineModelIndex", [this]()
			{
				FTextLayout& TextLayout = *SlateLazyTextLayout;
				const TArray<FLineView>& LineViews = TextLayout.GetLineViews();

				TestEqual(TEXT("LineViews.Num() before generation"), LineViews.Num(), 0);

				// After generating a model, scan LineViews for the ground-truth last view of that model.
				auto FindLastViewIndex = [&](int32 ModelIndex) -> int32
				{
					int32 Index = INDEX_NONE;
					for (int32 i = 0; i < LineViews.Num(); ++i)
					{
						if (LineViews[i].ModelIndex == ModelIndex)
						{
							Index = i;
						}
					}
					return Index;
				};

				auto CheckModel = [&](int32 ModelIndex)
				{
					FLineViewIterator It = FLineViewIterator::FromLastViewOfLineModelIndex(TextLayout, ModelIndex);
					if (!TestTrue(FString::Printf(TEXT("FromLastViewOfLineModelIndex(%d) should be valid"), ModelIndex), (bool)It))
					{
						return;
					}
					TestEqual(FString::Printf(TEXT("FromLastViewOfLineModelIndex(%d): ModelIndex"), ModelIndex), It->ModelIndex, ModelIndex);
					TestEqual(FString::Printf(TEXT("FromLastViewOfLineModelIndex(%d): LineViewIndex"), ModelIndex), It.GetLineViewIndex(), FindLastViewIndex(ModelIndex));
					EnsureLineViewOffsetsMatch(*this, TextLayout);
				};

				CheckModel(1); // inserts into empty array
				CheckModel(3); // appends after model 1 (gap for model 2 between them)
				CheckModel(0); // prepends before all existing views
				CheckModel(2); // fills the gap between models 1 and 3
				CheckModel(4); // appends after everything

				EnsureAllLineViewsAreGenerated(*this, TextLayout);
			});

			// Iterates forward through all wrapped views, verifying ModelIndex never skips or reverses.
			It("Forward", [this]()
			{
				FTextLayout& TextLayout = *SlateLazyTextLayout;
				const TArray<FLineView>& LineViews = TextLayout.GetLineViews();

				TestEqual(TEXT("LineViews.Num() before iteration"), LineViews.Num(), 0);

				int32 PreviousModelIndex = INDEX_NONE;
				for (FLineViewIterator It = FLineViewIterator::FromFirstViewOfLineModelIndex(TextLayout, 0); It; ++It)
				{
					const int32 CurrentModelIndex = It->ModelIndex;
					TestTrue(FString::Printf(TEXT("ModelIndex went from %d to %d - must be same or +1"), PreviousModelIndex, CurrentModelIndex),
						PreviousModelIndex == INDEX_NONE || CurrentModelIndex == PreviousModelIndex || CurrentModelIndex == PreviousModelIndex + 1);
					EnsureLineViewOffsetsMatch(*this, TextLayout);
					PreviousModelIndex = CurrentModelIndex;
				}
				EnsureAllLineViewsAreGenerated(*this, TextLayout);
			});

			// Iterates backward through all wrapped views, verifying ModelIndex never skips or advances forward.
			It("Backward", [this]()
			{
				FTextLayout& TextLayout = *SlateLazyTextLayout;
				const TArray<FLineModel>& LineModels = TextLayout.GetLineModels();
				const TArray<FLineView>& LineViews = TextLayout.GetLineViews();

				TestEqual(TEXT("LineViews.Num() before iteration"), LineViews.Num(), 0);

				int32 PreviousModelIndex = INDEX_NONE;
				for (FLineViewIterator It = FLineViewIterator::FromLastViewOfLineModelIndex(TextLayout, LineModels.Num()-1); It; --It)
				{
					const int32 CurrentModelIndex = It->ModelIndex;
					TestTrue(FString::Printf(TEXT("ModelIndex went from %d to %d - must be same or -1"), PreviousModelIndex, CurrentModelIndex),
						PreviousModelIndex == INDEX_NONE || CurrentModelIndex == PreviousModelIndex || CurrentModelIndex == PreviousModelIndex - 1);
					EnsureLineViewOffsetsMatch(*this, TextLayout);
					PreviousModelIndex = CurrentModelIndex;
				}
				EnsureAllLineViewsAreGenerated(*this, TextLayout);
			});

			// Mixing ++ and -- in lazy wrapping mode: confirms the direction of model-index movement,
			// deferred view generation reuse, and both past-start and past-end out-of-bounds states.
			// In wrapping mode, -- from a model's first view jumps directly to the previous model's last view.
			It("MixedNavigation", [this]()
			{
				FTextLayout& TextLayout = *SlateLazyTextLayout;
				const TArray<FLineView>& LineViews = TextLayout.GetLineViews();

				TestEqual(TEXT("LineViews.Num() after AddLines"), LineViews.Num(), 0);

				auto CheckIt = [&](const FLineViewIterator& InIt, const TCHAR* Label, int32 ExpectedModelIndex) -> bool
				{
					if (!TestTrue(FString::Printf(TEXT("%s: iterator should be valid"), Label), (bool)InIt))
					{
						return false;
					}
					TestEqual(FString::Printf(TEXT("%s: ModelIndex"), Label), InIt->ModelIndex, ExpectedModelIndex);
					EnsureLineViewOffsetsMatch(*this, TextLayout);
					return true;
				};

				// Start at first view of model 2 (middle): generates model 2's views.
				FLineViewIterator It = FLineViewIterator::FromFirstViewOfLineModelIndex(TextLayout, 2);
				if (!CheckIt(It, TEXT("Initial (model 2)"), 2)) { return; }
				TestGreaterThan(TEXT("Model 2 should produce multiple views with wrapping"), LineViews.Num(), 1);

				// 1 up: first view of model 2 -> last view of model 1 (generates model 1's views).
				const int32 ViewsBeforeModel1 = LineViews.Num();
				--It;
				if (!CheckIt(It, TEXT("After 1 up (model 1)"), 1)) { return; }
				TestGreaterThan(FString::Printf(TEXT("After 1 up: view count should grow (was %d)"), ViewsBeforeModel1), LineViews.Num(), ViewsBeforeModel1);

				// 1 down: last view of model 1 -> first view of model 2 (already generated, no new views).
				const int32 ViewsBeforeReentry = LineViews.Num();
				++It;
				if (!CheckIt(It, TEXT("After 1 down (model 2)"), 2)) { return; }
				TestEqual(TEXT("After 1 down: no new views should be generated"), LineViews.Num(), ViewsBeforeReentry);

				// Sweep forward from model 2 until model 3 is generated.
				while (It && It->ModelIndex < 3) { ++It; }
				if (!CheckIt(It, TEXT("At model 3 (forward sweep)"), 3)) { return; }

				// Sweep backward until model 0 is generated.
				while (It && It->ModelIndex > 0) { --It; }
				if (!CheckIt(It, TEXT("At model 0 (backward sweep)"), 0)) { return; }

				// Sweep forward until model 4 is generated.
				while (It && It->ModelIndex < 4) { ++It; }
				if (!CheckIt(It, TEXT("At model 4 (forward sweep)"), 4)) { return; }

				EnsureAllLineViewsAreGenerated(*this, TextLayout);
			});
		});

		// Tests for DeferVerticalLineShift and PreserveStartingLinePosition flags.
		// All scenarios use word-wrap so every model produces multiple LineViews, exercising
		// deferred vertical shift and scroll-offset compensation across wrapped content.
		Describe("Flags", [this]()
		{
			BeforeEach([this]()
			{
				FTextLayout& TextLayout = *SlateLazyTextLayout;
				ResetTextLayout(*this, TextLayout);
				TextLayout.SetWrappingWidth(1.0f); // wraps at every word boundary -> multiple views per model
				TextLayout.UpdateLayout();
				TextLayout.AddLines({
					CreateBasicNewLineData(MakeShared<FString>(Text1)),
					CreateBasicNewLineData(MakeShared<FString>(Text2)),
					CreateBasicNewLineData(MakeShared<FString>(Text3)),
					CreateBasicNewLineData(MakeShared<FString>(Text4)),
				});
			});

			// All flag combinations must produce an immediately invalid iterator on an empty layout.
			// The inner BeforeEach clears the lines added by the outer Flags BeforeEach.
			Describe("Empty", [this]()
			{
				BeforeEach([this]()
				{
					ResetTextLayout(*this, *SlateLazyTextLayout);
				});

				// Both factory methods with DeferVerticalLineShift must return an invalid iterator on an empty layout.
				It("DeferVerticalLineShift", [this]()
				{
					using EFlags = FLineViewIterator::EFlags;
					FTextLayout& TextLayout = *SlateLazyTextLayout;
					TestFalse(TEXT("FromFirstViewOfLineModelIndex with DeferVerticalLineShift should be invalid on empty layout"),
						(bool)FLineViewIterator::FromFirstViewOfLineModelIndex(TextLayout, 0, EFlags::DeferVerticalLineShift));
					TestFalse(TEXT("FromLastViewOfLineModelIndex with DeferVerticalLineShift should be invalid on empty layout"),
						(bool)FLineViewIterator::FromLastViewOfLineModelIndex(TextLayout, 0, EFlags::DeferVerticalLineShift));
				});

				// Both factory methods with PreserveStartingLinePosition must return an invalid iterator on an empty layout.
				It("PreserveStartingLinePosition", [this]()
				{
					using EFlags = FLineViewIterator::EFlags;
					FTextLayout& TextLayout = *SlateLazyTextLayout;
					TestFalse(TEXT("FromFirstViewOfLineModelIndex with PreserveStartingLinePosition should be invalid on empty layout"),
						(bool)FLineViewIterator::FromFirstViewOfLineModelIndex(TextLayout, 0, EFlags::PreserveStartingLinePosition));
					TestFalse(TEXT("FromLastViewOfLineModelIndex with PreserveStartingLinePosition should be invalid on empty layout"),
						(bool)FLineViewIterator::FromLastViewOfLineModelIndex(TextLayout, 0, EFlags::PreserveStartingLinePosition));
				});

				// Both factory methods with both flags combined must return an invalid iterator on an empty layout.
				It("BothFlags", [this]()
				{
					using EFlags = FLineViewIterator::EFlags;
					FTextLayout& TextLayout = *SlateLazyTextLayout;
					TestFalse(TEXT("FromFirstViewOfLineModelIndex with both flags should be invalid on empty layout"),
						(bool)FLineViewIterator::FromFirstViewOfLineModelIndex(TextLayout, 0, EFlags::DeferVerticalLineShift | EFlags::PreserveStartingLinePosition));
					TestFalse(TEXT("FromLastViewOfLineModelIndex with both flags should be invalid on empty layout"),
						(bool)FLineViewIterator::FromLastViewOfLineModelIndex(TextLayout, 0, EFlags::DeferVerticalLineShift | EFlags::PreserveStartingLinePosition));
				});
			});

			// Tests for EFlags::DeferVerticalLineShift: verifies that FixLinesForwardFromIndex is deferred
			// to the destructor rather than called inline, while the final layout is still correct.
			Describe("DeferVerticalLineShift", [this]()
			{
				// Verifies the constructor half of DeferVerticalLineShift: constructing at a gap must NOT
				// shift already-generated following models - that shift is deferred to the destructor.
				It("ConstructorDefersShift", [this]()
				{
					using EFlags = FLineViewIterator::EFlags;
					FTextLayout& TextLayout = *SlateLazyTextLayout;
					const TArray<FLineModel>& LineModels = TextLayout.GetLineModels();
					const TArray<FLineView>& LineViews = TextLayout.GetLineViews();

					if (!TestEqual(TEXT("Expected 0 views in lazy mode after AddLines"), LineViews.Num(), 0) ||
						!TestEqual(TEXT("Expected 4 models in lazy mode after AddLines"), LineModels.Num(), 4))
					{
						return;
					}

					// Pre-generate models 0 and 1 in isolation, then model 3, leaving model 2 as a gap.
					{ FLineViewIterator It = FLineViewIterator::FromFirstViewOfLineModelIndex(TextLayout, 0); }
					{ FLineViewIterator It = FLineViewIterator::FromFirstViewOfLineModelIndex(TextLayout, 1); }
					{ FLineViewIterator It = FLineViewIterator::FromFirstViewOfLineModelIndex(TextLayout, 3); }

					TestTrue(TEXT("Model 2 must still be dirty before construction"), !!(LineModels[2].DirtyFlags & FTextLayout::ELineModelDirtyState::LineView));

					// Record model 3's first view offset before the gap is filled.
					float Model3OffsetBefore = 0.f;
					for (const FLineView& View : LineViews)
					{
						if (View.ModelIndex == 3)
						{
							Model3OffsetBefore = View.OffsetY;
							break;
						}
					}

					// Construct with DeferVerticalLineShift at the gap: model 3 must NOT be shifted
					// inside the constructor - it stays at its pre-construction offset until the destructor.
					{
						FLineViewIterator It = FLineViewIterator::FromFirstViewOfLineModelIndex(TextLayout, 2, EFlags::DeferVerticalLineShift);
						for (const FLineView& View : LineViews)
						{
							if (View.ModelIndex == 3)
							{
								TestEqual(TEXT("DeferVerticalLineShift: constructor must not shift model 3 (deferred to destructor)"),
									Model3OffsetBefore, View.OffsetY);
								break;
							}
						}
					} // destructor: FixLinesForwardFromIndex now shifts model 3 into its correct position

					EnsureAllLineViewsAreGenerated(*this, TextLayout);
				});

				// Model 3 is pre-generated at its estimated offset before models 0-2 are known.
				// A forward sweep with DeferVerticalLineShift must correct model 3's first view eagerly
				// but leave its remaining pre-existing views at estimated offsets until the destructor.
				It("ForwardIntoPreExisting", [this]()
				{
					using EFlags = FLineViewIterator::EFlags;
					FTextLayout& TextLayout = *SlateLazyTextLayout;
					const TArray<FLineModel>& LineModels = TextLayout.GetLineModels();
					const TArray<FLineView>& LineViews = TextLayout.GetLineViews();

					if (!TestEqual(TEXT("Expected 0 views in lazy mode after AddLines"), LineViews.Num(), 0) ||
						!TestEqual(TEXT("Expected 4 models in lazy mode after AddLines"), LineModels.Num(), 4))
					{
						return;
					}

					// Pre-generate model 3 at its estimated offset (models 0-2 not yet real).
					{
						FLineViewIterator PreGen = FLineViewIterator::FromFirstViewOfLineModelIndex(TextLayout, 3);
					}
					const int32 NumPreExistingViews = LineViews.Num();
					TestGreaterThan(TEXT("Model 3 should have more than 1 view with wrapping"), NumPreExistingViews, 1);

					// Capture model 3's pre-existing view offsets before the forward sweep alters them.
					TArray<float> Model3PreGenOffsets;
					for (const FLineView& View : LineViews)
					{
						TestEqual(TEXT("Only model 3 should be pre-generated at this point"), View.ModelIndex, 3);
						Model3PreGenOffsets.Add(View.OffsetY);
					}

					{
						FLineViewIterator It = FLineViewIterator::FromFirstViewOfLineModelIndex(TextLayout, 0, EFlags::DeferVerticalLineShift);
						if (TestTrue(TEXT("DeferVerticalLineShift: initial iterator should be valid"), (bool)It))
						{
							float PrevBottom = It->GetBottomOffset();
							++It;
							for (; It; ++It)
							{
								const int32 ViewIndex = It.GetLineViewIndex();
								TestEqual(FString::Printf(TEXT("DeferVerticalLineShift: LineView[%d].OffsetY should follow previous LineView"), ViewIndex),
									It->OffsetY, PrevBottom);

								if (It->ModelIndex == 3)
								{
									// The first view of model 3 was just corrected; verify it actually moved.
									TestNotEqual(TEXT("DeferVerticalLineShift: model 3 first view should have moved from its estimated offset"),
										Model3PreGenOffsets[0], PrevBottom);
									// Remaining pre-existing views of model 3 must still be at their estimated offsets.
									int32 PreGenIdx = 1;
									for (int32 i = ViewIndex + 1; i < LineViews.Num() && LineViews[i].ModelIndex == 3; ++i, ++PreGenIdx)
									{
										TestEqual(FString::Printf(TEXT("DeferVerticalLineShift: model 3 trailing LineView[%d] should still have pre-existing offset"), PreGenIdx),
											LineViews[i].OffsetY, Model3PreGenOffsets[PreGenIdx]);
									}
									break;
								}

								PrevBottom = It->GetBottomOffset();
							}
						}
					} // destructor: FixLinesForwardFromIndex corrects model 3's remaining views

					TestGreaterThan(FString::Printf(TEXT("Expected more views after generating models 0-2, pre-existing count was %d"), NumPreExistingViews), LineViews.Num(), NumPreExistingViews);
					EnsureAllLineViewsAreGenerated(*this, TextLayout);
				});

				// Verifies DeferVerticalLineShift is a pure performance optimization: running with and without
				// the flag from identical starting state must produce the same final OffsetY for every view.
				It("EquivalentToNoFlags", [this]()
				{
					using EFlags = FLineViewIterator::EFlags;
					FTextLayout& TextLayout = *SlateLazyTextLayout;
					const TArray<FLineModel>& LineModels = TextLayout.GetLineModels();
					const TArray<FLineView>& LineViews = TextLayout.GetLineViews();

					// Helper lambda to reset and re-add lines for Run B.
					auto SetupWrappedLines = [&]() -> bool
					{
						ResetTextLayout(*this, TextLayout);
						TextLayout.SetWrappingWidth(1.0f); // wraps at every word boundary -> multiple views per model
						TextLayout.UpdateLayout();
						TextLayout.AddLines({
							CreateBasicNewLineData(MakeShared<FString>(Text1)),
							CreateBasicNewLineData(MakeShared<FString>(Text2)),
							CreateBasicNewLineData(MakeShared<FString>(Text3)),
							CreateBasicNewLineData(MakeShared<FString>(Text4)),
						});
						return TestEqual(TEXT("Expected 0 views in lazy mode after AddLines"), LineViews.Num(), 0)
							&& TestEqual(TEXT("Expected 4 models in lazy mode after AddLines"), LineModels.Num(), 4);
					};

					// Baseline: iterate forward with EFlags::None and capture every OffsetY.
					if (!SetupWrappedLines())
					{
						return;
					}
					{
						FLineViewIterator PreGen = FLineViewIterator::FromFirstViewOfLineModelIndex(TextLayout, 3);
					}
					TArray<float> OffsetsNoFlags;
					{
						FLineViewIterator It = FLineViewIterator::FromFirstViewOfLineModelIndex(TextLayout, 0, EFlags::None);
						while (It)
						{
							OffsetsNoFlags.Add(It->OffsetY);
							++It;
						}
					}
					EnsureAllLineViewsAreGenerated(*this, TextLayout);

					// Same starting state, but iterate forward with DeferVerticalLineShift. OffsetY values must match the baseline.
					if (!SetupWrappedLines())
					{
						return;
					}
					{ FLineViewIterator PreGen = FLineViewIterator::FromFirstViewOfLineModelIndex(TextLayout, 3); }
					{
						FLineViewIterator It = FLineViewIterator::FromFirstViewOfLineModelIndex(TextLayout, 0, EFlags::DeferVerticalLineShift);
						while (It)
						{
							int32 i = It.GetLineViewIndex();
							TestEqual(FString::Printf(TEXT("Forward LineView[%d] OffsetY: None vs DeferVerticalLineShift"), i),
								OffsetsNoFlags[i], LineViews[i].OffsetY);
							++It;
						}
					}
					EnsureAllLineViewsAreGenerated(*this, TextLayout);

					// Baseline for backward iteration with EFlags::None. Without PreserveStartingLinePosition,
					// the views are positioned relative to model 3's EstimatedVerticalOffset, so absolute values
					// may differ from the forward runs. The two backward runs must still match each other.
					if (!SetupWrappedLines())
					{
						return;
					}
					{ FLineViewIterator PreGen = FLineViewIterator::FromFirstViewOfLineModelIndex(TextLayout, 3); }
					TArray<float> OffsetsNoneBackward;
					{
						FLineViewIterator It = FLineViewIterator::FromLastViewOfLineModelIndex(TextLayout, 3, EFlags::None);
						while (It)
						{
							OffsetsNoneBackward.Add(It->OffsetY);
							--It;
						}
					}
					EnsureAllLineViewsAreGenerated(*this, TextLayout);

					// Backward iteration with DeferVerticalLineShift. OffsetY values must match the backward baseline.
					// GetLineViewIndex() is not used here: as models 0-2 are inserted during backward generation,
					// model 3's view indices shift. A sequential counter is the only reliable way to pair steps
					// with the backward baseline.
					if (!SetupWrappedLines())
					{
						return;
					}
					{ FLineViewIterator PreGen = FLineViewIterator::FromFirstViewOfLineModelIndex(TextLayout, 3); }
					{
						int32 BackwardIdx = 0;
						FLineViewIterator It = FLineViewIterator::FromLastViewOfLineModelIndex(TextLayout, 3, EFlags::DeferVerticalLineShift);
						while (It)
						{
							TestEqual(FString::Printf(TEXT("Backward step[%d] OffsetY: None vs DeferVerticalLineShift"), BackwardIdx),
								OffsetsNoneBackward[BackwardIdx], It->OffsetY);
							++BackwardIdx;
							--It;
						}
					}
					EnsureAllLineViewsAreGenerated(*this, TextLayout);
				});

				// When backward iteration uses DeferVerticalLineShift without PreserveStartingLinePosition,
				// the destructor only runs FixLinesForwardFromIndex. Verify that each preceding model's
				// EstimatedVerticalOffset still equals the previous model's bottom when iteration stops
				// mid-document.
				It("BackwardDeferOnly_PartialIteration", [this]()
				{
					using EFlags = FLineViewIterator::EFlags;

					FTextLayout& TextLayout = *SlateLazyTextLayout;
					const TArray<FLineModel>& LineModels = TextLayout.GetLineModels();
					const TArray<FLineView>& LineViews = TextLayout.GetLineViews();

					if (!TestEqual(TEXT("Expected 0 views in lazy mode after BeforeEach"), LineViews.Num(), 0) ||
						!TestEqual(TEXT("Expected 4 models in lazy mode after BeforeEach"), LineModels.Num(), 4))
					{
						return;
					}

					// Pre-generate model 3 only, so backward iteration has a starting point.
					{ FLineViewIterator PreGen = FLineViewIterator::FromFirstViewOfLineModelIndex(TextLayout, 3); }

					// Iterate backward to model 1 only. Model 0 is left ungenerated so its EstimatedVerticalOffset
					// is the value computed during the original FillLineModelEstimatedData pass.
					{
						FLineViewIterator It = FLineViewIterator::FromLastViewOfLineModelIndex(TextLayout, 3, EFlags::DeferVerticalLineShift);
						while (It && It->ModelIndex > 1)
						{
							--It;
						}
					}

					// Every model's EstimatedVerticalOffset must equal the previous model's GetEstimatedBottomOffset(),
					// including model 1 versus the still-ungenerated model 0.
					TestTrue(TEXT("ValidateLineLayout() must hold after partial backward iteration with DeferVerticalLineShift"),
						TextLayout.ValidateLineLayout());
					EnsureLineViewOffsetsMatch(*this, TextLayout);
				});
			});

			// Tests for EFlags::PreserveStartingLinePosition: when backward generation shifts the starting
			// model in content-space, the flag compensates via ScrollOffset.Y so its display-space Y stays constant.
			Describe("PreserveStartingLinePosition", [this]()
			{
				// Backward iteration from a pre-generated model: verifies the starting model's
				// display-space Y stays fixed as upstream models are generated and shift it in content-space.
				Describe("BackwardGeneration", [this]()
				{
					auto RunBackwardGeneration = [this](FLineViewIterator::EFlags Flags)
					{
						FTextLayout& TextLayout = *SlateLazyTextLayout;
						const TArray<FLineModel>& LineModels = TextLayout.GetLineModels();
						const TArray<FLineView>& LineViews = TextLayout.GetLineViews();

						if (!TestEqual(TEXT("Expected 0 views in lazy mode after AddLines"), LineViews.Num(), 0) ||
							!TestEqual(TEXT("Expected 4 models in lazy mode after AddLines"), LineModels.Num(), 4))
						{
							return;
						}

						// Pre-generate model 2 only.
						{ FLineViewIterator It = FLineViewIterator::FromFirstViewOfLineModelIndex(TextLayout, 2); }
						TestNotEqual(TEXT("Expected at least one pre-generated view"), LineViews.Num(), 0);
						TestEqual(TEXT("Expected model 2 to be the first pre-generated view"), LineViews[0].ModelIndex, 2);
						TestGreaterThan(TEXT("Model 2 should have more than 1 view with wrapping"), LineViews.Num(), 1);

						// Record model 2's display-space Y = content-space OffsetY + GetVerticalDisplayOffset().
						const float Model2InitDisplayY = LineViews[0].OffsetY + TextLayout.GetVerticalDisplayOffset();

						auto GetModel2DisplayY = [&]() -> float
						{
							for (const FLineView& View : LineViews)
							{
								if (View.ModelIndex == 2) { return View.OffsetY + TextLayout.GetVerticalDisplayOffset(); }
							}
							return 0.f;
						};

						// With DeferVerticalLineShift, FixLinesForwardFromIndex is deferred so model 2's
						// OffsetY is not updated at each step -only the destructor corrects it.
						// PreserveStartingLinePosition adjusts scroll based on the expected shift, so the
						// per-step display-space Y is only stable when the shift is applied immediately.
						const bool bDeferred = EnumHasAnyFlags(Flags, FLineViewIterator::EFlags::DeferVerticalLineShift);
						{
							FLineViewIterator It = FLineViewIterator::FromLastViewOfLineModelIndex(TextLayout, 2, Flags);
							while (It)
							{
								--It;
								if (!bDeferred)
								{
									TestEqual(TEXT("PreserveStartingLinePosition: model 2 display-space Y must remain constant after each step"),
										GetModel2DisplayY(), Model2InitDisplayY);
								}
							}
						} // destructor: FixLinesBackwardFromIndex then FixLinesForwardFromIndex

						// After the destructor runs, the display-space Y check holds regardless of deferral.
						TestEqual(TEXT("PreserveStartingLinePosition: model 2 display-space Y must be constant after iteration"),
							GetModel2DisplayY(), Model2InitDisplayY);
						EnsureLineViewOffsetsMatch(*this, TextLayout);
					};

					// Verifies the display-space Y check holds with DeferVerticalLineShift active.
					It("WithDeferVerticalLineShift", [this, RunBackwardGeneration]()
					{
						using EFlags = FLineViewIterator::EFlags;
						RunBackwardGeneration(EFlags::DeferVerticalLineShift | EFlags::PreserveStartingLinePosition);
					});

					// Verifies the display-space Y check holds without DeferVerticalLineShift (shift is immediate).
					It("WithoutDeferVerticalLineShift", [this, RunBackwardGeneration]()
					{
						using EFlags = FLineViewIterator::EFlags;
						RunBackwardGeneration(EFlags::PreserveStartingLinePosition);
					});
				});

				// Tests mixing -- and ++ with PreserveStartingLinePosition: the display-space Y
				// of model 2 must remain constant at every step regardless of direction changes.
				Describe("MixedNavigation", [this]()
				{
					auto RunMixedNavigation = [this](FLineViewIterator::EFlags Flags)
					{
						FTextLayout& TextLayout = *SlateLazyTextLayout;
						const TArray<FLineModel>& LineModels = TextLayout.GetLineModels();
						const TArray<FLineView>& LineViews = TextLayout.GetLineViews();

						if (!TestEqual(TEXT("Expected 0 views in lazy mode after AddLines"), LineViews.Num(), 0) ||
							!TestEqual(TEXT("Expected 4 models in lazy mode after AddLines"), LineModels.Num(), 4))
						{
							return;
						}

						// Pre-generate model 2 only.
						{ FLineViewIterator It = FLineViewIterator::FromFirstViewOfLineModelIndex(TextLayout, 2); }
						TestNotEqual(TEXT("Expected at least one pre-generated view"), LineViews.Num(), 0);
						TestEqual(TEXT("Expected model 2 to be the first pre-generated view"), LineViews[0].ModelIndex, 2);

						const float Model2InitDisplayY = LineViews[0].OffsetY + TextLayout.GetVerticalDisplayOffset();

						auto GetModel2DisplayY = [&]() -> float
						{
							for (const FLineView& View : LineViews)
							{
								if (View.ModelIndex == 2) { return View.OffsetY + TextLayout.GetVerticalDisplayOffset(); }
							}
							return 0.f;
						};

						// With DeferVerticalLineShift, model 2's OffsetY is stale during backward sweeps
						// (FixLinesForwardFromIndex is deferred), so the per-step display-space Y check
						// would be wrong. The check only passes once the destructor runs.
						const bool bDeferred = EnumHasAnyFlags(Flags, FLineViewIterator::EFlags::DeferVerticalLineShift);

						auto CheckIt = [&](const FLineViewIterator& InIt, const TCHAR* Label, int32 ExpectedModelIndex) -> bool
						{
							if (!TestTrue(FString::Printf(TEXT("%s: iterator should be valid"), Label), (bool)InIt))
							{
								return false;
							}
							TestEqual(FString::Printf(TEXT("%s: ModelIndex"), Label), InIt->ModelIndex, ExpectedModelIndex);
							if (!bDeferred)
							{
								TestEqual(FString::Printf(TEXT("%s: model 2 display-space Y"), Label), GetModel2DisplayY(), Model2InitDisplayY);
							}
							return true;
						};

						{
							FLineViewIterator It = FLineViewIterator::FromLastViewOfLineModelIndex(TextLayout, 2, Flags);

							// Sweep backward through models 1 and 0.
							while (It && It->ModelIndex > 1) { --It; }
							if (!CheckIt(It, TEXT("After backward sweep to model 1"), 1))
							{
								return;
							}
							while (It && It->ModelIndex > 0) { --It; }
							if (!CheckIt(It, TEXT("After backward sweep to model 0"), 0))
							{
								return;
							}

							// Switch direction: sweep forward through models 1, 2, 3.
							while (It && It->ModelIndex < 1) { ++It; }
							if (!CheckIt(It, TEXT("After forward sweep to model 1"), 1))
							{
								return;
							}
							while (It && It->ModelIndex < 2) { ++It; }
							if (!CheckIt(It, TEXT("After forward sweep to model 2"), 2))
							{
								return;
							}
							while (It && It->ModelIndex < 3) { ++It; }
							if (!CheckIt(It, TEXT("After forward sweep to model 3"), 3))
							{
								return;
							}

							// Switch direction again: sweep backward to model 2.
							while (It && It->ModelIndex > 2) { --It; }
							if (!CheckIt(It, TEXT("After backward sweep to model 2"), 2))
							{
								return;
							}
						} // destructor: deferred adjustments

						// After the destructor runs, the display-space Y check holds regardless of deferral.
						TestEqual(TEXT("PreserveStartingLinePosition: model 2 display-space Y must be constant after iteration"),
							GetModel2DisplayY(), Model2InitDisplayY);
						EnsureAllLineViewsAreGenerated(*this, TextLayout);
					};

					// Verifies the display-space Y check holds across direction changes with DeferVerticalLineShift active.
					It("WithDeferVerticalLineShift", [this, RunMixedNavigation]()
					{
						using EFlags = FLineViewIterator::EFlags;
						RunMixedNavigation(EFlags::DeferVerticalLineShift | EFlags::PreserveStartingLinePosition);
					});

					// Verifies the display-space Y check holds across direction changes without DeferVerticalLineShift.
					It("WithoutDeferVerticalLineShift", [this, RunMixedNavigation]()
					{
						using EFlags = FLineViewIterator::EFlags;
						RunMixedNavigation(EFlags::PreserveStartingLinePosition);
					});
				});
			});
		});

		// In lazy mode, each model's first view OffsetY must equal its EstimatedVerticalOffset.
		// Between existing views, a gap is preserved for any models that have not been generated.
		Describe("LineViewOffsets", [this]()
		{
			// Pre-generate models 0 and 2, leaving model 1 as a gap. Verifies that model 2's first view
			// OffsetY equals its EstimatedVerticalOffset and the gap equals model 1's estimated height.
			It("GapBetweenModels", [this]()
			{
				FTextLayout& TextLayout = *SlateLazyTextLayout;
				const TArray<FLineModel>& LineModels = TextLayout.GetLineModels();
				const TArray<FLineView>& LineViews = TextLayout.GetLineViews();

				// Setup: lazy layout with 4 wrapped models, 0 views generated.
				ResetTextLayout(*this, TextLayout);
				TextLayout.SetWrappingWidth(1.0f); // wraps at every word boundary -> multiple views per model
				TextLayout.UpdateLayout();
				TextLayout.AddLines({
					CreateBasicNewLineData(MakeShared<FString>(Text1)),
					CreateBasicNewLineData(MakeShared<FString>(Text2)),
					CreateBasicNewLineData(MakeShared<FString>(Text3)),
					CreateBasicNewLineData(MakeShared<FString>(Text4)),
				});
				if (!TestEqual(TEXT("Expected 0 views in lazy mode after AddLines"), LineViews.Num(), 0) ||
					!TestEqual(TEXT("Expected 4 models in lazy mode after AddLines"), LineModels.Num(), 4))
				{
					return;
				}

				// Generate model 0 only (bShiftFollowingLines=true by default: updates Estimated Vertical Offsets of models 1-3).
				{
					FLineViewIterator It = FLineViewIterator::FromFirstViewOfLineModelIndex(TextLayout, 0);
				}
				// Generate model 2 only (bShiftFollowingLines=true: uses the updated Estimated Vertical Offsets).
				{
					FLineViewIterator It = FLineViewIterator::FromFirstViewOfLineModelIndex(TextLayout, 2);
				}

				// Model 1 must remain ungenerated (the gap).
				TestTrue(TEXT("Model 1 must still be dirty (the gap)"), !!(LineModels[1].DirtyFlags & FTextLayout::ELineModelDirtyState::LineView));

				// Find the boundary indices.
				int32 LastViewModel0 = INDEX_NONE;
				int32 FirstViewModel2 = INDEX_NONE;
				for (int32 i = 0; i < LineViews.Num(); ++i)
				{
					if (LineViews[i].ModelIndex == 0)
					{
						LastViewModel0 = i;
					}
					else if (LineViews[i].ModelIndex == 2 && FirstViewModel2 == INDEX_NONE)
					{
						FirstViewModel2 = i;
					}
				}
				if (!TestNotEqual(TEXT("Expected at least one view for model 0"), LastViewModel0, (int32)INDEX_NONE) ||
					!TestNotEqual(TEXT("Expected at least one view for model 2"), FirstViewModel2, (int32)INDEX_NONE))
				{
					return;
				}

				// The gap between model 0's last view and model 2's first view must equal model 1's estimated full height.
				// Model 2's first view must NOT be adjacent to model 0's last view.
				const float Model0LastBottom = LineViews[LastViewModel0].GetBottomOffset();
				const float Model2FirstOffsetY = LineViews[FirstViewModel2].OffsetY;
				const float GapSize = Model2FirstOffsetY - Model0LastBottom;
				const float Model1EstimatedFullHeight = LineModels[1].GetEstimatedFullHeight();
				TestNotEqual(TEXT("Model 2 first view should NOT be adjacent to model 0 last view bottom - gap for model 1 must exist"), Model2FirstOffsetY, Model0LastBottom);
				TestEqual(TEXT("Gap between model 0 and model 2 should equal model 1 estimated full height"), GapSize, Model1EstimatedFullHeight);

				// Final check: for each model, the first view's OffsetY equals EstimatedVerticalOffset,
				// and every later view in the same model has OffsetY equal to the previous view's GetBottomOffset().
				EnsureLineViewOffsetsMatch(*this, TextLayout);
			});
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS