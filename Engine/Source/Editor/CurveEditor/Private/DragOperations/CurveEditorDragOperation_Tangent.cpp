// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CurveEditorDragOperation_Tangent.h"

#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "CoreTypes.h"
#include "CurveEditor.h"
#include "CurveEditorHelpers.h"
#include "CurveEditorScreenSpace.h"
#include "CurveEditorSelection.h"
#include "CurveEditorSettings.h"
#include "CurveModel.h"
#include "Curves/RichCurve.h"
#include "HAL/PlatformCrt.h"
#include "Input/Events.h"
#include "Internationalization/Internationalization.h"
#include "Internationalization/Text.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/AssertionMacros.h"
#include "Misc/EnumClassFlags.h"
#include "SCurveEditorView.h"
#include "ScopedTransaction.h"
#include "Templates/Tuple.h"
#include "Templates/UniquePtr.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/UnrealType.h"

namespace CurveEditorDragOperation
{
	/** Rotation room in radians on each side, before a handle reaches the vertical axis. */
	struct FTangentRotationRoom
	{
		double CounterClockwise = 0.0;
		double Clockwise = 0.0;
	};

	/** Rotates a screen-space offset counter-clockwise. */
	static FVector2D RotateOffset(const FVector2D& Offset, const double AngleRadians)
	{
		const double CosAngle = FMath::Cos(AngleRadians);
		const double SinAngle = FMath::Sin(AngleRadians);
		return FVector2D(
			Offset.X * CosAngle - Offset.Y * SinAngle,
			Offset.X * SinAngle + Offset.Y * CosAngle);
	}

	/**
	 * Finds how far a handle may rotate each way before its X reaches MinXMarginPixels from zero.
	 * bRightSide True keeps X at or above the margin, false at or below the negated margin.
	 * 
	 * Returns the rotation room in radians, never negative.
	 * Returns PI each way for a handle no longer than MinXMarginPixels.
	 */
	static FTangentRotationRoom ComputeRotationRoom(
		const FVector2D& Offset,
		const bool bRightSide,
		const double MinXMarginPixels)
	{
		FTangentRotationRoom Room;

		const double Length = Offset.Size();
		if (Length <= MinXMarginPixels)
		{
			// When the handle is no longer than the margin, no rotation moves its X past the margin,
			// so it limits neither direction.
			Room.CounterClockwise = UE_DOUBLE_PI;
			Room.Clockwise = UE_DOUBLE_PI;
			return Room;
		}

		// Measure the valid cone from the handle's own side of the X axis.
		const double ConeHalfAngle = FMath::Acos(MinXMarginPixels / Length);
		const double Angle = FMath::Atan2(Offset.Y, Offset.X);

		if (bRightSide)
		{
			// Measure against the +X axis, where the valid band spans plus and minus ConeHalfAngle.
			Room.CounterClockwise = FMath::Max(0.0, ConeHalfAngle - Angle);
			Room.Clockwise = FMath::Max(0.0, Angle + ConeHalfAngle);
		}
		else
		{
			// Bring the angle next to PI, so it measures against the band around the -X axis.
			const double AngleNearPi = Angle < 0.0 ? Angle + UE_DOUBLE_TWO_PI : Angle;
			Room.CounterClockwise = FMath::Max(0.0, (UE_DOUBLE_PI + ConeHalfAngle) - AngleNearPi);
			Room.Clockwise = FMath::Max(0.0, AngleNearPi - (UE_DOUBLE_PI - ConeHalfAngle));
		}

		return Room;
	}

