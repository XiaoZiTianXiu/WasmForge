// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DefaultMovementSet/CharacterMoverComponent.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "DefaultMovementSet/CharacterMoverSimulationTypes.h"
#include "Components/SkeletalMeshComponent.h"
#include "DefaultMovementSet/InstantMovementEffects/BasicInstantMovementEffects.h"
#include "DefaultMovementSet/LayeredMoves/MontageStateProvider.h"
#include "DefaultMovementSet/MovementModifiers/AnimRootMotionModifier.h"
#include "DefaultMovementSet/MovementModifiers/MontageStateProviderInterface.h"
#include "DefaultMovementSet/Modes/FallingMode.h"
#include "DefaultMovementSet/Modes/FlyingMode.h"
#include "DefaultMovementSet/Modes/WalkingMode.h"
#include "DefaultMovementSet/Settings/CommonLegacyMovementSettings.h"
#include "MoveLibrary/FloorQueryUtils.h"
#include "MoveLibrary/MovementUtils.h"


#include UE_INLINE_GENERATED_CPP_BY_NAME(CharacterMoverComponent)

#if !UE_BUILD_SHIPPING
FAutoConsoleVariable CVarLogSimProxyMontageReplication(
	TEXT("mover.debug.LogSimProxyMontageReplication"),
	false,
	TEXT("Whether to log detailed information about montage replication on a sim proxy using the Character-focused MoverComponent. 0: Disable, 1: Enable"),
	ECVF_Cheat);
#endif	// !UE_BUILD_SHIPPING

namespace UE::Mover::CharacterMoverComponent::Private
{
	// The data is read through FStanceModifierData, so its type is checked rather than assumed.
	const FStanceModifierData* GetStanceData(const FMovementModifierInstance* StanceModifier)
	{
		const FMovementModifierInstancedData* ModifierData = StanceModifier ? StanceModifier->GetData() : nullptr;
		return (ModifierData && ModifierData->GetScriptStruct()->IsChildOf(FStanceModifierData::StaticStruct()))
			? static_cast<const FStanceModifierData*>(ModifierData)
			: nullptr;
	}
}

UCharacterMoverComponent::UCharacterMoverComponent()
{
	// Default movement modes
	MovementModes.Add(DefaultModeNames::Walking, CreateDefaultSubobject<UWalkingMode>(TEXT("DefaultWalkingMode")));
	MovementModes.Add(DefaultModeNames::Falling, CreateDefaultSubobject<UFallingMode>(TEXT("DefaultFallingMode")));
	MovementModes.Add(DefaultModeNames::Flying,  CreateDefaultSubobject<UFlyingMode>(TEXT("DefaultFlyingMode")));

	StartingMovementMode = DefaultModeNames::Falling;
}

void UCharacterMoverComponent::BeginPlay()
{
	Super::BeginPlay();

	// Registered on every machine, because simulated proxies receive activations queued elsewhere (see PlayMoverMontage) and can only
	// run them with the logic registered. The basic and consumer logics use the mesh on the game thread, so an async backend can't run them.
	if (IsBackendAsync())
	{
		RegisterModifier<UAnimRootMotionSimDrivenModifierLogic>();
	}
	else
	{
		RegisterModifier<UAnimRootMotionModifierLogic>();
		RegisterModifier<UAnimRootMotionConsumerModifierLogic>();
	}

	OnHandlerSettingChanged();

	OnPostFinalize.AddDynamic(this, &UCharacterMoverComponent::OnMoverPostFinalize);
}

void UCharacterMoverComponent::OnPreSimulate(const FMoverTimeStep& TimeStep, const FMoverTickStartData& StartingData)
{
	// OnPreSimulationTick listeners run first, so jump and stance handling act on intent they set from this tick's input. Acting on the
	// previous tick's intent loops forever when a listener feeds OnStanceChanged back into its input, as the MoverExamples pawns do.
	Super::OnPreSimulate(TimeStep, StartingData);

	if (bHandleJump || bHandleStanceChanges)
	{
		OnMoverPreSimulationTick(TimeStep, StartingData.InputCmd);
	}
}

bool UCharacterMoverComponent::GetHandleJump() const
{
	return bHandleJump;
}

void UCharacterMoverComponent::SetHandleJump(bool bInHandleJump)
{
	if (bHandleJump != bInHandleJump)
	{
		bHandleJump = bInHandleJump;
		OnHandlerSettingChanged();
	}
}

