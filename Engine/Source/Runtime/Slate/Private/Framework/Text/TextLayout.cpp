// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Framework/Text/TextLayout.h"
#include "Algo/Accumulate.h"
#include "Fonts/FontCache.h"
#include "HAL/IConsoleManager.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Text/TextHitPoint.h"
#include "Framework/Text/ILayoutBlock.h"
#include "Internationalization/BreakIterator.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "Internationalization/TextChar.h"
#include "Internationalization/TextTransformer.h"
#include "Framework/Text/ShapedTextCache.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TextLayout)

DECLARE_CYCLE_STAT(TEXT("Text Layout"), STAT_SlateTextLayout, STATGROUP_Slate);

static TAutoConsoleVariable<int32> CVarDefaultTextFlowDirection(
	TEXT("Slate.DefaultTextFlowDirection"),
	static_cast<int32>(ETextFlowDirection::Auto),
	TEXT("0: Auto (default), 1: LeftToRight, 2: RightToLeft."),
	ECVF_Default
	);

ETextFlowDirection GetDefaultTextFlowDirection()
{
	const int32 DefaultTextFlowDirectionAsInt = CVarDefaultTextFlowDirection.AsVariable()->GetInt();
	if (DefaultTextFlowDirectionAsInt >= static_cast<int32>(ETextFlowDirection::Auto) && DefaultTextFlowDirectionAsInt <= static_cast<int32>(ETextFlowDirection::RightToLeft))
	{
		return static_cast<ETextFlowDirection>(DefaultTextFlowDirectionAsInt);
	}
	return ETextFlowDirection::Auto;
}


FTextLayout::FLineViewIterator::FLineViewIterator(FTextLayout& InTextLayout, int32 InLineModelIndex, int32 InLineViewIndex, bool bGenerateFromStart, EFlags InOptions)
	: TextLayout(InTextLayout)
	, LineViewIndex(InLineViewIndex)
	, Options(InOptions)
{
	if (LineViewIndex != INDEX_NONE && InLineModelIndex != INDEX_NONE)
	{
		// If both a LineModelIndex and a LineViewIndex were provided, we expect them to exist and match
		if (!TextLayout.LineModels.IsEmpty())
		{
			check(TextLayout.LineViews.IsValidIndex(LineViewIndex));
			check(TextLayout.LineModels.IsValidIndex(InLineModelIndex));
			check(TextLayout.LineViews[LineViewIndex].ModelIndex == InLineModelIndex);
			check(!(TextLayout.LineModels[InLineModelIndex].DirtyFlags & ELineModelDirtyState::LineView));
		}
	}
	else if (TextLayout.LineModels.IsValidIndex(InLineModelIndex))
	{
		const bool bDeferVerticalLineShift = EnumHasAnyFlags(InOptions, EFlags::DeferVerticalLineShift);
		if (bDeferVerticalLineShift)
		{
			// Generate views without shifting following lines; the destructor will fix positions via FixLinesForwardFromIndex.
			const FInt32Range CreatedViewIndices = TextLayout.CreateLineViewForLineModel(InLineModelIndex, INDEX_NONE, false /* bShiftFollowingLines */);
			LineViewIndex = CreatedViewIndices.IsEmpty()
				? TextLayout.GetFirstLineViewIndexForLineModel(InLineModelIndex)
				: CreatedViewIndices.GetLowerBoundValue();
			if (!CreatedViewIndices.IsEmpty())
			{
				bNeedDeferredForwardAdjustment = true;
			}
		}
		else
		{
			// If we were only given a LineModelIndex, ensure the LineView is generated and get the matching LineViewIndex
			LineViewIndex = TextLayout.EnsureLineViewIsCreatedForLineModel(InLineModelIndex, INDEX_NONE);
		}
		check(TextLayout.LineViews.IsValidIndex(LineViewIndex));

		if (!bGenerateFromStart)
		{
			// If we were given a model index and we want to iterate backward, we need to start from the last LineView of this LineModel
			while (TextLayout.LineViews.IsValidIndex(LineViewIndex+1) && TextLayout.LineViews[LineViewIndex+1].ModelIndex == InLineModelIndex)
			{
				++LineViewIndex;
			}
		}
	}
	StartingLineViewIndex = TextLayout.LineViews.IsValidIndex(LineViewIndex) ? LineViewIndex : INDEX_NONE;
	BiggestLineViewIndex = StartingLineViewIndex;
	SmallestLineViewIndex = StartingLineViewIndex;
#if WITH_SLATE_DEBUGGING
	ensure(TextLayout.ValidateLineLayout(SmallestLineViewIndex, BiggestLineViewIndex));
#endif
}

FTextLayout::FLineViewIterator::~FLineViewIterator()
{
	if (!EnumHasAnyFlags(Options, EFlags::DeferVerticalLineShift))
	{
		return;
	}

	auto FixLinesBackwardFromIndex = [this](int32 FromLineViewIndex)
	{
		check(TextLayout.LineViews.IsValidIndex(FromLineViewIndex));
		const int32 StartModelIndex = TextLayout.LineViews[FromLineViewIndex].ModelIndex;

		// Pass 1: fix EstimatedVerticalOffset for all LineModels before the starting model.
		// Each model's EstimatedVerticalOffset is derived from the next model's EstimatedVerticalOffset
		// minus the current model's full height. This propagates correctly through gaps (ungenerated
		// models) since their estimated heights are used, keeping the invisible space reserved for them.
		// This must run before the view position pass so anchoring uses correct offsets.
		for (int32 ModelIndex = StartModelIndex - 1; ModelIndex >= 0; ModelIndex--)
		{
			TextLayout.LineModels[ModelIndex].EstimatedVerticalOffset =
				TextLayout.LineModels[ModelIndex + 1].EstimatedVerticalOffset - TextLayout.LineModels[ModelIndex].GetEstimatedFullHeight();
		}

		// Pass 2: fix OffsetY and block positions for all existing LineViews before Start.
		// At model boundaries, i is the last (highest OffsetY) view of its model in the array.
		// It anchors to the model's estimated bottom minus its own height, so its bottom aligns
		// exactly with the model's GetEstimatedBottomOffset(). This creates invisible gaps for any
		// ungenerated model between it and the next model's views.
		// Within a model, preceding views chain backward from the next view's top.
		for (int32 i = FromLineViewIndex - 1; i >= 0; i--)
		{
			const float OldOffsetY = TextLayout.LineViews[i].OffsetY;
			if (TextLayout.LineViews[i].ModelIndex != TextLayout.LineViews[i + 1].ModelIndex)
			{
				TextLayout.LineViews[i].OffsetY = TextLayout.LineModels[TextLayout.LineViews[i].ModelIndex].GetEstimatedBottomOffset() - TextLayout.LineViews[i].Size.Y;
			}
			else
			{
				TextLayout.LineViews[i].OffsetY = TextLayout.LineViews[i + 1].OffsetY - TextLayout.LineViews[i].Size.Y;
			}
			const float PositionDelta = TextLayout.LineViews[i].OffsetY - OldOffsetY;
			for (const TSharedRef<ILayoutBlock>& Block : TextLayout.LineViews[i].Blocks)
			{
				Block->SetLocation(Block->GetLocation() + FVector2f(0.0f, PositionDelta));
			}
		}
	};
	auto FixLinesForwardFromIndex = [this](int32 FromLineViewIndex)
	{
		check(TextLayout.LineViews.IsValidIndex(FromLineViewIndex));
		const int32 StartModelIndex = TextLayout.LineViews[FromLineViewIndex].ModelIndex;

		// Pass 1: fix EstimatedVerticalOffset for all LineModels after the starting model.
		// Each model's EstimatedVerticalOffset is derived from the previous model's actual bottom,
		// regardless of whether the model has views. This propagates correctly through gaps
		// (ungenerated models) since their estimated heights keep the invisible space reserved for them.
		// This must run before the view position pass so anchoring uses correct offsets.
		for (int32 ModelIndex = StartModelIndex + 1; ModelIndex < TextLayout.LineModels.Num(); ModelIndex++)
		{
			TextLayout.LineModels[ModelIndex].EstimatedVerticalOffset = TextLayout.LineModels[ModelIndex - 1].GetEstimatedBottomOffset();
		}

		// Pass 2: fix OffsetY and block positions for all existing LineViews from Start+1 onwards.
		// At model boundaries, the first view of each model anchors to its EstimatedVerticalOffset
		// (set in Pass 1), creating invisible gaps for any ungenerated model in between.
		// Within a model, subsequent views chain from the previous view's bottom.
		for (int32 i = FromLineViewIndex + 1; i < TextLayout.LineViews.Num(); i++)
		{
			const float OldOffsetY = TextLayout.LineViews[i].OffsetY;
			if (TextLayout.LineViews[i].ModelIndex != TextLayout.LineViews[i - 1].ModelIndex)
			{
				TextLayout.LineViews[i].OffsetY = TextLayout.LineModels[TextLayout.LineViews[i].ModelIndex].EstimatedVerticalOffset;
			}
			else
			{
				TextLayout.LineViews[i].OffsetY = TextLayout.LineViews[i - 1].GetBottomOffset();
			}
			const float PositionDelta = TextLayout.LineViews[i].OffsetY - OldOffsetY;
			for (const TSharedRef<ILayoutBlock>& Block : TextLayout.LineViews[i].Blocks)
			{
				Block->SetLocation(Block->GetLocation() + FVector2f(0.0f, PositionDelta));
			}
		}
	};

	// With PreserveStartingLinePosition, backward generation may have shifted the scroll offset to keep
	// the starting line on screen, so both preceding and following models need their positions fixed
	// from the anchor point (SmallestLineViewIndex). Without it, preceding content is not anchored and
	// only a forward pass from the smallest generated view is needed.
	if (EnumHasAnyFlags(Options, EFlags::PreserveStartingLinePosition))
	{
		if (bNeedDeferredBackwardAdjustment)
		{
			FixLinesBackwardFromIndex(SmallestLineViewIndex);
			FixLinesForwardFromIndex(SmallestLineViewIndex);
		}
		else if (bNeedDeferredForwardAdjustment)
		{
			FixLinesForwardFromIndex(BiggestLineViewIndex);
		}
	}
	else
	{
		if (bNeedDeferredBackwardAdjustment)
		{
			FixLinesForwardFromIndex(SmallestLineViewIndex);
		}
		else if (bNeedDeferredForwardAdjustment)
		{
			FixLinesForwardFromIndex(BiggestLineViewIndex);
		}
	}

	TextLayout.UpdateTextLayoutHeight();
#if WITH_SLATE_DEBUGGING
	ensure(TextLayout.ValidateLineLayout());
#endif
}

FTextLayout::FLineViewIterator& FTextLayout::FLineViewIterator::operator++()
{
	const int32 PreviousModelIndex = TextLayout.LineViews.IsValidIndex(LineViewIndex) ? TextLayout.LineViews[LineViewIndex].ModelIndex : INDEX_NONE;
	const int32 CurrentModelIndex = PreviousModelIndex + 1;
	++LineViewIndex;

	const bool bDeferVerticalLineShift = EnumHasAnyFlags(Options, EFlags::DeferVerticalLineShift);

	int32 LineViewInsertionIndex = TextLayout.LineViews.Num(); // Generate at the end by default
	if (TextLayout.LineViews.IsValidIndex(LineViewIndex))
	{
		const FLineView& LineView = TextLayout.LineViews[LineViewIndex];
		// Three cases where no generation is needed:
		//   PreviousModelIndex == INDEX_NONE  - we were already past the end
		//   ModelIndex == PreviousModelIndex  - this is a wrapped view of the same model
		//   ModelIndex == CurrentModelIndex   - the next model's view already exists
		if (PreviousModelIndex == INDEX_NONE || LineView.ModelIndex == PreviousModelIndex || LineView.ModelIndex == CurrentModelIndex)
		{
			if (bDeferVerticalLineShift)
			{
				// Even in deferred mode the current line must be placed at the correct position immediately
				const float OldOffsetY = TextLayout.LineViews[LineViewIndex].OffsetY;
				float NewOffsetY = OldOffsetY;
				if (LineView.ModelIndex == CurrentModelIndex && TextLayout.LineModels.IsValidIndex(PreviousModelIndex))
				{
					// First view of the next model: anchor it to the model's EstimatedVerticalOffset.
					TextLayout.LineModels[CurrentModelIndex].EstimatedVerticalOffset = TextLayout.LineModels[PreviousModelIndex].GetEstimatedBottomOffset();
					NewOffsetY = TextLayout.LineModels[CurrentModelIndex].EstimatedVerticalOffset;
				}
				else if (TextLayout.LineViews.IsValidIndex(LineViewIndex - 1))
				{
					// Within the same model: chain from the previous view's bottom.
					NewOffsetY = TextLayout.LineViews[LineViewIndex - 1].GetBottomOffset();
				}
				TextLayout.LineViews[LineViewIndex].OffsetY = NewOffsetY;
				const float Delta = NewOffsetY - OldOffsetY;
				for (const TSharedRef<ILayoutBlock>& Block : TextLayout.LineViews[LineViewIndex].Blocks)
				{
					Block->SetLocation(Block->GetLocation() + FVector2f(0.0f, Delta));
				}
			}
			BiggestLineViewIndex = FMath::Max(BiggestLineViewIndex, LineViewIndex);
#if WITH_SLATE_DEBUGGING
			if (!bDeferVerticalLineShift)
			{
				ensure(TextLayout.ValidateLineLayout(SmallestLineViewIndex, BiggestLineViewIndex));
			}
#endif
			// if the Line View is for the same model or the previous model, nothing to do
			return *this;
		}
		// The next LineModel exists but has no views; generate them now
		LineViewInsertionIndex = LineViewIndex;
	}
	if (!TextLayout.LineModels.IsValidIndex(CurrentModelIndex)) // CurrentModelIndex is past the last model, nothing to generate
	{
		return *this;
	}

	// This LineModel has no views yet; generate them
	check(TextLayout.LineModels[CurrentModelIndex].DirtyFlags & ELineModelDirtyState::LineView);

	if (bDeferVerticalLineShift)
	{
		// Pre-set this model's vertical offset from the previous model's actual bottom
		if (TextLayout.LineModels.IsValidIndex(PreviousModelIndex))
		{
			TextLayout.LineModels[CurrentModelIndex].EstimatedVerticalOffset = TextLayout.LineModels[PreviousModelIndex].GetEstimatedBottomOffset();
		}
		bNeedDeferredForwardAdjustment = true; // Destructor will call FixLinesForwardFromIndex to propagate offsets
	}
	const FInt32Range CreatedViewIndices = TextLayout.CreateLineViewForLineModel(CurrentModelIndex, LineViewInsertionIndex, !bDeferVerticalLineShift /*bShiftFollowingLines*/);
	check(!CreatedViewIndices.IsEmpty());
	LineViewIndex = CreatedViewIndices.GetLowerBoundValue();
	BiggestLineViewIndex = CreatedViewIndices.GetUpperBoundValue();

#if WITH_SLATE_DEBUGGING
	if (!bDeferVerticalLineShift)
	{
		ensure(TextLayout.ValidateLineLayout(SmallestLineViewIndex, BiggestLineViewIndex));
	}
	else
	{
		// In deferred mode the preceding models' EstimatedVerticalOffsets are not yet adjusted.
		// The destructor will fix them via FixLinesForwardFromIndex; only validate the newly created views.
		ensure(TextLayout.ValidateLineLayout(CreatedViewIndices.GetLowerBoundValue(), CreatedViewIndices.GetUpperBoundValue()));
	}
#endif
	return *this;
}

FTextLayout::FLineViewIterator& FTextLayout::FLineViewIterator::operator--()
{
	const int32 PreviousModelIndex = TextLayout.LineViews.IsValidIndex(LineViewIndex) ? TextLayout.LineViews[LineViewIndex].ModelIndex : INDEX_NONE;
	const int32 CurrentModelIndex = PreviousModelIndex - 1;
	--LineViewIndex;

	const bool bDeferVerticalLineShift = EnumHasAnyFlags(Options, EFlags::DeferVerticalLineShift);

	int32 LineViewInsertionIndex = 0; // Generate at the start by default
	if (TextLayout.LineViews.IsValidIndex(LineViewIndex))
	{
		const FLineView& LineView = TextLayout.LineViews[LineViewIndex];
		// Three cases where no generation is needed:
		//   PreviousModelIndex == INDEX_NONE  - we were already before the start
		//   ModelIndex == PreviousModelIndex  - this is a wrapped view of the same model
		//   ModelIndex == CurrentModelIndex   - the previous model's view already exists
		if (PreviousModelIndex == INDEX_NONE || LineView.ModelIndex == PreviousModelIndex || LineView.ModelIndex == CurrentModelIndex)
		{
			if (bDeferVerticalLineShift && EnumHasAnyFlags(Options, EFlags::PreserveStartingLinePosition))
			{
				// Even in deferred mode the current line must be placed at the correct position immediately
				const float OldOffsetY = TextLayout.LineViews[LineViewIndex].OffsetY;
				float NewOffsetY = OldOffsetY;
				if (LineView.ModelIndex == CurrentModelIndex && TextLayout.LineModels.IsValidIndex(PreviousModelIndex))
				{
					// Last view of the previous model: anchor its bottom to the model's estimated bottom.
					TextLayout.LineModels[CurrentModelIndex].EstimatedVerticalOffset = TextLayout.LineModels[PreviousModelIndex].EstimatedVerticalOffset - TextLayout.LineModels[CurrentModelIndex].GetEstimatedFullHeight();
					NewOffsetY = TextLayout.LineModels[CurrentModelIndex].GetEstimatedBottomOffset() - TextLayout.LineViews[LineViewIndex].Size.Y;
				}
				else if (TextLayout.LineViews.IsValidIndex(LineViewIndex + 1))
				{
					// Within the same model: chain backward from the next view's top.
					NewOffsetY = TextLayout.LineViews[LineViewIndex + 1].OffsetY - TextLayout.LineViews[LineViewIndex].Size.Y;
				}
				TextLayout.LineViews[LineViewIndex].OffsetY = NewOffsetY;
				const float Delta = NewOffsetY - OldOffsetY;
				for (const TSharedRef<ILayoutBlock>& Block : TextLayout.LineViews[LineViewIndex].Blocks)
				{
					Block->SetLocation(Block->GetLocation() + FVector2f(0.0f, Delta));
				}
			}
			SmallestLineViewIndex = FMath::Min(SmallestLineViewIndex, LineViewIndex);
			// In deferred mode the preceding models' EstimatedVerticalOffsets are not yet adjusted, so skip
			// full-range validation. The destructor will fix them via FixLinesBackwardFromIndex.
#if WITH_SLATE_DEBUGGING
			if (!bDeferVerticalLineShift)
			{
				ensure(TextLayout.ValidateLineLayout(SmallestLineViewIndex, BiggestLineViewIndex));
			}
#endif
			// if the Line View is for the same model or the previous model, nothing to do
			return *this;
		}
		// The previous LineModel exists but has no views; generate them now
		LineViewInsertionIndex = LineViewIndex + 1;
	}
	if (!TextLayout.LineModels.IsValidIndex(CurrentModelIndex)) // CurrentModelIndex is before the first model, nothing to generate
	{
		return *this;
	}

	// We are pointing to a LineModel that does not have its LineViews generated, so generate them
	FLineModel& LineModel = TextLayout.LineModels[CurrentModelIndex];
	check(LineModel.DirtyFlags & ELineModelDirtyState::LineView);

	// In deferred mode, set the correct backward-direction EstimatedVerticalOffset before generation so that
	// CreateLineViewForLineModel places views at the right position. The backward formula places
	// CurrentModel just above PreviousModel.
	if (bDeferVerticalLineShift && TextLayout.LineModels.IsValidIndex(PreviousModelIndex))
	{
		TextLayout.LineModels[CurrentModelIndex].EstimatedVerticalOffset =
			TextLayout.LineModels[PreviousModelIndex].EstimatedVerticalOffset - TextLayout.LineModels[CurrentModelIndex].GetEstimatedFullHeight();
	}

	const float PreviousBottomOffset = LineModel.GetEstimatedBottomOffset();

	const FInt32Range CreatedViewIndices = TextLayout.CreateLineViewForLineModel(CurrentModelIndex, LineViewInsertionIndex, !bDeferVerticalLineShift /*bShiftFollowingLines*/);
	check(!CreatedViewIndices.IsEmpty());
	LineViewIndex = CreatedViewIndices.GetUpperBoundValue();
	// We know it was created before the starting index, otherwise the forward iterator would have created it.
	// Shift all tracking indices by the number of newly inserted views. Size() returns End - Start for an
	// inclusive range (one less than the actual element count), so +1 gives the true inserted view count.
	StartingLineViewIndex += CreatedViewIndices.Size<int32>() + 1;
	BiggestLineViewIndex += CreatedViewIndices.Size<int32>() + 1;
	SmallestLineViewIndex = LineViewIndex;

	if (bDeferVerticalLineShift)
	{
		bNeedDeferredBackwardAdjustment = true; // Destructor will call FixLinesBackwardFromIndex to propagate offsets

		// Ensure LineViews and blocks are properly located
		for (int32 i = CreatedViewIndices.GetLowerBoundValue() + 1; i <= CreatedViewIndices.GetUpperBoundValue(); ++i)
		{
			const float OldOffsetY = TextLayout.LineViews[i].OffsetY;
			TextLayout.LineViews[i].OffsetY = TextLayout.LineViews[i - 1].GetBottomOffset();
			const float Delta = TextLayout.LineViews[i].OffsetY - OldOffsetY;
			for (const TSharedRef<ILayoutBlock>& Block : TextLayout.LineViews[i].Blocks)
			{
				Block->SetLocation(Block->GetLocation() + FVector2f(0.0f, Delta));
			}
		}
	}

	// Counter-shift all lines if the generated height differs from the estimate, to keep the screen position stable.
	if (EnumHasAnyFlags(Options, EFlags::PreserveStartingLinePosition))
	{
		const float NewBottomOffset = LineModel.GetEstimatedBottomOffset();
		if (!FMath::IsNearlyEqual(NewBottomOffset, PreviousBottomOffset))
		{
			// Adjust the scroll offset to compensate, so the visible content appears to stay in the same screen position.
			const float Offset = -(NewBottomOffset - PreviousBottomOffset);
			TextLayout.ScrollOffset.Y -= Offset;
		}
	}

#if WITH_SLATE_DEBUGGING
	if (!bDeferVerticalLineShift)
	{
		ensure(TextLayout.ValidateLineLayout(SmallestLineViewIndex, BiggestLineViewIndex));
	}
	else
	{
		// In deferred mode the following model's EstimatedVerticalOffset is not yet adjusted.
		// The destructor will fix it via FixLinesForwardFromIndex; only validate the newly created views.
		ensure(TextLayout.ValidateLineLayout(CreatedViewIndices.GetLowerBoundValue(), CreatedViewIndices.GetUpperBoundValue()));
	}
#endif
	return *this;
}


