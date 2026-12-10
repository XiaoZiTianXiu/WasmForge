// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SelectionUtils.h"

#include "CurveEditor.h"
#include "CurveEditorTrace.h"
#include "ITimeSlider.h"
#include "Modification/Keys/Data/CurveKeyDataMap.h"
#include "SCurveEditor.h"
#include "Selection/ScopedSelectionChangeEventSuppression.h"

namespace UE::CurveEditor
{
namespace SelectionUtilsPrivate
{
static bool CleanseSingle(
	const TSharedRef<FCurveEditor>& InCurveEditor, FCurveEditorSelection& InSelection,
	const FCurveModelID& InModelId, const FKeyHandleSet& InSet
	)
{
	SCOPED_CURVE_EDITOR_TRACE(CleanseSingle);
	
	FCurveModel* CurveModel = InCurveEditor->FindCurve(InModelId);

	// If the entire curve was removed, just dump that out of the selection set.
	if (!CurveModel)
	{
		InSelection.Remove(InModelId);
		return true;
	}
	// Get all of the key handles from this curve.
	const TArray<FKeyHandle> KeyHandles = CurveModel->GetAllKeys();

	// The set handles will be mutated as we remove things so we need a copy that we can iterate through.
	const TConstArrayView<FKeyHandle> SelectedHandles = InSet.AsArray();
	const TArray<FKeyHandle> NonMutableArray(SelectedHandles.GetData(), SelectedHandles.Num());

	bool bContainedStaleKeys = false;
	for (const FKeyHandle& Handle : NonMutableArray)
	{
		// Check to see if our curve model contains this handle still.
		if (!KeyHandles.Contains(Handle))
		{
			InSelection.Remove(InModelId, ECurvePointType::Key, Handle);
			bContainedStaleKeys = true;
		}
	}
	return bContainedStaleKeys;
}

/** Returns the live key nearest InTargetTimeSeconds within InToleranceSeconds (nearest wins), or none. */
static TOptional<FKeyHandle> FindLiveKeyNearTime(
	TConstArrayView<FKeyHandle> InLiveHandles, TConstArrayView<FKeyPosition> InLivePositions,
	const double InTargetTimeSeconds, const double InToleranceSeconds
	)
{
	TOptional<FKeyHandle> BestHandle;
	double BestDelta = InToleranceSeconds;
	for (int32 Index = 0; Index < InLiveHandles.Num(); ++Index)
	{
		const double Delta = FMath::Abs(InLivePositions[Index].InputValue - InTargetTimeSeconds);
		if (Delta <= BestDelta)
		{
			BestDelta = Delta;
			BestHandle = InLiveHandles[Index];
		}
	}
	return BestHandle;
}
}

ECleanseResult CleanseSelection(
	const TSharedRef<FCurveEditor>& InCurveEditor, FCurveEditorSelection& InSelection
	)
{
	SCOPED_CURVE_EDITOR_TRACE(CleanseSelection);
	// Minor optimization to reduce selection changed calls
	const FScopedSelectionChangeEventSuppression SuppressSelectionEvents(InCurveEditor);

	bool bHadStaleCurvesOrKeys = false;
	TMap<FCurveModelID, FKeyHandleSet> SelectionSet = InSelection.GetAll();
	for (const TPair<FCurveModelID, FKeyHandleSet>& Set : SelectionSet)
	{
		bHadStaleCurvesOrKeys |= SelectionUtilsPrivate::CleanseSingle(InCurveEditor, InSelection, Set.Key, Set.Value);
	}

	return bHadStaleCurvesOrKeys ? ECleanseResult::HadStaleKeys : ECleanseResult::NoStaleKeys;
}

ECleanseResult CleanseSelection(
	const TSharedRef<FCurveEditor>& InCurveEditor, FCurveEditorSelection& InSelection, TConstArrayView<FCurveModelID> InOnlyTheseCurves
	)
{
	SCOPED_CURVE_EDITOR_TRACE(CleanseSelection);
	// Minor optimization to reduce selection changed calls
	const FScopedSelectionChangeEventSuppression SuppressSelectionEvents(InCurveEditor);
	
	bool bHadStaleCurvesOrKeys = false;
	for (const FCurveModelID& CurveId : InOnlyTheseCurves)
	{
		if (const FKeyHandleSet* Set = InSelection.FindForCurve(CurveId))
		{
			bHadStaleCurvesOrKeys |= SelectionUtilsPrivate::CleanseSingle(InCurveEditor, InSelection, CurveId, *Set);
		}
	}
	
	return bHadStaleCurvesOrKeys ? ECleanseResult::HadStaleKeys : ECleanseResult::NoStaleKeys;
}

void RetargetSelectionToLiveKeysAtSameTime(
	const TSharedRef<FCurveEditor>& InCurveEditor, FCurveEditorSelection& InSelection,
	const FCurveModelID& InModelId, const FCurveKeyData& InRemovedKeys
	)
{
	SCOPED_CURVE_EDITOR_TRACE(RetargetSelectionToLiveKeysAtSameTime);

	FCurveModel* CurveModel = InCurveEditor->FindCurve(InModelId);
	// Need the curve plus index-aligned handle+time arrays for the removed keys; otherwise leave everything to CleanseSelection.
	if (!CurveModel || !InRemovedKeys.HasKeyPositions() || InRemovedKeys.KeyPositions.Num() != InRemovedKeys.KeyHandles.Num())
	{
		return;
	}

	const FKeyHandleSet* SelectedSet = InSelection.FindForCurve(InModelId);
	if (!SelectedSet)
	{
		return;
	}

	// Snapshot handle -> point type BEFORE mutating: InSelection.Add below can realloc this curve's FKeyHandleSet,
	// dangling any view into it. The stored point type also preserves a tangent selection on a removed key.
	TMap<FKeyHandle, ECurvePointType> SelectedPointTypes;
	{
		const TConstArrayView<FKeyHandle> SelectedHandles = SelectedSet->AsArray();
		SelectedPointTypes.Reserve(SelectedHandles.Num());
		for (const FKeyHandle Handle : SelectedHandles)
		{
			SelectedPointTypes.Add(Handle, SelectedSet->PointType(Handle));
		}
	}

	// A re-add / drag-over lands on the EXACT removed frame (delta ~= 0); the sub-tick companion sits a full tick
	// away and must NOT be grabbed. Half a tick admits the former, excludes the latter; no time base -> exact match.
	double ToleranceSeconds = 0.0;
	if (const TSharedPtr<ITimeSliderController> TimeSliderController = InCurveEditor->GetTimeSliderController())
	{
		ToleranceSeconds = 0.5 * TimeSliderController->GetTickResolution().AsInterval();
	}

	// Resolve the live keys once for the whole curve.
	const TArray<FKeyHandle> LiveHandles = CurveModel->GetAllKeys();
	TArray<FKeyPosition> LivePositions;
	LivePositions.SetNum(LiveHandles.Num());
	CurveModel->GetKeyPositions(LiveHandles, LivePositions);

	for (int32 Index = 0; Index < InRemovedKeys.KeyHandles.Num(); ++Index)
	{
		const ECurvePointType* PointType = SelectedPointTypes.Find(InRemovedKeys.KeyHandles[Index]);
		if (!PointType)
		{
			// This removed key was not selected; nothing to transfer.
			continue;
		}

		const double RemovedTimeSeconds = InRemovedKeys.KeyPositions[Index].InputValue;
		const TOptional<FKeyHandle> LiveHandle = SelectionUtilsPrivate::FindLiveKeyNearTime(
			LiveHandles, LivePositions, RemovedTimeSeconds, ToleranceSeconds
			);
		if (!LiveHandle.IsSet())
		{
			// Nothing now occupies that time (the key genuinely moved away) - leave it for CleanseSelection to drop.
			continue;
		}

		// Idempotent if the live key is already selected (e.g. dragging one key onto another already-selected key).
		InSelection.Add(InModelId, *PointType, *LiveHandle);
	}
}

TMap<FCurveModelID, FKeyHandleSet> ResolveSelectedOrRelativeKeys(const FCurveEditor& InCurveEditor)
{
	TMap<FCurveModelID, FKeyHandleSet> CurvesToKeys = InCurveEditor.GetSelection().GetAll();
	if (!CurvesToKeys.IsEmpty())
	{
		return CurvesToKeys;
	}

	const TSharedPtr<ITimeSliderController> TimeSliderController = InCurveEditor.GetTimeSliderController();
	if (!TimeSliderController.IsValid())
	{
		return CurvesToKeys;
	}

	const FFrameRate TickResolution = TimeSliderController->GetTickResolution();
	const double CurrentTime = TickResolution.AsSeconds(TimeSliderController->GetScrubPosition());

	for (const FCurveModelID CurveID : InCurveEditor.GetEditedCurves())
	{
		const FCurveModel* const Curve = InCurveEditor.FindCurve(CurveID);
		if (!Curve)
		{
			continue;
		}

		const TArray<FKeyHandle> AllKeyHandles = Curve->GetAllKeys();
		if (AllKeyHandles.IsEmpty())
		{
			continue;
		}

		TArray<FKeyPosition> KeyPositions;
		KeyPositions.SetNum(AllKeyHandles.Num());
		Curve->GetKeyPositions(AllKeyHandles, KeyPositions);

		TArray<FKeyHandle> RelativeKeyHandles;

		for (int32 KeyIndex = 0; KeyIndex < KeyPositions.Num(); ++KeyIndex)
		{
			if (KeyPositions[KeyIndex].InputValue > CurrentTime)
			{
				RelativeKeyHandles.Add(AllKeyHandles[KeyIndex]);
			}
		}

		if (!RelativeKeyHandles.IsEmpty())
		{
			FKeyHandleSet& KeyHandleSet = CurvesToKeys.Add(CurveID);
			KeyHandleSet.Replace(RelativeKeyHandles, ECurvePointType::Key);
		}
	}

	return CurvesToKeys;
}

} // namespace UE::CurveEditor