bool UCharacterMoverComponent::GetHandleStanceChanges() const
{
	return bHandleStanceChanges;
}

void UCharacterMoverComponent::SetHandleStanceChanges(bool bInHandleStanceChanges)
{
	if (bHandleStanceChanges != bInHandleStanceChanges)
	{
		bHandleStanceChanges = bInHandleStanceChanges;
		OnHandlerSettingChanged();
	}
}

bool UCharacterMoverComponent::IsCrouching() const
{
	return HasGameplayTag(Mover_IsCrouching, true);
}

bool UCharacterMoverComponent::IsFlying() const
{
	return HasGameplayTag(Mover_IsFlying, true);
}

bool UCharacterMoverComponent::IsFalling() const
{
	return HasGameplayTag(Mover_IsFalling, true);
}

bool UCharacterMoverComponent::IsAirborne() const
{
	return HasGameplayTag(Mover_IsInAir, true);
}

bool UCharacterMoverComponent::IsOnGround() const
{
	return HasGameplayTag(Mover_IsOnGround, true);
}

bool UCharacterMoverComponent::IsSwimming() const
{
	return HasGameplayTag(Mover_IsSwimming, true);
}

bool UCharacterMoverComponent::IsSlopeSliding() const
{
	if (IsAirborne())
	{
		FFloorCheckResult HitResult;
		const UMoverBlackboard* MoverBlackboard = GetSimBlackboard();
		if (MoverBlackboard && MoverBlackboard->TryGet(CommonBlackboard::LastFloorResult, HitResult))
		{
			return HitResult.bBlockingHit && !HitResult.bWalkableFloor;
		}
	}

	return false;
}

bool UCharacterMoverComponent::CanActorJump() const
{
	return IsOnGround();
}

bool UCharacterMoverComponent::Jump()
{
	if (const UCommonLegacyMovementSettings* CommonSettings = FindSharedSettings<UCommonLegacyMovementSettings>())
	{
		TSharedPtr<FJumpImpulseEffect> JumpMove = MakeShared<FJumpImpulseEffect>();
		JumpMove->UpwardsSpeed = CommonSettings->JumpUpwardsSpeed;
		
		QueueInstantMovementEffect(FQueueInstantMovementEffectParams(JumpMove));

		return true;
	}

	return false;
}

bool UCharacterMoverComponent::CanCrouch()
{
	return true;
}

void UCharacterMoverComponent::Crouch()
{
	if (CanCrouch())
	{
		bWantsToCrouch = true;
	}
}

void UCharacterMoverComponent::UnCrouch()
{
	bWantsToCrouch = false;
}

void UCharacterMoverComponent::OnMoverPreSimulationTick(const FMoverTimeStep& TimeStep, const FMoverInputCmdContext& InputCmd)
{
	if (bHandleJump)
	{
		const FCharacterDefaultInputs* CharacterInputs = InputCmd.InputCollection.FindDataByType<FCharacterDefaultInputs>();
		if (CharacterInputs && CharacterInputs->bIsJumpJustPressed && CanActorJump())
		{
			Jump();
		}
	}
	
	// Crouch intent is local and not replicated, so a simulated proxy would cancel the stance it receives from the server on every tick.
	// Its stance follows the replicated state instead, reported in OnMoverPostFinalize.
	if (bHandleStanceChanges && GetOwnerRole() != ROLE_SimulatedProxy)
	{
		const FMovementModifierInstance* StanceModifier = FindInstancedMovementModifier(StanceModifierHandle);
		// Fail safe in case the handle is stale, e.g. after a correction replaced the activation: find one by logic class.
		if (!StanceModifier)
		{
			StanceModifier = FindInstancedMovementModifierByLogicClass<UStanceModifierLogic>();
		}
		const FStanceModifierData* StanceData = UE::Mover::CharacterMoverComponent::Private::GetStanceData(StanceModifier);

		const EStanceMode OldActiveStance = StanceData ? StanceData->ActiveStance : EStanceMode::Invalid;
		EStanceMode NewActiveStance = OldActiveStance;

		const bool bIsCrouching = HasGameplayTag(Mover_IsCrouching, true);
		if (bIsCrouching && (!bWantsToCrouch || !CanCrouch()))
		{
			const UStanceModifierLogic* StanceLogic = StanceModifier ? Cast<UStanceModifierLogic>(StanceModifier->GetLogicObject()) : nullptr;
			if (StanceLogic && StanceLogic->CanExpand(this))
			{
				// Handles aren't replicated, so an activation that arrived in a correction has none; cancel it by its tag instead.
				if (StanceModifier->GetHandle().IsValid())
				{
					CancelInstancedMovementModifier(StanceModifier->GetHandle());
				}
				else
				{
					CancelFeaturesWithTag(Mover_IsCrouching, /*bRequireExactMatch*/ true);
				}
				StanceModifierHandle.Invalidate();

				NewActiveStance = EStanceMode::Invalid;
			}
		}
		else if (!bIsCrouching && bWantsToCrouch && CanCrouch())
		{
			TSharedPtr<FStanceModifierData> NewStanceData = MakeShared<FStanceModifierData>();
			StanceModifierHandle = QueueInstancedMovementModifier(FQueueInstancedMovementModifierParams(UStanceModifierLogic::StaticClass(), NewStanceData));

			// Reported as soon as it's queued, as the struct-based stance modifier was.
			if (StanceModifierHandle.IsValid())
			{
				NewActiveStance = NewStanceData->ActiveStance;
			}
		}

		if (OldActiveStance != NewActiveStance)
		{
			// Kept current so a later switch to simulated proxy doesn't report this change again.
			LastReportedStance = NewActiveStance;
			OnStanceChanged.Broadcast(OldActiveStance, NewActiveStance);
		}
	}
}