	/**
	 * Clamps one rotation applied to both handles, so each stays MinXMarginPixels clear of the vertical
	 * axis on its own side, where arrive points left and leave points right.
	 *
	 * Returns the desired rotation, or the one that stops the pair at the first handle to reach the axis
	 */
	static double ClampBrokenTangentRotation(
		const FVector2D& ArriveOffset,
		const FVector2D& LeaveOffset,
		const double DesiredRotationRadians,
		const double MinXMarginPixels)
	{
		const FTangentRotationRoom ArriveRoom =
			ComputeRotationRoom(ArriveOffset, false, MinXMarginPixels);
		const FTangentRotationRoom LeaveRoom =
			ComputeRotationRoom(LeaveOffset, true, MinXMarginPixels);

		// Take the smaller room on each side, so the first handle to reach the axis stops the pair.
		const double MaxCounterClockwise =
			FMath::Min(ArriveRoom.CounterClockwise, LeaveRoom.CounterClockwise);
		const double MaxClockwise =
			FMath::Min(ArriveRoom.Clockwise, LeaveRoom.Clockwise);

		return FMath::Clamp(DesiredRotationRadians, -MaxClockwise, MaxCounterClockwise);
	}

	FTangentSolver::FTangentSolver(ECurvePointType InPointType, FKeyAttributes InInitialKeyAttributes)
		: InitialKeyAttributes(InInitialKeyAttributes)
		, PointType(InPointType)
	{}

	void FTangentSolver::Process(
		FCurveEditor* CurveEditor,
		const FPointerEvent& MouseEvent, 
		const FCurveEditorScreenSpace& CurveSpace, 
		const FVector2D& PixelDelta)
	{
		const float DisplayRatio = (CurveSpace.PixelsPerOutput() / CurveSpace.PixelsPerInput());

		// Record where each handle stood before this move, so a lock turned on now captures that pair.
		const TOptional<FVector2D> PreviousArriveOffset = LastArriveOffset;
		const TOptional<FVector2D> PreviousLeaveOffset = LastLeaveOffset;

		if (InitialKeyAttributes.HasArriveTangent() && EnumHasAnyFlags(PointType, ECurvePointType::ArriveTangent))
		{
			const bool bArriveTangent = true;
			const float ArriveTangent = InitialKeyAttributes.GetArriveTangent();
			const bool bDoMutable = InitialKeyAttributes.HasTangentWeightMode() && InitialKeyAttributes.HasArriveTangentWeight() &&
				(InitialKeyAttributes.GetTangentWeightMode() == RCTWM_WeightedBoth || InitialKeyAttributes.GetTangentWeightMode() == RCTWM_WeightedArrive);
			const bool bApplyDeltaToOtherWeight = bDoMutable && InitialKeyAttributes.GetTangentMode() != ERichCurveTangentMode::RCTM_Break;
			const FSolverParams SolverParams(
				CurveEditor,
				MouseEvent,
				CurveSpace,
				PixelDelta,
				DisplayRatio,
				bArriveTangent,
				bApplyDeltaToOtherWeight,
				ArriveTangent);

			if (bDoMutable)
			{
				SolveTangentMutableWeight(SolverParams, InitialKeyAttributes.GetArriveTangentWeight(), 
					InitialKeyAttributes.GetLeaveTangentWeight());
			}
			else
			{
				SolveTangentConstantWeight(SolverParams);
			}
		}

		if (InitialKeyAttributes.HasLeaveTangent() && EnumHasAnyFlags(PointType, ECurvePointType::LeaveTangent))
		{
			const bool bArriveTangent = false;
			const float LeaveTangent = InitialKeyAttributes.GetLeaveTangent();
			const bool bDoMutable = InitialKeyAttributes.HasTangentWeightMode() && InitialKeyAttributes.HasLeaveTangentWeight() &&
				(InitialKeyAttributes.GetTangentWeightMode() == RCTWM_WeightedBoth || InitialKeyAttributes.GetTangentWeightMode() == RCTWM_WeightedLeave);
			const bool bApplyDeltaToOtherWeight = bDoMutable && InitialKeyAttributes.GetTangentMode() != ERichCurveTangentMode::RCTM_Break;

			const FSolverParams SolverParams(
				CurveEditor,
				MouseEvent,
				CurveSpace,
				PixelDelta,
				DisplayRatio,
				bArriveTangent,
				bApplyDeltaToOtherWeight,
				LeaveTangent);

			if (bDoMutable)			{
				SolveTangentMutableWeight(SolverParams, InitialKeyAttributes.GetLeaveTangentWeight(), InitialKeyAttributes.GetArriveTangentWeight());
			}
			else
			{
				SolveTangentConstantWeight(SolverParams);
			}
		}

		// With the lock on, the broken tangents rotate together and keep the lengths they had when it
		// turned on.
		const bool bLockEnabled = CurveEditor->IsBrokenTangentsAngleLocked();

		const bool bIsBrokenTangent = 
			InitialKeyAttributes.HasTangentMode() && 
			InitialKeyAttributes.GetTangentMode() == ERichCurveTangentMode::RCTM_Break;

		if (bLockEnabled && bIsBrokenTangent)
		{
			ApplyBrokenTangentLock(CurveSpace, DisplayRatio, PreviousArriveOffset, PreviousLeaveOffset);
		}
		else
		{
			ReleaseBrokenTangentLock();
		}
	}

