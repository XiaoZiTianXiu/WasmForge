// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "Framework/Text/SlateTextRun.h"
#include "Framework/Text/TextLayout.h"
#include "Misc/AutomationTest.h"

#include "Widgets/Layout/SBox.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::SlateCore::Tests::Private
{
	// --------------------
	// -- Shared test data
	// --------------------
	static const FString Text1 = TEXT("First line of the FTextLayout.");
	static const FString Text2 = TEXT("This is the second line.");
	static const FString Text3 = TEXT("Third line.");
	static const FString Text4 = TEXT("The 4th line is a very very long line but maybe not that long.");
	static const FString Text5 = TEXT("Fifth line has a bigger font.");
	static const FString Text6 = TEXT("The Sixth line is the end line.");

	static const FVector2f DefaultViewSize{200.f, 100.f};

	// --------------------
	// -- Shared helpers
	// --------------------
	inline FTextLayout::FNewLineData CreateBasicNewLineData(const TSharedRef<FString>& InText, const FTextBlockStyle* InStyle = nullptr)
	{
		static const FTextBlockStyle TextStyle;

		TArray< TSharedRef< IRun > > Runs;
		Runs.Add(FSlateTextRun::Create(FRunInfo(), InText, InStyle ? *InStyle : TextStyle));
		return FTextLayout::FNewLineData(InText, MoveTemp(Runs));
	}

	/**
	 * Resets the text layout to a known baseline: clears lines, applies a fixed scale, margin,
	 * visible size, scroll offset, wrapping width, and line height, then calls UpdateLayout so
	 * the layout is clean on return. Tests that need different values must override them after
	 * calling this helper.
	 */
	inline void ResetTextLayout(FAutomationTestBase& Test, FTextLayout& InTextLayout, const FVector2f& InDefaultViewSize = DefaultViewSize)
	{
		InTextLayout.ClearLines();
		InTextLayout.SetScale(2.f);
		InTextLayout.SetMargin(FMargin(5.f, 10.f, 3.f, 7.f));
		InTextLayout.SetVisibleSize(InDefaultViewSize);
		InTextLayout.SetScaledScrollOffset(FVector2f::Zero());
		InTextLayout.SetWrappingWidth(0.f);
		InTextLayout.SetLineHeightPercentage(1.5f);
		InTextLayout.UpdateLayout(); // Clear the Dirty Layout flag
		Test.TestFalse(TEXT("Layout should not be dirty after UpdateLayout"), InTextLayout.IsLayoutDirty());
	}

	// Checks that every LineView sits in the correct vertical position relative to its LineModel:
	//   - The first view of each model has OffsetY equal to LineModel.EstimatedVerticalOffset.
	//   - Every later view inside the same model has OffsetY equal to the previous view's GetBottomOffset().
	//   - The LineModel referenced by each LineView no longer has its LineView dirty flag set.
	//   - LineView ModelIndex never decreases as you scan the array.
	// Unlike EnsureAllLineViewsAreGenerated, this helper allows gaps between model groups
	// (consecutive views belonging to non-adjacent models). That is the expected shape when
	// some models have not been generated yet. Models with no LineViews are skipped.
	inline void EnsureLineViewOffsetsMatch(FAutomationTestBase& Test, const FTextLayout& InTextLayout)
	{
		const TArray<FTextLayout::FLineModel>& LineModels = InTextLayout.GetLineModels();
		const TArray<FTextLayout::FLineView>& LineViews = InTextLayout.GetLineViews();

		for (int32 i = 0; i < LineViews.Num(); ++i)
		{
			const FTextLayout::FLineView& View = LineViews[i];
			if (!Test.TestTrue(
				FString::Printf(TEXT("LineView[%d] has invalid ModelIndex (%d)"), i, View.ModelIndex),
				LineModels.IsValidIndex(View.ModelIndex)))
			{
				return;
			}

			const FTextLayout::FLineModel& Model = LineModels[View.ModelIndex];
			Test.TestFalse(
				FString::Printf(TEXT("LineModel[%d] still has a LineView dirty flag even though the LineView is generated"), View.ModelIndex),
				!!(Model.DirtyFlags & FTextLayout::ELineModelDirtyState::LineView)
			);

			if (i > 0)
			{
				Test.TestTrue(
					FString::Printf(TEXT("LineView[%d] ModelIndex (%d) must be >= previous LineView's ModelIndex (%d)"),
						i, View.ModelIndex, LineViews[i - 1].ModelIndex),
					View.ModelIndex >= LineViews[i - 1].ModelIndex);
			}

			const bool bIsFirstViewOfModel = (i == 0 || LineViews[i - 1].ModelIndex != View.ModelIndex);
			if (bIsFirstViewOfModel)
			{
				// First view of a model: OffsetY should equal LineModel.EstimatedVerticalOffset.
				Test.TestEqual(
					FString::Printf(TEXT("LineView[%d] (first view of model %d) OffsetY should equal model EstimatedVerticalOffset"),
						i, View.ModelIndex),
					View.OffsetY, Model.EstimatedVerticalOffset);
			}
			else
			{
				// Later views in the same model: OffsetY should equal the previous view's GetBottomOffset().
				Test.TestEqual(
					FString::Printf(TEXT("LineView[%d] (model %d) OffsetY should equal previous view GetBottomOffset"),
						i, View.ModelIndex),
					View.OffsetY, LineViews[i - 1].GetBottomOffset());
			}
		}
	}

	inline void EnsureAllLineViewsAreGenerated(FAutomationTestBase& Test, const FTextLayout& InTextLayout)
	{
		using FLineModel = FTextLayout::FLineModel;
		using FLineView = FTextLayout::FLineView;

		const TArray<FLineModel>& LineModels = InTextLayout.GetLineModels();
		const TArray<FLineView>& LineViews = InTextLayout.GetLineViews();

		// Coverage: every LineModel must have at least one LineView. Combined with the
		// consecutive-ModelIndex constraint enforced inside the loop below, asserting
		// that the first view references LineModel[0] and the last view references the
		// final LineModel guarantees that every model in between has been generated.
		Test.TestEqual(
			TEXT("LineModels and LineViews must both be empty or both be non-empty"),
			LineModels.IsEmpty(), LineViews.IsEmpty());

		if (!LineModels.IsEmpty() && !LineViews.IsEmpty())
		{
			Test.TestEqual(
				TEXT("First LineView must reference LineModel[0]"),
				LineViews[0].ModelIndex, 0);

			Test.TestEqual(
				FString::Printf(TEXT("Last LineView must reference the last LineModel (index %d)"), LineModels.Num() - 1),
				LineViews.Last().ModelIndex, LineModels.Num() - 1);
		}

		int32 PreviousModelIndex = INDEX_NONE;
		float ExpectedModelHeight = 0.f;
		for (int LineViewIndex = 0; LineViewIndex < LineViews.Num(); ++LineViewIndex)
		{
			const FLineView& View = LineViews[LineViewIndex];
			if (!Test.TestTrue(
				FString::Printf(TEXT("LineView[%d] has invalid ModelIndex (%d). Num LineModels (%d)"), LineViewIndex, View.ModelIndex, LineModels.Num()),
				LineModels.IsValidIndex(View.ModelIndex)))
			{
				return;
			}
			const FLineModel& Model = LineModels[View.ModelIndex];

			const bool bIsFirstLineView = (LineViewIndex == 0);
			const bool bIsFirstLineModel = PreviousModelIndex == INDEX_NONE;
			const bool bIsLastLineView = (LineViewIndex == LineViews.Num()-1);
			const bool bIsPreviousModelDifferent = PreviousModelIndex != View.ModelIndex;
			const bool bIsNextModelDifferent = bIsLastLineView || (LineViews[LineViewIndex+1].ModelIndex != View.ModelIndex);

			if (!bIsFirstLineView)
			{
				const FLineView& PreviousView = LineViews[LineViewIndex-1];
				Test.TestEqual(
					FString::Printf(TEXT("LineView[%d] offset does not match bottom of previous LineView"), LineViewIndex),
					View.OffsetY, PreviousView.GetBottomOffset()
				);
				Test.TestTrue(
					FString::Printf(TEXT("LineView[%d] ModelIndex (%d) is unexpected. Preview LineView ModelIndex (%d)"), LineViewIndex, View.ModelIndex, PreviousView.ModelIndex),
					View.ModelIndex == PreviousView.ModelIndex + 1 || View.ModelIndex == PreviousView.ModelIndex
				);
			}

			if (bIsPreviousModelDifferent) // ensure the first LineView of each LineModel is positioned correctly
			{
				// LineView.OffsetY is content-space: it equals EstimatedVerticalOffset for the first view of each model.
				Test.TestEqual(
					FString::Printf(TEXT("LineModel[%d] estimated vertical offset not matching first LineView content-space offset"), View.ModelIndex),
					Model.EstimatedVerticalOffset, View.OffsetY
				);
				if (!bIsFirstLineModel)
				{
					const FLineModel& PreviousModel = LineModels[View.ModelIndex-1];
					Test.TestEqual(
						FString::Printf(TEXT("LineModel[%d] estimated vertical offset not matching previous LineModel bottom offset"), View.ModelIndex),
						Model.EstimatedVerticalOffset, PreviousModel.GetEstimatedBottomOffset()
					);
				}
				ExpectedModelHeight = 0.f;
			}
			ExpectedModelHeight += View.Size.Y;
			if (bIsNextModelDifferent) // ensure the total height of all LineViews for this LineModel matches the estimate
			{
				const float FullHeight = Model.GetEstimatedFullHeight();
				Test.TestEqual(
					FString::Printf(TEXT("LineModel[%d] estimated height not matching LineViews height"), View.ModelIndex),
					FullHeight, ExpectedModelHeight
				);
			}

			PreviousModelIndex = View.ModelIndex;
		}

		EnsureLineViewOffsetsMatch(Test, InTextLayout);

		Test.TestTrue(
			TEXT("ValidateLineLayout() failed on a layout that should be fully consistent"),
			InTextLayout.ValidateLineLayout());
	}

	/** Asserts LineModels.Num() == LineViews.Num(). Holds only in no-wrap greedy layouts. */
	inline bool EnsureNumberOfLinesMatch(FAutomationTestBase& Test, const FTextLayout& InTextLayout)
	{
		return Test.TestEqual(
			TEXT("Number of line models must equal number of line views"),
			InTextLayout.GetLineModels().Num(),
			InTextLayout.GetLineViews().Num());
	}

	/** Asserts the text content of LineModels[LineModelIndex] equals ExpectedText. */
	inline bool EnsureLineModelTextIs(FAutomationTestBase& Test, const FTextLayout& InTextLayout, int32 LineModelIndex, const FString& ExpectedText)
	{
		if (Test.TestTrue(
			FString::Printf(TEXT("Invalid ModelIndex [%d]:  Num LineModels: %d"), LineModelIndex, InTextLayout.GetLineModels().Num()),
			InTextLayout.GetLineModels().IsValidIndex(LineModelIndex)))
		{
			return Test.TestEqual(
				FString::Printf(TEXT("LineModel[%d] text does not match expected text"), LineModelIndex),
				InTextLayout.GetLineModels()[LineModelIndex].Text.Get(),
				ExpectedText);
		}
		return false;
	}
} // namespace UE::SlateCore::Tests::Private

#endif