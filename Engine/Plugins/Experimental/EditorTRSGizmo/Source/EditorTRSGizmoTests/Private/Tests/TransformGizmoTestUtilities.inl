// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Tests/InteractiveToolsFrameworkTestUtilities.inl"

#if WITH_EDITOR && WITH_AUTOMATION_TESTS

#include "EditorGizmos/EditorTransformGizmoUtil.h"
#include "EditorGizmos/TransformGizmoAccessor.h"
#include "EditorViewportCommands.h"
#include "InteractiveGizmoManager.h"
#include "TransformGizmoEditorSettings.h"

namespace UE::Editor::InteractiveToolsFramework::TransformGizmoTests
{
	namespace Private
	{
		inline FKey GetCommandKeyBind(const TSharedPtr<FUICommandInfo>& InCommandInfo)
		{
			if (InCommandInfo.IsValid())
			{
				return InCommandInfo->GetFirstValidChord()->Key;
			}

			return EKeys::Invalid;
		}
		
		inline FKey GetTransformModeKeyBind(const EGizmoTransformMode InTransformMode)
		{
			// @note: this assumes a single key, without modifiers
			switch (InTransformMode)
			{
			case EGizmoTransformMode::Translate:
				return GetCommandKeyBind(FEditorViewportCommands::Get().TranslateMode);

			case EGizmoTransformMode::Rotate:
				return GetCommandKeyBind(FEditorViewportCommands::Get().RotateMode);

			case EGizmoTransformMode::Scale:
				return GetCommandKeyBind(FEditorViewportCommands::Get().ScaleMode);

			default:
			case EGizmoTransformMode::None:
			case EGizmoTransformMode::Max:
				return EKeys::Invalid;
			}
		}
	}

	template <typename Derived, typename AsserterType>
	FVector2D TTransformGizmoTest<Derived, AsserterType>::UserDragDirectionMultiplier = FVector2D(1, -1);

	template <typename Derived, typename AsserterType>
	void TTransformGizmoTest<Derived, AsserterType>::Setup()
	{
		Super::Setup();

		// Select Gizmo (subject Actor)
		{
			this->TestCommandBuilder
			.Do(TEXT("Select the subject actor"),
				[this]()
				{
					this->TestWorld->SelectActor(this->TestWorld->GetActor());
				});
		}

		// Ensure experimental gizmo enabled
		{
			UTransformGizmoEditorSettings* GizmoSettings = GetMutableDefault<UTransformGizmoEditorSettings>();
			GizmoSettings->SetUseExperimentalGizmo(true);

			// UEditorTRSEditorSettings* TRSSettings = GetMutableDefault<UEditorTRSEditorSettings>();
			// TRSSettings->SetEnableExperimentalGizmo58(true);
			// TRSSettings->PostEditChange();
		}
	}

	template <typename Derived, typename AsserterType>
	double TTransformGizmoTest<Derived, AsserterType>::GetViewportDiagonalLength() const
	{
		return this->SharedEnvironment->EditorProvider->ViewportSize.Size();
	}

	template <typename Derived, typename AsserterType>
	bool TTransformGizmoTest<Derived, AsserterType>::GetViewportPositionOffset(FVector2D& OutOffset)
	{
		const UTransformGizmo* TransformGizmo = GetTransformGizmo();
		if (!this->Assert.IsNotNull(TransformGizmo, TEXT("Transform gizmo isn't valid")))
		{
			return false;
		}

		// The automation driver moves relative to the viewport widget's centre, whereas the gizmo's view context
		// works in absolute viewport pixels. Projecting the same world point through both gives the offset between
		// them without having to reason about how the two view rects are set up.
		const FVector GizmoOrigin = FTransformGizmoAccessor().GetGizmoTransform(*TransformGizmo).GetLocation();

		const TOptional<FVector2D> AbsolutePosition = TransformGizmo->GetOriginPositionInViewport();
		if (!AbsolutePosition.IsSet())
		{
			return false;
		}

		FVector2D RelativePosition = FVector2D::ZeroVector;
		if (!this->SharedEnvironment->EditorProvider->WorldToPixel(GizmoOrigin, RelativePosition))
		{
			return false;
		}

		OutOffset = AbsolutePosition.GetValue() - RelativePosition;

		return true;
	}