FTextLayout::FBreakCandidate FTextLayout::CreateBreakCandidate( int32& OutRunIndex, FLineModel& Line, int32 PreviousBreak, int32 CurrentBreak )
{
	const FRunTextContext RunTextContext(TextShapingMethod, Line.TextBaseDirection, Line.ShapedTextCache, &LoadingFontFaces);

	bool SuccessfullyMeasuredSlice = false;
	int16 MaxAboveBaseline = 0;
	int16 MaxBelowBaseline = 0;
	FVector2D BreakSize( ForceInitToZero );
	FVector2D BreakSizeWithoutTrailingWhitespace( ForceInitToZero );
	float FirstTrailingWhitespaceCharWidth = 0.0f;
	int32 WhitespaceStopIndex = CurrentBreak;
	int8 Kerning = 0;

	if ( Line.Runs.IsValidIndex( OutRunIndex ) )
	{
		FRunModel& Run = Line.Runs[ OutRunIndex ];
		const FTextRange Range = Run.GetTextRange();
		int32 BeginIndex = FMath::Max( PreviousBreak, Range.BeginIndex );

		if ( BeginIndex > 0 )
		{
			Kerning = Run.GetKerning( BeginIndex, Scale, RunTextContext );
		}
	}

	// We need to consider the Runs when detecting and measuring the text lengths of Lines because
	// the font style used makes a difference.
	const int32 FirstRunIndexChecked = OutRunIndex;
	for (; OutRunIndex < Line.Runs.Num(); OutRunIndex++)
	{
		FRunModel& Run = Line.Runs[ OutRunIndex ];
		const FTextRange Range = Run.GetTextRange();

		FVector2D SliceSize;
		FVector2D SliceSizeWithoutTrailingWhitespace;
		int32 StopIndex = PreviousBreak;

		WhitespaceStopIndex = StopIndex = FMath::Min( Range.EndIndex, CurrentBreak );
		int32 BeginIndex = FMath::Max( PreviousBreak, Range.BeginIndex );

		while( WhitespaceStopIndex > BeginIndex && FTextChar::IsWhitespace( (*Line.Text)[ WhitespaceStopIndex - 1 ] ) )
		{
			--WhitespaceStopIndex;
		}

		if ( BeginIndex == StopIndex )
		{
			// This slice is empty, no need to adjust anything
			SliceSize = SliceSizeWithoutTrailingWhitespace = FVector2D::ZeroVector;
		}
		else if ( BeginIndex == WhitespaceStopIndex )
		{
			// This slice contains only whitespace, no need to adjust SliceSizeWithoutTrailingWhitespace
			SliceSize = Run.Measure( BeginIndex, StopIndex, Scale, RunTextContext );
			SliceSizeWithoutTrailingWhitespace = FVector2D::ZeroVector;
		}
		else if ( WhitespaceStopIndex != StopIndex )
		{
			// This slice contains trailing whitespace, measure the text size, then add on the whitespace size
			SliceSize = SliceSizeWithoutTrailingWhitespace = Run.Measure( BeginIndex, WhitespaceStopIndex, Scale, RunTextContext );
			const float WhitespaceWidth = Run.Measure( WhitespaceStopIndex, StopIndex, Scale, RunTextContext ).X;
			SliceSize.X += WhitespaceWidth;

			// We also need to measure the width of the first piece of trailing whitespace
			if ( WhitespaceStopIndex + 1 == StopIndex )
			{
				// Only have one piece of whitespace
				FirstTrailingWhitespaceCharWidth = WhitespaceWidth;
			}
			else
			{
				// Deliberately use the run version of Measure as we don't want the run model to cache this measurement since it may be out of order and break the binary search
				FirstTrailingWhitespaceCharWidth = Run.GetRun()->Measure( WhitespaceStopIndex, WhitespaceStopIndex + 1, Scale, RunTextContext ).X;
			}
		}
		else
		{
			// This slice contains no whitespace, both sizes are the same and can use the same measurement
			SliceSize = SliceSizeWithoutTrailingWhitespace = Run.Measure( BeginIndex, StopIndex, Scale, RunTextContext );
		}

		BreakSize.X += SliceSize.X; // We accumulate the slice widths
		BreakSizeWithoutTrailingWhitespace.X += SliceSizeWithoutTrailingWhitespace.X; // We accumulate the slice widths

		// Get the baseline and flip it's sign; Baselines are generally negative
		const int16 Baseline = -(Run.GetBaseLine( Scale ));

		// For the height of the slice we need to take into account the largest value below and above the baseline and add those together
		MaxAboveBaseline = FMath::Max( MaxAboveBaseline, (int16)( Run.GetMaxHeight( Scale ) - Baseline ) );
		MaxBelowBaseline = FMath::Max( MaxBelowBaseline, Baseline );

		if ( StopIndex == CurrentBreak )
		{
			SuccessfullyMeasuredSlice = true;

			if ( OutRunIndex < Line.Runs.Num() && StopIndex == Line.Runs[ OutRunIndex ].GetTextRange().EndIndex )
			{
				++OutRunIndex;
			}
			break;
		}
	}
	
#if DO_CHECK
	if (!SuccessfullyMeasuredSlice)
	{
		FString AnonymizedText;
		AnonymizedText.Reserve(Line.Text->Len());
		for (const TCHAR Char : *Line.Text)
		{
			if (Char == TCHAR('\\'))
			{
				AnonymizedText += TEXT("\\\\");
			}
			else if (FChar::IsWhitespace(Char) || FChar::IsPunct(Char))
			{
				AnonymizedText += Char;
			}
			else if (FChar::IsDigit(Char))
			{
				AnonymizedText += TEXT("0");
			}
			else if (FChar::IsLower(Char))
			{
				AnonymizedText += TEXT("a");
			}
			else
			{
				AnonymizedText += TEXT("A");
			}
		}

		FString RunDebugData;
		for (int32 RunIndex = 0; RunIndex < Line.Runs.Num(); ++RunIndex)
		{
			const FRunModel& Run = Line.Runs[RunIndex];
			const FTextRange RunRange = Run.GetTextRange();
			RunDebugData.Append(FString::Printf(TEXT("\t\t[%d] - Range: {%d, %d}\n"), RunIndex, RunRange.BeginIndex, RunRange.EndIndex));
		}

		checkf(SuccessfullyMeasuredSlice, TEXT("Failed to measure a slice of text!\n\tDebug Source: %s\n\tAnonymized Text: %s\n\tStart Index: %d\n\tEnd Index: %d\n\tStart Run Index: %d\n\tLine Runs:\n%s"), *DebugSourceInfo.Get(FString()), *AnonymizedText, PreviousBreak, CurrentBreak, FirstRunIndexChecked, *RunDebugData);
	}
#endif // DO_CHECK

	BreakSize.Y = BreakSizeWithoutTrailingWhitespace.Y = MaxAboveBaseline + MaxBelowBaseline;

	FBreakCandidate BreakCandidate;
	BreakCandidate.ActualSize = BreakSize;
	BreakCandidate.TrimmedWidth = BreakSizeWithoutTrailingWhitespace.X;
	BreakCandidate.ActualRange = FTextRange( PreviousBreak, CurrentBreak );
	BreakCandidate.TrimmedRange = FTextRange( PreviousBreak, WhitespaceStopIndex );
	BreakCandidate.FirstTrailingWhitespaceCharWidth = FirstTrailingWhitespaceCharWidth;
	BreakCandidate.MaxAboveBaseline = MaxAboveBaseline;
	BreakCandidate.MaxBelowBaseline = MaxBelowBaseline;
	BreakCandidate.Kerning = Kerning;

#if TEXT_LAYOUT_DEBUG
	BreakCandidate.DebugSlice = FString( BreakCandidate.Range.EndIndex - BreakCandidate.Range.BeginIndex, (**Line.Text) + BreakCandidate.Range.BeginIndex );
#endif

	return BreakCandidate;
}

void FTextLayout::CreateLineViewBlocks( int32 LineModelIndex, int32 LineViewInsertionIndex, const int32 StopIndex, const float WrappedLineWidth, const TOptional<float>& JustificationWidth, int32& OutRunIndex, int32& OutRendererIndex, int32& OutPreviousBlockEnd, TArray< TSharedRef< ILayoutBlock > >& OutSoftLine )
{
	FLineModel& LineModel = LineModels[ LineModelIndex ];

	const FRunTextContext RunTextContext(TextShapingMethod, LineModel.TextBaseDirection, LineModel.ShapedTextCache, &LoadingFontFaces);

	int16 MaxAboveBaseline = 0;
	int16 MaxBelowBaseline = 0;

	int32 CurrentLineBegin = OutPreviousBlockEnd;
	if (OutRunIndex < LineModel.Runs.Num())
	{
		CurrentLineBegin = FMath::Max(CurrentLineBegin, LineModel.Runs[OutRunIndex].GetTextRange().BeginIndex);
	}

	int32 CurrentLineEnd = StopIndex;
	if (CurrentLineEnd == INDEX_NONE)
	{
		CurrentLineEnd = (LineModel.Runs.Num() > 0) ? LineModel.Runs.Last().GetTextRange().EndIndex : 0;
	}
	
	// KerningOnly shaping implies LTR only text, so we can skip the bidirectional detection and splitting
	TextBiDi::ETextDirection LineTextDirection = TextBiDi::ETextDirection::LeftToRight;
	TArray<TextBiDi::FTextDirectionInfo> TextDirectionInfos;
	if (TextShapingMethod != ETextShapingMethod::KerningOnly)
	{
		// The bidirectional text detection tells us the correct order for the blocks of text with regard to the base direction of the current line
		LineTextDirection = TextBiDiDetection->ComputeTextDirection(**LineModel.Text, CurrentLineBegin, CurrentLineEnd - CurrentLineBegin, LineModel.TextBaseDirection, TextDirectionInfos);
	}

	// Ensure there is at least one directional block. This can happen when using KerningOnly shaping (since we skip the bidirectional detection), or for empty strings that are run through the bidirectional detection.
	if (TextDirectionInfos.Num() == 0)
	{
		TextBiDi::FTextDirectionInfo TextDirectionInfo;
		TextDirectionInfo.StartIndex = CurrentLineBegin;
		TextDirectionInfo.Length = CurrentLineEnd - CurrentLineBegin;
		TextDirectionInfo.TextDirection = TextBiDi::ETextDirection::LeftToRight;
		TextDirectionInfos.Add(MoveTemp(TextDirectionInfo));
	}

	// We always add the runs to the line in ascending index order, so re-order a copy of the text direction data so that we can iterate it forwards by ascending index
	// We'll re-sort the line into the correct visual order once we've finished generating the blocks
	int32 CurrentSortedTextDirectionInfoIndex = 0;
	TArray<TextBiDi::FTextDirectionInfo> SortedTextDirectionInfos = TextDirectionInfos;
	SortedTextDirectionInfos.Sort([](const TextBiDi::FTextDirectionInfo& InFirst, const TextBiDi::FTextDirectionInfo& InSecond) -> bool
	{
		return InFirst.StartIndex < InSecond.StartIndex;
	});

	FTextRange SoftLineRange = FTextRange(MAX_int32, MIN_int32);
	for (; OutRunIndex < LineModel.Runs.Num(); )
	{
		const FRunModel& Run = LineModel.Runs[ OutRunIndex ];
		const FTextRange RunRange = Run.GetTextRange();

		int32 BlockBeginIndex = FMath::Max( OutPreviousBlockEnd, RunRange.BeginIndex );
		int32 BlockStopIndex = RunRange.EndIndex;

		// Blocks can only contain text with the same reading direction
		TextBiDi::ETextDirection BlockTextDirection = TextBiDi::ETextDirection::LeftToRight;
		int32 CurrentTextDirectionStopIndex = 0;
		if (CurrentSortedTextDirectionInfoIndex < SortedTextDirectionInfos.Num())
		{
			const TextBiDi::FTextDirectionInfo& CurrentTextDirectionInfo = SortedTextDirectionInfos[CurrentSortedTextDirectionInfoIndex];
			CurrentTextDirectionStopIndex = CurrentTextDirectionInfo.StartIndex + CurrentTextDirectionInfo.Length;

			checkf(BlockBeginIndex >= CurrentTextDirectionInfo.StartIndex, TEXT("Debug Source: %s"), *DebugSourceInfo.Get(FString()));

			BlockStopIndex = FMath::Min(BlockStopIndex, CurrentTextDirectionStopIndex);
			BlockTextDirection = CurrentTextDirectionInfo.TextDirection;
		}

		TSharedPtr< IRunRenderer > BlockRenderer = nullptr;

		if ( OutRendererIndex != INDEX_NONE )
		{
			// Grab the currently active renderer
			const FTextRunRenderer& Renderer = LineModel.RunRenderers[OutRendererIndex];

			// Check to see if the last block was rendered with the same renderer
			if ( OutPreviousBlockEnd >= Renderer.Range.BeginIndex )
			{
				//If the renderer ends before our directional run...
				if ( Renderer.Range.EndIndex <= BlockStopIndex )
				{
					// Adjust the stopping point of the block to be the end of the renderer range,
					// since highlights need their own block segments
					BlockStopIndex = Renderer.Range.EndIndex;
					BlockRenderer = Renderer.Renderer;
				}
				else
				{
					// This whole run is encompassed by the renderer
					BlockRenderer = Renderer.Renderer;
				}
			}
			else
			{
				// Does the renderer range begin before our directional run ends?
				if ( Renderer.Range.BeginIndex <= BlockStopIndex )
				{
					// then adjust the current block stopping point to just before the renderer range begins,
					// since renderers need their own block segments
					BlockStopIndex = Renderer.Range.BeginIndex;
					BlockRenderer = nullptr;
				}
			}
		}

		if (StopIndex != INDEX_NONE)
		{
			BlockStopIndex = FMath::Min(StopIndex, BlockStopIndex);
		}

		// Have we reached the end of this bidirectional block?
		if (BlockStopIndex == CurrentTextDirectionStopIndex)
		{
			++CurrentSortedTextDirectionInfoIndex;
		}

		const bool IsLastBlock = BlockStopIndex == StopIndex;

		checkf(BlockBeginIndex <= BlockStopIndex, TEXT("Debug Source: %s"), *DebugSourceInfo.Get(FString()));

		// Add the new block
		{
			FBlockDefinition BlockDefine;
			BlockDefine.ActualRange = FTextRange(BlockBeginIndex, BlockStopIndex);
			BlockDefine.Renderer = BlockRenderer;

			OutSoftLine.Add( Run.CreateBlock( BlockDefine, Scale, FLayoutBlockTextContext(RunTextContext, BlockTextDirection) ) );
			OutPreviousBlockEnd = BlockStopIndex;

			// Update the soft line bounds based on this new block (needed within this loop due to bi-directional text, as the extents of the line array are not always the start and end of the range)
			const FTextRange& BlockRange = OutSoftLine.Last()->GetTextRange();
			SoftLineRange.BeginIndex = FMath::Min(SoftLineRange.BeginIndex, BlockRange.BeginIndex);
			SoftLineRange.EndIndex   = FMath::Max(SoftLineRange.EndIndex, BlockRange.EndIndex);
		}

		// Get the baseline and flip it's sign; Baselines are generally negative
		const int16 Baseline = -(Run.GetBaseLine( Scale ));

		// For the height of the slice we need to take into account the largest value below and above the baseline and add those together
		MaxAboveBaseline = FMath::Max( MaxAboveBaseline, (int16)( Run.GetMaxHeight( Scale ) - Baseline ) );
		MaxBelowBaseline = FMath::Max( MaxBelowBaseline, Baseline );

		if ( BlockStopIndex == RunRange.EndIndex )
		{
			++OutRunIndex;
		}

		if ( OutRendererIndex != INDEX_NONE && BlockStopIndex == LineModel.RunRenderers[ OutRendererIndex ].Range.EndIndex )
		{
			++OutRendererIndex;

			if ( OutRendererIndex >= LineModel.RunRenderers.Num() )
			{
				OutRendererIndex = INDEX_NONE;
			}
		}

		if ( IsLastBlock )
		{
			break;
		}
	}

	FVector2f LineSize( ForceInitToZero );
	float UnscaleLineHeight = 0.f;

	if ( OutSoftLine.Num() > 0 )
	{
		// Re-order the blocks based on their visual direction
		if (OutSoftLine.Num() > 1 && LineTextDirection != TextBiDi::ETextDirection::LeftToRight)
		{
			TArray<TSharedRef<ILayoutBlock>> VisualSoftLine;
			VisualSoftLine.Reserve(OutSoftLine.Num());

			TArray<TSharedRef<ILayoutBlock>> CurrentVisualSoftLine;
			for (const TextBiDi::FTextDirectionInfo& VisualTextDirectionInfo : TextDirectionInfos)
			{
				const int32 VisualTextEndIndex = VisualTextDirectionInfo.StartIndex + VisualTextDirectionInfo.Length;

				for (int32 CurrentBlockStartIndex = VisualTextDirectionInfo.StartIndex; CurrentBlockStartIndex < VisualTextEndIndex; )
				{
					const TSharedRef<ILayoutBlock>* FoundLineBlock = OutSoftLine.FindByPredicate([&](const TSharedRef<ILayoutBlock>& InLineBlock) -> bool
					{
						return !InLineBlock->GetTextRange().IsEmpty() && InLineBlock->GetTextRange().BeginIndex == CurrentBlockStartIndex;
					});

					checkf(FoundLineBlock, TEXT("Debug Source: %s"), *DebugSourceInfo.Get(FString()));

					const TSharedRef<ILayoutBlock>& FoundLineBlockRef = *FoundLineBlock;
					if (VisualTextDirectionInfo.TextDirection == TextBiDi::ETextDirection::LeftToRight)
					{
						CurrentVisualSoftLine.Add(FoundLineBlockRef);
					}
					else
					{
						CurrentVisualSoftLine.Insert(FoundLineBlockRef, 0);
					}
					CurrentBlockStartIndex = FoundLineBlockRef->GetTextRange().EndIndex;
				}

				VisualSoftLine.Append(MoveTemp(CurrentVisualSoftLine));
				CurrentVisualSoftLine.Reset();
			}

			OutSoftLine = MoveTemp(VisualSoftLine);
		}

		float MaxLineWidth = 0.f;
		float PrevBlockOutlineWidth = 0.f;
		float CurrentHorizontalPos = 0.0f;
		for (int32 Index = 0; Index < OutSoftLine.Num(); Index++)
		{
			const TSharedRef< ILayoutBlock > Block = OutSoftLine[ Index ];
			const TSharedRef< IRun > Run = Block->GetRun();

			const FTextRange BlockTextRange = Block->GetTextRange();

			const int16 BlockBaseline = Run->GetBaseLine(Scale);
			const int16 VerticalOffset = MaxAboveBaseline - Block->GetBlockSize().Y - BlockBaseline;
			const int8 BlockKerning = Run->GetKerning(BlockTextRange.BeginIndex, Scale, RunTextContext);

			const FVector2d BlockShadowSize = Run->GetShadowSize(BlockTextRange.BeginIndex, BlockTextRange.EndIndex, Scale);
			const FVector2d BlockOutlineSize = Run->GetOutlineSize(BlockTextRange.BeginIndex, BlockTextRange.EndIndex, Scale);
		
			if (Index > 0)
			{
				// Scooch adjacent blocks with different outline sizes as needed to keep the actual glyph spacing correct 
				const float PrevBlockOutlineAdjustment = (PrevBlockOutlineWidth - BlockOutlineSize.X) * 0.5f;
				CurrentHorizontalPos += PrevBlockOutlineAdjustment;
			}
			Block->SetLocation( FVector2f( CurrentHorizontalPos + BlockKerning, LineModels[ LineModelIndex ].EstimatedVerticalOffset + VerticalOffset ) );

			// Track what the final width would be as each block is added, on the off-chance that one has
			// such a dramatic outline or shadow that it extends beyond the extent of the final block
			MaxLineWidth = FMath::Max(MaxLineWidth, CurrentHorizontalPos + Block->GetBlockSize().X);
			CurrentHorizontalPos += Block->GetBlockSize().X - BlockShadowSize.X - BlockOutlineSize.X;

			PrevBlockOutlineWidth = BlockOutlineSize.X;
		}

		UnscaleLineHeight = MaxAboveBaseline + MaxBelowBaseline;

		LineSize.X = MaxLineWidth;
		LineSize.Y = UnscaleLineHeight * LineHeightPercentage;

		FTextLayout::FLineView LineView;
		LineView.OffsetY = LineModels[LineModelIndex].EstimatedVerticalOffset;
		LineView.Size = LineSize;
		LineView.TextHeight = UnscaleLineHeight;
		LineView.JustificationWidth = JustificationWidth.Get(LineView.Size.X);
		LineView.Range = SoftLineRange;
		LineView.TextBaseDirection = LineModel.TextBaseDirection;
		LineView.ModelIndex = LineModelIndex;
		LineView.Blocks.Append( OutSoftLine );

		// Justification is applied as a DisplayOffset at render time (in SlateTextLayout::OnPaint / ArrangeChildren)

		LineViews.Insert(MoveTemp(LineView), LineViewInsertionIndex);
	}

	const float MarginWidth = Margin.GetTotalSpaceAlong<Orient_Horizontal>() * Scale;
	const float NewDrawWidth = LineSize.X + MarginWidth; // DrawWidth is the size of the longest line + the Margin
	TextLayoutSize.DrawWidth = FMath::Max(TextLayoutSize.DrawWidth, NewDrawWidth);
	TextLayoutSize.WrappedWidth = FMath::Max( TextLayoutSize.WrappedWidth, MarginWidth + (StopIndex == INDEX_NONE ? LineSize.X : WrappedLineWidth) ); // WrappedWidth is the size of the longest line + the Margin + any trailing whitespace width
}