void UCharacterMoverComponent::OnMoverPostFinalize(const FMoverSyncState& SyncState, const FMoverAuxStateContext& AuxState)
{
	UpdateSyncedMontageState(GetLastTimeStep(), SyncState, AuxState);

	if (bHandleStanceChanges && GetOwnerRole() == ROLE_SimulatedProxy)
	{
		const FMovementModifierInstance* StanceModifier = SyncState.InstancedMovementModifiers.FindActiveModifierByLogicClass(UStanceModifierLogic::StaticClass());
		const FStanceModifierData* StanceData = UE::Mover::CharacterMoverComponent::Private::GetStanceData(StanceModifier);
		const EStanceMode NewStance = StanceData ? StanceData->ActiveStance : EStanceMode::Invalid;

		if (NewStance != LastReportedStance)
		{
			const EStanceMode OldStance = LastReportedStance;
			LastReportedStance = NewStance;
			OnStanceChanged.Broadcast(OldStance, NewStance);
		}
	}
}

void UCharacterMoverComponent::OnHandlerSettingChanged()
{
	// Registered once play has begun, since registering creates the logic object. A duplicate registration is ignored.
	if (bHandleStanceChanges && HasBegunPlay())
	{
		RegisterModifier<UStanceModifierLogic>();
	}
}