	FTangentSolver::FSolverParams::FSolverParams(
		FCurveEditor* InCurveEditor,
		const FPointerEvent& InMouseEvent,
		const FCurveEditorScreenSpace& InCurveSpace,
		const FVector2D& InPixelDelta,
		const float InDisplayRatio,
		const bool bInArriveTangent,
		const bool bInApplyDeltaToOtherWeight,
		const float InInitialTangent)
		: CurveEditor(InCurveEditor)
		, MouseEvent(InMouseEvent)
		, CurveSpace(InCurveSpace)
		, PixelDelta(InPixelDelta)
		, DisplayRatio(InDisplayRatio)
		, bArriveTangent(bInArriveTangent)
		, bApplyDeltaToOtherWeight(bInApplyDeltaToOtherWeight)
		, InitialTangent(InInitialTangent)
	{}

	void FTangentSolver::SolveTangentConstantWeight(const FSolverParams& Params)
	{
		if (Params.MouseEvent.IsMouseButtonDown(EKeys::LeftMouseButton) ||
			Params.CurveEditor->GetSettings()->AllowMouseEdit(Params.MouseEvent))
		{				
			const float PixelLength = Params.bArriveTangent ? -60.0f : 60.f;
			const float Slope = Params.InitialTangent * -Params.DisplayRatio;

			const FVector2D InitialTangentOffset = CurveEditor::GetVectorFromSlopeAndLength(Slope, PixelLength);
			FVector2D NewTangentOffset = InitialTangentOffset + Params.PixelDelta;

			MendNearlyZeroXTangentOffset(Params.bArriveTangent, NewTangentOffset);

			const float Tangent = (-NewTangentOffset.Y / NewTangentOffset.X) / Params.DisplayRatio;

			if (Params.bArriveTangent)
			{
				KeyAttributes.SetArriveTangent(Tangent);
			}
			else
			{
				KeyAttributes.SetLeaveTangent(Tangent);
			}

			SetLastHandleOffset(Params.bArriveTangent, NewTangentOffset);
		}
	}

