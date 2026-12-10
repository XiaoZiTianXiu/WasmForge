// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RootMotionModifier.h"
#include "GameFramework/Character.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "MotionWarpingComponent.h"
#include "MotionWarpingAdapter.h"
#include "DrawDebugHelpers.h"
#include "UObject/FortniteMainBranchObjectVersion.h"
#include "VisualLogger/VisualLogger.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RootMotionModifier)


namespace FMotionWarpingRuntimeCVars
{
	// @todo: Switch this to default true after more testing.
	bool bUseMeshScale = false;
	static FAutoConsoleVariableRef CVarMotionWarping(
		TEXT("a.MotionWarping.UseMeshScale"),
		bUseMeshScale,
		TEXT("Account for mesh scale when calculating warp points (see CachedOffsetFromWarpPoint)."));
}

// FMotionWarpingTarget
///////////////////////////////////////////////////////////////

FMotionWarpingTarget::FMotionWarpingTarget(const FName& InName, const USceneComponent* InComp, FName InBoneName, bool bInFollowComponent, EWarpTargetLocationOffsetDirection InLocationOffsetDirection, const AActor* InAvatarActor, const FVector& InLocOffset, const FRotator& InRotOffset, bool bInbResolveAtWarpWindowStart)
{
	if (ensure(InComp))
	{
		Name = InName;
		Component = InComp;
		BoneName = InBoneName;
		bFollowComponent = bInFollowComponent;
		LocationOffset = InLocOffset;
		RotationOffset = InRotOffset;
		AvatarActor = InAvatarActor;
		LocationOffsetDirection = InLocationOffsetDirection;
		bResolveAtWarpWindowStart = bInbResolveAtWarpWindowStart;

		FTransform Transform = FTransform::Identity;
		if (BoneName != NAME_None)
		{
			Transform = FMotionWarpingTarget::GetTargetTransformFromComponent(InComp, InBoneName);
		}
		else
		{
			Transform = InComp->GetComponentTransform();
		}

		CacheOffset(Transform);
		RecalculateOffset(Transform);

		Location = Transform.GetLocation();
		Rotation = Transform.Rotator();
	}
}

FMotionWarpingTarget::FMotionWarpingTarget(const FName& InName, const USceneComponent* InComp, FName InBoneName, bool bInFollowComponent, const FVector& InLocOffset, const FRotator& InRotOffset)
	: FMotionWarpingTarget(InName, InComp, InBoneName, bInFollowComponent, EWarpTargetLocationOffsetDirection::TargetsForwardVector, nullptr, InLocOffset, InRotOffset)
{
}

FVector FMotionWarpingTarget::GetOffsetContextVector(const FTransform& InTransform) const
{
	FVector ContextVector = AvatarActor->GetActorLocation() - InTransform.GetLocation();
	if (LocationOffsetDirection == EWarpTargetLocationOffsetDirection::VectorFromTargetToOwner2D)
	{
		ContextVector = FVector::VectorPlaneProject(
					ContextVector,
					FVector::UpVector);
	}
	ContextVector.Normalize();
	
	return ContextVector;
}

FTransform FMotionWarpingTarget::GetTargetTransformFromComponent(const USceneComponent* Comp, const FName& BoneName)
{
	if (Comp == nullptr)
	{
		UE_LOGF(LogMotionWarping, Warning, "FMotionWarpingTarget::GetTargetTransformFromComponent: Invalid Component");
		return FTransform::Identity;
	}

	if (Comp->DoesSocketExist(BoneName) == false)
	{
		UE_LOGF(LogMotionWarping, Warning, "FMotionWarpingTarget::GetTargetTransformFromComponent: Invalid Bone or Socket. Comp: %ls Owner: %ls BoneName: %ls",
			*GetNameSafe(Comp), *GetNameSafe(Comp->GetOwner()), *BoneName.ToString());

		return Comp->GetComponentTransform();
	}

	return Comp->GetSocketTransform(BoneName);
}

void URootMotionModifier_Warp::Serialize(FArchive& Ar)
{
	// Handle change of default blend type
	Ar.UsingCustomVersion(FFortniteMainBranchObjectVersion::GUID);
	const int32 CustomVersion = Ar.CustomVer(FFortniteMainBranchObjectVersion::GUID);
	if (Ar.IsLoading())
	{
		if (CustomVersion < FFortniteMainBranchObjectVersion::ChangeDefaultAlphaBlendType)
		{
			// Switch the default back to Linear so old data remains the same
			// Important: this is done before loading so if data has changed from default it still works
			AddTranslationEasingFunc = EAlphaBlendOption::Linear;
		}
	}

	// Now load so any other deprecation fixup can work properly
	Super::Serialize(Ar);

	if (Ar.IsLoading())
	{
		PRAGMA_DISABLE_DEPRECATION_WARNINGS
		if (CustomVersion < FFortniteMainBranchObjectVersion::RootMotionModifierRotationOffset)
		{
			if (RotationType == EMotionWarpRotationType::OppositeDefault)
			{
				RotationType = EMotionWarpRotationType::Default;
				AdditionalRotationOffset.Yaw += 180.0f;
				AdditionalRotationOffset.Normalize();
			}
			else if ( RotationType == EMotionWarpRotationType::OppositeFacing )
			{
				RotationType = EMotionWarpRotationType::Facing;
				AdditionalRotationOffset.Yaw += 180.0f;
				AdditionalRotationOffset.Normalize();
			}
		}
		PRAGMA_ENABLE_DEPRECATION_WARNINGS
	}
}

