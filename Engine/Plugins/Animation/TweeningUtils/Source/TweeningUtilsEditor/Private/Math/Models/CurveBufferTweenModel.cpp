// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Math/Models/CurveBufferTweenModel.h"

#include "CurveEditor.h"
#include "CurveEditorSelection.h"
#include "CurveModel.h"

namespace UE::TweeningUtilsEditor
{

FCurveBufferTweenModel::FCurveBufferTweenModel(TAttribute<TWeakPtr<FCurveEditor>> InWeakCurveEditor)
	: WeakCurveEditor(MoveTemp(InWeakCurveEditor))
{}

void FCurveBufferTweenModel::StartBlendOperation()
{
	TargetCurves.Reset();
	KeysToBlend.Reset();
	OriginalKeyState.Reset();
	bLastBlendApplied = false;

	const TSharedPtr<FCurveEditor> CurveEditor = WeakCurveEditor.Get().Pin();
	if (!CurveEditor)
	{
		return;
	}

	// Context-aware target selection: blend the selected keys if there are any, otherwise every key of every drawn curve.
	const TMap<FCurveModelID, FKeyHandleSet>& KeySelection = CurveEditor->Selection.GetAll();
	if (KeySelection.Num() > 0)
	{
		for (const TPair<FCurveModelID, FKeyHandleSet>& Pair : KeySelection)
		{
			TargetCurves.Add(Pair.Key);
			KeysToBlend.Add(Pair.Key, TArray<FKeyHandle>(Pair.Value.AsArray()));
		}
	}
	else
	{
		// No keys selected: blend all curves over all of their keys (leave KeysToBlend empty for those curves).
		TargetCurves = CurveEditor->GetEditedCurves();
	}

	// Snapshot the affected keys' positions up front so every BlendValues blends relative to the pre-drag original
	// rather than the already-blended state from the previous slider position.
	for (const FCurveModelID& CurveId : TargetCurves)
	{
		FCurveModel* Curve = CurveEditor->FindCurve(CurveId);
		if (!Curve)
		{
			continue;
		}

		FCurveSnapshot Snapshot;
		const TArray<FKeyHandle>* Keys = KeysToBlend.Find(CurveId);
		Snapshot.Handles = Keys ? *Keys : Curve->GetAllKeys();
		Snapshot.Positions.SetNum(Snapshot.Handles.Num());
		Curve->GetKeyPositions(Snapshot.Handles, Snapshot.Positions);
		OriginalKeyState.Add(CurveId, MoveTemp(Snapshot));
	}
}

void FCurveBufferTweenModel::StopBlendOperation()
{
	TargetCurves.Reset();
	KeysToBlend.Reset();
	OriginalKeyState.Reset();
}

void FCurveBufferTweenModel::BlendValues(float InNormalizedValue)
{
	const TSharedPtr<FCurveEditor> CurveEditor = WeakCurveEditor.Get().Pin();
	if (!CurveEditor)
	{
		return;
	}

	// Restore the pre-drag values first so the blend is always measured from the original, keeping the slider idempotent.
	for (const TPair<FCurveModelID, FCurveSnapshot>& Pair : OriginalKeyState)
	{
		if (FCurveModel* Curve = CurveEditor->FindCurve(Pair.Key))
		{
			Curve->SetKeyPositions(Pair.Value.Handles, Pair.Value.Positions);
		}
	}

	// Signed weight: positive blends toward the buffer (1 == fully buffer), negative blends away from it.
	const double Weight = ScaleBlendValue(InNormalizedValue);
	bLastBlendApplied = CurveEditor->BlendBufferedCurves(TargetCurves, Weight, KeysToBlend);
}

bool FCurveBufferTweenModel::HasBlendTarget() const
{
	const TSharedPtr<FCurveEditor> CurveEditor = WeakCurveEditor.Get().Pin();
	return !TargetCurves.IsEmpty() && CurveEditor.IsValid() && CurveEditor->GetNumBufferedCurves() > 0;
}

bool FCurveBufferTweenModel::DidBlend() const
{
	return bLastBlendApplied;
}

} // namespace UE::TweeningUtilsEditor
