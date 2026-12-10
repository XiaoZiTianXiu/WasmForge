// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DragOperations/CurveEditorDragOperation_MoveKeys.h"

#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "CoreTypes.h"
#include "CurveEditor.h"
#include "CurveEditorScreenSpace.h"
#include "CurveEditorSelection.h"
#include "CurveModel.h"
#include "HAL/PlatformCrt.h"
#include "Internationalization/Internationalization.h"
#include "Internationalization/Text.h"
#include "Math/NumericLimits.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/AssertionMacros.h"
#include "SCurveEditorView.h"
#include "ScopedTransaction.h"
#include "Modification/Utils/ScopedCurveChange.h"
#include "Modification/Utils/ScopedKeyMoveContext.h"
#include "Templates/Tuple.h"
#include "Templates/UniquePtr.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/UnrealType.h"

struct FPointerEvent;

void FCurveEditorDragOperation_MoveKeys::OnInitialize(FCurveEditor* InCurveEditor, const TOptional<FCurvePointHandle>& InCardinalPoint)
{
	CurveEditor = InCurveEditor;
	CardinalPoint = InCardinalPoint;
}

void FCurveEditorDragOperation_MoveKeys::OnBeginDrag(FVector2D InitialPosition, FVector2D CurrentPosition, const FPointerEvent& MouseEvent)
{
	using namespace UE::CurveEditor;
	
	ScopedKeyChange.Emplace(
		FCurvesSnapshotBuilder(CurveEditor->AsShared(), ECurveChangeFlags::MoveKeysAndRemoveStackedKeys)
		.TrackSelectedCurves()
		);

	KeysByCurve.Reset();
	CurveEditor->SuppressBoundTransformUpdates(true);

	LastMousePosition = CurrentPosition;

	for (const TTuple<FCurveModelID, FKeyHandleSet>& Pair : CurveEditor->GetSelection().GetAll())
	{
		FCurveModelID CurveID = Pair.Key;
		FCurveModel*  Curve   = CurveEditor->FindCurve(CurveID);

		if (ensureAlways(Curve))
		{
			TArrayView<const FKeyHandle> Handles = Pair.Value.AsArray();

			FKeyData& KeyData = KeysByCurve.Emplace_GetRef(CurveID);
			KeyData.Handles = TArray<FKeyHandle>(Handles.GetData(), Handles.Num());

			KeyData.StartKeyPositions.SetNumZeroed(KeyData.Handles.Num());
			Curve->GetKeyPositions(KeyData.Handles, KeyData.StartKeyPositions);

			KeyData.InitialDragTransform = Curve->GetCurveTransform();
			KeyData.LastDraggedKeyPositions = KeyData.StartKeyPositions;

			// Freeze each key's snap-exempt role for the whole drag (mirrors FChannelKeyRangeCache::CacheSnapExemptions):
			// a companion's role is fixed at drag start, so this avoids re-evaluating ShouldPrevent every tick.
			KeyData.ShouldSnapInputByKey.SetNumUninitialized(KeyData.Handles.Num());
			for (int32 KeyIndex = 0; KeyIndex < KeyData.Handles.Num(); ++KeyIndex)
			{
				KeyData.ShouldSnapInputByKey[KeyIndex] = Curve->ShouldSnapKeyInput(KeyData.Handles[KeyIndex]);
			}
		}
	}

	SnappingState.Reset();
}

void FCurveEditorDragOperation_MoveKeys::OnDrag(FVector2D InitialPosition, FVector2D CurrentPosition, const FPointerEvent& MouseEvent)
{
	// OnDrag may be called multiple times in the same frame. We'll accumulate the end position and process it in OnFinishedPointerInput.
	GetOrAddAccumulatedMouseMovement(InitialPosition).EndMousePosition = CurveEditor->GetAxisSnap().GetSnappedPosition(
		InitialPosition, LastMousePosition, CurrentPosition, MouseEvent, SnappingState
		);
	LastMousePosition = CurrentPosition;
}

void FCurveEditorDragOperation_MoveKeys::OnFinishedPointerInput()
{
	// OnFinishedPointerInput is called once the engine is done pumping messages.
	if (AccumulatedMouseMovement)
	{
		UpdateFromDrag(AccumulatedMouseMovement->InitialPosition, AccumulatedMouseMovement->EndMousePosition);
		AccumulatedMouseMovement.Reset();
	}
}