	template <typename Derived, typename AsserterType>
	TOptional<FVector2D> TTransformGizmoTest<Derived, AsserterType>::GetGizmoOriginViewportPosition()
	{
		const UTransformGizmo* TransformGizmo = GetTransformGizmo();
		if (!this->Assert.IsNotNull(TransformGizmo, TEXT("Transform gizmo isn't valid")))
		{
			return {};
		}

		const FVector GizmoOrigin = FTransformGizmoAccessor().GetGizmoTransform(*TransformGizmo).GetLocation();

		FVector2D OriginPosition = FVector2D::ZeroVector;
		if (!this->SharedEnvironment->EditorProvider->WorldToPixel(GizmoOrigin, OriginPosition))
		{
			return {};
		}

		return OriginPosition;
	}

	template <typename Derived, typename AsserterType>
	TOptional<FVector2D> TTransformGizmoTest<Derived, AsserterType>::GetViewportPositionAlongScreenAxis(const EAxis::Type InAxis, const double InPixelDistance)
	{
		const UTransformGizmo* TransformGizmo = GetTransformGizmo();
		if (!this->Assert.IsNotNull(TransformGizmo, TEXT("Transform gizmo isn't valid")))
		{
			return {};
		}

		const TOptional<FVector2D> OriginPosition = GetGizmoOriginViewportPosition();
		if (!OriginPosition.IsSet())
		{
			return {};
		}

		// Note this is the raw screen projection, in pixel space where Y grows downwards - UserDragDirectionMultiplier
		// is deliberately not applied, as this is a viewport position rather than a user-facing drag direction.
		const FVector AxisVector = Tests::GetAxisVector(InAxis);
		const FVector2D ScreenAxis = FTransformGizmoAccessor().GetScreenProjectedDirection(*TransformGizmo, AxisVector);

		return OriginPosition.GetValue() + ScreenAxis * InPixelDistance;
	}

	template <typename Derived, typename AsserterType>
	TOptional<FVector2D> TTransformGizmoTest<Derived, AsserterType>::GetDefaultClickReferencePosition(const ETransformGizmoPartIdentifier InPartId, const EAxis::Type InAxis)
	{
		// A distance of at least the viewport diagonal guarantees the reference position is outside the viewport, so
		// the resolved point is always the part's outer extent in that direction rather than something part way along
		// it. UGizmoViewContext::PixelToScreenRay clamps the position back to the viewport bounds when building the ray.
		const double ReferenceDistance = GetViewportDiagonalLength();

		const bool bIsRotatePart =
			InPartId == ETransformGizmoPartIdentifier::RotateXAxis ||
			InPartId == ETransformGizmoPartIdentifier::RotateYAxis ||
			InPartId == ETransformGizmoPartIdentifier::RotateZAxis ||
			InPartId == ETransformGizmoPartIdentifier::RotateXGimbal ||
			InPartId == ETransformGizmoPartIdentifier::RotateYGimbal ||
			InPartId == ETransformGizmoPartIdentifier::RotateZGimbal;

		if (!bIsRotatePart)
		{
			// Translate and scale handles extend along their axis, so their far end lies along the projected axis.
			return GetViewportPositionAlongScreenAxis(InAxis, ReferenceDistance);
		}

		// A rotation ring lies in the plane perpendicular to its axis, so it is at its narrowest along the projected
		// axis and at its widest perpendicular to it. Grab it at its widest point.
		const TOptional<FVector2D> AlongAxis = GetViewportPositionAlongScreenAxis(InAxis, ReferenceDistance);
		const TOptional<FVector2D> OriginPosition = GetGizmoOriginViewportPosition();
		if (!AlongAxis.IsSet() || !OriginPosition.IsSet())
		{
			return {};
		}

		const FVector2D AxisOffset = AlongAxis.GetValue() - OriginPosition.GetValue();

		return OriginPosition.GetValue() + FVector2D(-AxisOffset.Y, AxisOffset.X);
	}