FTransform FMotionWarpingTarget::GetTargetTrasform() const
{
	if (Component.IsValid() && bFollowComponent)
	{
		FTransform Transform = FTransform::Identity;
		if (BoneName != NAME_None)
		{
			Transform = FMotionWarpingTarget::GetTargetTransformFromComponent(Component.Get(), BoneName);
		}
		else
		{
			Transform = Component->GetComponentTransform();
		}

		RecalculateOffset(Transform);
		return FTransform(Transform.GetRotation(), Transform.GetLocation());
	}

	return FTransform(Rotation, Location);
}

/*	Because vector from target to owner changes during warping, offset needs to be cached. */
void FMotionWarpingTarget::CacheOffset(const FTransform& InTransform)
{
	// Forward offset doesn't need to be cached if it's the only one used. Otherwise, cache it too.
	bCacheForwardOffset =
		(LocationOffsetDirection == EWarpTargetLocationOffsetDirection::VectorFromTargetToOwner || 
		LocationOffsetDirection == EWarpTargetLocationOffsetDirection::VectorFromTargetToOwner2D) &&
			FMath::Abs(LocationOffset.X) > SMALL_NUMBER &&
				(FMath::Abs(LocationOffset.Y) > SMALL_NUMBER || FMath::Abs(LocationOffset.Z) > SMALL_NUMBER);
	
	if (LocationOffsetDirection == EWarpTargetLocationOffsetDirection::VectorFromTargetToOwner || 
		LocationOffsetDirection == EWarpTargetLocationOffsetDirection::VectorFromTargetToOwner2D)
	{
		if (AvatarActor.IsValid())
		{
			const FVector ContextVector = GetOffsetContextVector(InTransform);
			const FVector RightVector = -FVector::CrossProduct(ContextVector, FVector::UpVector);

			if (bCacheForwardOffset)
			{
				CachedForwardOffset = (ContextVector * LocationOffset.X);
			}

			CachedRightOffset = RightVector * LocationOffset.Y;
			CachedUpOffset = -FVector::CrossProduct(RightVector, ContextVector) * LocationOffset.Z;
		}
		else
		{
			UE_LOGF(LogMotionWarping, Warning, "Motion warping offset is set to %ls but avatar actor is invalid", *UEnum::GetValueAsString(LocationOffsetDirection));
		}
	}
}

void FMotionWarpingTarget::RecalculateOffset(FTransform& InTransform) const
{
	FVector Offset = FVector::ZeroVector;
	
	switch (LocationOffsetDirection)
	{
		case EWarpTargetLocationOffsetDirection::TargetsForwardVector:
			Offset = LocationOffset;
			break;
			
		case EWarpTargetLocationOffsetDirection::VectorFromTargetToOwner:
		case EWarpTargetLocationOffsetDirection::VectorFromTargetToOwner2D:
			if (AvatarActor.IsValid())
			{
				if (bCacheForwardOffset)
				{
					Offset = Component->GetComponentTransform().Inverse().TransformVector(CachedForwardOffset + CachedUpOffset + CachedRightOffset);
				}
				else
				{
					const FVector ContextVector = GetOffsetContextVector(InTransform);
					const FVector ForwardOffset = (ContextVector * LocationOffset.X);
					
					Offset = Component->GetComponentTransform().Inverse().TransformVector(ForwardOffset + CachedUpOffset + CachedRightOffset);
				}
			}
			else
			{
				UE_LOGF(LogMotionWarping, Warning, "Motion warping offset is set to %ls but avatar actor is invalid", *UEnum::GetValueAsString(LocationOffsetDirection));
			}
			break;
			
		case EWarpTargetLocationOffsetDirection::WorldSpace:
			Offset = Component->GetComponentTransform().Inverse().TransformVector(LocationOffset);
			break;
			
		default:
			checkNoEntry();
	}
	
	InTransform = FTransform(RotationOffset, Offset) * InTransform;
}

// URootMotionModifier
///////////////////////////////////////////////////////////////