float FTextLayout::GetLineViewHorizontalDisplayOffset(const FLineView& LineView) const
{
	if (LineView.Blocks.IsEmpty())
	{
		return 0.0f;
	}

	const float LayoutWidthNoMargin = FMath::Max(TextLayoutSize.DrawWidth, ViewSize.X * Scale) - (Margin.GetTotalSpaceAlong<Orient_Horizontal>() * Scale);

	const ETextJustify::Type VisualJustification = CalculateLineViewVisualJustification(LineView);

	// The JustificationWidth of a line omits any trailing whitespace that might have been left over from soft-wrapping the text
	// We only want to use this (rather than the full line width) when the justification is at odds with the text flow direction at the edge being justified
	// That is, when right-justifying LTR text we will use the JustificationWidth as the trailing whitespace is visually on the right, but when
	// right-justifying RTL text we will use the full line width as the trailing whitespace is visually on the left
	float LineJustificationWidth = LineView.JustificationWidth;
	if ((VisualJustification == ETextJustify::Right && LineView.Blocks.Last()->GetTextContext().TextDirection == TextBiDi::ETextDirection::RightToLeft) ||
		(VisualJustification == ETextJustify::Left && LineView.Blocks[0]->GetTextContext().TextDirection == TextBiDi::ETextDirection::LeftToRight))
	{
		LineJustificationWidth = LineView.Size.X;
	}

	float OffsetAdjustment = 0.f;
	switch (VisualJustification)
	{
	case ETextJustify::Left:
	case ETextJustify::InvariantLeft:
		{
			const float ExtraSpace = LineView.Size.X - LineJustificationWidth;
			OffsetAdjustment = -ExtraSpace;
		}
		break;

	case ETextJustify::Center:
		{
			const float ExtraSpace = LayoutWidthNoMargin - LineJustificationWidth;
			OffsetAdjustment = ExtraSpace * 0.5f;
		}
		break;

	case ETextJustify::Right:
	case ETextJustify::InvariantRight:
		{
			const float ExtraSpace = LayoutWidthNoMargin - LineJustificationWidth;
			OffsetAdjustment = ExtraSpace;
		}
		break;

	default:
		checkf(false, TEXT("Unknown ETextJustify"));
		break;
	}

	return -ScrollOffset.X + Margin.Left * Scale + OffsetAdjustment;
}

FInt32Range FTextLayout::CreateLineViewForLineModel(int32 LineModelIndex, int32 LineViewInsertionIndex, bool bShiftFollowingLines)
{
	FLineModel& LineModel = LineModels[LineModelIndex];

	if (!(LineModel.DirtyFlags & ELineModelDirtyState::LineView))
	{
		return FInt32Range::Empty(); // if it was generated already, just exit
	}

	if (LineViewInsertionIndex == INDEX_NONE) // not known, find where to insert
	{
		LineViewInsertionIndex = GetFirstLineViewInsertionIndexForLineModel(LineModelIndex);
		if (!ensure(LineViewInsertionIndex != INDEX_NONE)) // it is already inserted but the dirty flag is wrong
		{
			return FInt32Range::Empty();
		}
	}

	CalculateLineTextDirection(LineModel);
	FlushLineTextShapingCache(LineModel);
	CreateLineWrappingCache(LineModel);

	BeginLineLayout(LineModel);

	TArray<TSharedRef<ILayoutBlock>> SoftLine;
	const FInt32Range CreatedLineViewIndices = FlowLineLayout(LineModelIndex, LineViewInsertionIndex, GetWrappingDrawWidth(), SoftLine, bShiftFollowingLines);

	if (!CreatedLineViewIndices.IsEmpty())
	{
		// Here we ensure the line is created where we expect it
		const int32 PreviousLineIndex = CreatedLineViewIndices.GetLowerBoundValue() - 1;
		const int32 NextLineIndex = CreatedLineViewIndices.GetUpperBoundValue() + 1;
		check(!LineViews.IsValidIndex(PreviousLineIndex) || LineViews[PreviousLineIndex].ModelIndex < LineModelIndex);
		check(!LineViews.IsValidIndex(NextLineIndex) || LineViews[NextLineIndex].ModelIndex > LineModelIndex);
	}

	EndLineLayout(LineModel);

	check(!(LineModel.DirtyFlags & ELineModelDirtyState::LineView));

	if (!CreatedLineViewIndices.IsEmpty() && !(DirtyFlags & ETextLayoutDirtyState::Layout))
	{
		for (int32 i = CreatedLineViewIndices.GetLowerBoundValue(); i <= CreatedLineViewIndices.GetUpperBoundValue(); ++i)
		{
			FlowHighlightsForLineView(LineViews[i]);
		}
	}

	return CreatedLineViewIndices;
}

void FTextLayout::FillLineModelEstimatedData(int32 LineModelIndex, bool bAdjustFollowingLines)
{
	check(LineModels.IsValidIndex(LineModelIndex));
	FLineModel& LineModel = LineModels[LineModelIndex];

	// Save current estimated bottom to detect size changes
	const float PreviousBottomOffset = LineModel.GetEstimatedBottomOffset();

	// Estimate height and vertical offset for this model
	const float EstimatedTextHeight = Algo::Accumulate(LineModel.Runs, 0.f, [this](float Result, const FRunModel& Run)
	{
		return FMath::Max(Result, Run.GetMaxHeight(Scale));
	});
	LineModel.EstimatedHeightScaled = EstimatedTextHeight;
	LineModel.EstimatedOverHeightScaled = EstimatedTextHeight * (LineHeightPercentage - 1.0f);
	LineModel.EstimatedVerticalOffset = LineModelIndex == 0 ? 0.f : LineModels[LineModelIndex-1].GetEstimatedBottomOffset();

	if (!bAdjustFollowingLines)
	{
		return;
	}

	// If the estimated size changed, shift all following lines
	const float NewBottomOffset = LineModel.GetEstimatedBottomOffset();
	if (LineModels.IsValidIndex(LineModelIndex+1) && !FMath::IsNearlyEqual(NewBottomOffset, PreviousBottomOffset))
	{
		ShiftLinesVertically(LineModelIndex + 1);
	}

	UpdateTextLayoutHeight();
}

void FTextLayout::UpdateTextLayoutHeight()
{
	TextLayoutSize.Height = Margin.GetTotalSpaceAlong<EOrientation::Orient_Vertical>() * Scale;
	OverHeight = 0.f;
	if (!LineModels.IsEmpty())
	{
		const FLineModel& LineModel = LineModels.Last();
		TextLayoutSize.Height += LineModel.GetEstimatedBottomOffset();
		OverHeight = LineModel.EstimatedOverHeightScaled;
	}
}

float FTextLayout::GetWrappingDrawWidth() const
{
	checkf(WrappingWidth >= 0, TEXT("Debug Source: %s"), *DebugSourceInfo.Get(FString()));
	return FMath::Max( 0.01f, ( WrappingWidth - Margin.GetTotalSpaceAlong<Orient_Horizontal>() ) * Scale );
}

void FTextLayout::FlowLayout()
{
	check(LineViews.IsEmpty());

	if (!bLazyViewGeneration)
	{
		// The first model has no predecessor, so its EstimatedVerticalOffset must be set to 0 here.
		// The iterator skips this case on its first advance (PreviousModelIndex is INDEX_NONE) and
		// updates every later model from the previous model's bottom.
		if (!LineModels.IsEmpty())
		{
			LineModels[0].EstimatedVerticalOffset = 0.f;
		}
		for (FLineViewIterator LineView = FLineViewIterator::FromFirstViewOfLineModelIndex(*this, 0, FLineViewIterator::EFlags::DeferVerticalLineShift); LineView; ++LineView)
		{
			// The iterator generates each view and assigns every model's EstimatedVerticalOffset from
			// the previous model's GetEstimatedBottomOffset(). We do not maintain a separate running
			// total here: it would drift from GetEstimatedBottomOffset() due to float rounding.
		}
	}
	else if (!LineModels.IsEmpty()) // If we are lazy generating the views, we need to estimate the size of the LineModel
	{
		LineModels[0].EstimatedVerticalOffset = 0.f;
		for (int32 LineModelIndex = 0; LineModelIndex < LineModels.Num(); LineModelIndex++)
		{
			FLineModel& LineModel = LineModels[ LineModelIndex ];
			LineModel.DirtyFlags |= ELineModelDirtyState::LineView;

			const bool bAdjustFollowingLines = false; // we don't want to shift the following lines as they will be processed anyway
			FillLineModelEstimatedData(LineModelIndex, bAdjustFollowingLines);
		}
	}

	UpdateTextLayoutHeight();
}

FInt32Range FTextLayout::FlowLineLayout(const int32 LineModelIndex, int32 LineViewInsertionIndex, const float WrappingDrawWidth, TArray<TSharedRef<ILayoutBlock>>& SoftLine, bool bShiftFollowingLines)
{
	checkf(!LineViews.IsValidIndex(LineViewInsertionIndex-1) || LineViews[LineViewInsertionIndex-1].ModelIndex < LineModelIndex, TEXT("The LineViewInsertionIndex is out of order. Debug Source: %s"), *DebugSourceInfo.Get(FString()))
	checkf(!LineViews.IsValidIndex(LineViewInsertionIndex) || LineViews[LineViewInsertionIndex].ModelIndex > LineModelIndex, TEXT("The LineViewInsertionIndex is out of order. Debug Source: %s"), *DebugSourceInfo.Get(FString()))

	FLineModel& LineModel = LineModels[ LineModelIndex ];

	int32 CurrentRunIndex = 0;
	int32 PreviousBlockEnd = 0;

	int32 CurrentRendererIndex = 0;
	if ( CurrentRendererIndex >= LineModel.RunRenderers.Num() )
	{
		CurrentRendererIndex = INDEX_NONE;
	}

	const bool IsWrapping = WrappingWidth > 0.0f;
	const int32 OriginalLineViewInsertionIndex = LineViewInsertionIndex;
	int32 PreviousNumLineViews = LineViews.Num();

	// if the Line doesn't have any BreakCandidates, or we're not wrapping text
	if (!IsWrapping || LineModel.BreakCandidates.Num() == 0 )
	{
		//Then iterate over all of its runs
		CreateLineViewBlocks(LineModelIndex, LineViewInsertionIndex, INDEX_NONE, 0.0f, TOptional<float>(), /*OUT*/CurrentRunIndex, /*OUT*/CurrentRendererIndex, /*OUT*/PreviousBlockEnd, SoftLine );
		checkf(CurrentRunIndex == LineModel.Runs.Num(), TEXT("Debug Source: %s"), *DebugSourceInfo.Get(FString()));
		if (PreviousNumLineViews != LineViews.Num())
		{
			PreviousNumLineViews = LineViews.Num();
			++LineViewInsertionIndex; // to be consistent with the wrapping version below
		}
		SoftLine.Reset();
	}
	else
	{
		float CurrentWidth = 0.0f;
		for (int32 BreakIndex = 0; BreakIndex < LineModel.BreakCandidates.Num(); BreakIndex++)
		{
			const FBreakCandidate& Break = LineModel.BreakCandidates[ BreakIndex ];

			const bool IsLastBreak = BreakIndex + 1 == LineModel.BreakCandidates.Num();
			const bool IsFirstBreakOnSoftLine = CurrentWidth == 0.0f;
			const int8 Kerning = ( IsFirstBreakOnSoftLine ) ? Break.Kerning : 0;
			const bool BreakDoesFit = CurrentWidth + Break.ActualSize.X + Kerning <= WrappingDrawWidth;
			const bool BreakWithoutTrailingWhitespaceDoesFit = CurrentWidth + Break.TrimmedWidth + Kerning <= WrappingDrawWidth;

			if ( WrappingPolicy == ETextWrappingPolicy::AllowPerCharacterWrapping && !BreakWithoutTrailingWhitespaceDoesFit && IsFirstBreakOnSoftLine )
			{
				const FRunTextContext RunTextContext(TextShapingMethod, LineModel.TextBaseDirection, LineModel.ShapedTextCache, &LoadingFontFaces);

				// This is a single word that's too long to fit onto a line, so we'll fallback to wrapping this word at grapheme cluster boundaries - this may require more than a single split
				const int32 NonBreakingStringIndexOffset = PreviousBlockEnd;
				const FString NonBreakingString = FString::ConstructFromPtrSize(**LineModel.Text + NonBreakingStringIndexOffset, Break.TrimmedRange.EndIndex - NonBreakingStringIndexOffset);
				GraphemeBreakIterator->SetStringRef(&NonBreakingString);

				CurrentWidth = 0.0f;
				for (int32 PreviousBreak = 0, CurrentBreak = GraphemeBreakIterator->MoveToNext(); CurrentBreak != INDEX_NONE;)
				{
					// The break range may span multiple runs
					float BreakWidth = 0.0f;
					for (int32 BreakRunIndex = CurrentRunIndex; BreakRunIndex < LineModel.Runs.Num(); ++BreakRunIndex)
					{
						const FRunModel& RunModel = LineModel.Runs[BreakRunIndex];
						const FTextRange RunRange = RunModel.GetTextRange();

						const int32 StartIndex = FMath::Max(RunRange.BeginIndex - NonBreakingStringIndexOffset, PreviousBreak);
						const int32 StopIndex = FMath::Max(StartIndex, FMath::Min(RunRange.EndIndex - NonBreakingStringIndexOffset, CurrentBreak));

						BreakWidth += RunModel.GetRun()->Measure(StartIndex + NonBreakingStringIndexOffset, StopIndex + NonBreakingStringIndexOffset, Scale, RunTextContext).X;

						if (StopIndex == CurrentBreak)
						{
							break;
						}
					}

					bool bAdvanceIterator = true;

					const bool IsLastGraphemeBreak = CurrentBreak == NonBreakingString.Len();
					const bool IsFirstGraphemeBreakOnSoftLine = CurrentWidth == 0.0f;
					const bool GraphemeBreakDoesFit = CurrentWidth + BreakWidth <= WrappingDrawWidth;
					
					// TODO : This probably needs to be handled differently
					// if your break fits, 
					// and you're the last grapheme, 
					// and you have another break candidate available, 
					// and that break candidate fits on the line (excluding trailing whitespace), 
					// then hand over responsibility of adding the line to the next iteration of the outer loop
					if (GraphemeBreakDoesFit && IsLastGraphemeBreak && BreakIndex + 1 < LineModel.BreakCandidates.Num())
					{
						const bool NextBreakWithoutTrailingWhitespaceDoesFit = CurrentWidth + BreakWidth + LineModel.BreakCandidates[BreakIndex + 1].TrimmedWidth + Kerning <= WrappingDrawWidth;
						if (NextBreakWithoutTrailingWhitespaceDoesFit)
						{
							break;
						}
					}

					if (!GraphemeBreakDoesFit || IsLastGraphemeBreak)
					{
						bool bHasTrailingText = IsLastGraphemeBreak;

						int32 CurrentBlockEnd = INDEX_NONE;
						if (IsLastGraphemeBreak && (GraphemeBreakDoesFit || IsFirstGraphemeBreakOnSoftLine))
						{
							bHasTrailingText = false;

							// Use the actual range if we've reached the end of the string, as that includes any trailing whitespace that we want to include on this line
							CurrentBlockEnd = Break.ActualRange.EndIndex;
						}
						else if (IsFirstGraphemeBreakOnSoftLine)
						{
							// We mustn't break without adding any grapheme clusters as that would cause an infinite loop
							CurrentBlockEnd = CurrentBreak + NonBreakingStringIndexOffset;
						}
						else
						{
							bAdvanceIterator = false; // Don't advance the iterator in this case since we need to include the current grapheme cluster on the line after we split
							CurrentBlockEnd = PreviousBreak + NonBreakingStringIndexOffset;
						}
						
						CreateLineViewBlocks(LineModelIndex, LineViewInsertionIndex, CurrentBlockEnd, CurrentWidth, TOptional<float>(), /*OUT*/CurrentRunIndex, /*OUT*/CurrentRendererIndex, /*OUT*/PreviousBlockEnd, SoftLine);
						if (PreviousNumLineViews != LineViews.Num())
						{
							PreviousNumLineViews = LineViews.Num();
							++LineViewInsertionIndex;
						}

						if (CurrentRunIndex < LineModel.Runs.Num() && CurrentBlockEnd == LineModel.Runs[CurrentRunIndex].GetTextRange().EndIndex)
						{
							++CurrentRunIndex;
						}

						PreviousBlockEnd = CurrentBlockEnd;

						CurrentWidth = 0.0f;
						SoftLine.Reset();

						// Add any trailing text
						if (bHasTrailingText)
						{
							CurrentBlockEnd = Break.ActualRange.EndIndex;
							CreateLineViewBlocks(LineModelIndex, LineViewInsertionIndex, CurrentBlockEnd, CurrentWidth, TOptional<float>(), /*OUT*/CurrentRunIndex, /*OUT*/CurrentRendererIndex, /*OUT*/PreviousBlockEnd, SoftLine);
							if (PreviousNumLineViews != LineViews.Num())
							{
								PreviousNumLineViews = LineViews.Num();
								++LineViewInsertionIndex;
							}

							if (CurrentRunIndex < LineModel.Runs.Num() && CurrentBlockEnd == LineModel.Runs[CurrentRunIndex].GetTextRange().EndIndex)
							{
								++CurrentRunIndex;
							}

							PreviousBlockEnd = CurrentBlockEnd;

							CurrentWidth = 0.0f;
							SoftLine.Reset();

							// Always advance the iterator when we've finished processing the text so that we exit the loop
							bAdvanceIterator = true;
						}
					}
					else
					{
						CurrentWidth += BreakWidth;
					}

					if (bAdvanceIterator)
					{
						PreviousBreak = CurrentBreak;
						CurrentBreak = GraphemeBreakIterator->MoveToNext();
					}
				}

				GraphemeBreakIterator->ClearString();
			}
			else if ( !BreakDoesFit || IsLastBreak )
			{
				const bool IsFirstBreak = BreakIndex == 0;

				const FBreakCandidate& FinalBreakOnSoftLine = ( !IsFirstBreak && !IsFirstBreakOnSoftLine && !BreakWithoutTrailingWhitespaceDoesFit ) ? LineModel.BreakCandidates[ --BreakIndex ] : Break;
				
				// We want the wrapped line width to contain the first piece of trailing whitespace for a line, however we only do this if we have trailing whitespace
				// otherwise very long non-breaking words can cause the wrapped line width to expand beyond the desired wrap width
				float WrappedLineWidth = CurrentWidth;
				if ( BreakWithoutTrailingWhitespaceDoesFit )
				{
					// This break has trailing whitespace
					WrappedLineWidth += ( FinalBreakOnSoftLine.TrimmedWidth + FinalBreakOnSoftLine.FirstTrailingWhitespaceCharWidth );
				}
				else
				{
					// This break is longer than the wrapping point, so make sure and clamp the line size to the given wrapping width
					WrappedLineWidth += FinalBreakOnSoftLine.ActualSize.X;
					WrappedLineWidth = FMath::Min(WrappedLineWidth, WrappingDrawWidth);
				}

				// We want wrapped lines to ignore any trailing whitespace when justifying
				// If FinalBreakOnSoftLine isn't the current Break, then the size of FinalBreakOnSoftLine (including its trailing whitespace) will have already
				// been added to CurrentWidth, so we need to remove that again before adding the trimmed width (which is the width we should justify with)
				// We should not attempt to adjust the last break on a soft-line as that might have explicit trailing whitespace
				TOptional<float> JustifiedLineWidth;
				if ( &FinalBreakOnSoftLine != &LineModel.BreakCandidates.Last() )
				{
					JustifiedLineWidth = CurrentWidth - (&FinalBreakOnSoftLine == &Break ? 0.0f : FinalBreakOnSoftLine.ActualSize.X) + FinalBreakOnSoftLine.TrimmedWidth;
				}

				CreateLineViewBlocks(LineModelIndex, LineViewInsertionIndex, FinalBreakOnSoftLine.ActualRange.EndIndex, WrappedLineWidth, JustifiedLineWidth, /*OUT*/CurrentRunIndex, /*OUT*/CurrentRendererIndex, /*OUT*/PreviousBlockEnd, SoftLine );
				if (PreviousNumLineViews != LineViews.Num())
				{
					PreviousNumLineViews = LineViews.Num();
					++LineViewInsertionIndex;
				}

				if ( CurrentRunIndex < LineModel.Runs.Num() && FinalBreakOnSoftLine.ActualRange.EndIndex == LineModel.Runs[ CurrentRunIndex ].GetTextRange().EndIndex )
				{
					++CurrentRunIndex;
				}

				PreviousBlockEnd = FinalBreakOnSoftLine.ActualRange.EndIndex;

				CurrentWidth = 0.0f;
				SoftLine.Reset();
			} 
			else
			{
				CurrentWidth += Break.ActualSize.X;
			}
		}
	}

	// Clear the LineView dirty bit even when no views were emitted (e.g. a model with no runs),
	// so callers can rely on the bit being clear once FlowLineLayout returns.
	LineModel.DirtyFlags &= ~ELineModelDirtyState::LineView;

	if (OriginalLineViewInsertionIndex == LineViewInsertionIndex || !LineViews.IsValidIndex(OriginalLineViewInsertionIndex))
	{
		// No LineViews were generated (e.g., model has no runs)
		return FInt32Range::Empty();
	}
	// Update the model's estimated height and shift following lines based on the actual generated size

	const float PreviousBottomOffset = LineModel.GetEstimatedBottomOffset();
	float RealLineModelHeight = LineViews[OriginalLineViewInsertionIndex].Size.Y;
	// Adjust wrapped line positions and compute the actual height of this model
	// Note: LineViewInsertionIndex now points one past the last inserted view (may be out of bounds)
	for (int32 i = OriginalLineViewInsertionIndex + 1; i < LineViewInsertionIndex; ++i)
	{
		FLineView& LineView = LineViews[i];

		LineView.OffsetY += RealLineModelHeight;
		for (const TSharedRef< ILayoutBlock >& Block : LineView.Blocks)
		{
			Block->SetLocation( Block->GetLocation() + FVector2f( 0.0f, RealLineModelHeight ) );
		}

		RealLineModelHeight += LineView.Size.Y;
	}
	LineModel.EstimatedOverHeightScaled = LineViews[LineViewInsertionIndex - 1].GetOverHeight();
	// The height of the model line is the height of all the view lines minus the last overheight
	LineModel.EstimatedHeightScaled = RealLineModelHeight - LineModel.EstimatedOverHeightScaled;

	if (bShiftFollowingLines)
	{
		// If actual height differs from the estimate, shift all following lines
		const float NewBottomOffset = LineModel.GetEstimatedBottomOffset();
		if (LineModels.IsValidIndex(LineModelIndex + 1) && !FMath::IsNearlyEqual(NewBottomOffset, PreviousBottomOffset))
		{
			ShiftLinesVertically(LineModelIndex + 1, LineViewInsertionIndex);
		}

		UpdateTextLayoutHeight();
	}

	return FInt32Range::Inclusive(OriginalLineViewInsertionIndex, LineViewInsertionIndex - 1);
}