	template <typename Derived, typename AsserterType>
	ETransformGizmoPartIdentifier TTransformGizmoTest<Derived, AsserterType>::GetHitPartAtViewportPosition(const FVector2D& InPosition)
	{
		const UTransformGizmo* TransformGizmo = GetTransformGizmo();
		if (!TransformGizmo)
		{
			return ETransformGizmoPartIdentifier::Default;
		}

		FVector2D PositionOffset = FVector2D::ZeroVector;
		if (!GetViewportPositionOffset(PositionOffset))
		{
			return ETransformGizmoPartIdentifier::Default;
		}
		
		if (!TransformGizmo->GizmoViewContext || !TransformGizmo->HitTarget)
		{
			return ETransformGizmoPartIdentifier::Default;
		}

		const FVector2D ViewportPosition = InPosition + PositionOffset;
		FInputDeviceRay DeviceRay(TransformGizmo->GizmoViewContext->PixelToScreenRay(ViewportPosition), ViewportPosition);

		const FInputRayHit Hit = TransformGizmo->HitTarget->IsHit(DeviceRay);
		if (!Hit.bHit)
		{
			return ETransformGizmoPartIdentifier::Default;
		}

		return static_cast<ETransformGizmoPartIdentifier>(Hit.HitIdentifier);
	}

	template <typename Derived, typename AsserterType>
	TOptional<FVector2D> TTransformGizmoTest<Derived, AsserterType>::GetIndirectDragStartPosition()
	{
		const TOptional<FVector2D> OriginPosition = GetGizmoOriginViewportPosition();
		if (!OriginPosition.IsSet())
		{
			return {};
		}

		// Walk outwards from the gizmo origin until the hit test comes back empty, bounded to stay inside the viewport.
		static constexpr double StepPixels = 32.0;
		static const FVector2D SearchDirection = FVector2D(1.0, 1.0).GetSafeNormal();

		const FVector2D& ViewportSize = this->SharedEnvironment->EditorProvider->ViewportSize;
		const double MaxDistance = FMath::Min(ViewportSize.X, ViewportSize.Y) * 0.5 - StepPixels;

		for (double Distance = StepPixels; Distance <= MaxDistance; Distance += StepPixels)
		{
			const FVector2D Candidate = OriginPosition.GetValue() + SearchDirection * Distance;
			if (GetHitPartAtViewportPosition(Candidate) == ETransformGizmoPartIdentifier::Default)
			{
				return Candidate;
			}
		}

		return {};
	}

