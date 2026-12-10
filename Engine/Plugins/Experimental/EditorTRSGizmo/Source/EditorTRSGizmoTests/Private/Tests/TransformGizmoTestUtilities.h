// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/AutomationTest.h"

#if WITH_EDITOR && WITH_AUTOMATION_TESTS

#include "Editor/LevelEditor/Private/SLevelEditor.h"
#include "EditorGizmos/TransformGizmo.h"
#include "TransformGizmoEditorSettings.h"
#include "InteractiveToolsFrameworkTestUtilities.h"

namespace UE::Editor::InteractiveToolsFramework::TransformGizmoTests
{
	/** Assumes Previous and New transform have the same orientation. */
	float GetTranslateDeltaAlongAxis(const FTransform& InPreviousTransform, const FTransform& InNewTransform, const EAxis::Type InAxis);

	float GetRotateDeltaOnAxis(const FTransform& InPreviousTransform, const FTransform& InNewTransform, const EAxis::Type InAxis);

	/** Assumes Previous and New transform have the same orientation. */
	float GetScaleDeltaAlongAxis(const FTransform& InPreviousTransform, const FTransform& InNewTransform, const EAxis::Type InAxis);

	TArray<EMouseButtons::Type> GetMouseButtonsForIndirectAxis(EAxis::Type InAxis);

	enum class EInteractionType : uint8
	{
		Direct,
		Indirect,

		Max
	};

	enum class EGizmoComponentType : uint8
	{
		Axis,
		Planar,
		Uniform,
		Screen,
		Arcball,

		Max
	};

	struct FInteractionTestParams
	{
		ETransformGizmoPartIdentifier PartId;

		EGizmoTransformMode TransformMode;
		EInteractionType InteractionType;
		EGizmoComponentType ComponentType;
		ECoordSystem CoordinateSystem;
		EAxisList::Type AxisList;
		EAxisRotateMode::Type RotateMode = EAxisRotateMode::Pull;

		Tests::EViewportType ViewportType;

		TOptional<FVector2D> DragDirection; // Explicit drag direction, rather than auto-aligned
	};

	/** Returns valid components for the given transform mode, ie. arcball only applies to rotate. */
	TArray<EGizmoComponentType> GetGizmoComponentTypesForTransformMode(const EGizmoTransformMode InTransformMode);

	/** Returns all valid AxisList combinations for the given component type and transform mode. */
	TArray<EAxisList::Type> GetAxisListValuesForTransformModeAndComponentType(const EGizmoTransformMode InTransformMode, const EGizmoComponentType InComponentType);

	template <typename Derived, typename AsserterType>
	struct TTransformGizmoTest : public Tests::TInteractionTest<Derived, AsserterType>
	{
		using Super = Tests::TInteractionTest<Derived, AsserterType>;
		
	protected:
		virtual void Setup() override;

#pragma region ClickTargeting
		/**
		 * Resolves where to click in order to grab InPartId, as the point on that part closest to
		 * InReferencePosition. Both positions are in viewport pixels relative to the viewport centre, matching
		 * FEditorProvider::WorldToPixel and the offsets accepted by FLocator.
		 *
		 * The result is verified by hit testing it. If another part would be hit instead, alternative reference
		 * directions around the gizmo are tried at the same distance.
		 */
		bool GetClickPositionForPart(const ETransformGizmoPartIdentifier InPartId, const FVector2D& InReferencePosition, FVector2D& OutClickPosition);

		/**
		 * Returns the reference position used by GetClickPositionForPart when a test doesn't specify one. This
		 * resolves to the outer extent of the part along the relevant screen direction, which is far from the
		 * gizmo origin and from the other parts, and so is a stable place to grab it.
		 */
		TOptional<FVector2D> GetDefaultClickReferencePosition(const ETransformGizmoPartIdentifier InPartId, const EAxis::Type InAxis);

		/** Returns the gizmo origin in viewport pixels relative to the viewport centre. */
		TOptional<FVector2D> GetGizmoOriginViewportPosition();

		/**
		 * Returns the position InPixelDistance away from the gizmo origin along the screen projection of InAxis,
		 * in viewport pixels relative to the viewport centre.
		 */
		TOptional<FVector2D> GetViewportPositionAlongScreenAxis(const EAxis::Type InAxis, const double InPixelDistance);

		/** Returns the part that a click at the given position would hit. Position is relative to the viewport centre. */
		ETransformGizmoPartIdentifier GetHitPartAtViewportPosition(const FVector2D& InPosition);

		/** Returns where to press to begin an indirect drag, clear of the gizmo, in viewport pixels relative to the viewport centre. */
		TOptional<FVector2D> GetIndirectDragStartPosition();

		/** Returns the length of the viewport diagonal in pixels, used as a "far enough to leave the viewport" distance. */
		double GetViewportDiagonalLength() const;