	void FTangentSolver::SolveTangentMutableWeight(const FSolverParams& Params, float InitialWeight, float OtherInitialWeight)
	{
		InitialWeight = Params.bArriveTangent ? -InitialWeight : InitialWeight;

		FVector2D InitialTangentOffset = CurveEditor::ComputeScreenSpaceTangentOffset(
			Params.CurveSpace,
			Params.InitialTangent,
			InitialWeight);

		FVector2D NewTangentOffset;

		if (Params.MouseEvent.IsMouseButtonDown(EKeys::LeftMouseButton) ||
			Params.CurveEditor->GetSettings()->AllowMouseEdit(Params.MouseEvent))
		{
			const FVector2D PreviousTangentOffset =
				GetLastHandleOffset(Params.bArriveTangent).Get(InitialTangentOffset);
			const FVector2D PointAtOffset = InitialTangentOffset + Params.PixelDelta;

			if (Params.MouseEvent.IsShiftDown() &&
				Params.MouseEvent.IsControlDown())
			{				
				// Draging with Ctrl-Shift modifiers adjusts the tangent, but not the weight
				const double Weigth = PreviousTangentOffset.Size();
				NewTangentOffset = PointAtOffset.GetSafeNormal() * Weigth;

				// When the handle comes closer to the vertical axis than the margin, pin it on the margin with
				// the same length, so the mend below leaves the weight unchanged.
				const bool bIsInsideMargin = Params.bArriveTangent
					? NewTangentOffset.X > -TangentCrossoverThresholdPx
					: NewTangentOffset.X < TangentCrossoverThresholdPx;
				if (bIsInsideMargin)
				{
					const double MarginX = Params.bArriveTangent ? -TangentCrossoverThresholdPx : TangentCrossoverThresholdPx;
					const double MarginY = FMath::Sqrt(FMath::Max(0.0, FMath::Square(Weigth) - FMath::Square(MarginX)));
					NewTangentOffset = { MarginX, MarginY * FMath::Sign(NewTangentOffset.Y) };
				}
			}
			else if (Params.MouseEvent.IsShiftDown())
			{				
				// Draging with Shift modifier adjusts the weight, but not the tangent
				const double Scalar = FVector2D::DotProduct(PointAtOffset, PreviousTangentOffset.GetSafeNormal());

				if (Scalar >= 1.0)
				{
					NewTangentOffset = PreviousTangentOffset.GetSafeNormal() * Scalar;
				}
				else
				{
					NewTangentOffset = PreviousTangentOffset.GetSafeNormal();
				}
			}
			else
			{
				// Draging without modifiers adjusts the tangent and weight 
				NewTangentOffset = InitialTangentOffset + Params.PixelDelta;
			}

			MendNearlyZeroXTangentOffset(Params.bArriveTangent, NewTangentOffset);

			// Store the mended offset, so every reader sees the handle on the side it is drawn on.
			SetLastHandleOffset(Params.bArriveTangent, NewTangentOffset);

			float Tangent;
			float Weight;
			CurveEditor::TangentAndWeightFromOffset(Params.CurveSpace, NewTangentOffset, Tangent, Weight);

			if (Params.bArriveTangent)
			{
				KeyAttributes.SetArriveTangent(Tangent);
				KeyAttributes.SetArriveTangentWeight(Weight);
				if (Params.bApplyDeltaToOtherWeight)
				{
					const float Delta = Weight + InitialWeight; //InitialWeight got negated above since it's an arrive tangnet
					const float NewOtherWeight = OtherInitialWeight + Delta;
					KeyAttributes.SetLeaveTangentWeight(NewOtherWeight);
				}
			}
			else
			{
				KeyAttributes.SetLeaveTangent(Tangent);
				KeyAttributes.SetLeaveTangentWeight(Weight);
				if (Params.bApplyDeltaToOtherWeight)
				{
					const float Delta = Weight - InitialWeight;
					const float NewOtherWeight = OtherInitialWeight + Delta;
					KeyAttributes.SetArriveTangentWeight(NewOtherWeight);
				}
			}
		}
	}

	void FTangentSolver::MendNearlyZeroXTangentOffset(const bool bArriveTangent, FVector2D& InOutTangentOffset) const
	{
		if (bArriveTangent)
		{
			InOutTangentOffset.X = FMath::Min(InOutTangentOffset.X, -TangentCrossoverThresholdPx);
		}
		else
		{
			InOutTangentOffset.X = FMath::Max(InOutTangentOffset.X, TangentCrossoverThresholdPx);
		}
	}

	bool FTangentSolver::IsHandleWeighted(bool bArriveTangent) const
	{
		if (!InitialKeyAttributes.HasTangentWeightMode())
		{
			return false;
		}

		const ERichCurveTangentWeightMode WeightMode = InitialKeyAttributes.GetTangentWeightMode();
		if (bArriveTangent)
		{
			return InitialKeyAttributes.HasArriveTangentWeight()
				&& (WeightMode == RCTWM_WeightedBoth || WeightMode == RCTWM_WeightedArrive);
		}

		return InitialKeyAttributes.HasLeaveTangentWeight()
			&& (WeightMode == RCTWM_WeightedBoth || WeightMode == RCTWM_WeightedLeave);
	}