void FTextLayout::FlowHighlightsForLineView(FLineView& LineView)
{
	LineView.UnderlayHighlights.Empty();
	LineView.OverlayHighlights.Empty();
	const float ContentSpaceLineY = LineView.OffsetY;

	FLineModel& LineModel = LineModels[LineView.ModelIndex];

	const FRunTextContext RunTextContext(TextShapingMethod, LineModel.TextBaseDirection, LineModel.ShapedTextCache, &LoadingFontFaces);

	// Insert each highlighter into every line view that's within its range, either as an underlay, or as an overlay
	for (FTextLineHighlight& LineHighlight : LineModel.LineHighlights)
	{
		if (LineHighlight.LineIndex != LineView.ModelIndex)
		{
			continue;
		}

		const FTextRange LineViewHighlightRange = LineView.Range.Intersect(LineHighlight.Range);
		if (LineViewHighlightRange.IsEmpty() && LineViewHighlightRange != LineView.Range)
		{
			continue;
		}

		FLineViewHighlight LineViewHighlight;
		LineViewHighlight.Offset = FVector2f(0.0f, 0.0f);
		LineViewHighlight.Width = 0.0f;
		LineViewHighlight.Highlighter = LineHighlight.Highlighter;

		bool bHasStartedHighlighting = false;
		float RunningBlockOffset = LineViewHighlight.Offset.X;

		auto AppendLineViewHighlight = [&LineHighlight, &LineView, &LineViewHighlight, &LineViewHighlightRange]()
		{
			if (LineViewHighlightRange.IsEmpty() || LineViewHighlight.Width > 0.0f)
			{
				if (LineHighlight.ZOrder < 0)
				{
					LineView.UnderlayHighlights.Add(LineViewHighlight);
				}
				else
				{
					LineView.OverlayHighlights.Add(LineViewHighlight);
				}
			}
		};

		auto AppendLineViewHighlightAndReset = [&AppendLineViewHighlight, &LineViewHighlight, &RunningBlockOffset]()
		{
			AppendLineViewHighlight();

			LineViewHighlight.Offset.X = RunningBlockOffset;
			LineViewHighlight.Width = 0.0f;
		};

		float PrevBlockOutlineWidth = 0.f;
		for (int32 CurrentBlockIndex = 0; CurrentBlockIndex < LineView.Blocks.Num(); ++CurrentBlockIndex)
		{
			const TSharedRef<ILayoutBlock>& Block = LineView.Blocks[CurrentBlockIndex];
			const FTextRange& BlockTextRange = Block->GetTextRange();
			const TSharedRef<IRun> Run = Block->GetRun();

			const FVector2d BlockShadowSize = Run->GetShadowSize(BlockTextRange.BeginIndex, BlockTextRange.EndIndex, Scale);
			const FVector2d BlockOutlineSize = Run->GetOutlineSize(BlockTextRange.BeginIndex, BlockTextRange.EndIndex, Scale);

			if (CurrentBlockIndex > 0)
			{
				// Scooch adjacent blocks with different outline sizes as needed to keep the actual glyph spacing correct
				const float PrevBlockOutlineAdjustment = (PrevBlockOutlineWidth - BlockOutlineSize.X) * 0.5f;
				RunningBlockOffset += PrevBlockOutlineAdjustment;
			}
			PrevBlockOutlineWidth = BlockOutlineSize.X;

			const float CurrentBlockRunningOffset = RunningBlockOffset;

			RunningBlockOffset += Block->GetBlockSize().X - BlockShadowSize.X - BlockOutlineSize.X;

			const FTextRange IntersectedRange = BlockTextRange.Intersect(LineViewHighlightRange);
			const bool bBlockIsHighlighted = !IntersectedRange.IsEmpty() || IntersectedRange == LineViewHighlightRange;
			const bool bBlockIsFullyHighlighted = IntersectedRange == BlockTextRange;

			if (bBlockIsHighlighted)
			{
				// This block should be part of the highlight... but how?
				if (!bHasStartedHighlighting)
				{
					// This block is the start of the highlight
					bHasStartedHighlighting = true;

					LineViewHighlight.Offset.X = CurrentBlockRunningOffset;
					LineViewHighlight.Offset.Y = Block->GetLocation().Y - ContentSpaceLineY;

					// The width always includes size of the intersecting text
					if (!IntersectedRange.IsEmpty())
					{
						LineViewHighlight.Width += Run->Measure(IntersectedRange.BeginIndex, IntersectedRange.EndIndex, Scale, RunTextContext).X;

						// In LTR text, the space before the start of the text is added as an offset
						// In RTL text, the space after the end of the text (which is visually on the left) is added as an offset
						if (Block->GetTextContext().TextDirection == TextBiDi::ETextDirection::LeftToRight)
						{
							const FVector2d ShadowSize = Run->GetShadowSize(BlockTextRange.BeginIndex, IntersectedRange.BeginIndex, Scale);
							const FVector2d OutlineSize = Run->GetOutlineSize(BlockTextRange.BeginIndex, IntersectedRange.BeginIndex, Scale);

							LineViewHighlight.Offset.X += Run->Measure(BlockTextRange.BeginIndex, IntersectedRange.BeginIndex, Scale, RunTextContext).X - ShadowSize.X - OutlineSize.X;
						}
						else
						{
							const FVector2d ShadowSize = Run->GetShadowSize(IntersectedRange.EndIndex, BlockTextRange.EndIndex, Scale);
							const FVector2d OutlineSize = Run->GetOutlineSize(IntersectedRange.EndIndex, BlockTextRange.EndIndex, Scale);

							LineViewHighlight.Offset.X += Run->Measure(IntersectedRange.EndIndex, BlockTextRange.EndIndex, Scale, RunTextContext).X - ShadowSize.X - OutlineSize.X;
						}
					}
				}
				else
				{

					// For the y offset, we'll use the smallest LocationOffset included in the highlighted area. This should align any highlights with the tallest block
					if (Block->GetLocation().Y < LineViewHighlight.Offset.Y + ContentSpaceLineY)
					{
						LineViewHighlight.Offset.Y = Block->GetLocation().Y - ContentSpaceLineY;
					}

					// Test to see whether the current highlight covered the RHS of the previous block
					const bool bPrevBlockHighlightedRHS = (LineViewHighlight.Offset.X + LineViewHighlight.Width) >= CurrentBlockRunningOffset;

					// This block is part of an existing highlight... but should it split the current visual highlight?
					if (bBlockIsFullyHighlighted)
					{
						if (bPrevBlockHighlightedRHS)
						{
							// Fully highlighted blocks following a block that highlighted its RHS can continue the current visual highlight, so just append its width
							LineViewHighlight.Width += Block->GetBlockSize().X;
						}
						else
						{
							// Fully highlighted blocks following a visual gap highlighted block have to start a new visual highlight
							AppendLineViewHighlightAndReset();

							LineViewHighlight.Offset.X = CurrentBlockRunningOffset;
							LineViewHighlight.Width += Block->GetBlockSize().X;
						}
					}
					else
					{
						// When the text flow direction doesn't match the block text flow direction, we'll need to apply an offset to compensate for the selection potentially starting mid-way through the block
						float BlockHighlightOffsetAdjustment = 0.0f;
						if (Block->GetTextContext().TextDirection != Block->GetTextContext().BaseDirection)
						{
							// In LTR text, the space before the start of the text is added as an offset
							// In RTL text, the space after the end of the text (which is visually on the left) is added as an offset
							if (Block->GetTextContext().TextDirection == TextBiDi::ETextDirection::LeftToRight)
							{
								BlockHighlightOffsetAdjustment += Run->Measure(BlockTextRange.BeginIndex, IntersectedRange.BeginIndex, Scale, RunTextContext).X;
							}
							else
							{
								BlockHighlightOffsetAdjustment += Run->Measure(IntersectedRange.EndIndex, BlockTextRange.EndIndex, Scale, RunTextContext).X;
							}
						}

						// Append the partial width to the current visual highlight before starting another
						float BlockHighlightWidth = 0.0f;
						if (!IntersectedRange.IsEmpty())
						{
							BlockHighlightWidth += Run->Measure(IntersectedRange.BeginIndex, IntersectedRange.EndIndex, Scale, RunTextContext).X;
						}

						// Test to see whether the extra highlight will cover the LHS of this block
						const bool bBlockHighlightsLHS = BlockHighlightOffsetAdjustment == 0.0f;

						// Partially highlighted blocks can continue the current visual highlight if it highlighted the RHS of the previous block, and this block highlights its LHS
						const bool bIsVisuallyContiguous = bPrevBlockHighlightedRHS && bBlockHighlightsLHS;

						if (bIsVisuallyContiguous)
						{
							// Append the partial width to the current visual highlight before starting another
							LineViewHighlight.Width += BlockHighlightWidth;
							AppendLineViewHighlightAndReset();
						}
						else
						{
							// There's a visual gap, so we need to end this visual highlight and start another
							AppendLineViewHighlightAndReset();
							LineViewHighlight.Offset.X = CurrentBlockRunningOffset + BlockHighlightOffsetAdjustment;
							LineViewHighlight.Width += BlockHighlightWidth;
						}
					}
				}
			}
			else
			{
				// This block is not part of the current highlight... end any current highlight
				AppendLineViewHighlightAndReset();
			}
		}

		// Append any trailing highlight
		AppendLineViewHighlight();
	}
}


void FTextLayout::FlowHighlights()
{
	// FlowLayout must have been called first
	checkf(!(DirtyFlags & ETextLayoutDirtyState::Layout), TEXT("Debug Source: %s"), *DebugSourceInfo.Get(FString()));

	for (FLineView& LineView : LineViews)
	{
		FlowHighlightsForLineView(LineView);
	}
}

void FTextLayout::EndLayout()
{
	if (LoadingFontFaces.IsEmpty())
	{
		// We just finished loading all fonts 
		if (bLoadingFontFacesOnPreviousLayout)
		{
			HandleAllFontFacesFinishLoading();
			bLoadingFontFacesOnPreviousLayout = !LoadingFontFaces.IsEmpty();
		}
	}
	else
	{
		// We just started loading necessary font faces
		if (!bLoadingFontFacesOnPreviousLayout)
		{
			bLoadingFontFacesOnPreviousLayout = !LoadingFontFaces.IsEmpty();
		}
	}
}

void FTextLayout::EndLineLayout(FLineModel& LineModel)
{
	for (FRunModel& RunModel : LineModel.Runs)
	{
		RunModel.EndLayout();
	}
}

void FTextLayout::BeginLayout()
{
}

void FTextLayout::BeginLineLayout(FLineModel& LineModel)
{
	for (FRunModel& RunModel : LineModel.Runs)
	{
		RunModel.BeginLayout();
	}
}

void FTextLayout::ClearView()
{
	TextLayoutSize = FTextLayoutSize();
	OverHeight = 0.f;
	LineViews.Empty();

	for (FLineModel& LineModel : LineModels)
	{
		LineModel.DirtyFlags |= ELineModelDirtyState::LineView;
	}

	if (!bLazyViewGeneration)
	{
		DirtyFlags |= ETextLayoutDirtyState::Layout;
	}
}

void FTextLayout::TransformLineText(FLineModel& LineModel) const
{
	auto ApplyTransformedText = [&LineModel](FString&& InNewText)
	{
		if (ensure(LineModel.Text->Len() == InNewText.Len()))
		{
			*LineModel.Text = MoveTemp(InNewText);
		}
	};

	switch (TransformPolicy)
	{
	case ETextTransformPolicy::ToLower:
		ApplyTransformedText(FTextTransformer::ToLower(*LineModel.Text));
		break;
	case ETextTransformPolicy::ToUpper:
		ApplyTransformedText(FTextTransformer::ToUpper(*LineModel.Text));
		break;
	default:
		break;
	}
}

void FTextLayout::CalculateTextDirection()
{
	for (FLineModel& LineModel : LineModels)
	{
		CalculateLineTextDirection(LineModel);
	}
}

void FTextLayout::CalculateLineTextDirection(FLineModel& LineModel) const
{
	if (!(LineModel.DirtyFlags & ELineModelDirtyState::TextBaseDirection))
	{
		return;
	}

	switch(TextFlowDirection)
	{
	case ETextFlowDirection::Auto:
		// KerningOnly shaping implies LTR only text, so we can skip the text direction detection
		LineModel.TextBaseDirection = (TextShapingMethod == ETextShapingMethod::KerningOnly) ? TextBiDi::ETextDirection::LeftToRight : TextBiDi::ComputeBaseDirection(*LineModel.Text);
		break;
	case ETextFlowDirection::LeftToRight:
		LineModel.TextBaseDirection = TextBiDi::ETextDirection::LeftToRight;
		break;
	case ETextFlowDirection::RightToLeft:
		LineModel.TextBaseDirection = TextBiDi::ETextDirection::RightToLeft;
		break;
	case ETextFlowDirection::Culture:
		LineModel.TextBaseDirection = FInternationalization::Get().GetCurrentLanguage()->IsRightToLeft() ? TextBiDi::ETextDirection::RightToLeft : TextBiDi::ETextDirection::LeftToRight;
		break;
	default:
		break;
	}

	LineModel.DirtyFlags &= ~ELineModelDirtyState::TextBaseDirection;
}

ETextJustify::Type FTextLayout::CalculateLineViewVisualJustification(const FLineView& LineView) const
{
	// Work out the visual justification to use for this line
	ETextJustify::Type VisualJustification = Justification;
	if (LineView.TextBaseDirection == TextBiDi::ETextDirection::RightToLeft)
	{
		if (VisualJustification == ETextJustify::Left)
		{
			VisualJustification = ETextJustify::Right;
		}
		else if (VisualJustification == ETextJustify::Right)
		{
			VisualJustification = ETextJustify::Left;
		}
	}
	return VisualJustification;
}

void FTextLayout::CreateWrappingCache()
{
	for (FLineModel& LineModel : LineModels)
	{
		CreateLineWrappingCache(LineModel);
	}
}

void FTextLayout::CreateLineWrappingCache(FLineModel& LineModel)
{
	if (!(LineModel.DirtyFlags & ELineModelDirtyState::WrappingInformation))
	{
		return;
	}

	LineModel.BreakCandidates.Empty();
	LineModel.DirtyFlags &= ~ELineModelDirtyState::WrappingInformation;

	for (int32 RunIndex = 0; RunIndex < LineModel.Runs.Num(); RunIndex++)
	{
		LineModel.Runs[RunIndex].ClearCache();
	}

	const bool IsWrapping = WrappingWidth > 0.0f;
	if (!IsWrapping)
	{
		return;
	}

	// If we've not yet been provided with a custom line break iterator, then just use the default one
	if (!LineBreakIterator.IsValid())
	{
		LineBreakIterator = GSlateUseSharedBreakIterator  ? FBreakIterator::GetLineBreakIterator() : FBreakIterator::CreateLineBreakIterator();
	}

	LineBreakIterator->SetStringRef(&LineModel.Text.Get());

	int32 PreviousBreak = 0;
	int32 CurrentBreak = 0;
	int32 CurrentRunIndex = 0;

	while( ( CurrentBreak = LineBreakIterator->MoveToNext() ) != INDEX_NONE )
	{
		LineModel.BreakCandidates.Add( CreateBreakCandidate(/*OUT*/CurrentRunIndex, LineModel, PreviousBreak, CurrentBreak) );
		PreviousBreak = CurrentBreak;
	}

	LineBreakIterator->ClearString();
}

void FTextLayout::FlushTextShapingCache()
{
	for (FLineModel& LineModel : LineModels)
	{
		FlushLineTextShapingCache(LineModel);
	}
}

void FTextLayout::FlushLineTextShapingCache(FLineModel& LineModel)
{
	if (!(LineModel.DirtyFlags & ELineModelDirtyState::ShapingCache))
	{
		return;
	}

	LineModel.ShapedTextCache->Clear();
	LineModel.DirtyFlags &= ~ELineModelDirtyState::ShapingCache;
}