void UCharacterMoverComponent::UpdateSyncedMontageState(const FMoverTimeStep& TimeStep, const FMoverSyncState& SyncState, const FMoverAuxStateContext& AuxState)
{
	if (GetOwnerRole() == ROLE_SimulatedProxy)
	{
		const FLayeredMove_MontageStateProvider* MontageStateProvider = static_cast<const FLayeredMove_MontageStateProvider*>(SyncState.LayeredMoves.FindActiveMove(FLayeredMove_MontageStateProvider::StaticStruct()));

		// The montage may instead come from an instanced modifier whose logic provides montage state
		FMoverAnimMontageState ModifierMontageState;
		const bool bHasModifierMontageState = !MontageStateProvider
			&& UE::Mover::FindModifierMontageState(SyncState.InstancedMovementModifiers, Simulation, ModifierMontageState);

		const bool bHasMontageState = MontageStateProvider || bHasModifierMontageState;
		auto GetMontageState = [MontageStateProvider, &ModifierMontageState]()
			{
				return MontageStateProvider ? MontageStateProvider->GetMontageState() : ModifierMontageState;
			};

		bool bShouldStopSyncedMontage = false;
		bool bShouldStartNewMontage = false;
		FMoverAnimMontageState NewMontageState;

		if (SyncedMontageState.Montage)
		{
			if (bHasMontageState)
			{
				NewMontageState = GetMontageState();

				if (NewMontageState.Montage != SyncedMontageState.Montage)
				{
					bShouldStartNewMontage = true;
					bShouldStopSyncedMontage = true;
				}
				else
				{
					// We are continuing a montage. Check for the local mesh's montage drifting and subtly adjust playback rate to keep it close to the movement state.
					const USkeletalMeshComponent* MeshComp = Cast<USkeletalMeshComponent>(GetPrimaryVisualComponent());
					if (UAnimInstance* MeshAnimInstance = MeshComp ? MeshComp->GetAnimInstance() : nullptr)
					{
						const float LocalMontagePos = MeshAnimInstance->Montage_GetPosition(SyncedMontageState.Montage);

						const float MontagePosError = NewMontageState.CurrentPosition - LocalMontagePos;

						constexpr float MaxDriftCorrectionPct = 0.1f;	// +- 10% play rate adjustment
						constexpr float DriftSecsForMaxCorrection = 0.010f;	// if more than 10 ms away, apply full drift correction

						const float CorrectivePlayRate = NewMontageState.PlayRate + (MaxDriftCorrectionPct * (FMath::Clamp(MontagePosError, -DriftSecsForMaxCorrection, DriftSecsForMaxCorrection) / DriftSecsForMaxCorrection));
					
						MeshAnimInstance->Montage_SetPlayRate(SyncedMontageState.Montage, CorrectivePlayRate);

						#if !UE_BUILD_SHIPPING
						UE_CLOGF(CVarLogSimProxyMontageReplication->GetBool(), LogMover, Log, "Mover SP montage continued (SimF %i SimT: %.3f) LocalMontagePos %.3f (Drift %.3f) => corrective playrate: %.2f",
							TimeStep.ServerFrame, TimeStep.BaseSimTimeMs, LocalMontagePos, MontagePosError, CorrectivePlayRate);
						#endif // !UE_BUILD_SHIPPING
					}
				}
			}
			else
			{
				bShouldStopSyncedMontage = true;
			}
		}
		else // We aren't actively syncing a montage state yet
		{
			if (bHasMontageState)
			{
				// We have just received a montage state to sync against
				NewMontageState = GetMontageState();
				bShouldStartNewMontage = true;
			}
		}

		if (bShouldStopSyncedMontage || bShouldStartNewMontage)
		{
			const USkeletalMeshComponent* MeshComp = Cast<USkeletalMeshComponent>(GetPrimaryVisualComponent());
			UAnimInstance* MeshAnimInstance = MeshComp ? MeshComp->GetAnimInstance() : nullptr;

			if (bShouldStopSyncedMontage)
			{
				#if !UE_BUILD_SHIPPING
				UE_CLOGF(CVarLogSimProxyMontageReplication->GetBool(), LogMover, Log, "Mover SP montage repl (SimF %i SimT: %.3f): STOP %ls",
					TimeStep.ServerFrame, TimeStep.BaseSimTimeMs, *SyncedMontageState.Montage->GetName());
				#endif // !UE_BUILD_SHIPPING

				if (MeshAnimInstance)
				{
					MeshAnimInstance->Montage_Stop(SyncedMontageState.Montage->GetDefaultBlendOutTime(), SyncedMontageState.Montage);
				}

				SyncedMontageState.Reset();
			}

			if (bShouldStartNewMontage && NewMontageState.Montage && MeshAnimInstance)
			{
				const float StartPosition = NewMontageState.CurrentPosition;
				const float PlaySeconds = MeshAnimInstance->Montage_Play(NewMontageState.Montage, NewMontageState.PlayRate, EMontagePlayReturnType::MontageLength, StartPosition);

				#if !UE_BUILD_SHIPPING
				UE_CLOGF(CVarLogSimProxyMontageReplication->GetBool(), LogMover, Log, "Mover SP montage repl (SimF %i SimT: %.3f): PLAY %ls (StartPos: %.3f  Rate: %.3f  PlaySecs: %.3f)",
					TimeStep.ServerFrame, TimeStep.BaseSimTimeMs, *NewMontageState.Montage->GetName(), StartPosition, NewMontageState.PlayRate, PlaySeconds);
				#endif // !UE_BUILD_SHIPPING

				if (PlaySeconds > 0.0f)
				{
					SyncedMontageState = NewMontageState;	// only consider us sync'd if the montage actually started
				}
			}
		}
	}
}

void UCharacterMoverComponent::ProcessSimulationEvent(const FMoverSimulationEventData& EventData)
{
	Super::ProcessSimulationEvent(EventData);

	// Landed event
	if (const FLandedEventData* LandedData = EventData.CastTo<FLandedEventData>())
	{
		OnLanded.Broadcast(LandedData->NewModeName, LandedData->HitResult);
	}
}