	FVector2D FTangentSolver::ComputeInitialHandleOffset(
		const FCurveEditorScreenSpace& CurveSpace,
		float DisplayRatio,
		bool bArriveTangent) const
	{
		const float Tangent = bArriveTangent
			? InitialKeyAttributes.GetArriveTangent()
			: InitialKeyAttributes.GetLeaveTangent();

		if (IsHandleWeighted(bArriveTangent))
		{
			const float Weight = bArriveTangent
				? InitialKeyAttributes.GetArriveTangentWeight()
				: InitialKeyAttributes.GetLeaveTangentWeight();
			// Arrive handles point left, so their weight is negated.
			const float SignedWeight = bArriveTangent ? -Weight : Weight;
			return CurveEditor::ComputeScreenSpaceTangentOffset(CurveSpace, Tangent, SignedWeight);
		}

		const float Slope = Tangent * -DisplayRatio;
		const float PixelLength = bArriveTangent ? -60.0f : 60.0f;
		return CurveEditor::GetVectorFromSlopeAndLength(Slope, PixelLength);
	}

	const TOptional<FVector2D>& FTangentSolver::GetLastHandleOffset(const bool bArriveTangent) const
	{
		return bArriveTangent ? LastArriveOffset : LastLeaveOffset;
	}

	void FTangentSolver::SetLastHandleOffset(const bool bArriveTangent, const FVector2D HandleOffset)
	{
		if (bArriveTangent)
		{
			LastArriveOffset = HandleOffset;
		}
		else
		{
			LastLeaveOffset = HandleOffset;
		}
	}

	void FTangentSolver::ReleaseBrokenTangentLock()
	{
		LockedPair.Reset();
	}

	void FTangentSolver::ApplyBrokenTangentLock(
		const FCurveEditorScreenSpace& CurveSpace,
		float DisplayRatio,
		const TOptional<FVector2D>& PreviousArriveOffset,
		const TOptional<FVector2D>& PreviousLeaveOffset)
	{
		const bool bArriveDragged = EnumHasAnyFlags(PointType, ECurvePointType::ArriveTangent)
			&& InitialKeyAttributes.HasArriveTangent();
		const bool bLeaveDragged = EnumHasAnyFlags(PointType, ECurvePointType::LeaveTangent)
			&& InitialKeyAttributes.HasLeaveTangent();
		if (!bArriveDragged && !bLeaveDragged)
		{
			return;
		}

		// With both handles dragged the leave handle drives, so the pair turns as one.
		const bool bDraggedIsArrive = bArriveDragged && !bLeaveDragged;
		const bool bFollowerIsArrive = !bDraggedIsArrive;

		const bool bFollowerExists = bFollowerIsArrive
			? InitialKeyAttributes.HasArriveTangent()
			: InitialKeyAttributes.HasLeaveTangent();
		if (!bFollowerExists || !GetLastHandleOffset(bDraggedIsArrive).IsSet())
		{
			return;
		}

		// Capture the pair as it stood before this move, so a lock turned on mid-drag keeps the shape the
		// handles have then. A handle that has not moved yet falls back to where the drag started.
		if (!LockedPair.IsSet())
		{
			FLockedPair CapturedPair;
			CapturedPair.ArriveOffset = PreviousArriveOffset.Get(
				ComputeInitialHandleOffset(CurveSpace, DisplayRatio, true));
			CapturedPair.LeaveOffset = PreviousLeaveOffset.Get(
				ComputeInitialHandleOffset(CurveSpace, DisplayRatio, false));
			LockedPair = CapturedPair;
		}

		// Read the captured offsets on their fixed sides, where arrive points left and leave points right.
		const FVector2D ArriveLockedOffset = LockedPair->ArriveOffset;
		const FVector2D LeaveLockedOffset = LockedPair->LeaveOffset;
		const FVector2D DraggedLockedOffset =
			bDraggedIsArrive ? ArriveLockedOffset : LeaveLockedOffset;
		const FVector2D FollowerLockedOffset =
			bFollowerIsArrive ? ArriveLockedOffset : LeaveLockedOffset;

		// Measure how far the dragged handle turned since the capture, normalized to (-PI, PI].
		const FVector2D DraggedCurrentOffset = GetLastHandleOffset(bDraggedIsArrive).GetValue();
		double DesiredRotation = FMath::Atan2(DraggedCurrentOffset.Y, DraggedCurrentOffset.X)
			- FMath::Atan2(DraggedLockedOffset.Y, DraggedLockedOffset.X);
		while (DesiredRotation > UE_DOUBLE_PI)
		{
			DesiredRotation -= UE_DOUBLE_TWO_PI;
		}
		while (DesiredRotation <= -UE_DOUBLE_PI)
		{
			DesiredRotation += UE_DOUBLE_TWO_PI;
		}

		// Stop both handles together at the vertical axis, so the locked angle survives the limit.
		const double LockedRotation = ClampBrokenTangentRotation(
			ArriveLockedOffset,
			LeaveLockedOffset,
			DesiredRotation,
			TangentCrossoverThresholdPx);

		// Rotate both captured offsets, so each handle keeps the length it had at the capture.
		const FVector2D FollowerOffset = RotateOffset(FollowerLockedOffset, LockedRotation);
		WriteHandleFromOffset(bFollowerIsArrive, FollowerOffset, CurveSpace, DisplayRatio);

		// Overrides the dragged handle's mouse-driven solve, which would otherwise change its weight.
		const FVector2D DraggedOffset = RotateOffset(DraggedLockedOffset, LockedRotation);
		WriteHandleFromOffset(bDraggedIsArrive, DraggedOffset, CurveSpace, DisplayRatio);
	}