URootMotionModifier::URootMotionModifier(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

UMotionWarpingComponent* URootMotionModifier::GetOwnerComponent() const
{
	return Cast<UMotionWarpingComponent>(GetOuter());
}

UMotionWarpingBaseAdapter* URootMotionModifier::GetOwnerAdapter() const
{
	UMotionWarpingComponent* OwnerComp = GetOwnerComponent();
	return OwnerComp ? OwnerComp->GetOwnerAdapter() : nullptr;
}

AActor* URootMotionModifier::GetActorOwner() const
{
	if (UMotionWarpingBaseAdapter* OwnerAdapter = GetOwnerAdapter())
	{
		return OwnerAdapter->GetActor();
	}

	return nullptr;
}

TSharedPtr<FRootMotionModifierSwapState> URootMotionModifier::GetSwapState() const
{
	TSharedPtr<FRootMotionModifierSwapState> Result = MakeShared<FRootMotionModifierSwapState>();
	PopulateSwapState(Result);
	return Result;
}

void URootMotionModifier::PopulateSwapState(TSharedPtr<FRootMotionModifierSwapState> InSwapState) const
{
	InSwapState->StartTime = StartTime;
	InSwapState->EndTime = EndTime;
	InSwapState->PreviousPosition = PreviousPosition;
	InSwapState->CurrentPosition = CurrentPosition;
	InSwapState->Weight = Weight;
	InSwapState->PlayRate = PlayRate;
	InSwapState->StartTransform = StartTransform;
	InSwapState->ActualStartTime = ActualStartTime;
	InSwapState->TotalRootMotionWithinWindow = TotalRootMotionWithinWindow;
	InSwapState->State = State;
}

void URootMotionModifier::RestoreFromSwapState(TSharedPtr<FRootMotionModifierSwapState> InSwapState)
{
	StartTime = InSwapState->StartTime;
	EndTime = InSwapState->EndTime;
	PreviousPosition = InSwapState->PreviousPosition;
	CurrentPosition = InSwapState->CurrentPosition;
	Weight = InSwapState->Weight;
	PlayRate = InSwapState->PlayRate;
	StartTransform = InSwapState->StartTransform;
	ActualStartTime = InSwapState->ActualStartTime;
	TotalRootMotionWithinWindow = InSwapState->TotalRootMotionWithinWindow;
	State = InSwapState->State;
}

void URootMotionModifier::Update(const FMotionWarpingUpdateContext& Context)
{
	const AActor* ActorOwner = GetActorOwner();

	// Mark for removal if our animation is not relevant anymore
	if (!Context.Animation.IsValid() || Context.Animation.Get() != Animation)
	{
		UE_LOGF(LogMotionWarping, Verbose, "MotionWarping: Marking RootMotionModifier for removal. Reason: Animation is not valid. Char: %ls Current Animation: %ls. Window: Animation: %ls [%f %f] [%f %f]",
			*GetNameSafe(ActorOwner), *GetNameSafe(Context.Animation.Get()), *GetNameSafe(Animation.Get()), StartTime, EndTime, PreviousPosition, CurrentPosition);

		SetState(ERootMotionModifierState::MarkedForRemoval);
		return;
	}

	// Update playback times and weight
	PreviousPosition = Context.PreviousPosition;
	CurrentPosition = Context.CurrentPosition;
	Weight = Context.Weight;
	PlayRate = Context.PlayRate;

	// Mark for removal if the animation already passed the warping window
	if (PreviousPosition >= EndTime)
	{
		UE_LOGF(LogMotionWarping, Verbose, "MotionWarping: Marking RootMotionModifier for removal. Reason: Window has ended. Char: %ls Animation: %ls [%f %f] [%f %f]",
			*GetNameSafe(ActorOwner), *GetNameSafe(Animation.Get()), StartTime, EndTime, PreviousPosition, CurrentPosition);

		SetState(ERootMotionModifierState::MarkedForRemoval);
		return;
	}

	// Mark for removal if we jumped to a position outside the warping window
	if (State == ERootMotionModifierState::Active && PreviousPosition < EndTime && (CurrentPosition > EndTime || CurrentPosition < StartTime))
	{
		const float ExpectedDelta = Context.DeltaSeconds * Context.PlayRate;
		const float ActualDelta = CurrentPosition - PreviousPosition;
		if (!FMath::IsNearlyZero(FMath::Abs(ActualDelta - ExpectedDelta), KINDA_SMALL_NUMBER))
		{
			UE_LOGF(LogMotionWarping, Verbose, "MotionWarping: Marking RootMotionModifier for removal. Reason: CurrentPosition manually changed. PrevPos: %f CurrPos: %f DeltaTime: %f ExpectedDelta: %f ActualDelta: %f",
				PreviousPosition, CurrentPosition, Context.DeltaSeconds, ExpectedDelta, ActualDelta);

			SetState(ERootMotionModifierState::MarkedForRemoval);
			return;
		}
	}

	// Check if we are inside the warping window
	if (PreviousPosition >= StartTime && PreviousPosition < EndTime)
	{
		// If we were waiting, switch to active
		if (GetState() == ERootMotionModifierState::Waiting)
		{
			SetState(ERootMotionModifierState::Active);
		}
	}

	if (State == ERootMotionModifierState::Active)
	{
		if (UMotionWarpingComponent* OwnerComp = GetOwnerComponent())
		{
			OnUpdateDelegate.ExecuteIfBound(OwnerComp, this);
		}
	}
}

void URootMotionModifier::SetState(ERootMotionModifierState NewState)
{
	if (State != NewState)
	{
		ERootMotionModifierState LastState = State;

		State = NewState;

		OnStateChanged(LastState);
	}
}

void URootMotionModifier::OnStateChanged(ERootMotionModifierState LastState)
{
	if (UMotionWarpingComponent* OwnerComp = GetOwnerComponent())
	{
		if (LastState != ERootMotionModifierState::Active && State == ERootMotionModifierState::Active)
		{
			const UMotionWarpingBaseAdapter* OwnerAdapter = GetOwnerAdapter();

			checkf(OwnerAdapter, TEXT("Root motion modifiers expect an owner and adapter"));

			const FVector CurrentLocation = OwnerAdapter->GetVisualRootLocation();
			const FQuat CurrentRotation = OwnerAdapter->GetCurrentRotation();
			
			ActualStartTime = PreviousPosition;

			StartTransform = FTransform(CurrentRotation, CurrentLocation);

			TotalRootMotionWithinWindow = UMotionWarpingUtilities::ExtractRootMotionFromAnimation(Animation.Get(), StartTime, EndTime);

#if ENABLE_VISUAL_LOG
			if (FVisualLogger::IsRecording())
			{
				const URootMotionModifier_Warp* WarpMod = Cast<URootMotionModifier_Warp>(this);
				const AActor* Owner = OwnerComp->GetOwner();
				UE_VLOG(Owner, LogMotionWarping, Log, TEXT("Modifier ACTIVE: %s Target:%s Anim:%s Time:[%.2f-%.2f] Pos:%s"),
					*GetNameSafe(this), WarpMod ? *WarpMod->WarpTargetName.ToString() : TEXT("N/A"),
					*GetNameSafe(Animation.Get()), StartTime, EndTime, *CurrentLocation.ToCompactString());
			}
#endif

			OnActivateDelegate.ExecuteIfBound(OwnerComp, this);
		}
		else if (LastState == ERootMotionModifierState::Active && (State == ERootMotionModifierState::Disabled || State == ERootMotionModifierState::MarkedForRemoval))
		{
#if ENABLE_VISUAL_LOG
			if (FVisualLogger::IsRecording())
			{
				const URootMotionModifier_Warp* WarpMod = Cast<URootMotionModifier_Warp>(this);
				const AActor* Owner = OwnerComp->GetOwner();
				const TCHAR* StateStr = State == ERootMotionModifierState::Disabled ? TEXT("DISABLED") : TEXT("REMOVED");
				UE_VLOG(Owner, LogMotionWarping, Log, TEXT("Modifier %s: %s Target:%s Anim:%s Time:[%.2f-%.2f]"),
					StateStr, *GetNameSafe(this), WarpMod ? *WarpMod->WarpTargetName.ToString() : TEXT("N/A"),
					*GetNameSafe(Animation.Get()), StartTime, EndTime);
			}
#endif

			OnDeactivateDelegate.ExecuteIfBound(OwnerComp, this);
		}
	}
}

URootMotionModifier_Warp::URootMotionModifier_Warp(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

void URootMotionModifier_Warp::Update(const FMotionWarpingUpdateContext& Context)
{
	// Update playback times and state
	Super::Update(Context);

	// Cache sync point transform and trigger OnTargetTransformChanged if needed
	UMotionWarpingComponent* OwnerComp = GetOwnerComponent();
	if (OwnerComp && GetState() == ERootMotionModifierState::Active)
	{
		const FMotionWarpingTarget* WarpTargetPtr = OwnerComp->FindWarpTarget(WarpTargetName);

		// Disable if there is no target for us
		if (WarpTargetPtr == nullptr)
		{
			UE_LOGF(LogMotionWarping, Verbose, "MotionWarping: Marking RootMotionModifier as Disabled. Reason: Invalid Warp Target (%ls). Char: %ls Animation: %ls [%f %f] [%f %f]",
				*WarpTargetName.ToString(), *GetNameSafe(OwnerComp->GetOwner()), *GetNameSafe(Animation.Get()), StartTime, EndTime, PreviousPosition, CurrentPosition);

			SetState(ERootMotionModifierState::Disabled);
			return;
		}

		bRootMotionPaused = WarpTargetPtr->bRootMotionPaused;
		bWarpingPaused = WarpTargetPtr->bWarpingPaused;
		
		// Get the warp point sent by the game
		FTransform WarpPointTransformGame;
		
		if (WarpTargetPtr->bResolveAtWarpWindowStart)
		{
			if (!bHasWindowStartWarpTargetTransform)
			{
				// bFollowComponent has the behavior of reevaluating the target transform
				// use it for a single frame here to cache the target transform at the beginning of MW window
				FMotionWarpingTarget TargetAtWindowStart = *WarpTargetPtr;
				TargetAtWindowStart.bFollowComponent = true;

				// Re-cache the offset directions so they reflect the owner's position at window start
				if (const USceneComponent* TargetComp = TargetAtWindowStart.Component.Get())
				{
					const FTransform CompTransform = TargetAtWindowStart.BoneName != NAME_None
						? FMotionWarpingTarget::GetTargetTransformFromComponent(TargetComp, TargetAtWindowStart.BoneName)
						: TargetComp->GetComponentTransform();
					TargetAtWindowStart.CacheOffset(CompTransform);
				}

				WindowStartWarpTargetTransform = TargetAtWindowStart.GetTargetTrasform();
				bHasWindowStartWarpTargetTransform = true;

				// Store the resolved transform on the warp target so other readers (e.g. switch off conditions) see the same transform as this warp
				TargetAtWindowStart.Location = WindowStartWarpTargetTransform.GetLocation();
				TargetAtWindowStart.Rotation = WindowStartWarpTargetTransform.Rotator();
				TargetAtWindowStart.bFollowComponent = false;
				OwnerComp->AddOrUpdateWarpTarget(TargetAtWindowStart);
			}
			WarpPointTransformGame = WindowStartWarpTargetTransform;
		}
		else
		{
			WarpPointTransformGame = WarpTargetPtr->GetTargetTrasform();
		}

		// Cache the rotation offset to later apply when rotation warping 
		RotationOffset = WarpTargetPtr->RotationOffset.Quaternion();
		
		// Initialize our target transform (where the root should end at the end of the window) with the warp point sent by the game
		FTransform TargetTransform = WarpPointTransformGame;

		// Check if a warp point is defined in the animation. If so, we need to extract it and offset the target transform 
		// the same amount the root bone is offset from the warp point in the animation
		if (WarpPointAnimProvider != EWarpPointAnimProvider::None)
		{
			if (!CachedOffsetFromWarpPoint.IsSet())
			{
				if (const UMotionWarpingBaseAdapter* OwnerAdapter = GetOwnerAdapter())
				{
					if (WarpPointAnimProvider == EWarpPointAnimProvider::Static)
					{
						CachedOffsetFromWarpPoint = UMotionWarpingUtilities::CalculateRootTransformRelativeToWarpPointAtTime(*OwnerAdapter, GetAnimation(), EndTime, WarpPointAnimTransform);
					}
					else if (WarpPointAnimProvider == EWarpPointAnimProvider::Bone)
					{
						CachedOffsetFromWarpPoint = UMotionWarpingUtilities::CalculateRootTransformRelativeToWarpPointAtTime(*OwnerAdapter, GetAnimation(), EndTime, WarpPointAnimBoneName);
					}

					// Scale the animation-space offset by mesh world scale so the target accounts for the scaled skeleton
					if (FMotionWarpingRuntimeCVars::bUseMeshScale && CachedOffsetFromWarpPoint.IsSet())
					{
						if (const USkeletalMeshComponent* Mesh = OwnerAdapter->GetMesh())
						{
							CachedOffsetFromWarpPoint.GetValue().ScaleTranslation(Mesh->GetComponentTransform().GetScale3D());
						}
					}
				}
			}

			// Update Target Transform based on the offset between the root and the warp point in the animation
			TargetTransform = CachedOffsetFromWarpPoint.GetValue() * WarpPointTransformGame;
		}
		
		CachedTargetTransform *= RootMotionRemainingAfterNotify.Inverse();
		
		if (!CachedTargetTransform.Equals(TargetTransform))
		{
			CachedTargetTransform = TargetTransform;

			OnTargetTransformChanged();
		}
	}
}

void URootMotionModifier_Warp::OnTargetTransformChanged()
{
 	if (const UMotionWarpingBaseAdapter* WarpingAdapter = GetOwnerAdapter())
	{
		ActualStartTime = PreviousPosition;

		const FQuat CurrentRotation = WarpingAdapter->GetCurrentRotation();
		const FVector CurrentLocation = WarpingAdapter->GetVisualRootLocation();
		StartTransform = FTransform(CurrentRotation, CurrentLocation);
	}
}

void URootMotionModifier_Warp::OnStateChanged(ERootMotionModifierState LastState)
{
	Super::OnStateChanged(LastState);

	if (bSubtractRemainingRootMotion)
	{
		RootMotionRemainingAfterNotify = UMotionWarpingUtilities::ExtractRootMotionFromAnimation(Animation.Get(), EndTime, Animation.Get()->GetPlayLength());
	}
	
	if (GetState() == ERootMotionModifierState::Active &&
		LastState != ERootMotionModifierState::Active)
	{
		bHasWindowStartWarpTargetTransform = false;
		WindowStartWarpTargetTransform = FTransform::Identity;
	}
}


TSharedPtr<FRootMotionModifierSwapState> URootMotionModifier_Warp::GetSwapState() const
{
	TSharedPtr<FRootMotionModifierSwapState> Result = MakeShared<FRootMotionModifier_WarpSwapState>();
	PopulateSwapState(Result);
	return Result;
}

void URootMotionModifier_Warp::PopulateSwapState(TSharedPtr<FRootMotionModifierSwapState> InSwapState) const
{
	Super::PopulateSwapState(InSwapState);

	TSharedPtr<FRootMotionModifier_WarpSwapState> WarpSwapState = StaticCastSharedPtr<FRootMotionModifier_WarpSwapState>(InSwapState);

	WarpSwapState->AdditionalRotationOffset = AdditionalRotationOffset;
	WarpSwapState->CachedTargetTransform = CachedTargetTransform;
	WarpSwapState->RootMotionRemainingAfterNotify = RootMotionRemainingAfterNotify;
	WarpSwapState->CachedOffsetFromWarpPoint = CachedOffsetFromWarpPoint;
	WarpSwapState->RotationOffset = RotationOffset;
	WarpSwapState->bWarpingPaused = bWarpingPaused;
	WarpSwapState->bRootMotionPaused = bRootMotionPaused;
	WarpSwapState->bHasWindowStartWarpTargetTransform = bHasWindowStartWarpTargetTransform;
	WarpSwapState->WindowStartWarpTargetTransform = WindowStartWarpTargetTransform;
}

void URootMotionModifier_Warp::RestoreFromSwapState(TSharedPtr<FRootMotionModifierSwapState> InSwapState)
{
	Super::RestoreFromSwapState(InSwapState);

	TSharedPtr<FRootMotionModifier_WarpSwapState> WarpSwapState = StaticCastSharedPtr<FRootMotionModifier_WarpSwapState>(InSwapState);

	AdditionalRotationOffset = WarpSwapState->AdditionalRotationOffset;
	CachedTargetTransform = WarpSwapState->CachedTargetTransform;
	RootMotionRemainingAfterNotify = WarpSwapState->RootMotionRemainingAfterNotify;
	CachedOffsetFromWarpPoint = WarpSwapState->CachedOffsetFromWarpPoint;
	RotationOffset = WarpSwapState->RotationOffset;
	bWarpingPaused = WarpSwapState->bWarpingPaused;
	bRootMotionPaused = WarpSwapState->bRootMotionPaused;
	bHasWindowStartWarpTargetTransform = WarpSwapState->bHasWindowStartWarpTargetTransform;
	WindowStartWarpTargetTransform = WarpSwapState->WindowStartWarpTargetTransform;
}

FQuat URootMotionModifier_Warp::GetTargetRotation() const
{
	switch (RotationType)
	{
		case EMotionWarpRotationType::Default:
			return FQuat::MakeFromRotator(AdditionalRotationOffset) * CachedTargetTransform.GetRotation();
		
		case EMotionWarpRotationType::Facing:
			if (const AActor* ActorOwner = GetActorOwner())
			{
				const FTransform& ActorTransform = ActorOwner->GetActorTransform();
				const FVector ToSyncPoint = (CachedTargetTransform.GetLocation() - ActorTransform.GetLocation()).GetSafeNormal2D();
				return FQuat::MakeFromRotator(AdditionalRotationOffset) * FRotationMatrix::MakeFromXZ(ToSyncPoint, FVector::UpVector).ToQuat();
			}
			break;
		
		default:
			checkNoEntry();
	}

	return FQuat::Identity;
}

FQuat URootMotionModifier_Warp::WarpRotation(const FTransform& RootMotionDelta, const FTransform& RootMotionTotal, float DeltaSeconds)
{
	if (bRootMotionPaused)
	{
		return FQuat::Identity;
	}

	if (bWarpingPaused)
	{
		return RootMotionDelta.GetRotation();
	}
	
	FQuat CurrentRotation;
	FQuat TargetRotation;

	if (const UMotionWarpingBaseAdapter* WarpingAdapter = GetOwnerAdapter())
	{
		CurrentRotation = WarpingAdapter->GetCurrentRotation() * WarpingAdapter->GetBaseVisualRotationOffset();
		TargetRotation = CurrentRotation.Inverse() * (GetTargetRotation() * WarpingAdapter->GetBaseVisualRotationOffset() * RootMotionRemainingAfterNotify.GetRotation().Inverse());
	}
	else
	{
		// No owner, no warping possible
		return FQuat::Identity;
	}

	const FQuat TotalRootMotionRotation = RootMotionTotal.GetRotation();

	// Turn the desired orientation for this frame into a warp correction (relative to the animation's own rotation) and compose it onto the frame's root motion.
	// Shared final step for every method except Scale.
	auto ComposeWarpedRotation = [&RootMotionDelta, &TotalRootMotionRotation](const FQuat& TargetRotThisFrame) -> FQuat
	{
		FQuat DeltaOut = TargetRotThisFrame * TotalRootMotionRotation.Inverse();
		DeltaOut = DeltaOut.Equals(FQuat::Identity) ? FQuat::Identity : DeltaOut;
		return DeltaOut * RootMotionDelta.GetRotation();
	};

	switch (RotationMethod)
	{
	case EMotionWarpRotationMethod::Scale:
		return ComputeScaledRotationDelta(RootMotionDelta, TotalRootMotionRotation, TargetRotation, DeltaSeconds);

	case EMotionWarpRotationMethod::Slerp:
		return ComposeWarpedRotation(FQuat::Slerp(TotalRootMotionRotation, TargetRotation, ComputeRotationWarpAlpha(DeltaSeconds)));

	case EMotionWarpRotationMethod::SlerpWithClampedRate:
	{
		FQuat TargetRotThisFrame = FQuat::Slerp(TotalRootMotionRotation, TargetRotation, ComputeRotationWarpAlpha(DeltaSeconds));
		TargetRotThisFrame = ClampRotationToMaxRate(TotalRootMotionRotation, TargetRotation, TargetRotThisFrame, DeltaSeconds);
		return ComposeWarpedRotation(TargetRotThisFrame);
	}

	case EMotionWarpRotationMethod::ConstantRate:
		return ComposeWarpedRotation(ComputeConstantRateRotation(TotalRootMotionRotation, TargetRotation, DeltaSeconds));

	default:
		checkNoEntry();
		return RootMotionDelta.GetRotation();
	}
}

float URootMotionModifier_Warp::ComputeRotationWarpAlpha(float DeltaSeconds) const
{
	constexpr float RootMotionRotationThreshold = 2.0f * UE_KINDA_SMALL_NUMBER;
	const bool bInjectingRotation = TotalRootMotionWithinWindow.GetRotation().IsIdentity(RootMotionRotationThreshold);

	if (!bInjectingRotation || AddRotationEasingFunc == EAlphaBlendOption::Linear)
	{
		const float TimeRemaining = (EndTime - PreviousPosition) * WarpRotationTimeMultiplier;
		return TimeRemaining > UE_KINDA_SMALL_NUMBER ? FMath::Clamp((DeltaSeconds * PlayRate) / TimeRemaining, 0.f, 1.f) : 1.f;
	}

	const float EffectiveDuration = (EndTime - ActualStartTime) * WarpRotationTimeMultiplier;
	if (EffectiveDuration <= UE_KINDA_SMALL_NUMBER)
	{
		return 1.f;
	}

	const float tPrev = FMath::Clamp((PreviousPosition - ActualStartTime) / EffectiveDuration, 0.f, 1.f);
	const float tCurr = FMath::Clamp((CurrentPosition  - ActualStartTime) / EffectiveDuration, 0.f, 1.f);
	const float e0 = FAlphaBlend::AlphaToBlendOption(tPrev, AddRotationEasingFunc, AddRotationEasingCurve);
	const float e1 = FAlphaBlend::AlphaToBlendOption(tCurr, AddRotationEasingFunc, AddRotationEasingCurve);
	return (e0 < 1.f - UE_KINDA_SMALL_NUMBER) ? FMath::Clamp((e1 - e0) / (1.f - e0), 0.f, 1.f) : 1.f;
}

FQuat URootMotionModifier_Warp::ComputeScaledRotationDelta(const FTransform& RootMotionDelta, const FQuat& TotalRootMotionRotation, const FQuat& TargetRotation, float DeltaSeconds) const
{
	// Scale the animation's rotation so it lands on the target by the window's end.
	const FRotator TotalRotator(TotalRootMotionRotation);
	const FRotator TargetRotator(TargetRotation);

	const double YawDiff   = FMath::FindDeltaAngleDegrees(TotalRotator.Yaw,   TargetRotator.Yaw);
	const double PitchDiff = FMath::FindDeltaAngleDegrees(TotalRotator.Pitch, TargetRotator.Pitch);

	// Target relative to total avoids e.g. 170 & -170 yielding a -1 scale instead of 1.11.
	const double YawScale   = FMath::IsNearlyZero(TotalRotator.Yaw)   ? 0.0 : (TotalRotator.Yaw   + YawDiff)   / TotalRotator.Yaw;
	const double PitchScale = FMath::IsNearlyZero(TotalRotator.Pitch) ? 0.0 : (TotalRotator.Pitch + PitchDiff) / TotalRotator.Pitch;

	const float MaxRotation = WarpMaxRotationRate * DeltaSeconds;
	FRotator ScaledDeltaRotation(RootMotionDelta.GetRotation());
	ScaledDeltaRotation.Yaw   = FMath::Clamp(ScaledDeltaRotation.Yaw   * YawScale,   -MaxRotation, MaxRotation);
	ScaledDeltaRotation.Pitch = FMath::Clamp(ScaledDeltaRotation.Pitch * PitchScale, -MaxRotation, MaxRotation);
	return ScaledDeltaRotation.Quaternion();
}

FQuat URootMotionModifier_Warp::ClampRotationToMaxRate(const FQuat& TotalRootMotionRotation, const FQuat& TargetRotation, const FQuat& SlerpedRotThisFrame, float DeltaSeconds) const
{
	// Keep the slerped result unless it would rotate faster than WarpMaxRotationRate this frame.
	const float MaxAngleDelta       = FMath::Abs(FMath::DegreesToRadians(DeltaSeconds * PlayRate * WarpMaxRotationRate));
	const float AngleDeltaThisFrame = TotalRootMotionRotation.AngularDistance(SlerpedRotThisFrame);

	if (AngleDeltaThisFrame <= MaxAngleDelta)
	{
		return SlerpedRotThisFrame;
	}

	// Too fast. Rotate exactly MaxAngleDelta about Z, toward the target.
	const FVector CrossProduct  = FVector::CrossProduct(TotalRootMotionRotation.Vector(), TargetRotation.Vector());
	const float   SignDirection = FMath::CopySign(1.0f, CrossProduct.Z);
	return FQuat(FVector::ZAxisVector, MaxAngleDelta * SignDirection);
}

FQuat URootMotionModifier_Warp::ComputeConstantRateRotation(const FQuat& TotalRootMotionRotation, const FQuat& TargetRotation, float DeltaSeconds) const
{
	// Step toward the target at a fixed WarpMaxRotationRate, snapping once it is within a frame's budget.
	const float MaxAngleDelta   = FMath::Abs(FMath::DegreesToRadians(DeltaSeconds * PlayRate * WarpMaxRotationRate));
	const float TotalAngleDelta = TotalRootMotionRotation.AngularDistance(TargetRotation);

	if (TotalAngleDelta <= MaxAngleDelta)
	{
		return TargetRotation;
	}

	const FVector CrossProduct  = FVector::CrossProduct(TotalRootMotionRotation.Vector(), TargetRotation.Vector());
	const float   SignDirection = FMath::CopySign(1.0f, CrossProduct.Z);
	return FQuat(FVector::ZAxisVector, MaxAngleDelta * SignDirection);
}

#if !(UE_BUILD_SHIPPING || UE_BUILD_TEST)
void URootMotionModifier_Warp::PrintLog(const FString& Name, const FTransform& OriginalRootMotion, const FTransform& WarpedRootMotion) const
{
	const AActor* ActorOwner = nullptr;

	FVector CurrentLocation;
	USkeletalMeshComponent* SkelMesh = nullptr;

	if (const UMotionWarpingBaseAdapter* WarpingAdapter = GetOwnerAdapter())
	{
		ActorOwner = WarpingAdapter->GetActor();
		SkelMesh = WarpingAdapter->GetMesh();
		CurrentLocation = WarpingAdapter->GetVisualRootLocation();
	}

	if (ActorOwner && SkelMesh)
	{
		const FVector CurrentToTarget = (GetTargetLocation() - CurrentLocation).GetSafeNormal2D();
		const FVector FutureLocation = CurrentLocation + (SkelMesh->ConvertLocalRootMotionToWorld(WarpedRootMotion)).GetTranslation();
		const FRotator CurrentRotation = ActorOwner->GetActorRotation();
		const FRotator FutureRotation = (WarpedRootMotion.GetRotation() * ActorOwner->GetActorQuat()).Rotator();
		const float Dot = FVector::DotProduct(ActorOwner->GetActorForwardVector(), CurrentToTarget);
		const float CurrentDist2D = FVector::Dist2D(GetTargetLocation(), CurrentLocation);
		const float FutureDist2D = FVector::Dist2D(GetTargetLocation(), FutureLocation);
		const float DeltaSeconds = ActorOwner->GetWorld()->GetDeltaSeconds();
		const float Speed = WarpedRootMotion.GetTranslation().Size() / DeltaSeconds;
		const float EndTimeOffset = CurrentPosition - EndTime;

		UE_LOGF(LogMotionWarping, Log, "%ls NetMode: %d Char: %ls Anim: %ls Win: [%f %f][%f %f] DT: %f WT: %f ETOffset: %f Dist2D: %f Z: %f FDist2D: %f FZ: %f Dot: %f Delta: %ls (%f) FDelta: %ls (%f) Speed: %f Loc: %ls FLoc: %ls Rot: %ls FRot: %ls",
			*Name, (int32)ActorOwner->GetWorld()->GetNetMode(), *GetNameSafe(ActorOwner), *GetNameSafe(Animation.Get()), StartTime, EndTime, PreviousPosition, CurrentPosition, DeltaSeconds, ActorOwner->GetWorld()->GetTimeSeconds(), EndTimeOffset,
			CurrentDist2D, (GetTargetLocation().Z - CurrentLocation.Z), FutureDist2D, (GetTargetLocation().Z - FutureLocation.Z), Dot,
			*OriginalRootMotion.GetTranslation().ToString(), OriginalRootMotion.GetTranslation().Size(), *WarpedRootMotion.GetTranslation().ToString(), WarpedRootMotion.GetTranslation().Size(), Speed,
			*CurrentLocation.ToString(), *FutureLocation.ToString(), *CurrentRotation.ToCompactString(), *FutureRotation.ToCompactString());
	}
}
#endif

// URootMotionModifier_SimpleWarp
///////////////////////////////////////////////////////////////

UDEPRECATED_RootMotionModifier_SimpleWarp::UDEPRECATED_RootMotionModifier_SimpleWarp(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

FTransform UDEPRECATED_RootMotionModifier_SimpleWarp::ProcessRootMotion(const FTransform& InRootMotion, float DeltaSeconds)
{
	const ACharacter* CharacterOwner = nullptr;

	if (const UMotionWarpingBaseAdapter* Adapter = GetOwnerAdapter())
	{
		CharacterOwner = Cast<ACharacter>(Adapter->GetActor());
	}

	if (CharacterOwner == nullptr)
	{
		return InRootMotion;
	}

	const FTransform& CharacterTransform = CharacterOwner->GetActorTransform();

	FTransform FinalRootMotion = InRootMotion;

	const FTransform RootMotionTotal = UMotionWarpingUtilities::ExtractRootMotionFromAnimation(Animation.Get(), PreviousPosition, EndTime);

	if (bWarpTranslation)
	{
		FVector DeltaTranslation = InRootMotion.GetTranslation();

		const FTransform RootMotionDelta = UMotionWarpingUtilities::ExtractRootMotionFromAnimation(Animation.Get(), PreviousPosition, FMath::Min(CurrentPosition, EndTime));

		const float HorizontalDelta = RootMotionDelta.GetTranslation().Size2D();
		const float HorizontalTarget = FVector::Dist2D(CharacterTransform.GetLocation(), GetTargetLocation());
		const float HorizontalOriginal = RootMotionTotal.GetTranslation().Size2D();
		const float HorizontalTranslationWarped = !FMath::IsNearlyZero(HorizontalOriginal) ? ((HorizontalDelta * HorizontalTarget) / HorizontalOriginal) : 0.f;

		const FTransform MeshRelativeTransform = FTransform(CharacterOwner->GetBaseRotationOffset(), CharacterOwner->GetBaseTranslationOffset());
		const FTransform MeshTransform = MeshRelativeTransform * CharacterOwner->GetActorTransform();
		DeltaTranslation = MeshTransform.InverseTransformPositionNoScale(GetTargetLocation()).GetSafeNormal2D() * HorizontalTranslationWarped;

		if (!bIgnoreZAxis)
		{
			const float CapsuleHalfHeight = CharacterOwner->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
			const FVector CapsuleBottomLocation = (CharacterOwner->GetActorLocation() - FVector(0.f, 0.f, CapsuleHalfHeight));
			const float VerticalDelta = RootMotionDelta.GetTranslation().Z;
			const float VerticalTarget = GetTargetLocation().Z - CapsuleBottomLocation.Z;
			const float VerticalOriginal = RootMotionTotal.GetTranslation().Z;
			const float VerticalTranslationWarped = !FMath::IsNearlyZero(VerticalOriginal) ? ((VerticalDelta * VerticalTarget) / VerticalOriginal) : 0.f;

			DeltaTranslation.Z = VerticalTranslationWarped;
		}
		else
		{
			DeltaTranslation.Z = InRootMotion.GetTranslation().Z;
		}

		FinalRootMotion.SetTranslation(DeltaTranslation);
	}

	if (bWarpRotation)
	{
		const FQuat WarpedRotation = WarpRotation(InRootMotion, RootMotionTotal, DeltaSeconds);
		FinalRootMotion.SetRotation(WarpedRotation);
	}

	// Debug
#if !(UE_BUILD_SHIPPING || UE_BUILD_TEST)
	const int32 DebugLevel = FMotionWarpingCVars::CVarMotionWarpingDebug.GetValueOnGameThread();
	if (DebugLevel == 1 || DebugLevel == 3)
	{
		PrintLog(TEXT("SimpleWarp"), InRootMotion, FinalRootMotion);
	}

	if (DebugLevel == 2 || DebugLevel == 3)
	{
		const float DrawDebugDuration = FMotionWarpingCVars::CVarMotionWarpingDrawDebugDuration.GetValueOnGameThread();
		DrawDebugCoordinateSystem(CharacterOwner->GetWorld(), GetTargetLocation(), GetTargetRotator(), 50.f, false, DrawDebugDuration, 0, 1.f);
	}
#endif

	return FinalRootMotion;
}

// URootMotionModifier_Scale
///////////////////////////////////////////////////////////////

URootMotionModifier_Scale* URootMotionModifier_Scale::AddRootMotionModifierScale(UMotionWarpingComponent* InMotionWarpingComp, const UAnimSequenceBase* InAnimation, float InStartTime, float InEndTime, FVector InScale, int32 InTrackIndex)
{
	if (ensureAlways(InMotionWarpingComp))
	{
		URootMotionModifier_Scale* NewModifier = NewObject<URootMotionModifier_Scale>(InMotionWarpingComp);
		NewModifier->Animation = InAnimation;
		NewModifier->StartTime = InStartTime;
		NewModifier->EndTime = InEndTime;
		NewModifier->Scale = InScale;
		NewModifier->ModifierTrackIndex = InTrackIndex;

		InMotionWarpingComp->AddModifier(NewModifier);

		return NewModifier;
	}

	return nullptr;
}


// URootMotionModifier_Blueprintable
///////////////////////////////////////////////////////////////

FTransform URootMotionModifier_Blueprintable::ProcessRootMotion(const FTransform& InRootMotion, float DeltaSeconds)
{
	check(IsInGameThread()); // checking since BP_ProcessRootMotion is not threadsafe
	if (const UMotionWarpingBaseAdapter* Adapter = GetOwnerAdapter())
	{
		return BP_ProcessRootMotion(Adapter->GetActor(), Adapter->GetMesh(), InRootMotion, DeltaSeconds);
	}

	return InRootMotion;
}
