// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "CurveDataAbstraction.h"
#include "CurveEditorTypes.h"
#include "Curves/KeyHandle.h"
#include "ICurveEditorDragOperation.h"
#include "Math/Vector2D.h"
#include "Misc/EnumClassFlags.h"
#include "Misc/Optional.h"
#include "Modification/Utils/ScopedCurveChange.h"

class FCurveEditor;
struct FCurveEditorScreenSpace;
struct FPointerEvent;

namespace CurveEditorDragOperation
{
	/** Solves the tangent offset for a single key depending on mouse button and modifier keys */
	class FTangentSolver
	{
	public:
		FTangentSolver(ECurvePointType InPointType, FKeyAttributes InInitialKeyAttributes);

		/** 
		 * Solves the tangent considering the current mouse position, the mouse buttons and modifier keys
		 * 
		 * @param MouseEvent			The mouse event to Process
		 * @param CurveSpace			The screen space of the curve editor
		 * @param PixelDelta			The mouse position delta from the initial mouse position in pixels
		 */
		void Process(FCurveEditor* CurveEditor, const FPointerEvent& MouseEvent, const FCurveEditorScreenSpace& CurveSpace, const FVector2D& PixelDelta);

		/** Returns the current key attributes */
		const FKeyAttributes& GetKeyAttributes() const { return KeyAttributes; }

		/** Returns the initial key attributes */
		const FKeyAttributes& GetInitialKeyAttributes() const { return InitialKeyAttributes; }

	private:
		/** Struct that holds relevant data to compute the new tangent */
		struct FSolverParams
		{
			FSolverParams(
				FCurveEditor* InCurveEditor,
				const FPointerEvent& InMouseEvent,
				const FCurveEditorScreenSpace& InCurveSpace,
				const FVector2D& InPixelDelta,
				const float InDisplayRatio,
				const bool bInArriveTangent,
				const bool bApplyDeltaToOtherWeight,
				const float InInitialTangent);

			/** The curve editor */
			FCurveEditor* CurveEditor;

			/** The current mouse event */
			const FPointerEvent& MouseEvent;

			/** The current curve space */
			const FCurveEditorScreenSpace& CurveSpace;

			/** The delta of the mouse cursor from the initial position in pixels */
			const FVector2D& PixelDelta;

			/** The current display ratio */
			const float DisplayRatio;

			/** True if the tangent to process is an arrive tangent, else it is a leave tangent */
			const bool bArriveTangent;

			/** If true we apply delta of the weight change to the other channel and set the tangent weight*
			We do this now when editing weighted, non-broken tangents*/
			const bool bApplyDeltaToOtherWeight;

			/** The initial tangent when the drag drop op started */
			const float InitialTangent;

			// Non-copyable
			FSolverParams(const FSolverParams&) = delete;
			FSolverParams& operator=(const FSolverParams&) = delete;
		};

		/** Solves tangent leaving the weight untouched. Useful when tangent weight mode is disabled. */
		void SolveTangentConstantWeight(const FSolverParams& Params);

		/** Solves tangent and weight. Useful when tangent weight mode is enabled. */
		void SolveTangentMutableWeight(const FSolverParams& Params, float InitialWeight, float OtherInitialWeight);

		/**
		 * Prevents the handle from crossing over the 0 point. Curve editor would handle it but it creates
		 * an ugly pop in the curve and it lets the Arrive tangents become Leave tangents which defeats the point.
		 */
		void MendNearlyZeroXTangentOffset(const bool bArriveTangent, FVector2D& InOutTangentOffset) const;

		/**
		 * Rotates a broken key's arrive and leave handles by however far the dragged handle has turned
		 * since the lock captured them, so both keep the angle and the lengths they had at that capture.
		 *
		 * Captures the pair on the first call after the lock turns on.
		 * Clamps the rotation so neither handle crosses the vertical axis, stopping both together.
		 * Drives the rotation from the leave handle while both handles are dragged.
		 * Refuses a key with neither handle dragged.
		 *
		 * @param PreviousArriveOffset The arrive handle's offset before this move, unset until it moves
		 * @param PreviousLeaveOffset The leave handle's offset before this move, unset until it moves
		 */
		void ApplyBrokenTangentLock(
			const FCurveEditorScreenSpace& CurveSpace,
			float DisplayRatio,
			const TOptional<FVector2D>& PreviousArriveOffset,
			const TOptional<FVector2D>& PreviousLeaveOffset);