	template <typename Derived, typename AsserterType>
	bool TTransformGizmoTest<Derived, AsserterType>::GetClickPositionForPart(const ETransformGizmoPartIdentifier InPartId, const FVector2D& InReferencePosition, FVector2D& OutClickPosition)
	{
		const UTransformGizmo* TransformGizmo = GetTransformGizmo();
		if (!this->Assert.IsNotNull(TransformGizmo, TEXT("Transform gizmo isn't valid")))
		{
			return false;
		}

		if (!TransformGizmo->GizmoViewContext || !TransformGizmo->HitTarget)
		{
			return false;
		}

		FVector2D PositionOffset = FVector2D::ZeroVector;
		if (!this->Assert.IsTrue(GetViewportPositionOffset(PositionOffset), TEXT("Unable to resolve viewport position offset")))
		{
			return false;
		}

		// Resolves the point on the part closest to the given reference position, and returns it if a click there
		// would actually reach the part.
		const auto TryReferencePosition = [this, TransformGizmo, InPartId, &PositionOffset, &OutClickPosition](const FVector2D& InCandidateReference) -> bool
		{
			const FRay ReferenceRay = TransformGizmo->GizmoViewContext->PixelToScreenRay(InCandidateReference + PositionOffset);
			const TOptional<FVector> ClosestPoint = TransformGizmo->HitTarget->GetClosestPointOnPart(ReferenceRay, static_cast<uint32>(InPartId));
			if (!ClosestPoint.IsSet())
			{
				return false;
			}

			FVector2D AbsoluteClickPosition = FVector2D::ZeroVector;
			if (!TransformGizmo->GizmoViewContext->ScreenToPixel(
				TransformGizmo->GizmoViewContext->WorldToScreen(ClosestPoint.GetValue()),
				AbsoluteClickPosition))
			{
				return false;
			}

			const FInputDeviceRay DeviceRay(
				TransformGizmo->GizmoViewContext->PixelToScreenRay(AbsoluteClickPosition),
				AbsoluteClickPosition);
			const FInputRayHit Hit = TransformGizmo->HitTarget->IsHit(DeviceRay);
			if (!Hit.bHit || Hit.HitIdentifier != static_cast<uint32>(InPartId))
			{
				return false;
			}

			const FVector2D ResolvedClickPosition = AbsoluteClickPosition - PositionOffset;
			const FVector2D CandidateClickPosition(
				static_cast<int32>(ResolvedClickPosition.X),
				static_cast<int32>(ResolvedClickPosition.Y));
			if (GetHitPartAtViewportPosition(CandidateClickPosition) != InPartId)
			{
				return false;
			}

			OutClickPosition = CandidateClickPosition;

			return true;
		};

		if (TryReferencePosition(InReferencePosition))
		{
			return true;
		}

		const TOptional<FVector2D> OriginPosition = GetGizmoOriginViewportPosition();
		if (OriginPosition.IsSet())
		{
			const FVector2D ReferenceOffset = InReferencePosition - OriginPosition.GetValue();
			static constexpr int32 NumFallbackDirections = 16;
			for (int32 DirectionIndex = 1; DirectionIndex < NumFallbackDirections; ++DirectionIndex)
			{
				const double AngleRad = (UE_DOUBLE_TWO_PI * DirectionIndex) / static_cast<double>(NumFallbackDirections);
				const FVector2D RotatedOffset(
					ReferenceOffset.X * FMath::Cos(AngleRad) - ReferenceOffset.Y * FMath::Sin(AngleRad),
					ReferenceOffset.X * FMath::Sin(AngleRad) + ReferenceOffset.Y * FMath::Cos(AngleRad));

				if (TryReferencePosition(OriginPosition.GetValue() + RotatedOffset))
				{
					return true;
				}
			}
		}

		this->Assert.Fail(FString::Printf(
			TEXT("Unable to find a click position on gizmo part %d reachable from reference position %s"),
			static_cast<uint32>(InPartId), *InReferencePosition.ToString()));

		return false;
	}

	template <typename Derived, typename AsserterType>
	UInteractiveGizmoManager* TTransformGizmoTest<Derived, AsserterType>::GetGizmoManager()
	{
		const UInteractiveToolsContext* ToolsContext = this->SharedEnvironment->EditorProvider->ToolsContext;
		if (!ToolsContext)
		{
			return nullptr;
		}

		UInteractiveGizmoManager* GizmoManager = ToolsContext->GizmoManager;
		if (!this->Assert.IsNotNull(GizmoManager, TEXT("Gizmo manager is null")))
		{
			return nullptr;
		};

		return GizmoManager;
	}