	void FTangentSolver::WriteHandleFromOffset(
		const bool bArriveTangent,
		FVector2D HandleOffset,
		const FCurveEditorScreenSpace& CurveSpace,
		const float DisplayRatio)
	{
		// Keep the handle on its own side of the key (arrive points left, leave points right).
		MendNearlyZeroXTangentOffset(bArriveTangent, HandleOffset);

		if (IsHandleWeighted(bArriveTangent))
		{
			float Tangent = 0.0f;
			float Weight = 0.0f;
			CurveEditor::TangentAndWeightFromOffset(CurveSpace, HandleOffset, Tangent, Weight);
			if (bArriveTangent)
			{
				KeyAttributes.SetArriveTangent(Tangent);
				KeyAttributes.SetArriveTangentWeight(Weight);
			}
			else
			{
				KeyAttributes.SetLeaveTangent(Tangent);
				KeyAttributes.SetLeaveTangentWeight(Weight);
			}
		}
		else
		{
			const float Tangent = (-HandleOffset.Y / HandleOffset.X) / DisplayRatio;
			if (bArriveTangent)
			{
				KeyAttributes.SetArriveTangent(Tangent);
			}
			else
			{
				KeyAttributes.SetLeaveTangent(Tangent);
			}
		}

		SetLastHandleOffset(bArriveTangent, HandleOffset);
	}
}

void FCurveEditorDragOperation_Tangent::OnInitialize(FCurveEditor* InCurveEditor, const TOptional<FCurvePointHandle>& InCardinalPoint)
{
	CurveEditor = InCurveEditor;
}