void FTextLayout::DirtyAllLineModels(const ELineModelDirtyState::Flags InDirtyFlags)
{
	for (FLineModel& LineModel : LineModels)
	{
		LineModel.DirtyFlags |= InDirtyFlags;
	}

	if (InDirtyFlags & ELineModelDirtyState::LineView)
	{
		LineViews.Empty();
	}
}

FTextLayout::FTextLayout(bool bInLazyViewGeneration)
	: ViewSize(0.f, 0.f)
	, ScrollOffset(0.f, 0.f)
	, LineBreakIterator() // Initialized in FTextLayout::CreateWrappingCache if no custom iterator is provided
	, GraphemeBreakIterator(GSlateUseSharedBreakIterator ? FBreakIterator::GetCharacterBoundaryIterator() : FBreakIterator::CreateCharacterBoundaryIterator())
	, WordBreakIterator(GSlateUseSharedBreakIterator ? FBreakIterator::GetWordBreakIterator() : FBreakIterator::CreateWordBreakIterator())
	, Justification(ETextJustify::Left)
	, TextBiDiDetection(TextBiDi::CreateTextBiDi())
	, Scale(1.0f)
	, WrappingWidth(0.0f)
	, LineHeightPercentage(1.0f)
	, OverHeight(0.0f)
	, DirtyFlags( ETextLayoutDirtyState::None )
	, TextShapingMethod( GetDefaultTextShapingMethod() )
	, TextFlowDirection( GetDefaultTextFlowDirection() )
	, WrappingPolicy( ETextWrappingPolicy::DefaultWrapping )
	, TransformPolicy( ETextTransformPolicy::None )
	, ApplyLineHeightToBottomLine( true )
	, bLoadingFontFacesOnPreviousLayout(false)
	, bLazyViewGeneration(bInLazyViewGeneration)
{
}

void FTextLayout::UpdateIfNeeded()
{
	QUICK_SCOPE_CYCLE_COUNTER(FTextLayout_UpdateIfNeeded)

	// GSlateLayoutGeneration is incremented when font faces are finally done async lazily loaded
	// This re-measures and lays out the text accordingly
	if (CachedLayoutGeneration != GSlateLayoutGeneration)
	{
		CachedLayoutGeneration = GSlateLayoutGeneration;
		DirtyFlags |= ETextLayoutDirtyState::Layout;
		DirtyAllLineModels(ELineModelDirtyState::All);
	}

	const bool bHasChangedLayout = !!(DirtyFlags & ETextLayoutDirtyState::Layout);
	const bool bHasChangedHighlights = !!(DirtyFlags & ETextLayoutDirtyState::Highlights);

	if ( bHasChangedLayout )
	{
		// if something has changed then create a new View
		UpdateLayout();
	}

	{
		QUICK_SCOPE_CYCLE_COUNTER(FTextLayout_UpdateIfNeeded_CreateLineView)

		// Find the first visible LineModel and generate LineViews as long as they are at least partially visible.
		const float ContentSpaceViewTop = -GetVerticalDisplayOffset();
		const float ContentSpaceViewBottom = ContentSpaceViewTop + ViewSize.Y * Scale;
		int32 LineModelIndex = FMath::Max(0, Algo::UpperBoundBy(LineModels, ContentSpaceViewTop, &FLineModel::EstimatedVerticalOffset) - 1);
		const FLineViewIterator::EFlags Flags = FLineViewIterator::EFlags::DeferVerticalLineShift | FLineViewIterator::EFlags::PreserveStartingLinePosition;

		// When scrolling up in lazy mode, the starting model may be ungenerated while models further down are already generated.
		// We generate backward from the first generated LineModel to keep existing lines in the same visual position
		if (bLazyViewGeneration && LineModels.IsValidIndex(LineModelIndex) && (LineModels[LineModelIndex].DirtyFlags & ELineModelDirtyState::LineView))
		{
			int32 FirstGeneratedModelIndex = INDEX_NONE;
			for (int32 i = LineModelIndex + 1; i < LineModels.Num(); ++i)
			{
				if (!(LineModels[i].DirtyFlags & ELineModelDirtyState::LineView))
				{
					FirstGeneratedModelIndex = i;
					break;
				}
				if (LineModels[i].EstimatedVerticalOffset > ContentSpaceViewBottom)
				{
					break; // Don't search past the visible range
				}
			}

			if (FirstGeneratedModelIndex != INDEX_NONE)
			{
				// We keep the first visible generated LineModel in the same position and generate backward from that
				for (FLineViewIterator LineView = FLineViewIterator::FromFirstViewOfLineModelIndex(*this, FirstGeneratedModelIndex, Flags); LineView; --LineView)
				{
					if (LineView->OffsetY <= ContentSpaceViewTop)
					{
						break;
					}
				}
				LineModelIndex = FirstGeneratedModelIndex;
			}
		}
		for (FLineViewIterator LineView = FLineViewIterator::FromLastViewOfLineModelIndex(*this, LineModelIndex, Flags); LineView; ++LineView)
		{
			if (LineView->GetBottomOffset() > ContentSpaceViewBottom)
			{
				break;
			}
		}
	}

	// If the layout has changed, we always need to update the highlights
	if ( bHasChangedLayout || bHasChangedHighlights)
	{
		UpdateHighlights();
	}
}

void FTextLayout::UpdateLayout()
{
	SCOPE_CYCLE_COUNTER(STAT_SlateTextLayout);

	// We clear all loading font faces every re-layout so that it can be populated anew during shaping
	LoadingFontFaces.Empty();
	ClearView();
	BeginLayout();

	FlowLayout();

	EndLayout();

	DirtyFlags &= ~ETextLayoutDirtyState::Layout;
}

void FTextLayout::UpdateHighlights()
{
	FlowHighlights();

	DirtyFlags &= ~ETextLayoutDirtyState::Highlights;
}

void FTextLayout::DirtyRunLayout(const TSharedRef<const IRun>& Run)
{
	for (int32 LineModelIndex = 0; LineModelIndex < LineModels.Num(); LineModelIndex++)
	{
		FLineModel& LineModel = LineModels[LineModelIndex];

		if (!(LineModel.DirtyFlags & ELineModelDirtyState::WrappingInformation))
		{
			for (int32 RunIndex = 0; RunIndex < LineModel.Runs.Num(); RunIndex++)
			{
				if (LineModel.Runs[RunIndex].GetRun() == Run)
				{
					LineModel.Runs[RunIndex].ClearCache();
					break;
				}
			}
		}
	}

	DirtyFlags |= ETextLayoutDirtyState::Layout;
}

void FTextLayout::DirtyLayout()
{
	DirtyFlags |= ETextLayoutDirtyState::Layout;

	// Clear out the entire cache so it gets regenerated on the text call to FlowLayout
	DirtyAllLineModels(ELineModelDirtyState::All);
}

bool FTextLayout::IsLayoutDirty() const
{
	return !!(DirtyFlags & ETextLayoutDirtyState::Layout);
}

void FTextLayout::ClearRunRenderers()
{
	for (int32 Index = 0; Index < LineModels.Num(); Index++)
	{
		if (LineModels[ Index ].RunRenderers.Num() )
		{
			LineModels[ Index ].RunRenderers.Empty();
			DirtyFlags |= ETextLayoutDirtyState::Layout;
		}
	}
}

void FTextLayout::SetRunRenderers( const TArray< FTextRunRenderer >& Renderers )
{
	ClearRunRenderers();

	for (int32 Index = 0; Index < Renderers.Num(); Index++)
	{
		AddRunRenderer( Renderers[ Index ] );
	}
}

void FTextLayout::AddRunRenderer( const FTextRunRenderer& Renderer )
{
	checkf(LineModels.IsValidIndex(Renderer.LineIndex), TEXT("Renderers must be for a valid Line Index!\n\tDebug Source: %s"), *DebugSourceInfo.Get(FString()));

	FLineModel& LineModel = LineModels[ Renderer.LineIndex ];

	// Renderers needs to be in order and not overlap
	bool bWasInserted = false;
	for (int32 Index = 0; Index < LineModel.RunRenderers.Num() && !bWasInserted; Index++)
	{
		if ( LineModel.RunRenderers[ Index ].Range.BeginIndex > Renderer.Range.BeginIndex )
		{
			checkf(Index == 0 || LineModel.RunRenderers[Index - 1].Range.EndIndex <= Renderer.Range.BeginIndex, TEXT("Renderers cannot overlap!\n\tDebug Source: %s"), *DebugSourceInfo.Get(FString()));
			LineModel.RunRenderers.Insert( Renderer, FMath::Max(0, Index - 1) );
			bWasInserted = true;
		}
		else if ( LineModel.RunRenderers[ Index ].Range.EndIndex > Renderer.Range.EndIndex )
		{
			checkf(LineModel.RunRenderers[Index].Range.BeginIndex >= Renderer.Range.EndIndex, TEXT("Renderers cannot overlap!\n\tDebug Source: %s"), *DebugSourceInfo.Get(FString()));
			LineModel.RunRenderers.Insert( Renderer, FMath::Max(0, Index - 1) );
			bWasInserted = true;
		}
	}

	if ( !bWasInserted )
	{
		LineModel.RunRenderers.Add( Renderer );
	}

	DirtyFlags |= ETextLayoutDirtyState::Layout;
}

void FTextLayout::RemoveRunRenderer( const FTextRunRenderer& Renderer )
{
	checkf(LineModels.IsValidIndex(Renderer.LineIndex), TEXT("Renderers must be for a valid Line Index!\n\tDebug Source: %s"), *DebugSourceInfo.Get(FString()));

	FLineModel& LineModel = LineModels[Renderer.LineIndex];

	bool bWasRemoved = false;
	for (int32 Index = 0; Index < LineModel.RunRenderers.Num(); ++Index)
	{
		if (LineModel.RunRenderers[Index] == Renderer)
		{
			LineModel.RunRenderers.RemoveAt(Index, EAllowShrinking::No);
			bWasRemoved = true;
			break;
		}
	}

	if (bWasRemoved)
	{
		DirtyFlags |= ETextLayoutDirtyState::Layout;
	}
}

void FTextLayout::ClearLineHighlights()
{
	for (int32 Index = 0; Index < LineModels.Num(); Index++)
	{
		if (LineModels[ Index ].LineHighlights.Num())
		{
			LineModels[ Index ].LineHighlights.Empty();
			DirtyFlags |= ETextLayoutDirtyState::Highlights;
		}
	}
}

void FTextLayout::SetLineHighlights( const TArray< FTextLineHighlight >& Highlights )
{
	ClearLineHighlights();

	for (int32 Index = 0; Index < Highlights.Num(); Index++)
	{
		AddLineHighlight( Highlights[ Index ] );
	}
}

void FTextLayout::AddLineHighlight( const FTextLineHighlight& Highlight )
{
	checkf(LineModels.IsValidIndex(Highlight.LineIndex), TEXT("Highlights must be for a valid Line Index!\n\tDebug Source: %s"), *DebugSourceInfo.Get(FString()));
	checkf(Highlight.ZOrder, TEXT("The highlight Z-order must be <0 to create an underlay, or >0 to create an overlay!\n\tDebug Source: %s"), *DebugSourceInfo.Get(FString()));

	FLineModel& LineModel = LineModels[ Highlight.LineIndex ];

	// Try and maintain a stable sorted z-order - highlights with the same z-order should just render in the order they were added
	bool bWasInserted = false;
	for (int32 Index = 0; Index < LineModel.LineHighlights.Num() && !bWasInserted; Index++)
	{
		if ( LineModel.LineHighlights[ Index ].ZOrder > Highlight.ZOrder )
		{
			LineModel.LineHighlights.Insert( Highlight, FMath::Max(0, Index - 1) );
			bWasInserted = true;
		}
	}

	if ( !bWasInserted )
	{
		LineModel.LineHighlights.Add( Highlight );
	}

	DirtyFlags |= ETextLayoutDirtyState::Highlights;
}

void FTextLayout::RemoveLineHighlight( const FTextLineHighlight& Highlight )
{
	checkf(LineModels.IsValidIndex(Highlight.LineIndex), TEXT("Highlights must be for a valid Line Index!\n\tDebug Source: %s"), *DebugSourceInfo.Get(FString()));
	checkf(Highlight.ZOrder, TEXT("The highlight Z-order must be <0 to create an underlay, or >0 to create an overlay!\n\tDebug Source: %s"), *DebugSourceInfo.Get(FString()));

	FLineModel& LineModel = LineModels[Highlight.LineIndex];

	bool bWasRemoved = false;
	for (int32 Index = 0; Index < LineModel.LineHighlights.Num(); ++Index)
	{
		if (LineModel.LineHighlights[Index] == Highlight)
		{
			LineModel.LineHighlights.RemoveAt(Index, EAllowShrinking::No);
			bWasRemoved = true;
			break;
		}
	}

	if (bWasRemoved)
	{
		DirtyFlags |= ETextLayoutDirtyState::Highlights;
	}
}

FTextLocation FTextLayout::GetTextLocationAt( const FLineView& LineView, const FVector2D& Relative, ETextHitPoint* const OutHitPoint ) const
{
	// Convert display-space input to content-space for block comparisons
	const float HorizDisplayOffset = GetLineViewHorizontalDisplayOffset(LineView);
	const float VertDisplayOffset = GetVerticalDisplayOffset();
	const FVector2D ContentRelative(Relative.X - HorizDisplayOffset, Relative.Y - VertDisplayOffset);

	for (int32 BlockIndex = 0; BlockIndex < LineView.Blocks.Num(); BlockIndex++)
	{
		const TSharedRef< ILayoutBlock >& Block = LineView.Blocks[ BlockIndex ];
		const int32 TextIndex = Block->GetRun()->GetTextIndexAt(Block, FVector2D(ContentRelative.X, Block->GetLocation().Y), Scale, OutHitPoint);

		if ( TextIndex == INDEX_NONE )
		{
			continue;
		}

		return FTextLocation( LineView.ModelIndex, TextIndex );
	}

	const FLineModel& LineModel = LineModels[ LineView.ModelIndex ];
	const int32 LineTextLength = LineModel.Text->Len();
	if ( LineTextLength == 0 || !LineView.Blocks.Num() )
	{
		if(OutHitPoint)
		{
			*OutHitPoint = ETextHitPoint::WithinText;
		}
		return FTextLocation( LineView.ModelIndex, 0 );
	}
	else if (ContentRelative.X < LineView.Blocks[0]->GetLocation().X)
	{
		const auto& Block = LineView.Blocks[0];
		const FTextRange BlockRange = Block->GetTextRange();
		const FLayoutBlockTextContext BlockContext = Block->GetTextContext();
		if (BlockContext.TextDirection == TextBiDi::ETextDirection::LeftToRight)
		{
			if(OutHitPoint)
			{
				*OutHitPoint = ETextHitPoint::LeftGutter;
			}
			return FTextLocation(LineView.ModelIndex, BlockRange.BeginIndex);
		}
		else
		{
			if(OutHitPoint)
			{
				*OutHitPoint = ETextHitPoint::RightGutter;
			}
			return FTextLocation(LineView.ModelIndex, BlockRange.EndIndex);
		}
	}
	else
	{
		const auto& Block = LineView.Blocks.Last();
		const FTextRange BlockRange = Block->GetTextRange();
		const FLayoutBlockTextContext BlockContext = Block->GetTextContext();
		if (BlockContext.TextDirection == TextBiDi::ETextDirection::LeftToRight)
		{
			if(OutHitPoint)
			{
				*OutHitPoint = ETextHitPoint::RightGutter;
			}
			return FTextLocation(LineView.ModelIndex, BlockRange.EndIndex);
		}
		else
		{
			if(OutHitPoint)
			{
				*OutHitPoint = ETextHitPoint::LeftGutter;
			}
			return FTextLocation(LineView.ModelIndex, BlockRange.BeginIndex);
		}
	}
}

int32 FTextLayout::GetLineViewIndexForTextLocation(const FTextLocation& Location, const bool bPerformInclusiveBoundsCheck) const
{
	const int32 LineModelIndex = Location.GetLineIndex();
	const int32 Offset = Location.GetOffset();

	if (!LineModels.IsValidIndex(LineModelIndex))
	{
		return INDEX_NONE;
	}

	const FLineModel& LineModel = LineModels[LineModelIndex];

	int32 Index = const_cast<FTextLayout*>(this)->EnsureLineViewIsCreatedForLineModel(LineModelIndex, INDEX_NONE);
	for (; Index < LineViews.Num(); Index++)
	{
		const FLineView& LineView = LineViews[Index];

		if (LineView.ModelIndex > LineModelIndex)
		{
			break;
		}
		check(LineView.ModelIndex == LineModelIndex);

		// Simple case where we're either the start of, or are contained within, the line view
		if (Offset == 0 || LineModel.Text->IsEmpty() || LineView.Range.Contains(Offset))
		{
			return Index;
		}

		// If we're the last line, then we also need to test for the end index being part of the range
		const bool bIsLastLineForModel = Index == (LineViews.Num() - 1) || LineViews[Index + 1].ModelIndex != LineModelIndex;
		if ((bIsLastLineForModel || bPerformInclusiveBoundsCheck) && LineView.Range.EndIndex == Offset)
		{
			return Index;
		}
	}

	return INDEX_NONE;
}

FTextLocation FTextLayout::GetTextLocationAt( const FVector2D& Relative, ETextHitPoint* const OutHitPoint ) const
{
	if (LineModels.IsEmpty())
	{
		return FTextLocation(0,0);
	}

	const int32 LineModelIndex = FMath::Max( 0, Algo::UpperBoundBy(LineModels, Relative.Y - GetVerticalDisplayOffset(), &FLineModel::EstimatedVerticalOffset) - 1);
	int32 LineViewIndex = const_cast<FTextLayout*>(this)->EnsureLineViewIsCreatedForLineModel(LineModelIndex, INDEX_NONE);

	// Find the right ViewLine, as this LineModel could have multiple
	int32 ViewIndex;
	for (ViewIndex = LineViewIndex + 1; ViewIndex < LineViews.Num(); ViewIndex++)
	{
		const FLineView& LineView = LineViews[ ViewIndex ];
		if (LineView.OffsetY + GetVerticalDisplayOffset() > Relative.Y)
		{
			break;
		}
	}
	LineViewIndex = ViewIndex - 1;

	const FLineView& LineView = LineViews[LineViewIndex];
	return GetTextLocationAt( LineView, FVector2D(Relative.X, LineView.OffsetY + GetVerticalDisplayOffset()), OutHitPoint );
}

UE::Slate::FDeprecateVector2DResult FTextLayout::GetLocationAt( const FTextLocation& Location, const bool bPerformInclusiveBoundsCheck ) const
{
	const int32 Offset = Location.GetOffset();

	// Find the LineView which encapsulates the location's offset
	const int32 LineViewIndex = GetLineViewIndexForTextLocation( Location, bPerformInclusiveBoundsCheck );

	// if we failed to find a LineView for the location, early out
	if ( !LineViews.IsValidIndex( LineViewIndex ) )
	{
		return FVector2f( ForceInitToZero );
	}

	const FLineView& LineView = LineViews[ LineViewIndex ];

	// Iterate over the LineView's blocks...
	for (int32 BlockIndex = 0; BlockIndex < LineView.Blocks.Num(); BlockIndex++)
	{
		const TSharedRef< ILayoutBlock >& Block = LineView.Blocks[ BlockIndex ];
		const FTextRange& BlockRange = Block->GetTextRange();

		// if the block's range contains the specified locations offset...
		if (BlockRange.InclusiveContains(Offset))
		{
			// Ask the block for the exact screen location
			const FVector2D ScreenLocation = Block->GetRun()->GetLocationAt( Block, Offset - BlockRange.BeginIndex, Scale );

			// if the block was unable to provide a location continue iterating
			if ( !ensure(!ScreenLocation.IsZero()) )
			{
				continue;
			}

			// Add display offset to convert content-space -> display-space
			const FVector2f LineDisplayOffset(GetLineViewHorizontalDisplayOffset(LineView), GetVerticalDisplayOffset());
			return FVector2f(ScreenLocation) + LineDisplayOffset;
		}
	}

	// Failed to find the screen location
	return FVector2f( ForceInitToZero );
}