void FCurveEditorDragOperation_MoveKeys::OnCancelDrag()
{
	ICurveEditorKeyDragOperation::OnCancelDrag();

	for (FKeyData& KeyData : KeysByCurve)
	{
		if (FCurveModel* Curve = CurveEditor->FindCurve(KeyData.CurveID))
		{
			FTransform2d InverseInitialDragTransform = KeyData.InitialDragTransform.Inverse();
			for (FKeyPosition& Position : KeyData.StartKeyPositions)
			{
				Position = Position.Transform(InverseInitialDragTransform);
			}

			// A cancel writes every key back to its start (no move context): companions are restored directly
			// rather than deferred to the switch key as a live move would.
			Curve->SetKeyPositions(KeyData.Handles, KeyData.StartKeyPositions, EPropertyChangeType::ValueSet);
		}
	}

	CurveEditor->SuppressBoundTransformUpdates(false);

	ScopedKeyChange->Cancel();
	ScopedKeyChange.Reset();
}

void FCurveEditorDragOperation_MoveKeys::OnEndDrag(FVector2D InitialPosition, FVector2D CurrentPosition, const FPointerEvent& MouseEvent)
{
	ICurveEditorKeyDragOperation::OnEndDrag(InitialPosition, CurrentPosition, MouseEvent);

	// Publish the move so each SetKeyPositions drops companions the co-moving switch key already relocates,
	// instead of fighting that relocation and forcing a corrective compensation.
	const UE::CurveEditor::FScopedKeyMoveContext Move(CurveEditor->AsWeak(), BuildMoveEntries());

	for (const FKeyData& KeyData : KeysByCurve)
	{
		if (FCurveModel* Curve = CurveEditor->FindCurve(KeyData.CurveID))
		{
			Curve->SetKeyPositions(KeyData.Handles, KeyData.LastDraggedKeyPositions, EPropertyChangeType::ValueSet);
		}
	}

	CurveEditor->SuppressBoundTransformUpdates(false);

	ScopedKeyChange.Reset();
}

FCurveEditorDragOperation_MoveKeys::FAccumulatedMouseMovement& FCurveEditorDragOperation_MoveKeys::GetOrAddAccumulatedMouseMovement(
	const FVector2D& InitialPosition
	)
{
	if (!AccumulatedMouseMovement)
	{
		AccumulatedMouseMovement.Emplace(InitialPosition);
	}
	return *AccumulatedMouseMovement;
}