		/** Clears the captured pair, so the next lock captures the handles where they stand. */
		void ReleaseBrokenTangentLock();

		/**
		 * Writes one handle from a screen-space offset mended onto its own side, including its weight while
		 * weighted, and records the mended offset as the handle's last offset.
		 */
		void WriteHandleFromOffset(
			bool bArriveTangent,
			FVector2D HandleOffset,
			const FCurveEditorScreenSpace& CurveSpace,
			float DisplayRatio);

		/** Returns one handle's initial screen-space offset, at a fixed length while unweighted. */
		FVector2D ComputeInitialHandleOffset(
			const FCurveEditorScreenSpace& CurveSpace,
			float DisplayRatio,
			bool bArriveTangent) const;

		/** Returns true if the initial attributes weight this handle. */
		bool IsHandleWeighted(bool bArriveTangent) const;

		/** Minimum offset X kept between a handle and the vertical axis, so the two never swap sides. */
		static constexpr float TangentCrossoverThresholdPx = 1.f;

		/** Screen-space handle offsets captured when the lock turned on. */
		struct FLockedPair
		{
			FVector2D ArriveOffset = FVector2D::ZeroVector;
			FVector2D LeaveOffset = FVector2D::ZeroVector;
		};

		/**
		 * Set by the first lock solve after the dragged handle moves, on a key that has the follower handle.
		 * Cleared when the lock turns off.
		 */
		TOptional<FLockedPair> LockedPair;

		/** Returns one handle's offset from the last solve, unset until that handle first moves. */
		const TOptional<FVector2D>& GetLastHandleOffset(bool bArriveTangent) const;

		/** Records where one handle ended up, after the offset was mended onto the handle's own side. */
		void SetLastHandleOffset(bool bArriveTangent, FVector2D HandleOffset);

		/** The arrive handle's offset from the last solve, unset until it first moves. */
		TOptional<FVector2D> LastArriveOffset;

		/** The leave handle's offset from the last solve, unset until it first moves. */
		TOptional<FVector2D> LastLeaveOffset;

		/** The current attributes */
		FKeyAttributes KeyAttributes;

		/** The initial attributes of the key */
		const FKeyAttributes InitialKeyAttributes;

		/** The point type of the key handle for which the tangent is solved */
		const ECurvePointType PointType;
	};
}

class FCurveEditorDragOperation_Tangent : public ICurveEditorKeyDragOperation
{
public:

	virtual void OnInitialize(FCurveEditor* InCurveEditor, const TOptional<FCurvePointHandle>& InCardinalPoint) override;
	virtual void OnBeginDrag(FVector2D InitialPosition, FVector2D CurrentPosition, const FPointerEvent& MouseEvent) override;
	virtual void OnDrag(FVector2D InitialPosition, FVector2D CurrentPosition, const FPointerEvent& MouseEvent) override;
	virtual void OnEndDrag(FVector2D InitialPosition, FVector2D CurrentPosition, const FPointerEvent& MouseEvent) override;
	virtual void OnCancelDrag() override;

private:		
	/** Ptr back to the curve editor */
	FCurveEditor* CurveEditor;

private:

	struct FKeyData
	{
		FKeyData(FCurveModelID InCurveID)
			: CurveID(InCurveID)
		{}

		/** The curve that contains the keys we're dragging */
		FCurveModelID CurveID;

		/** The handles that are being dragged */
		TArray<FKeyHandle> Handles;

		/** Tangent solvers for the handles that are being dragged */
		TArray<CurveEditorDragOperation::FTangentSolver> TangentSolvers;
	};

	/** Key dragging data stored per-curve */
	TArray<FKeyData> KeysByCurve;
	
	/** Transacts the keys' tangents. */
	TOptional<UE::CurveEditor::FScopedCurveChange> ScopedKeyChange;
};