bool FTextLayout::InsertAt(const FTextLocation& Location, TCHAR Character)
{
	++ModelChangeCounter;

	const int32 InsertLocation = Location.GetOffset();
	const int32 LineModelIndex = Location.GetLineIndex();

	if (!LineModels.IsValidIndex(LineModelIndex))
	{
		return false;
	}

	FLineModel& LineModel = LineModels[LineModelIndex];

	LineModel.Text->InsertAt(InsertLocation, Character);
	LineModel.DirtyFlags |= ELineModelDirtyState::All;
	const int32 PreviousLineViewIndex = RemoveLineViewsForLineModel(LineModelIndex); // always clear the LineView when the LineView dirty flag is added

	bool RunIsAfterInsertLocation = false;
	for (int32 RunIndex = 0; RunIndex < LineModel.Runs.Num(); RunIndex++)
	{
		FRunModel& RunModel = LineModel.Runs[ RunIndex ];
		const FTextRange& RunRange = RunModel.GetTextRange();

		const bool bIsLastRun = RunIndex == LineModel.Runs.Num() - 1;
		if (RunRange.Contains(InsertLocation) || (bIsLastRun && !RunIsAfterInsertLocation))
		{
			checkf(RunIsAfterInsertLocation == false, TEXT("Debug Source: %s"), *DebugSourceInfo.Get(FString()));
			RunIsAfterInsertLocation = true;

			if ((RunModel.GetRun()->GetRunAttributes() & ERunAttributes::SupportsText) != ERunAttributes::None)
			{
				RunModel.SetTextRange( FTextRange( RunRange.BeginIndex, RunRange.EndIndex + 1 ) );
			}
			else
			{
				// Non-text runs are supposed to have a single dummy character in them
				checkf(RunRange.Len() == 1, TEXT("Debug Source: %s"), *DebugSourceInfo.Get(FString()));

				// This run doesn't support text, so we need to insert a new text run before or after the current run depending on the insertion point
				const bool bIsInsertingToTheLeft = InsertLocation == RunRange.BeginIndex;
				if (bIsInsertingToTheLeft)
				{
					// Insert the new text run to the left of the non-text run
					TSharedRef<IRun> NewTextRun = CreateDefaultTextRun( LineModel.Text, FTextRange( RunRange.BeginIndex, RunRange.BeginIndex + 1 ) );
					RunModel.SetTextRange( FTextRange( RunRange.BeginIndex + 1, RunRange.EndIndex + 1 ) );
					LineModel.Runs.Insert( NewTextRun, RunIndex++ );
				}
				else
				{
					// Insert the new text run to the right of the non-text run
					TSharedRef<IRun> NewTextRun = CreateDefaultTextRun( LineModel.Text, FTextRange( RunRange.EndIndex, RunRange.EndIndex + 1 ) );
					LineModel.Runs.Insert( NewTextRun, ++RunIndex );
				}
			}
		}
		else if (RunIsAfterInsertLocation)
		{
			FTextRange NewRange = RunRange;
			NewRange.Offset(1);
			RunModel.SetTextRange(NewRange);
		}
	}

	if (!(DirtyFlags & ETextLayoutDirtyState::Layout) && !bLazyViewGeneration)
	{
		CreateLineViewForLineModel(LineModelIndex, PreviousLineViewIndex);
	}

	return true;
}

bool FTextLayout::InsertAt(const FTextLocation& Location, const FString& Text)
{
	++ModelChangeCounter;

	const int32 InsertLocation = Location.GetOffset();
	const int32 LineModelIndex = Location.GetLineIndex();

	if (!LineModels.IsValidIndex(LineModelIndex))
	{
		return false;
	}

	FLineModel& LineModel = LineModels[LineModelIndex];

	LineModel.Text->InsertAt(InsertLocation, Text);
	LineModel.DirtyFlags |= ELineModelDirtyState::All;
	const int32 PreviousLineViewIndex = RemoveLineViewsForLineModel(LineModelIndex); // always clear the LineView when the LineView dirty flag is added

	bool RunIsAfterInsertLocation = false;
	for (int32 RunIndex = 0; RunIndex < LineModel.Runs.Num(); RunIndex++)
	{
		FRunModel& RunModel = LineModel.Runs[ RunIndex ];
		const FTextRange& RunRange = RunModel.GetTextRange();

		const bool bIsLastRun = RunIndex == LineModel.Runs.Num() - 1;
		if (RunRange.Contains(InsertLocation) || (bIsLastRun && !RunIsAfterInsertLocation))
		{
			checkf(RunIsAfterInsertLocation == false, TEXT("Debug Source: %s"), *DebugSourceInfo.Get(FString()));
			RunIsAfterInsertLocation = true;

			if ((RunModel.GetRun()->GetRunAttributes() & ERunAttributes::SupportsText) != ERunAttributes::None)
			{
				RunModel.SetTextRange( FTextRange( RunRange.BeginIndex, RunRange.EndIndex + Text.Len() ) );
			}
			else
			{
				// Non-text runs are supposed to have a single dummy character in them
				checkf(RunRange.Len() == 1, TEXT("Debug Source: %s"), *DebugSourceInfo.Get(FString()));

				// This run doesn't support text, so we need to insert a new text run before or after the current run depending on the insertion point
				const bool bIsInsertingToTheLeft = InsertLocation == RunRange.BeginIndex;
				if (bIsInsertingToTheLeft)
				{
					// Insert the new text run to the left of the non-text run
					TSharedRef<IRun> NewTextRun = CreateDefaultTextRun( LineModel.Text, FTextRange( RunRange.BeginIndex, RunRange.BeginIndex + Text.Len() ) );
					// Move the Non-Text Run to right to free space for the new run.
					RunModel.SetTextRange( FTextRange( RunRange.BeginIndex + Text.Len(), RunRange.EndIndex + Text.Len() ) );
					LineModel.Runs.Insert( NewTextRun, RunIndex++ );
				}
				else
				{
					// Insert the new text run to the right of the non-text run
					TSharedRef<IRun> NewTextRun = CreateDefaultTextRun( LineModel.Text, FTextRange( RunRange.EndIndex, RunRange.EndIndex + Text.Len() ) );
					LineModel.Runs.Insert( NewTextRun, ++RunIndex );
				}
			}
		}
		else if (RunIsAfterInsertLocation)
		{
			FTextRange NewRange = RunRange;
			NewRange.Offset(Text.Len());
			RunModel.SetTextRange(NewRange);
		}
	}

	if (!(DirtyFlags & ETextLayoutDirtyState::Layout) && !bLazyViewGeneration)
	{
		CreateLineViewForLineModel(LineModelIndex, PreviousLineViewIndex);
	}

	return true;
}

bool FTextLayout::InsertAt(const FTextLocation& Location, const TSharedRef<IRun>& InRun, const bool bAlwaysKeepRightRun)
{
	++ModelChangeCounter;

	const int32 InsertLocation = Location.GetOffset();
	const int32 LineModelIndex = Location.GetLineIndex();

	if (!LineModels.IsValidIndex(LineModelIndex))
	{
		return false;
	}

	FLineModel& LineModel = LineModels[LineModelIndex];

	FString NewRunText;
	InRun->AppendTextTo(NewRunText);

	LineModel.Text->InsertAt(InsertLocation, NewRunText);
	LineModel.DirtyFlags |= ELineModelDirtyState::All;
	const int32 PreviousLineViewIndex = RemoveLineViewsForLineModel(LineModelIndex); // always clear the LineView when the LineView dirty flag is added

	bool RunIsAfterInsertLocation = false;
	for (int32 RunIndex = 0; RunIndex < LineModel.Runs.Num(); RunIndex++)
	{
		const TSharedRef<IRun> Run = LineModel.Runs[RunIndex].GetRun();
		const FTextRange& RunRange = Run->GetTextRange();

		const bool bIsLastRun = RunIndex == LineModel.Runs.Num() - 1;
		if (RunRange.Contains(InsertLocation) || (bIsLastRun && !RunIsAfterInsertLocation))
		{
			checkf(RunIsAfterInsertLocation == false, TEXT("Debug Source: %s"), *DebugSourceInfo.Get(FString()));
			RunIsAfterInsertLocation = true;

			const int32 InsertLocationEnd = InsertLocation + NewRunText.Len();

			// This run contains the insertion point, so we need to split it
			TSharedPtr<IRun> LeftRun;
			TSharedPtr<IRun> RightRun;
			if ((Run->GetRunAttributes() & ERunAttributes::SupportsText) != ERunAttributes::None)
			{
				LeftRun = Run->Clone();
				LeftRun->SetTextRange(FTextRange(RunRange.BeginIndex, InsertLocation));

				RightRun = Run;
				RightRun->SetTextRange(FTextRange(InsertLocationEnd, RunRange.EndIndex + NewRunText.Len()));
			}
			else
			{
				// Non-text runs are supposed to have a single dummy character in them
				checkf(RunRange.Len() == 1, TEXT("Debug Source: %s"), *DebugSourceInfo.Get(FString()));

				// This run doesn't support text, so we need to insert a new text run before or after the current run depending on the insertion point
				const bool bIsInsertingToTheLeft = InsertLocation == RunRange.BeginIndex;
				if (bIsInsertingToTheLeft)
				{
					// Insert the new text run to the left of the non-text run
					LeftRun = CreateDefaultTextRun(LineModel.Text, FTextRange(RunRange.BeginIndex, InsertLocation));
				
					RightRun = Run;
					RightRun->SetTextRange(FTextRange(InsertLocationEnd, RunRange.EndIndex + NewRunText.Len()));
				}
				else
				{
					// Insert the new text run to the right of the non-text run
					LeftRun = Run;

					RightRun = CreateDefaultTextRun(LineModel.Text, FTextRange(InsertLocationEnd, RunRange.EndIndex + NewRunText.Len()));
				}
			}

			InRun->Move(LineModel.Text, FTextRange(InsertLocation, InsertLocationEnd));

			// Remove the old run (it may get re-added again as the right hand run)
			LineModel.Runs.RemoveAt(RunIndex--, EAllowShrinking::No);

			// Insert the new runs at the correct place, and then skip over these new array entries
			const bool LeftRunHasText = !LeftRun->GetTextRange().IsEmpty();
			const bool RightRunHasText = !RightRun->GetTextRange().IsEmpty();
			if (LeftRunHasText)
			{
				LineModel.Runs.Insert(LeftRun.ToSharedRef(), ++RunIndex);
			}
			LineModel.Runs.Insert(InRun, ++RunIndex);
			if (RightRunHasText || bAlwaysKeepRightRun)
			{
				LineModel.Runs.Insert(RightRun.ToSharedRef(), ++RunIndex);
			}
		}
		else if (RunIsAfterInsertLocation)
		{
			FTextRange NewRange = RunRange;
			NewRange.Offset(NewRunText.Len());
			Run->SetTextRange(NewRange);
		}
	}

	if (!(DirtyFlags & ETextLayoutDirtyState::Layout) && !bLazyViewGeneration)
	{
		CreateLineViewForLineModel(LineModelIndex, PreviousLineViewIndex);
	}

	return true;
}

bool FTextLayout::JoinLineWithNextLine(int32 LineModelIndex)
{
	++ModelChangeCounter;

	if (!LineModels.IsValidIndex(LineModelIndex) || !LineModels.IsValidIndex(LineModelIndex + 1))
	{
		return false;
	}

	//Grab both lines we are supposed to join
	FLineModel& LineModel = LineModels[LineModelIndex];
	FLineModel& NextLineModel = LineModels[LineModelIndex + 1];

	//If the next line is empty we'll just remove it
	if (NextLineModel.Text->Len() == 0)
	{
		return RemoveLine(LineModelIndex + 1);
	}

	const int32 LineLength = LineModel.Text->Len();

	//Append the next line to the current line
	LineModel.Text->InsertAt(LineLength, NextLineModel.Text.Get());

	//Dirty the current line
	LineModel.DirtyFlags |= ELineModelDirtyState::All;
	const int32 PreviousLineViewIndex = RemoveLineViewsForLineModel(LineModelIndex); // always clear the LineView when the LineView dirty flag is added

	//Iterate through all of the next lines runs and bring them over to the current line
	for (int32 RunIndex = 0; RunIndex < NextLineModel.Runs.Num(); RunIndex++)
	{
		const TSharedRef<IRun> Run = NextLineModel.Runs[RunIndex].GetRun();
		FTextRange NewRange = Run->GetTextRange();

		if (!NewRange.IsEmpty())
		{
			NewRange.Offset(LineLength);

			Run->Move(LineModel.Text, NewRange);
			LineModel.Runs.Add(FRunModel(Run));
		}
	}

	// Remove the next line
	RemoveLine(LineModelIndex + 1);

	if (!(DirtyFlags & ETextLayoutDirtyState::Layout) && !bLazyViewGeneration)
	{
		CreateLineViewForLineModel(LineModelIndex, PreviousLineViewIndex);
	}

	return true;
}

bool FTextLayout::SplitLineAt(const FTextLocation& Location)
{
	++ModelChangeCounter;

	int32 BreakLocation = Location.GetOffset();
	int32 LineModelIndex = Location.GetLineIndex();

	if (!LineModels.IsValidIndex(LineModelIndex))
	{
		return false;
	}

	FLineModel& LineModel = LineModels[LineModelIndex];

	FLineModel LeftLineModel(MakeShareable(new FString(FString::ConstructFromPtrSize(**LineModel.Text, BreakLocation))));
	FLineModel RightLineModel(MakeShareable(new FString(FString::ConstructFromPtrSize(**LineModel.Text + BreakLocation, LineModel.Text->Len() - BreakLocation))));

	checkf(LeftLineModel.Text->Len() == BreakLocation, TEXT("Debug Source: %s"), *DebugSourceInfo.Get(FString()));

	bool RunIsToTheLeftOfTheBreakLocation = true;
	for (int32 RunIndex = 0; RunIndex < LineModel.Runs.Num(); RunIndex++)
	{
		const TSharedRef<IRun> Run = LineModel.Runs[RunIndex].GetRun();
		const FTextRange& RunRange = Run->GetTextRange();
		
		const bool bIsLastRun = RunIndex == LineModel.Runs.Num() - 1;
		if (RunRange.Contains(BreakLocation) || (bIsLastRun && RunIsToTheLeftOfTheBreakLocation))
		{
			checkf(RunIsToTheLeftOfTheBreakLocation == true, TEXT("Debug Source: %s"), *DebugSourceInfo.Get(FString()));
			RunIsToTheLeftOfTheBreakLocation = false;

			TSharedPtr<IRun> LeftRun;
			TSharedPtr<IRun> RightRun;
			if ((Run->GetRunAttributes() & ERunAttributes::SupportsText) != ERunAttributes::None)
			{
				LeftRun = Run->Clone();
				LeftRun->Move(LeftLineModel.Text, FTextRange(RunRange.BeginIndex, LeftLineModel.Text->Len()));
				
				RightRun = Run;
				RightRun->Move(RightLineModel.Text, FTextRange(0, RunRange.EndIndex - LeftLineModel.Text->Len()));
			}
			else
			{
				// Non-text runs are supposed to have a single dummy character in them
				checkf(RunRange.Len() == 1, TEXT("Debug Source: %s"), *DebugSourceInfo.Get(FString()));

				// This run doesn't support text, so we need to insert a new text run before or after the current run depending on the insertion point
				const bool bIsInsertingToTheLeft = BreakLocation == RunRange.BeginIndex;
				if (bIsInsertingToTheLeft)
				{
					// Insert the new text run to the left of the non-text run
					LeftRun = CreateDefaultTextRun(LeftLineModel.Text, FTextRange(RunRange.BeginIndex, LeftLineModel.Text->Len()));
				
					RightRun = Run;
					RightRun->Move(RightLineModel.Text, FTextRange(0, RunRange.EndIndex - LeftLineModel.Text->Len()));
				}
				else
				{
					// Insert the new text run to the right of the non-text run
					LeftRun = Run;
					LeftRun->Move(LeftLineModel.Text, FTextRange(RunRange.BeginIndex, LeftLineModel.Text->Len()));

					RightRun = CreateDefaultTextRun(RightLineModel.Text, FTextRange(0, RunRange.EndIndex - LeftLineModel.Text->Len()));
				}
			}

			LeftLineModel.Runs.Add(FRunModel(LeftRun.ToSharedRef()));
			RightLineModel.Runs.Add(FRunModel(RightRun.ToSharedRef()));
		}
		else if (RunIsToTheLeftOfTheBreakLocation)
		{
			Run->Move(LeftLineModel.Text, RunRange);
			LeftLineModel.Runs.Add(FRunModel(Run));
		}
		else
		{
			// This run is after the break, so adjust the range to match that of RHS of the split (RightLineModel)
			// We can do this by subtracting the LeftLineModel text size, since that's the LHS of the split
			FTextRange NewRange = RunRange;
			NewRange.Offset(-LeftLineModel.Text->Len());

			Run->Move(RightLineModel.Text, NewRange);
			RightLineModel.Runs.Add(FRunModel(Run));
		}
	}


	const bool bAdjustFollowingLines = false; // We don't want to shift the following lines yet

	// Then we replace the LineModel with the Left one
	LineModels[LineModelIndex] = LeftLineModel;
	FillLineModelEstimatedData(LineModelIndex, bAdjustFollowingLines);

	// And we add the Right one
	LineModels.Insert(RightLineModel, LineModelIndex + 1);
	FillLineModelEstimatedData(LineModelIndex + 1, bAdjustFollowingLines);

	// We need to delete the associated LineView and to shift the ModelIndex and the Offset of the remaining LineViews
	const int32 NextLineViewIndex = RemoveLineViewsForLineModel(LineModelIndex); // NextLineViewIndex now points to the next LineView (or -1)
	const int32 NextLineModelIndex = LineModelIndex + 2; // We want to start after the last line we inserted which is already right
	const int32 ResolvedNextLineViewIndex = ShiftLineViewModelIndices(NextLineModelIndex, NextLineViewIndex, +1); // Fix stale ModelIndices before ShiftLinesVertically reads them
	ShiftLinesVertically(NextLineModelIndex, ResolvedNextLineViewIndex);

	if (!(DirtyFlags & ETextLayoutDirtyState::Layout) && !bLazyViewGeneration)
	{
		const FInt32Range NewIndices = CreateLineViewForLineModel(LineModelIndex, NextLineViewIndex);
		check(!NewIndices.IsEmpty());
		CreateLineViewForLineModel(LineModelIndex + 1, NewIndices.GetUpperBoundValue() + 1);
	}

#if WITH_SLATE_DEBUGGING
	ensure(ValidateLineLayout());
#endif
	return true;
}

bool FTextLayout::RemoveAt( const FTextLocation& Location, int32 Count )
{
	++ModelChangeCounter;

	int32 RemoveLocation = Location.GetOffset();
	int32 LineModelIndex = Location.GetLineIndex();

	if (!LineModels.IsValidIndex(LineModelIndex))
	{
		return false;
	}

	FLineModel& LineModel = LineModels[LineModelIndex];

	//Make sure we aren't trying to remove more characters then we have
	Count = FMath::Min(Count, LineModel.Text->Len() - RemoveLocation);

	if (Count == 0)
	{
		return false;
	}

	LineModel.Text->RemoveAt(RemoveLocation, Count);
	LineModel.DirtyFlags |= ELineModelDirtyState::All;
	const int32 PreviousLineViewIndex = RemoveLineViewsForLineModel(LineModelIndex); // always clear the LineView when the LineView dirty flag is added

	const FTextRange RemoveTextRange(RemoveLocation, RemoveLocation + Count);
	for (int32 RunIndex = LineModel.Runs.Num() - 1; RunIndex >= 0; --RunIndex)
	{
		FRunModel& RunModel = LineModel.Runs[RunIndex];
		const FTextRange RunRange = RunModel.GetTextRange();

		const FTextRange IntersectedRangeToRemove = RunRange.Intersect(RemoveTextRange);
		if (IntersectedRangeToRemove.IsEmpty() && RunRange.BeginIndex >= RemoveTextRange.EndIndex)
		{
			// The whole run is contained to the right of the removal range, just adjust its range by the amount of text that was removed
			FTextRange NewRange = RunRange;
			NewRange.Offset(-Count);
			RunModel.SetTextRange(NewRange);
		}
		else if (!IntersectedRangeToRemove.IsEmpty())
		{
			const int32 RunLength = RunRange.Len();
			const int32 IntersectedLength = IntersectedRangeToRemove.Len();
			if (RunLength == IntersectedLength)
			{
				// The text for this entire run has been removed, so remove this run
				LineModel.Runs.RemoveAt(RunIndex);

				// Every line needs at least one run - if we just removed the last run for this line, add a new default text run with a zero range
				if (LineModel.Runs.Num() == 0)
				{
					TSharedRef<IRun> NewTextRun = CreateDefaultTextRun(LineModel.Text, FTextRange(0, 0));
					LineModel.Runs.Add(NewTextRun);
				}
			}
			else if (RunRange.BeginIndex > RemoveTextRange.BeginIndex)
			{
				// Some of this run has been removed, and this run is the right hand part of the removal
				// So we need to adjust the range so that we start at the removal point since the text has been removed from the beginning of this run
				const FTextRange NewRange(RemoveTextRange.BeginIndex, RunRange.EndIndex - Count);
				checkf(!NewRange.IsEmpty(), TEXT("Debug Source: %s"), *DebugSourceInfo.Get(FString()));
				RunModel.SetTextRange(NewRange);
			}
			else
			{
				// Some of this run has been removed, and this run is the left hand part of the removal
				// So we need to adjust the range by the amount of text that has been removed from the end of this run
				const FTextRange NewRange(RunRange.BeginIndex, RunRange.EndIndex - IntersectedLength);
				checkf(!NewRange.IsEmpty(), TEXT("Debug Source: %s"), *DebugSourceInfo.Get(FString()));
				RunModel.SetTextRange(NewRange);
			}

			if (RunRange.BeginIndex <= RemoveTextRange.BeginIndex)
			{
				// break since we don't need to process the runs to the left of the removal point
				break;
			}
		}
		else if(IntersectedRangeToRemove.IsEmpty() && RunRange.IsEmpty() && RemoveTextRange.Contains(RunRange.BeginIndex) && RemoveTextRange.Contains(RunRange.EndIndex))
		{
			// empty run that was inside our removed range, safe to remove
			LineModel.Runs.RemoveAt(RunIndex);
		}
	}

	if (!(DirtyFlags & ETextLayoutDirtyState::Layout) && !bLazyViewGeneration)
	{
		CreateLineViewForLineModel(LineModelIndex, PreviousLineViewIndex);
	}

	return true;
}