void FCurveEditorDragOperation_MoveKeys::UpdateFromDrag(const FVector2D& InitialPosition, const FVector2D& MousePosition)
{
	// Two passes: writing one curve can relocate keys on OTHER curves (a switch key carries its companions), so
	// compute every target from the untouched snapshot first, then apply - else a write moves data before it is read.

	// Pass 1: compute and cache each curve's new key positions; write nothing yet.
	TArray<TArray<FKeyPosition>> NewKeyPositionsByCurve;
	NewKeyPositionsByCurve.SetNum(KeysByCurve.Num());

	for (int32 CurveIndex = 0; CurveIndex < KeysByCurve.Num(); ++CurveIndex)
	{
		FKeyData& KeyData = KeysByCurve[CurveIndex];

		const SCurveEditorView* View = CurveEditor->FindFirstInteractiveView(KeyData.CurveID);
		if (!View)
		{
			continue;
		}

		FCurveModel* Curve = CurveEditor->FindCurve(KeyData.CurveID);
		if (!ensureAlways(Curve))
		{
			continue;
		}

		FCurveEditorScreenSpace CurveSpace = View->GetCurveSpace(KeyData.CurveID);

		double DeltaInput = (MousePosition.X - InitialPosition.X) / CurveSpace.PixelsPerInput();
		double DeltaOutput = -(MousePosition.Y - InitialPosition.Y) / CurveSpace.PixelsPerOutput();

		TArray<FKeyPosition>& NewKeyPositionScratch = NewKeyPositionsByCurve[CurveIndex];
		NewKeyPositionScratch.Reset();
		NewKeyPositionScratch.Reserve(KeyData.StartKeyPositions.Num());

		FCurveSnapMetrics SnapMetrics = CurveEditor->GetCurveSnapMetrics(KeyData.CurveID);

		// Transform by the inverse curve transform to put the start positions in view space
		FTransform2d CurveTransform               = Curve->GetCurveTransform();
		FTransform2d InverseInitialCurveTransform = KeyData.InitialDragTransform.Inverse();

		if (CardinalPoint.IsSet())
		{
			for (int KeyIndex = 0; KeyIndex < KeyData.StartKeyPositions.Num(); ++KeyIndex)
			{
				FKeyHandle KeyHandle = KeyData.Handles[KeyIndex];
				if (CardinalPoint->KeyHandle == KeyHandle)
				{
					FKeyPosition StartPosition = KeyData.StartKeyPositions[KeyIndex].Transform(InverseInitialCurveTransform);

					// Skip time-snap on a grabbed key its section forbids snapping (a switch-boundary companion):
					// snapping the delta would yank the sub-frame key up a full tick onto its on-frame partner.
					if (View->IsTimeSnapEnabled() && KeyData.ShouldSnapInputByKey[KeyIndex])
					{
						DeltaInput = SnapMetrics.SnapInputSeconds(StartPosition.InputValue + DeltaInput) - StartPosition.InputValue;
					}

					// If view is not absolute, snap based on the key that was grabbed, not all keys individually.
					if (View->IsValueSnapEnabled() && View->ViewTypeID != ECurveEditorViewID::Absolute)
					{
						DeltaOutput = SnapMetrics.SnapOutput(StartPosition.OutputValue + DeltaOutput) - StartPosition.OutputValue;
					}

					break;
				}
			}
		}
		for (int32 KeyIndex = 0; KeyIndex < KeyData.StartKeyPositions.Num(); ++KeyIndex)
		{
			FKeyPosition StartPosition = KeyData.StartKeyPositions[KeyIndex];
			StartPosition = StartPosition.Transform(InverseInitialCurveTransform);

			StartPosition.InputValue += DeltaInput;
			StartPosition.OutputValue += DeltaOutput;

			// Snap each key's absolute time unless its section forbids it: a switch-boundary companion keeps its
			// exact sub-frame tick so the rigid T / T-1 pair is not collapsed onto one frame.
			if (View->IsTimeSnapEnabled() && KeyData.ShouldSnapInputByKey[KeyIndex])
			{
				StartPosition.InputValue = SnapMetrics.SnapInputSeconds(StartPosition.InputValue);
			}

			// Snap value keys individually if view mode is absolute.
			if (View->ViewTypeID == ECurveEditorViewID::Absolute)
			{
				StartPosition.OutputValue = View->IsValueSnapEnabled() ? SnapMetrics.SnapOutput(StartPosition.OutputValue) : StartPosition.OutputValue;
			}

			NewKeyPositionScratch.Add(StartPosition.Transform(CurveTransform));
		}
	}

	// Pass 2: apply the cached targets. Re-find each curve fresh (a prior write can rebuild another curve's model);
	// empty entries are skipped. Publishing the move lets each write drop companions the switch key already relocated.
	const UE::CurveEditor::FScopedKeyMoveContext Move(CurveEditor->AsWeak(), BuildMoveEntries());

	for (int32 CurveIndex = 0; CurveIndex < KeysByCurve.Num(); ++CurveIndex)
	{
		FKeyData& KeyData = KeysByCurve[CurveIndex];
		const TArray<FKeyPosition>& NewKeyPositionScratch = NewKeyPositionsByCurve[CurveIndex];
		if (NewKeyPositionScratch.Num() == 0)
		{
			continue;
		}

		FCurveModel* Curve = CurveEditor->FindCurve(KeyData.CurveID);
		if (!Curve)
		{
			continue;
		}

		Curve->SetKeyPositions(KeyData.Handles, NewKeyPositionScratch, EPropertyChangeType::Interactive);

		// Refresh the last-dragged snapshot so a dropped companion reads back where the switch key put it, keeping
		// this array aligned with KeyData.Handles for OnEndDrag.
		Curve->GetKeyPositions(KeyData.Handles, KeyData.LastDraggedKeyPositions);
	}
}

TArray<UE::CurveEditor::FKeyMoveEntry> FCurveEditorDragOperation_MoveKeys::BuildMoveEntries() const
{
	TArray<UE::CurveEditor::FKeyMoveEntry> Entries;
	Entries.Reserve(KeysByCurve.Num());

	for (const FKeyData& KeyData : KeysByCurve)
	{
		UE::CurveEditor::AppendMoveEntry(Entries, KeyData.CurveID, KeyData.Handles);
	}

	return Entries;
}