	template <typename Derived, typename AsserterType>
	UTransformGizmo* TTransformGizmoTest<Derived, AsserterType>::GetTransformGizmo()
	{
		const UInteractiveToolsContext* ToolsContext = this->SharedEnvironment->EditorProvider->ToolsContext;
		if (!ToolsContext)
		{
			return nullptr;
		}

		UTransformGizmo* TransformGizmo = UE::EditorTransformGizmoUtil::FindDefaultTransformGizmo(ToolsContext->ToolManager);
		if (!this->Assert.IsNotNull(TransformGizmo, TEXT("Transform gizmo is null")))
		{
			return nullptr;
		};

		return TransformGizmo;
	}

	template <typename Derived, typename AsserterType>
	void TTransformGizmoTest<Derived, AsserterType>::SetTransformMode(const EGizmoTransformMode InTransformMode)
	{
		// Assumes viewport focus and object selection
		this->TestCommandBuilder
		.template DoAsync<bool>(
			TEXT("Set Interaction Mode"),
			[this, InTransformMode]() -> TAsyncResult<bool>
			{
				const TSharedRef<IAsyncDriverSequence> LocalSequence = this->Driver->CreateSequence();
				LocalSequence->Actions()
				.Type(Private::GetTransformModeKeyBind(InTransformMode));

				return LocalSequence->Perform();
			},
			[this, InTransformMode](bool)
			{
				if (UTransformGizmo* TransformGizmo = GetTransformGizmo())
				{
					ASSERT_THAT(AreEqual(FTransformGizmoAccessor().GetCurrentMode(*TransformGizmo), InTransformMode, TEXT("Transform gizmo is in the expected interaction mode")));
				}
			},
			this->DriverWaitTimeout);			
	}

	template <typename Derived, typename AsserterType>
	void TTransformGizmoTest<Derived, AsserterType>::SetCoordinateSystem(const ECoordSystem InCoordinateSystem)
	{
		if (FEditorViewportClient* ViewportClient = this->SharedEnvironment->EditorProvider->GetEditorViewportClient())
		{
			ViewportClient->SetWidgetCoordSystemSpace(InCoordinateSystem);
		}
	}
	
	inline TAutoConsoleVariable<int32> CVarDragSteps(
		TEXT("Editor.Gizmos.Tests.DragSteps"),
		16,
		TEXT("Controls the number of steps in a simulated drag.")
	);
	
	inline TAutoConsoleVariable<float> CVarDragScale(
		TEXT("Editor.Gizmos.Test.DragScale"),
		.25f,
		TEXT("The default size of test mouse moves relative to the size of the viewport.")
	);

	template <typename Derived, typename AsserterType>
	void TTransformGizmoTest<Derived, AsserterType>::TestTransformDirectAxis(
		const TArray<FKey>& InModifierKeys, const TArray<EMouseButtons::Type>& InMouseButtons, const ETransformGizmoPartIdentifier InPartId, const EAxis::Type InAxis, const FVector2D& InDragDirection,
		const TFunction<float(const FTransform&, const FTransform&, const EAxis::Type)>& InGetDeltaFunction, const TFunction<FString(const FTransform&, const EAxis::Type)>& InGetValueStringFunction,
		const FString& InValuePastFormLabel, const TOptional<FVector2D>& InClickReferencePosition)
	{
		this->TestTransformDirectAxisInternal(
			InModifierKeys,
			InMouseButtons,
			InPartId,
			InAxis,
			TOptional<const Tests::FLocator>(),
			Tests::FLocator::FromOffset(
				FIntPoint(InDragDirection.X * (this->SharedEnvironment->EditorProvider->ViewportSize.X * CVarDragScale.GetValueOnGameThread()),
					InDragDirection.Y * (this->SharedEnvironment->EditorProvider->ViewportSize.Y * CVarDragScale.GetValueOnGameThread())),
					CVarDragSteps.GetValueOnAnyThread()),
			InGetDeltaFunction,
			InGetValueStringFunction,
			InValuePastFormLabel,
			InClickReferencePosition);
	}