bool FTextLayout::RemoveLine(int32 LineModelIndex)
{
	++ModelChangeCounter;

	if (!LineModels.IsValidIndex(LineModelIndex))
	{
		return false;
	}

	// We need to delete the associated LineView and to shift the ModelIndex and the Offset of the remaining LineViews
	const int32 NextLineViewIndex = RemoveLineViewsForLineModel(LineModelIndex);
	FLineModel PreviousLineModel = MoveTemp(LineModels[LineModelIndex]);
	LineModels.RemoveAt(LineModelIndex);

	const int32 ResolvedNextLineViewIndex = ShiftLineViewModelIndices(LineModelIndex, NextLineViewIndex, -1); // Fix stale ModelIndices before ShiftLinesVertically reads them
	ShiftLinesVertically(LineModelIndex, ResolvedNextLineViewIndex);

	OnLineRemoved(PreviousLineModel);

#if WITH_SLATE_DEBUGGING
	ensure(ValidateLineLayout());
#endif
	return true;
}

void FTextLayout::AddLine( const FNewLineData& NewLine )
{
	++ModelChangeCounter;

	{
		FLineModel LineModel( NewLine.Text );
		TransformLineText(LineModel);

		Algo::Transform(NewLine.Runs, LineModel.Runs, [](const TSharedRef<IRun>& Run) { return FRunModel(Run); });

		const int32 NewIndex = LineModels.Add(MoveTemp(LineModel));
		FillLineModelEstimatedData(NewIndex);
	}

	// If our layout is clean, then we can add this new line immediately (and efficiently)
	// If our layout is dirty, then we might as well wait as the next UpdateLayout call will add it
	if (!(DirtyFlags & ETextLayoutDirtyState::Layout) && !bLazyViewGeneration)
	{
		CreateLineViewForLineModel(LineModels.Num() - 1, LineViews.Num()); // Add at the end
	}
}

void FTextLayout::AddLines( const TArray<FNewLineData>& NewLines )
{
	++ModelChangeCounter;

	LineModels.Reserve(LineModels.Num() + NewLines.Num());
	for (const FNewLineData& NewLine : NewLines)
	{
		FLineModel LineModel( NewLine.Text );
		TransformLineText(LineModel);

		Algo::Transform(NewLine.Runs, LineModel.Runs, [](const TSharedRef<IRun>& Run) { return FRunModel(Run); });

		const int32 NewIndex = LineModels.Add(MoveTemp(LineModel));
		FillLineModelEstimatedData(NewIndex);
	}

	// If our layout is clean, then we can add this new line immediately (and efficiently)
	// If our layout is dirty, then we might as well wait as the next UpdateLayout call will add it
	if (!(DirtyFlags & ETextLayoutDirtyState::Layout) && !bLazyViewGeneration)
	{
		const int32 FirstNewLineModelIndex = LineModels.Num() - NewLines.Num();
		for (FLineViewIterator LineView = FLineViewIterator::FromFirstViewOfLineModelIndex(*this, FirstNewLineModelIndex); LineView; ++LineView)
		{
			// This will generate the LineViews
		}
	}
}

void FTextLayout::ClearLines()
{
	++ModelChangeCounter;

	LineModels.Empty();
	ClearView();
	DirtyFlags |= ETextLayoutDirtyState::Layout;
}

bool FTextLayout::IsEmpty() const
{
	return (LineModels.Num() == 0 || (LineModels.Num() == 1 && LineModels[0].Text->Len() == 0));
}

int32 FTextLayout::GetLineCount() const
{
	return LineModels.Num();
}

void FTextLayout::GetAsText(FString& DisplayText, FTextOffsetLocations* const OutTextOffsetLocations) const
{
	GetAsTextAndOffsets(&DisplayText, OutTextOffsetLocations, nullptr);
}

void FTextLayout::GetAsText(FText& DisplayText, FTextOffsetLocations* const OutTextOffsetLocations) const
{
	FString DisplayString;
	GetAsText(DisplayString, OutTextOffsetLocations);
	DisplayText = FText::FromString(DisplayString);
}

void FTextLayout::GetTextOffsetLocations(FTextOffsetLocations& OutTextOffsetLocations) const
{
	GetAsTextAndOffsets(nullptr, &OutTextOffsetLocations, nullptr);
}

void FTextLayout::GetAsTextAndOffsets(FString* const OutDisplayText, FTextOffsetLocations* const OutTextOffsetLocations) const
{
	GetAsTextAndOffsets(OutDisplayText, OutTextOffsetLocations, nullptr);
}

void FTextLayout::GetAsTextAndOffsets(FString* const OutDisplayText, FTextOffsetLocations* const OutTextOffsetLocations, const TCHAR* LineTerminatorOverride) const
{
	int32 DisplayTextLength = 0;

	if (OutTextOffsetLocations)
	{
		OutTextOffsetLocations->OffsetData.Reserve(LineModels.Num());
	}

	// Allow callers (e.g. the TSF/IME text-input path) to override the platform line terminator so that the
	// flat-string offsets (ACP) use a single-character line break, keeping them in sync with what the IME expects.
	const TCHAR* const ActualLineTerminator = LineTerminatorOverride ? LineTerminatorOverride : LINE_TERMINATOR;
	const int32 LineTerminatorLength = FCString::Strlen(ActualLineTerminator);

	// Pre-size the output buffer in a single integer-only pass so the appends below don't trigger repeated
	// reallocations
	if (OutDisplayText)
	{
		int32 TotalLength = 0;
		for (int32 LineModelIndex = 0; LineModelIndex < LineModels.Num(); LineModelIndex++)
		{
			if (LineModelIndex > 0)
			{
				TotalLength += LineTerminatorLength;
			}

			for (const FRunModel& Run : LineModels[LineModelIndex].Runs)
			{
				TotalLength += Run.GetTextRange().Len();
			}
		}

		OutDisplayText->Reserve(OutDisplayText->Len() + TotalLength);
	}

	for (int32 LineModelIndex = 0; LineModelIndex < LineModels.Num(); LineModelIndex++)
	{
		const FLineModel& LineModel = LineModels[LineModelIndex];

		// Append line terminator to the end of the previous line
		if (LineModelIndex > 0)
		{
			if (OutDisplayText)
			{
				*OutDisplayText += ActualLineTerminator;
			}
			DisplayTextLength += LineTerminatorLength;
		}

		int32 LineLength = 0;
		for (int32 RunIndex = 0; RunIndex < LineModel.Runs.Num(); RunIndex++)
		{
			const FRunModel& Run = LineModel.Runs[RunIndex];
			if (OutDisplayText)
			{
				Run.AppendTextTo(*OutDisplayText);
			}
			LineLength += Run.GetTextRange().Len();
		}

		if (OutTextOffsetLocations)
		{
			OutTextOffsetLocations->OffsetData.Add(FTextOffsetLocations::FOffsetEntry(DisplayTextLength, LineLength));
		}

		DisplayTextLength += LineLength;
	}
}

int32 FTextLayout::GetFirstLineViewIndexForLineModel(int32 LineModelIndex) const
{
	// using UpperBound to be sure we get the first LineView with the given LineModel
	const int32 Index = Algo::UpperBoundBy(LineViews, LineModelIndex-1, &FLineView::ModelIndex);
	if (LineViews.IsValidIndex(Index) && LineViews[Index].ModelIndex == LineModelIndex)
	{
		return Index;
	}
	return INDEX_NONE;
}

int32 FTextLayout::GetFirstLineViewIndexAfterLineModel(int32 LineModelIndex) const
{
	// Note that UpperBound returns LineViews.Num() if not found or empty
	return Algo::UpperBoundBy(LineViews, LineModelIndex, &FLineView::ModelIndex);
}

int32 FTextLayout::GetFirstLineViewInsertionIndexForLineModel(int32 LineModelIndex) const
{
	if (LineViews.IsEmpty())
	{
		return 0;
	}

	// Note that GetFirstLineViewIndexAfterLineModel returns LineViews.Num() if not found or empty
	const int32 Index = GetFirstLineViewIndexAfterLineModel(LineModelIndex);
	if (!LineViews.IsValidIndex(Index-1) || ensure(LineViews[Index-1].ModelIndex != LineModelIndex))
	{
		return Index;
	}
	return INDEX_NONE; // The preceding LineView was generated from this LineModel
}

int32 FTextLayout::RemoveLineViewsForLineModel(int32 LineModelIndex)
{
	const float MarginWidth = Margin.GetTotalSpaceAlong<Orient_Horizontal>() * Scale;

	// Capture this line's width contribution while removing its views
	float OldLineMaxWidth = 0.f;
	const int32 LineViewIndex = GetFirstLineViewIndexForLineModel(LineModelIndex);
	if (LineViewIndex != INDEX_NONE)
	{
		while (LineViews.IsValidIndex(LineViewIndex) && LineViews[LineViewIndex].ModelIndex == LineModelIndex)
		{
			OldLineMaxWidth = FMath::Max(OldLineMaxWidth, LineViews[LineViewIndex].Size.X);
			LineViews.RemoveAt(LineViewIndex, EAllowShrinking::No);
		}
	}
	if (LineModels.IsValidIndex(LineModelIndex))
	{
		LineModels[LineModelIndex].DirtyFlags |= ELineModelDirtyState::LineView;
	}

	// If this line was driving DrawWidth, recompute it from the remaining views
	if (OldLineMaxWidth + MarginWidth >= TextLayoutSize.DrawWidth)
	{
		float MaxLineWidth = 0.f;
		for (const FLineView& View : LineViews)
		{
			MaxLineWidth = FMath::Max(MaxLineWidth, View.Size.X);
		}

		const float NewDrawWidth = MaxLineWidth + MarginWidth;
		if (NewDrawWidth != TextLayoutSize.DrawWidth)
		{
			TextLayoutSize.DrawWidth = NewDrawWidth;
		}
	}

	return LineViewIndex;
}

bool FTextLayout::ValidateLineLayout() const
{
	const float SmallNumber = 1e-8f; // we only care about pixel difference

	// Check the full EstimatedVerticalOffset chain for all models, including those without generated views.
	for (int32 ModelIndex = 0; ModelIndex < LineModels.Num(); ++ModelIndex)
	{
		const float ExpectedVerticalOffset = (ModelIndex == 0) ? 0.f : LineModels[ModelIndex - 1].GetEstimatedBottomOffset();
		if (!FMath::IsNearlyEqual(LineModels[ModelIndex].EstimatedVerticalOffset, ExpectedVerticalOffset, SmallNumber))
		{
			UE_LOGF(LogSlate, Error, "ValidateLineLayout: ModelIndex=%d EstimatedVerticalOffset=%.8f does not match ExpectedVerticalOffset=%.8f", ModelIndex, LineModels[ModelIndex].EstimatedVerticalOffset, ExpectedVerticalOffset);
			return false;
		}
	}

	// Delegate view-position checks to the range overload.
	return LineViews.IsEmpty() || ValidateLineLayout(0, LineViews.Num() - 1);
}

bool FTextLayout::ValidateLineLayout(int32 FromLineViewIndex, int32 ToLineViewIndex) const
{
	const float SmallNumber = 1e-8f; // we only care about pixel difference

	if (FromLineViewIndex == INDEX_NONE && ToLineViewIndex == INDEX_NONE)
	{
		return true;
	}
	if (!LineViews.IsValidIndex(FromLineViewIndex) || !LineViews.IsValidIndex(ToLineViewIndex))
	{
		UE_LOGF(LogSlate, Error, "ValidateLineLayout: Invalid view index range [%d, %d], LineViews.Num()=%d", FromLineViewIndex, ToLineViewIndex, LineViews.Num());
		return false;
	}

	// Check the EstimatedVerticalOffset chain for all model indices spanned by this view range,
	// including any gap models without generated views.
	for (int32 ModelIndex = LineViews[FromLineViewIndex].ModelIndex; ModelIndex <= LineViews[ToLineViewIndex].ModelIndex; ++ModelIndex)
	{
		const float ExpectedVerticalOffset = (ModelIndex == 0) ? 0.f : LineModels[ModelIndex - 1].GetEstimatedBottomOffset();
		if (!FMath::IsNearlyEqual(LineModels[ModelIndex].EstimatedVerticalOffset, ExpectedVerticalOffset, SmallNumber))
		{
			UE_LOGF(LogSlate, Error, "ValidateLineLayout: ModelIndex=%d EstimatedVerticalOffset=%.8f does not match ExpectedVerticalOffset=%.8f", ModelIndex, LineModels[ModelIndex].EstimatedVerticalOffset, ExpectedVerticalOffset);
			return false;
		}
	}

	for (int32 ViewIndex = FromLineViewIndex; ViewIndex <= ToLineViewIndex; ++ViewIndex)
	{
		const FLineView& View = LineViews[ViewIndex];
		if (!LineModels.IsValidIndex(View.ModelIndex))
		{
			UE_LOGF(LogSlate, Error, "ValidateLineLayout: ViewIndex=%d has invalid ModelIndex=%d, LineModels.Num()=%d", ViewIndex, View.ModelIndex, LineModels.Num());
			return false;
		}

		const bool bIsFirstViewOfModel = ViewIndex == 0 || LineViews[ViewIndex - 1].ModelIndex != View.ModelIndex;
		if (bIsFirstViewOfModel)
		{
			// First view of a model must anchor to its EstimatedVerticalOffset.
			if (!FMath::IsNearlyEqual(View.OffsetY, LineModels[View.ModelIndex].EstimatedVerticalOffset, SmallNumber))
			{
				UE_LOGF(LogSlate, Error, "ValidateLineLayout: ViewIndex=%d (first of ModelIndex=%d) OffsetY=%.8f does not match EstimatedVerticalOffset=%.8f", ViewIndex, View.ModelIndex, View.OffsetY, LineModels[View.ModelIndex].EstimatedVerticalOffset);
				return false;
			}

			// At a cross-model boundary between directly consecutive model indices, verify the EstimatedVerticalOffset chain.
			// Gap models (non-consecutive indices) cannot be validated here as their EstimatedVerticalOffsets may be deferred.
			if (ViewIndex > FromLineViewIndex)
			{
				const int32 PrevModelIndex = LineViews[ViewIndex - 1].ModelIndex;
				if (View.ModelIndex == PrevModelIndex + 1)
				{
					if (!FMath::IsNearlyEqual(LineModels[View.ModelIndex].EstimatedVerticalOffset, LineModels[PrevModelIndex].GetEstimatedBottomOffset(), SmallNumber))
					{
						UE_LOGF(LogSlate, Error, "ValidateLineLayout: ViewIndex=%d cross-model boundary ModelIndex=%d EstimatedVerticalOffset=%.8f does not match PrevModel GetEstimatedBottomOffset=%.8f", ViewIndex, View.ModelIndex, LineModels[View.ModelIndex].EstimatedVerticalOffset, LineModels[PrevModelIndex].GetEstimatedBottomOffset());
						return false;
					}
				}
			}
		}
		else
		{
			// Within a model, each view chains from the previous view's bottom.
			if (!FMath::IsNearlyEqual(View.OffsetY, LineViews[ViewIndex - 1].GetBottomOffset(), SmallNumber))
			{
				UE_LOGF(LogSlate, Error, "ValidateLineLayout: ViewIndex=%d OffsetY=%.8f does not match previous view GetBottomOffset=%.8f", ViewIndex, View.OffsetY, LineViews[ViewIndex - 1].GetBottomOffset());
				return false;
			}
		}
	}

	return true;
}

int32 FTextLayout::ShiftLinesVertically(int32 StartLineModelIndex, int32 StartLineViewIndex)
{
	if (StartLineViewIndex == INDEX_NONE && LineModels.IsValidIndex(StartLineModelIndex))
	{
		// We want to adjust the LineViews matching the given LineModel onwards, but they might not be generated
		StartLineViewIndex = GetFirstLineViewIndexAfterLineModel(StartLineModelIndex - 1);
	}

	// First, recompute each LineModel's EstimatedVerticalOffset from the previous model's bottom.
	// Assigning the value directly (rather than adding a height delta to the existing offset) keeps
	// it consistent with GetEstimatedBottomOffset() of the model above, without float drift.
	if (LineModels.IsValidIndex(StartLineModelIndex))
	{
		for (int32 i = StartLineModelIndex; i < LineModels.Num(); ++i)
		{
			LineModels[i].EstimatedVerticalOffset = (i == 0) ? 0.f : LineModels[i - 1].GetEstimatedBottomOffset();
		}
	}

	// Then update each LineView's OffsetY using the EstimatedVerticalOffset values just set. The first
	// view of each model uses the model's EstimatedVerticalOffset directly; later views of the same
	// model sit just below the previous view.
	if (LineViews.IsValidIndex(StartLineViewIndex))
	{
		for (int32 i = StartLineViewIndex; i < LineViews.Num(); ++i)
		{
			FLineView& LineView = LineViews[i];
			const bool bIsFirstViewOfModel = (i == 0) || (LineViews[i - 1].ModelIndex != LineView.ModelIndex);
			const float NewOffsetY = bIsFirstViewOfModel
				? LineModels[LineView.ModelIndex].EstimatedVerticalOffset
				: LineViews[i - 1].GetBottomOffset();

			const float Delta = NewOffsetY - LineView.OffsetY;
			LineView.OffsetY = NewOffsetY;
			for (const TSharedRef<ILayoutBlock>& Block : LineView.Blocks)
			{
				Block->SetLocation(Block->GetLocation() + FVector2f(0.0f, Delta));
			}
		}
	}

	UpdateTextLayoutHeight();

	return StartLineViewIndex;
}

int32 FTextLayout::ShiftLineViewModelIndices(int32 StartLineModelIndex, int32 StartLineViewIndex, int32 ModelIndexShift)
{
	if (StartLineViewIndex == INDEX_NONE && LineModels.IsValidIndex(StartLineModelIndex))
	{
		StartLineViewIndex = GetFirstLineViewIndexAfterLineModel(StartLineModelIndex - 1);
	}

	if (LineViews.IsValidIndex(StartLineViewIndex))
	{
		for (int32 i = StartLineViewIndex; i < LineViews.Num(); ++i)
		{
			LineViews[i].ModelIndex += ModelIndexShift;
		}
	}
	return StartLineViewIndex;
}

void GetRangeAsTextFromLine(FString& DisplayText, const FTextLayout::FLineModel& LineModel, const FTextRange& Range)
{
	for (int32 RunIndex = 0; RunIndex < LineModel.Runs.Num(); RunIndex++)
	{
		const FTextLayout::FRunModel& Run = LineModel.Runs[RunIndex];
		const FTextRange& RunRange = Run.GetTextRange();

		const FTextRange IntersectRange = RunRange.Intersect(Range);

		if (!IntersectRange.IsEmpty())
		{
			Run.AppendTextTo(DisplayText, IntersectRange);
		}
		else if (RunRange.BeginIndex > Range.EndIndex)
		{
			//We're past the selection range so we can stop
			break;
		}
	}
}

void FTextLayout::GetSelectionAsText(FString& DisplayText, const FTextSelection& Selection) const
{
	int32 SelectionBeginningLineIndex = Selection.GetBeginning().GetLineIndex();
	int32 SelectionBeginningLineOffset = Selection.GetBeginning().GetOffset();

	int32 SelectionEndLineIndex = Selection.GetEnd().GetLineIndex();
	int32 SelectionEndLineOffset = Selection.GetEnd().GetOffset();

	if (LineModels.IsValidIndex(SelectionBeginningLineIndex) && LineModels.IsValidIndex(SelectionEndLineIndex))
	{
		if (SelectionBeginningLineIndex == SelectionEndLineIndex)
		{
			const FTextRange SelectionRange(SelectionBeginningLineOffset, SelectionEndLineOffset);
			const FLineModel& LineModel = LineModels[SelectionBeginningLineIndex];

			GetRangeAsTextFromLine(DisplayText, LineModel, SelectionRange);
		}
		else
		{
			for (int32 LineIndex = SelectionBeginningLineIndex; LineIndex <= SelectionEndLineIndex; LineIndex++)
			{
				if (LineIndex == SelectionBeginningLineIndex)
				{
					const FLineModel& LineModel = LineModels[SelectionBeginningLineIndex];
					const FTextRange SelectionRange(SelectionBeginningLineOffset, LineModel.Text->Len());

					GetRangeAsTextFromLine(DisplayText, LineModel, SelectionRange);
				}
				else if (LineIndex == SelectionEndLineIndex)
				{
					const FLineModel& LineModel = LineModels[SelectionEndLineIndex];
					const FTextRange SelectionRange(0, SelectionEndLineOffset);

					GetRangeAsTextFromLine(DisplayText, LineModel, SelectionRange);
				}
				else
				{
					const FLineModel& LineModel = LineModels[LineIndex];
					const FTextRange SelectionRange(0, LineModel.Text->Len());

					GetRangeAsTextFromLine(DisplayText, LineModel, SelectionRange);
				}

				if (LineIndex != SelectionEndLineIndex)
				{
					DisplayText += LINE_TERMINATOR;
				}
			}
		}
	}
}

