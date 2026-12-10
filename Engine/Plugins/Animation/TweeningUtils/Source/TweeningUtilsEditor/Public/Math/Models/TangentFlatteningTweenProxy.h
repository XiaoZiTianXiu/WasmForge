// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CurveEditor.h"
#include "Math/Models/TweenModel.h"
#include "Misc/Attribute.h"
#include "Misc/Mirror/TangentSelectionFlattener.h"
#include <type_traits>

#include "Misc/Mirror/TangentSingleKeyFlattener.h"

namespace UE::TweeningUtilsEditor
{
/**
 * This class squishes the curves based on how much the tween function squishes the keys vertically.
 * The squishing is achieved by interpolating the tangents to 0.
 */
template<typename TBase> requires std::is_base_of_v<FTweenModel, TBase>
class TTangentFlatteningTweenProxy : public TBase
{
public:

	template<typename... TArg>
	explicit TTangentFlatteningTweenProxy(TAttribute<TWeakPtr<FCurveEditor>> WeakCurveEditorAttr, TArg&&... Arg)
		: TBase(Forward<TArg>(Arg)...)
		, WeakCurveEditor(MoveTemp(WeakCurveEditorAttr))
	{
		check(WeakCurveEditorAttr.IsBound() || WeakCurveEditorAttr.IsSet());
	}

	//~ Begin FTweenModel Interface
	virtual void StartBlendOperation() override
	{
		TBase::StartBlendOperation();
		
		if (const TSharedPtr<FCurveEditor> CurveEditorPin = WeakCurveEditor.Get().Pin())
		{
			TangentTweener.ResetFromSelection(*CurveEditorPin);
			// Anchor the single-key flattener to the tween's fixed neighbor (if any) so ComputeMirroringParallel uses
			// its well-behaved same-side path for either neighbor; otherwise it keeps the default left-preferred anchor.
			SingleKeyTangentTweener.ResetFromSelection(*CurveEditorPin, GetForcedFlattenSide());
		}
	}
	virtual void BlendValues(float InNormalizedValue) override
	{
		using namespace CurveEditor;
		
		TBase::BlendValues(InNormalizedValue);
		if (const TSharedPtr<FCurveEditor> CurveEditorPin = WeakCurveEditor.Get().Pin())
		{
			const double FinalBlendValue = TBase::ScaleBlendValue(InNormalizedValue);
			
			// Conceptually, we've got two horizontal, parallel edges: the top one, which moves InNormalizedValue goes from 0 to +/- 1, and the bottom edge at 0.
			// The tangents move depending on the edge relative distance. During overshoot mode, if the value exceeds +/- 1, the top edge has crossed the 0 edge.
			const bool bIsOvershooting = FMath::Abs(FinalBlendValue) > 1.f;
			const bool bTopEdgeHasCrossedBottomEdge = bIsOvershooting;
			TangentTweener.ComputeMirroringParallel(*CurveEditorPin, bTopEdgeHasCrossedBottomEdge);
			
			// By default the pivot follows the slider's sign, but some tweens (e.g. Scale From Neighbor) always pivot
			// toward one fixed neighbor regardless of drag direction. GetForcedFlattenSide reports that policy; the
			// flattener was anchored to the same side in StartBlendOperation so both signs stay on its same-side path.
			const ESide NeighborToBlendTowards = GetForcedFlattenSide().Get(FinalBlendValue < 0.f ? ESide::Left : ESide::Right);
			SingleKeyTangentTweener.ComputeMirroringParallel(*CurveEditorPin, NeighborToBlendTowards);
		}
	}
	//~ Begin FTweenModel Interface

private:

	/**
	 * @return The fixed neighbor the active tween always flattens tangents toward, or unset when the pivot should
	 * follow the slider's sign. Used both to anchor the flattener and to choose the per-blend mirror target.
	 */
	TOptional<CurveEditor::ESide> GetForcedFlattenSide() const
	{
		switch (TBase::GetTangentFlattenSide())
		{
		case ETweenTangentFlattenSide::Left:	return CurveEditor::ESide::Left;
		case ETweenTangentFlattenSide::Right:	return CurveEditor::ESide::Right;
		default:								return {};
		}
	}

	/** Needed as arg for TangentTweener. */
	const TAttribute<TWeakPtr<FCurveEditor>> WeakCurveEditor;
	/** Implements the logic for flattening tangents of consecutive keys. */
	CurveEditor::FTangentSelectionFlattener TangentTweener;
	/** Implements logic for flattening tangents of single keys */
	CurveEditor::FTangentSingleKeyFlattener SingleKeyTangentTweener;
};
}