	private:
		/**
		 * Returns the offset to add to a viewport-centre-relative position to get the absolute viewport pixel
		 * position that the gizmo's view context expects. Derived by projecting the gizmo origin through both
		 * paths, so it stays correct regardless of how the two view rects relate.
		 */
		bool GetViewportPositionOffset(FVector2D& OutOffset);
#pragma endregion ClickTargeting

	protected:
		UInteractiveGizmoManager* GetGizmoManager();
		UTransformGizmo* GetTransformGizmo();

		/** Set via the mapped shortcut keys for each mode, emulating user input. */
		void SetTransformMode(const EGizmoTransformMode InTransformMode);

		/** Sets directly, not via user input emulation. */
		void SetCoordinateSystem(const ECoordSystem InCoordinateSystem);

#pragma region Interaction
		void TestTransformDirectAxis(
			const TArray<FKey>& InModifierKeys, const TArray<EMouseButtons::Type>& InMouseButtons,
			const ETransformGizmoPartIdentifier InPartId,
			const EAxis::Type InAxis,
			const FVector2D& InDragDirection,
			const TFunction<float(const FTransform&, const FTransform&, const EAxis::Type)>& InGetDeltaFunction,
			const TFunction<FString(const FTransform&, const EAxis::Type)>& InGetValueStringFunction,
			const FString& InValuePastFormLabel,
			const TOptional<FVector2D>& InClickReferencePosition = {});

		void TestTransformDirectAxis(
			const TArray<FKey>& InModifierKeys, const TArray<EMouseButtons::Type>& InMouseButtons,
			const ETransformGizmoPartIdentifier InPartId,
			const EAxis::Type InAxis,
			const TOptional<const Tests::FLocator>& InStartLocatorOverride,
			const Tests::FLocator::FOffsetFunction& InDragFunction,
			const TFunction<float(const FTransform&, const FTransform&, const EAxis::Type)>& InGetDeltaFunction,
			const TFunction<FString(const FTransform&, const EAxis::Type)>& InGetValueStringFunction,
			const FString& InValuePastFormLabel,
			const TOptional<FVector2D>& InClickReferencePosition = {});

		void TestTransformIndirectAxis(
			const TArray<FKey>& InModifierKeys, const TArray<EMouseButtons::Type>& InMouseButtons,
			const EAxis::Type InAxis,
			const FVector2D& InDragDirection,
			const TFunction<float(const FTransform&, const FTransform&, const EAxis::Type)>& InGetDeltaFunction,
			const TFunction<FString(const FTransform&, const EAxis::Type)>& InGetValueStringFunction,
			const FString& InValuePastFormLabel);
#pragma endregion Interaction

	protected:
		void TestTransformDirectAxisInternal(
			const TArray<FKey>& InModifierKeys, const TArray<EMouseButtons::Type>& InMouseButtons,
			const ETransformGizmoPartIdentifier InPartId,
			const EAxis::Type InAxis,
			const TOptional<const Tests::FLocator>& InStartLocatorOverride,
			const Tests::FLocator& InEndLocator,
			const TFunction<float(const FTransform&, const FTransform&, const EAxis::Type)>& InGetDeltaFunction,
			const TFunction<FString(const FTransform&, const EAxis::Type)>& InGetValueStringFunction,
			const FString& InValuePastFormLabel,
			const TOptional<FVector2D>& InClickReferencePosition);

	protected:
		static FVector2D UserDragDirectionMultiplier; // Flip the Y axis so that positive Y = upper right

		/** Owns dynamically built command descriptions; FTestCommandBuilder only stores the raw TCHAR* until the command runs. */
		TArray<FString> CommandDescriptions;
	};
}

const TCHAR* LexToString(EGizmoTransformMode InTransformMode);

const TCHAR* LexToString(UE::Editor::InteractiveToolsFramework::TransformGizmoTests::EInteractionType InInteractionType);

const TCHAR* LexToString(UE::Editor::InteractiveToolsFramework::TransformGizmoTests::EGizmoComponentType InComponentType);

ENUM_RANGE_BY_FIRST_AND_LAST(
	EGizmoTransformMode,
	EGizmoTransformMode::Translate,
	EGizmoTransformMode::Scale);

ENUM_RANGE_BY_COUNT(
	UE::Editor::InteractiveToolsFramework::TransformGizmoTests::EInteractionType,
	UE::Editor::InteractiveToolsFramework::TransformGizmoTests::EInteractionType::Max);

ENUM_RANGE_BY_COUNT(
	UE::Editor::InteractiveToolsFramework::TransformGizmoTests::EGizmoComponentType,
	UE::Editor::InteractiveToolsFramework::TransformGizmoTests::EGizmoComponentType::Max);

#endif