FTextSelection FTextLayout::GetGraphemeAt(const FTextLocation& Location) const
{
	const int32 LineIndex = Location.GetLineIndex();
	const int32 Offset = Location.GetOffset();

	if (!LineModels.IsValidIndex(LineIndex))
	{
		return FTextSelection();
	}

	const FLineModel& LineModel = LineModels[LineIndex];

	GraphemeBreakIterator->SetStringRef(&LineModel.Text.Get());

	const int32 PreviousBreak = (Offset < LineModel.Text->Len()) ? GraphemeBreakIterator->MoveToCandidateAfter(Offset) : GraphemeBreakIterator->ResetToEnd();
	const int32 CurrentBreak = GraphemeBreakIterator->MoveToPrevious();

	GraphemeBreakIterator->ClearString();

	if (PreviousBreak == CurrentBreak || CurrentBreak == INDEX_NONE)
	{
		return FTextSelection();
	}

	return FTextSelection(FTextLocation(LineIndex, CurrentBreak), FTextLocation(LineIndex, PreviousBreak));
}

FTextSelection FTextLayout::GetWordAt(const FTextLocation& Location) const
{
	const int32 LineIndex = Location.GetLineIndex();
	const int32 Offset = Location.GetOffset();

	if (!LineModels.IsValidIndex(LineIndex))
	{
		return FTextSelection();
	}

	const FLineModel& LineModel = LineModels[LineIndex];

	WordBreakIterator->SetStringRef(&LineModel.Text.Get());

	int32 PreviousBreak = (Offset < LineModel.Text->Len()) ? WordBreakIterator->MoveToCandidateAfter(Offset) : WordBreakIterator->ResetToEnd();
	int32 CurrentBreak = 0;

	while ((CurrentBreak = WordBreakIterator->MoveToPrevious()) != INDEX_NONE)
	{
		bool HasLetter = false;
		for (int32 Index = CurrentBreak; Index < PreviousBreak; Index++)
		{
			if (!FTextChar::IsWhitespace((*LineModel.Text)[Index]))
			{
				HasLetter = true;
				break;
			}
		}

		if (HasLetter)
		{
			break;
		}

		PreviousBreak = CurrentBreak;
	}

	WordBreakIterator->ClearString();

	if (PreviousBreak == CurrentBreak || CurrentBreak == INDEX_NONE)
	{
		return FTextSelection();
	}

	return FTextSelection(FTextLocation(LineIndex, CurrentBreak), FTextLocation(LineIndex, PreviousBreak));
}

bool FTextLayout::AreAnyFontFacesLoading() const
{
	return !LoadingFontFaces.IsEmpty();
}

void FTextLayout::SetVisibleSize(const FVector2f& InViewSize)
{
	if (ViewSize != InViewSize)
	{
		// We only dirty if the horizontal size has changed, because this can affect wrapping and justification.
		// Changes in vertical size will only affect the line view displayed, and that is handled in UpdateIfNeeded
		if (ViewSize.X != InViewSize.X)
		{
			// If the view size has changed, we may need to update our positions based on our justification
			if (bLazyViewGeneration)
			{
				DirtyAllLineModels(ELineModelDirtyState::LineView);
			}
			else
			{
				DirtyFlags |= ETextLayoutDirtyState::Layout;
			}
		}

		ViewSize = InViewSize;
	}
}

void FTextLayout::SetScaledScrollOffset(const FVector2f& InScaledScrollOffset)
{
	if (ScrollOffset != InScaledScrollOffset)
	{
		ScrollOffset = InScaledScrollOffset;
	}
}

void FTextLayout::SetLineBreakIterator( TSharedPtr<IBreakIterator> InLineBreakIterator )
{
	LineBreakIterator = MoveTemp(InLineBreakIterator);
	DirtyFlags |= ETextLayoutDirtyState::Layout;

	// Changing the line break iterator will affect the wrapping information for *all lines*
	// Clear out the entire cache so it gets regenerated on the text call to FlowLayout
	DirtyAllLineModels(ELineModelDirtyState::WrappingInformation);
}

void FTextLayout::SetMargin( const FMargin& InMargin )
{
	if ( Margin == InMargin )
	{
		return;
	}

	if (Margin.GetTotalSpaceAlong<Orient_Horizontal>() != InMargin.GetTotalSpaceAlong<Orient_Horizontal>())
	{
		// Justification offsets are computed at render time and do not require a relayout.
		// Word-wrap depends on GetWrappingDrawWidth, which subtracts the horizontal margin from WrappingWidth.
		const bool bIsWrapping = WrappingWidth > 0.0f;
		if (bIsWrapping)
		{
			if (bLazyViewGeneration)
			{
				DirtyAllLineModels(ELineModelDirtyState::LineView);
			}
			else
			{
				DirtyFlags |= ETextLayoutDirtyState::Layout;
			}
		}
	}
	Margin = InMargin;
	UpdateTextLayoutHeight();
}

void FTextLayout::SetScale( float Value )
{
	if (FMath::IsNaN(Value))
	{
		return;
	}

	ensureMsgf(Value >= SMALL_NUMBER, TEXT("FTextLayout::SetScale called with non-positive value %f; clamping to SMALL_NUMBER."), Value);
	Value = FMath::Max(SMALL_NUMBER, Value);
	if (Scale != Value)
	{
		Scale = Value;
		DirtyFlags |= ETextLayoutDirtyState::Layout;

		// Changing the scale will affect the wrapping information for *all lines*
		// Clear out the entire cache so it gets regenerated on the text call to FlowLayout
		DirtyAllLineModels(ELineModelDirtyState::WrappingInformation | ELineModelDirtyState::ShapingCache);
	}
}

void FTextLayout::SetTextShapingMethod( const ETextShapingMethod InTextShapingMethod )
{
	if ( TextShapingMethod == InTextShapingMethod )
	{
		return;
	}

	TextShapingMethod = InTextShapingMethod;
	DirtyFlags |= ETextLayoutDirtyState::Layout;

	// Changing the shaping method will affect the wrapping information for *all lines*
	// Clear out the entire cache so it gets regenerated on the text call to FlowLayout
	// Also clear our the base direction for each line, as the shaping method can affect that
	DirtyAllLineModels(ELineModelDirtyState::All);
}

void FTextLayout::SetTextFlowDirection( const ETextFlowDirection InTextFlowDirection )
{
	if ( TextFlowDirection == InTextFlowDirection )
	{
		return;
	}

	TextFlowDirection = InTextFlowDirection;
	DirtyFlags |= ETextLayoutDirtyState::Layout;

	// Changing the flow direction will affect the wrapping information for *all lines*
	// Clear out the entire cache so it gets regenerated on the text call to FlowLayout
	// Also clear our the base direction for each line, as the flow direction can affect that
	DirtyAllLineModels(ELineModelDirtyState::All);
}

void FTextLayout::SetTextOverflowPolicy(const TOptional<ETextOverflowPolicy>& InTextOverflowPolicy)
{
	if (TextOverflowPolicyOverride == InTextOverflowPolicy)
	{
		return;
	}

	TextOverflowPolicyOverride = InTextOverflowPolicy;
	DirtyFlags |= ETextLayoutDirtyState::Layout;
}

void FTextLayout::SetJustification( ETextJustify::Type Value )
{
	if ( Justification == Value )
	{
		return;
	}
	Justification = Value;
}

ETextJustify::Type FTextLayout::GetVisualJustification() const
{
	return LineViews.Num() > 0 ? CalculateLineViewVisualJustification(LineViews[0]) : GetJustification();
}

void FTextLayout::SetLineHeightPercentage( float Value )
{
	if ( LineHeightPercentage != Value )
	{
		LineHeightPercentage = Value; 
		DirtyFlags |= ETextLayoutDirtyState::Layout;
	}
}

void FTextLayout::SetApplyLineHeightToBottomLine( bool Value )
{
	ApplyLineHeightToBottomLine = Value;
}

void FTextLayout::SetWrappingWidth( float Value )
{
	const bool WasWrapping = WrappingWidth > 0.0f;
	const bool IsWrapping = Value > 0.0f;

	if ( WrappingWidth != Value )
	{
		WrappingWidth = Value; 
		DirtyFlags |= ETextLayoutDirtyState::Layout;

		if ( WasWrapping != IsWrapping )
		{
			// Changing from wrapping/not-wrapping will affect the wrapping information for *all lines*
			// Clear out the entire cache so it gets regenerated on the text call to FlowLayout
			DirtyAllLineModels(ELineModelDirtyState::WrappingInformation);
		}
	}
}

void FTextLayout::SetWrappingPolicy(ETextWrappingPolicy Value)
{
	if (WrappingPolicy != Value)
	{
		WrappingPolicy = Value;
		DirtyFlags |= ETextLayoutDirtyState::Layout;
	}
}

void FTextLayout::SetTransformPolicy(ETextTransformPolicy Value)
{
	if (TransformPolicy != Value)
	{
		TransformPolicy = Value;
		DirtyFlags |= ETextLayoutDirtyState::Layout;
	}
}

void FTextLayout::SetDebugSourceInfo(const TAttribute<FString>& InDebugSourceInfo)
{
	DebugSourceInfo = InDebugSourceInfo;
#if !UE_BUILD_SHIPPING
	DebugSourceInfo.Get(FString());
#endif	// !UE_BUILD_SHIPPING
}

UE::Slate::FDeprecateVector2DResult FTextLayout::GetSize() const
{
	return GetDrawSize() * Inverse(Scale);
}

UE::Slate::FDeprecateVector2DResult FTextLayout::GetViewSize() const
{
	return ViewSize;
}

UE::Slate::FDeprecateVector2DResult FTextLayout::GetDrawSize() const
{
	return TextLayoutSize.GetDrawSize() + (ApplyLineHeightToBottomLine ? FVector2f::Zero() : FVector2f(0.0, -OverHeight));
}

UE::Slate::FDeprecateVector2DResult FTextLayout::GetWrappedSize() const
{
	return GetWrappedDrawSize() * Inverse(Scale);
}

UE::Slate::FDeprecateVector2DResult FTextLayout::GetWrappedDrawSize() const
{
	return TextLayoutSize.GetWrappedSize() + (ApplyLineHeightToBottomLine ? FVector2f::Zero() : FVector2f(0.0, -OverHeight));
}

FTextLayout::~FTextLayout()
{

}

FTextLayout::FLineModel::FLineModel( const TSharedRef< FString >& InText )
	: Text( InText )
	, ShapedTextCache( FShapedTextCache::Create(FSlateApplication::Get().GetRenderer()->GetFontCache()))
	, Runs()
	, BreakCandidates()
	, RunRenderers()
	, TextBaseDirection( TextBiDi::ETextDirection::LeftToRight )
	, DirtyFlags( ELineModelDirtyState::All )
{
}

void FTextLayout::FRunModel::ClearCache()
{
	MeasuredRanges.Empty();
	MeasuredRangeSizes.Empty();
}

void FTextLayout::FRunModel::AppendTextTo(FString& Text) const
{
	Run->AppendTextTo(Text);
}

void FTextLayout::FRunModel::AppendTextTo(FString& Text, const FTextRange& Range) const
{
	Run->AppendTextTo(Text, Range);
}

TSharedRef< ILayoutBlock > FTextLayout::FRunModel::CreateBlock( const FBlockDefinition& BlockDefine, float InScale, const FLayoutBlockTextContext& InTextContext ) const
{
	const FTextRange& SizeRange = BlockDefine.ActualRange;

	if ( MeasuredRanges.Num() == 0 )
	{
		FTextRange RunRange = Run->GetTextRange();
		return Run->CreateBlock( BlockDefine.ActualRange.BeginIndex, BlockDefine.ActualRange.EndIndex, Run->Measure( SizeRange.BeginIndex, SizeRange.EndIndex, InScale, InTextContext ), InTextContext, BlockDefine.Renderer );
	}

	int32 StartRangeIndex = 0;
	int32 EndRangeIndex = 0;

	if ( MeasuredRanges.Num() > 16 )
	{
		if ( SizeRange.BeginIndex != 0 )
		{
			StartRangeIndex = BinarySearchForBeginIndex( MeasuredRanges, SizeRange.BeginIndex );
			check( MeasuredRanges.IsValidIndex(StartRangeIndex));
		}

		EndRangeIndex = StartRangeIndex;
		if ( StartRangeIndex != MeasuredRanges.Num() - 1 )
		{
			EndRangeIndex = BinarySearchForEndIndex( MeasuredRanges, StartRangeIndex, SizeRange.EndIndex );
			check( MeasuredRanges.IsValidIndex(EndRangeIndex));
		}
	}
	else
	{
		const int32 MaxValidIndex = MeasuredRanges.Num() - 1;

		if ( SizeRange.BeginIndex != 0 )
		{
			bool FoundBeginIndexMatch = false;
			for (; StartRangeIndex < MaxValidIndex; StartRangeIndex++)
			{
				FoundBeginIndexMatch = MeasuredRanges[ StartRangeIndex ].BeginIndex >= SizeRange.BeginIndex;
				if ( FoundBeginIndexMatch ) 
				{
					break;
				}
			}
			check( FoundBeginIndexMatch == true || StartRangeIndex == MaxValidIndex );
		}

		EndRangeIndex = StartRangeIndex;
		if ( StartRangeIndex != MaxValidIndex )
		{
			bool FoundEndIndexMatch = false;
			for (; EndRangeIndex < MeasuredRanges.Num(); EndRangeIndex++)
			{
				FoundEndIndexMatch = MeasuredRanges[ EndRangeIndex ].EndIndex >= SizeRange.EndIndex;
				if ( FoundEndIndexMatch ) 
				{
					break;
				}
			}
			check( FoundEndIndexMatch == true || EndRangeIndex == MaxValidIndex );
		}
	}

	FVector2D BlockSize( ForceInitToZero );
	if ( StartRangeIndex == EndRangeIndex )
	{
		if ( MeasuredRanges[ StartRangeIndex ].BeginIndex == SizeRange.BeginIndex && 
			MeasuredRanges[ StartRangeIndex ].EndIndex == SizeRange.EndIndex )
		{
			BlockSize += FVector2D(MeasuredRangeSizes[StartRangeIndex]);
		}
		else
		{
			BlockSize += Run->Measure( SizeRange.BeginIndex, SizeRange.EndIndex, InScale, InTextContext );
		}
	}
	else
	{
		if ( MeasuredRanges[ StartRangeIndex ].BeginIndex == SizeRange.BeginIndex )
		{
			BlockSize += FVector2D(MeasuredRangeSizes[StartRangeIndex]);
		}
		else
		{
			BlockSize += Run->Measure( SizeRange.BeginIndex, MeasuredRanges[ StartRangeIndex ].EndIndex, InScale, InTextContext );
		}

		for (int32 Index = StartRangeIndex + 1; Index < EndRangeIndex; Index++)
		{
			BlockSize.X += MeasuredRangeSizes[Index].X;
			BlockSize.Y = FMath::Max(MeasuredRangeSizes[Index].Y, BlockSize.Y);
		}

		if ( MeasuredRanges[ EndRangeIndex ].EndIndex == SizeRange.EndIndex )
		{
			BlockSize.X += MeasuredRangeSizes[EndRangeIndex].X;
			BlockSize.Y = FMath::Max(MeasuredRangeSizes[EndRangeIndex].Y, BlockSize.Y);
		}
		else
		{
			FVector2D Size = Run->Measure( MeasuredRanges[ EndRangeIndex ].BeginIndex, SizeRange.EndIndex, InScale, InTextContext );
			BlockSize.X += Size.X;
			BlockSize.Y = FMath::Max( Size.Y, BlockSize.Y );
		}
	}

	return Run->CreateBlock( BlockDefine.ActualRange.BeginIndex, BlockDefine.ActualRange.EndIndex, BlockSize, InTextContext, BlockDefine.Renderer );
}

int32 FTextLayout::FRunModel::BinarySearchForEndIndex( const TArray< FTextRange >& Ranges, int32 RangeBeginIndex, int32 EndIndex )
{
	int32 Min = RangeBeginIndex;
	int32 Mid = 0;
	int32 Max = Ranges.Num() - 1;
	while (Max >= Min)
	{
		Mid = Min + ((Max - Min) / 2);
		if ( Ranges[Mid].EndIndex == EndIndex )
		{
			return Mid; 
		}
		else if ( Ranges[Mid].EndIndex < EndIndex )
		{
			Min = Mid + 1;
		}
		else
		{
			Max = Mid - 1;
		}
	}

	return Mid;
}

int32 FTextLayout::FRunModel::BinarySearchForBeginIndex( const TArray< FTextRange >& Ranges, int32 BeginIndex )
{
	int32 Min = 0;
	int32 Mid = 0;
	int32 Max = Ranges.Num() - 1;
	while (Max >= Min)
	{
		Mid = Min + ((Max - Min) / 2);
		if ( Ranges[Mid].BeginIndex == BeginIndex )
		{
			return Mid; 
		}
		else if ( Ranges[Mid].BeginIndex < BeginIndex )
		{
			Min = Mid + 1;
		}
		else
		{
			Max = Mid - 1;
		}
	}

	return Mid;
}

int8 FTextLayout::FRunModel::GetKerning(int32 CurrentIndex, float InScale, const FRunTextContext& InTextContext) const
{
	return Run->GetKerning(CurrentIndex, InScale, InTextContext);
}

FVector2D FTextLayout::FRunModel::Measure(int32 BeginIndex, int32 EndIndex, float InScale, const FRunTextContext& InTextContext)
{
	FVector2D Size = Run->Measure(BeginIndex, EndIndex, InScale, InTextContext);

	MeasuredRanges.Add( FTextRange( BeginIndex, EndIndex ) );
	MeasuredRangeSizes.Add(Size);

	return Size;
}

int16 FTextLayout::FRunModel::GetMaxHeight(float InScale) const
{
	return Run->GetMaxHeight(InScale);
}

int16 FTextLayout::FRunModel::GetBaseLine( float InScale ) const
{
	return Run->GetBaseLine(InScale);
}

FTextRange FTextLayout::FRunModel::GetTextRange() const
{
	return Run->GetTextRange();
}

void FTextLayout::FRunModel::SetTextRange( const FTextRange& Value )
{
	Run->SetTextRange( Value );
}

void FTextLayout::FRunModel::EndLayout()
{
	Run->EndLayout();
}

void FTextLayout::FRunModel::BeginLayout()
{
	Run->BeginLayout();
}

TSharedRef< IRun > FTextLayout::FRunModel::GetRun() const
{
	return Run;
}

FTextLayout::FRunModel::FRunModel( const TSharedRef< IRun >& InRun )
	: Run( InRun )
{
	SLATE_CROSS_THREAD_CHECK();
}

int32 FTextLayout::FTextOffsetLocations::TextLocationToOffset(const FTextLocation& InLocation) const
{
	const int32 LineIndex = InLocation.GetLineIndex();
	if(LineIndex >= 0 && LineIndex < OffsetData.Num())
	{
		const FOffsetEntry& OffsetEntry = OffsetData[LineIndex];
		return OffsetEntry.FlatStringIndex + InLocation.GetOffset();
	}
	return INDEX_NONE;
}

FTextLocation FTextLayout::FTextOffsetLocations::OffsetToTextLocation(const int32 InOffset) const
{
	for(int32 OffsetEntryIndex = 0; OffsetEntryIndex < OffsetData.Num(); ++OffsetEntryIndex)
	{
		const FOffsetEntry& OffsetEntry = OffsetData[OffsetEntryIndex];
		const FTextRange FlatLineRange(OffsetEntry.FlatStringIndex, OffsetEntry.FlatStringIndex + OffsetEntry.DocumentLineLength);
		if(FlatLineRange.InclusiveContains(InOffset))
		{
			const int32 OffsetWithinLine = InOffset - OffsetEntry.FlatStringIndex;
			return FTextLocation(OffsetEntryIndex, OffsetWithinLine);
		}
	}
	return FTextLocation();
}

int32 FTextLayout::FTextOffsetLocations::GetTextLength() const
{
	if(OffsetData.Num())
	{
		const FOffsetEntry& OffsetEntry = OffsetData.Last();
		return OffsetEntry.FlatStringIndex + OffsetEntry.DocumentLineLength;
	}
	return 0;
}