	template <typename Derived, typename AsserterType>
	void TTransformGizmoTest<Derived, AsserterType>::TestTransformDirectAxis(
		const TArray<FKey>& InModifierKeys, const TArray<EMouseButtons::Type>& InMouseButtons, const ETransformGizmoPartIdentifier InPartId, const EAxis::Type InAxis, const TOptional<const Tests::FLocator>& InStartLocatorOverride, const Tests::FLocator::FOffsetFunction& InDragFunction,
		const TFunction<float(const FTransform&, const FTransform&, const EAxis::Type)>& InGetDeltaFunction, const TFunction<FString(const FTransform&, const EAxis::Type)>& InGetValueStringFunction,
		const FString& InValuePastFormLabel, const TOptional<FVector2D>& InClickReferencePosition)
	{
		this->TestTransformDirectAxisInternal(
			InModifierKeys,
			InMouseButtons,
			InPartId,
			InAxis,
			InStartLocatorOverride,
			Tests::FLocator::FromOffsetFunction(
				[this, InDragFunction](const float InAlpha)
				{
					return InDragFunction(InAlpha) * UserDragDirectionMultiplier;
				},
				CVarDragSteps.GetValueOnAnyThread()),
			InGetDeltaFunction,
			InGetValueStringFunction,
			InValuePastFormLabel,
			InClickReferencePosition);
	}