void FCurveEditorDragOperation_Tangent::OnBeginDrag(FVector2D InitialPosition, FVector2D CurrentPosition, const FPointerEvent& MouseEvent)
{
	using namespace UE::CurveEditor;
	
	ScopedKeyChange.Emplace(FCurvesSnapshotBuilder(CurveEditor->AsShared(), ECurveChangeFlags::KeyAttributes).TrackSelectedCurves());
	CurveEditor->SuppressBoundTransformUpdates(true);

	KeysByCurve.Reset();
	for (const TTuple<FCurveModelID, FKeyHandleSet>& Pair : CurveEditor->GetSelection().GetAll())
	{
		FCurveModelID CurveID = Pair.Key;
		FCurveModel* Curve    = CurveEditor->FindCurve(CurveID);

		if (ensureAlways(Curve))
		{
			TArrayView<const FKeyHandle> Handles = Pair.Value.AsArray();

			FKeyData& KeyData = KeysByCurve.Emplace_GetRef(CurveID);
			KeyData.Handles = TArray<FKeyHandle>(Handles.GetData(), Handles.Num());

			TArray<FKeyAttributes> KeyAttributesArray;
			KeyAttributesArray.SetNum(KeyData.Handles.Num());
			Curve->GetKeyAttributes(KeyData.Handles, KeyAttributesArray);

			KeyData.TangentSolvers.Reserve(Handles.Num());
			for (int32 HandleIndex = 0; HandleIndex < Handles.Num(); ++HandleIndex)
			{
				const FKeyHandle& Handle = Handles[HandleIndex];
				const ECurvePointType PointType = Pair.Value.PointType(Handle);
				const FKeyAttributes& KeyAttributes = KeyAttributesArray[HandleIndex];

				KeyData.TangentSolvers.Add(CurveEditorDragOperation::FTangentSolver(PointType, KeyAttributes));
			}
		}
	}
}

void FCurveEditorDragOperation_Tangent::OnDrag(FVector2D InitialPosition, FVector2D CurrentPosition, const FPointerEvent& MouseEvent)
{
	FVector2D PixelDelta = CurrentPosition - InitialPosition;

	TArray<FKeyAttributes> NewKeyAttributesScratch;

	for (FKeyData& KeyData : KeysByCurve)
	{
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

		NewKeyAttributesScratch.Reset();
		NewKeyAttributesScratch.Reserve(KeyData.TangentSolvers.Num());

		for (CurveEditorDragOperation::FTangentSolver& Solver : KeyData.TangentSolvers)
		{
			Solver.Process(CurveEditor, MouseEvent, CurveSpace, PixelDelta);

			NewKeyAttributesScratch.Add(Solver.GetKeyAttributes());
		}

		Curve->SetKeyAttributes(KeyData.Handles, NewKeyAttributesScratch, EPropertyChangeType::Interactive);
	}
}

void FCurveEditorDragOperation_Tangent::OnCancelDrag()
{
	ICurveEditorKeyDragOperation::OnCancelDrag();

	for (const FKeyData& KeyData : KeysByCurve)
	{
		if (FCurveModel* Curve = CurveEditor->FindCurve(KeyData.CurveID))
		{
			TArray<FKeyAttributes> InitialAttributes;
			InitialAttributes.Reserve(KeyData.TangentSolvers.Num());
			Algo::Transform(KeyData.TangentSolvers, InitialAttributes, &CurveEditorDragOperation::FTangentSolver::GetInitialKeyAttributes);

			Curve->SetKeyAttributes(KeyData.Handles, InitialAttributes, EPropertyChangeType::ValueSet);
		}
	}

	CurveEditor->SuppressBoundTransformUpdates(false);

	ScopedKeyChange->Cancel();
	ScopedKeyChange.Reset();
}

void FCurveEditorDragOperation_Tangent::OnEndDrag(FVector2D InitialPosition, FVector2D CurrentPosition, const FPointerEvent& MouseEvent)
{
	ICurveEditorKeyDragOperation::OnEndDrag(InitialPosition, CurrentPosition, MouseEvent);

	for (const FKeyData& KeyData : KeysByCurve)
	{
		if (FCurveModel* Curve = CurveEditor->FindCurve(KeyData.CurveID))
		{
			TArray<FKeyAttributes> FinalAttributes;
			FinalAttributes.Reserve(KeyData.TangentSolvers.Num());
			Algo::Transform(KeyData.TangentSolvers, FinalAttributes, &CurveEditorDragOperation::FTangentSolver::GetKeyAttributes);

			Curve->SetKeyAttributes(KeyData.Handles, FinalAttributes, EPropertyChangeType::ValueSet);
		}
	}
	
	CurveEditor->SuppressBoundTransformUpdates(false);
	ScopedKeyChange.Reset();
}