	template <typename Derived, typename AsserterType>
	void TTransformGizmoTest<Derived, AsserterType>::TestTransformDirectAxisInternal(
		const TArray<FKey>& InModifierKeys, const TArray<EMouseButtons::Type>& InMouseButtons, const ETransformGizmoPartIdentifier InPartId, const EAxis::Type InAxis, const TOptional<const Tests::FLocator>& InStartLocatorOverride, const Tests::FLocator& InEndLocator,
		const TFunction<float(const FTransform&, const FTransform&, const EAxis::Type)>& InGetDeltaFunction, const TFunction<FString(const FTransform&, const EAxis::Type)>& InGetValueStringFunction,
		const FString& InValuePastFormLabel, const TOptional<FVector2D>& InClickReferencePosition)
	{
		using namespace UE::Editor::InteractiveToolsFramework::Tests;

		AActor* TestActor = this->TestWorld->GetActor();
		ASSERT_THAT(IsNotNull(TestActor, TEXT("Test actor isn't valid")));

		const FTransform InitialTransform = TestActor->GetTransform();

		Tests::FLocator StartLocator = Tests::FLocator::Empty();
		if (InStartLocatorOverride.IsSet())
		{
			StartLocator = InStartLocatorOverride.GetValue();
		}
		else
		{
			const TOptional<FVector2D> ClickReferencePosition = InClickReferencePosition.IsSet()
				? InClickReferencePosition
				: this->GetDefaultClickReferencePosition(InPartId, InAxis);
			ASSERT_THAT(IsTrue(ClickReferencePosition.IsSet(), *FString::Printf(TEXT("Unable to resolve a click reference position for gizmo part %d"), static_cast<uint32>(InPartId))));

			FVector2D ClickPosition2D = FVector2D::ZeroVector;
			const bool bResolvedClickPosition = this->GetClickPositionForPart(InPartId, ClickReferencePosition.GetValue(), ClickPosition2D);
			ASSERT_THAT(IsTrue(bResolvedClickPosition, *FString::Printf(TEXT("Unable to get click position for gizmo part %d"), static_cast<uint32>(InPartId))));

			StartLocator = FLocator::FromOffset(
				this->SharedEnvironment->EditorProvider->ViewportLocator.ToSharedRef(),
				FIntPoint(ClickPosition2D.X, ClickPosition2D.Y));
		}

		this->DoClickDrag(
			this->TestCommandBuilder,
			InModifierKeys,
			InMouseButtons,
			StartLocator,
			InEndLocator);

		this->TestCommandBuilder
			.Then(*this->CommandDescriptions.Add_GetRef(FString::Printf(TEXT("Check that the actor was %s in the %s axis"), *InValuePastFormLabel, LexToString(InAxis))),
				[this, InitialTransform, InAxis, InValuePastFormLabel, TestActor,
					GetDeltaFunction = InGetDeltaFunction,
					GetValueStringFunction = InGetValueStringFunction]()
				{
					ASSERT_THAT(IsNotNull(TestActor, TEXT("Test actor isn't valid")));

					const FTransform NewTransform = TestActor->GetTransform();
					const float Delta = GetDeltaFunction(InitialTransform, NewTransform, InAxis);

					ASSERT_THAT(IsFalse(FMath::IsNearlyZero(Delta, UE_KINDA_SMALL_NUMBER), *FString::Printf(TEXT("Actor should have %s along axis (was %s, is now %s"),
						*InValuePastFormLabel,
						*GetValueStringFunction(InitialTransform, InAxis),
						*GetValueStringFunction(NewTransform, InAxis))));
				});
	}
	
	
	template <typename Derived, typename AsserterType>
	void TTransformGizmoTest<Derived, AsserterType>::TestTransformIndirectAxis(
		const TArray<FKey>& InModifierKeys, const TArray<EMouseButtons::Type>& InMouseButtons, const EAxis::Type InAxis, const FVector2D& InDragDirection,
		const TFunction<float(const FTransform&, const FTransform&, const EAxis::Type)>& InGetDeltaFunction, const TFunction<FString(const FTransform&, const EAxis::Type)>& InGetValueStringFunction,
		const FString& InValuePastFormLabel)
	{
		using namespace UE::Editor::InteractiveToolsFramework::Tests;

		AActor* TestActor = this->TestWorld->GetActor();
		ASSERT_THAT(IsNotNull(TestActor, TEXT("Test actor isn't valid")));

		const FTransform InitialTransform = TestActor->GetTransform();

		// Pressing at the viewport centre can land on a handle and let the direct behavior win the press instead.
		const TOptional<FVector2D> StartPosition = GetIndirectDragStartPosition();
		ASSERT_THAT(IsTrue(StartPosition.IsSet(), TEXT("Unable to resolve a drag start position clear of the gizmo")));

		this->DoClickDrag(
			this->TestCommandBuilder,
			InModifierKeys,
			InMouseButtons,
			FLocator::FromOffset(
				this->SharedEnvironment->EditorProvider->ViewportLocator.ToSharedRef(),
				FIntPoint(StartPosition.GetValue().X, StartPosition.GetValue().Y)),
			FLocator::FromOffset(
				FIntPoint(InDragDirection.X * (this->SharedEnvironment->EditorProvider->ViewportSize.X * CVarDragScale.GetValueOnGameThread()),
					InDragDirection.Y * (this->SharedEnvironment->EditorProvider->ViewportSize.Y * CVarDragScale.GetValueOnGameThread())),
					CVarDragSteps.GetValueOnAnyThread()));

		this->TestCommandBuilder
			.Then(*this->CommandDescriptions.Add_GetRef(FString::Printf(TEXT("Check that the actor was %s in the %s axis"), *InValuePastFormLabel, LexToString(InAxis))),
				[this, InitialTransform, InAxis, InValuePastFormLabel, TestActor,
					GetDeltaFunction = InGetDeltaFunction,
					GetValueStringFunction = InGetValueStringFunction]()
				{
					ASSERT_THAT(IsNotNull(TestActor, TEXT("Test actor isn't valid")));

					const FTransform NewTransform = TestActor->GetTransform();
					const float Delta = GetDeltaFunction(InitialTransform, NewTransform, InAxis);

					ASSERT_THAT(IsFalse(FMath::IsNearlyZero(Delta, UE_KINDA_SMALL_NUMBER), *FString::Printf(TEXT("Actor should have %s along axis (was %s, is now %s"),
						*InValuePastFormLabel,
						*GetValueStringFunction(InitialTransform, InAxis),
						*GetValueStringFunction(NewTransform, InAxis))));
				});
	}
}

#endif
