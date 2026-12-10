// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MoveLibrary/PlayMoverMontageCallbackProxy.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "MoverComponent.h"
#include "DefaultMovementSet/LayeredMoves/AnimRootMotionLayeredMove.h"
#include "DefaultMovementSet/LayeredMoves/AnimRootMotionConsumerLayeredMove.h"
#include "DefaultMovementSet/MovementModifiers/AnimRootMotionModifier.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PlayMoverMontageCallbackProxy)

FAutoConsoleVariable CVarMoverUseConsumerForRootMotionMontages(
	TEXT("mover.anim.UseRootMotionMontageConsumer"),
	false,
	TEXT("If enabled, use a consumer-style layered move for root motion montages. If disabled, use the basic extractive style.  Only enable for non-player characters and when animation and movement will tick at the same rate. Corrections will occur otherwise."),
	ECVF_Cheat);

FAutoConsoleVariable CVarMoverUseModifierForRootMotionMontages(
	TEXT("mover.anim.UseRootMotionMontageModifier"),
	false,
	TEXT("If enabled, root motion montages use instanced movement modifiers instead of layered moves: UAnimRootMotionModifierLogic, UAnimRootMotionSimDrivenModifierLogic with an async backend, or UAnimRootMotionConsumerModifierLogic with mover.anim.UseRootMotionMontageConsumer (ignored with an async backend)."),
	ECVF_Cheat);

UPlayMoverMontageCallbackProxy::UPlayMoverMontageCallbackProxy(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

UPlayMoverMontageCallbackProxy* UPlayMoverMontageCallbackProxy::CreateProxyObjectForPlayMoverMontage(
	class UMoverComponent* InMoverComponent,
	class UAnimMontage* MontageToPlay,
	float PlayRate,
	float StartingPosition,
	FName StartingSection,
	bool bShouldStopAllMontages,
	float BlendOutOverride)
{
	USkeletalMeshComponent* SkelMeshComp = nullptr; 
	
	if (InMoverComponent)
	{
		SkelMeshComp = Cast<USkeletalMeshComponent>(InMoverComponent->GetPrimaryVisualComponent());

		if (!SkelMeshComp)
		{
			SkelMeshComp = InMoverComponent->GetOwner()->GetComponentByClass<USkeletalMeshComponent>();
		}
	}

	UPlayMoverMontageCallbackProxy* Proxy = NewObject<UPlayMoverMontageCallbackProxy>();
	Proxy->SetFlags(RF_StrongRefOnFrame);
	Proxy->PlayMoverMontage(InMoverComponent, SkelMeshComp, MontageToPlay, PlayRate, StartingPosition, StartingSection, bShouldStopAllMontages, BlendOutOverride, EMoveMixMode::OverrideAll);

	return Proxy;
}


bool UPlayMoverMontageCallbackProxy::PlayMoverMontage(
	UMoverComponent* InMoverComponent,
	USkeletalMeshComponent* InSkeletalMeshComponent,
	UAnimMontage* MontageToPlay,
	float PlayRate,
	float StartingPosition,
	FName StartingSection,
	bool bShouldStopAllMontages,
	float BlendOutOverride,
	EMoveMixMode MixMode)
{
	UE_CLOGF(!MontageToPlay, LogMover, Warning, "PlayMoverMontage: MontageToPlay is null");

	bool bDidPlay = PlayMontage(InSkeletalMeshComponent, MontageToPlay, PlayRate, StartingPosition, StartingSection, bShouldStopAllMontages);

	if (bDidPlay && PlayRate != 0.f && MontageToPlay && MontageToPlay->HasRootMotion() && !FMath::IsNearlyZero(MontageToPlay->RateScale))
	{
		// Only one montage layered move can be active at a time, so cancel any others.  This will NOT cancel the skeletal mesh counterparts.
		InMoverComponent->CancelFeaturesWithTag(Mover_AnimRootMotion_Montage, /* bExactMatch? */false);

		if (UAnimInstance* AnimInstance = InSkeletalMeshComponent->GetAnimInstance())
		{
			if (FAnimMontageInstance* MontageInstance = AnimInstance->GetActiveInstanceForMontage(MontageToPlay))
			{
				// Listen for possible ways the montage could end
				OnCompleted.AddUniqueDynamic(this, &UPlayMoverMontageCallbackProxy::OnMoverMontageEnded);
				OnInterrupted.AddUniqueDynamic(this, &UPlayMoverMontageCallbackProxy::OnMoverMontageEnded);

				const float StartingMontagePosition = MontageInstance->GetPosition();	// position in seconds, disregarding PlayRate

				const bool bUseModifier = CVarMoverUseModifierForRootMotionMontages->GetBool();

				// The consumer modifier consumes the mesh's root motion on the game thread, so an async backend keeps using the layered move
				if (CVarMoverUseConsumerForRootMotionMontages->GetBool() && bUseModifier && !InMoverComponent->IsBackendAsync())
				{
					// Usually registered already (UCharacterMoverComponent does so on every machine); a duplicate registration is ignored.
					// Remote machines must register it themselves to run the activation.
					InMoverComponent->RegisterModifier<UAnimRootMotionConsumerModifierLogic>();

					TSharedPtr<FAnimRootMotionConsumerModifierData> ModifierData = MakeShared<FAnimRootMotionConsumerModifierData>();
					ModifierData->MontageState.Montage = MontageToPlay;
					ModifierData->MontageState.PlayRate = PlayRate;
					ModifierData->MontageState.StartingMontagePosition = StartingMontagePosition;
					ModifierData->MontageState.CurrentPosition = StartingMontagePosition;
					ModifierData->MoveSettings.MixMode = MixMode;

					InMoverComponent->QueueInstancedMovementModifier(FQueueInstancedMovementModifierParams(UAnimRootMotionConsumerModifierLogic::StaticClass(), ModifierData));
				}
				else if (CVarMoverUseConsumerForRootMotionMontages->GetBool())
				{
					TSharedPtr<FLayeredMove_AnimRootMotionConsumer> ConsumerMove = MakeShared<FLayeredMove_AnimRootMotionConsumer>();
					ConsumerMove->MontageState.Montage = MontageToPlay;
					ConsumerMove->MontageState.PlayRate = PlayRate;
					ConsumerMove->MontageState.StartingMontagePosition = StartingMontagePosition;
					ConsumerMove->MontageState.CurrentPosition = StartingMontagePosition;
					ConsumerMove->MixMode = MixMode;

					InMoverComponent->QueueLayeredMove(FQueueLayeredMoveParams(ConsumerMove));

				}
				else
				{
					// Disable the actual animation-driven root motion, in favor of our own move (layered move or modifier)
					MontageInstance->PushDisableRootMotion();

					FMoverAnimMontageState MontageState;
					MontageState.Montage = MontageToPlay;
					MontageState.PlayRate = PlayRate;
					MontageState.StartingMontagePosition = StartingMontagePosition;
					MontageState.CurrentPosition = StartingMontagePosition;
					MontageState.BlendOutTimeSeconds = (BlendOutOverride >= 0.f) ? BlendOutOverride : MontageToPlay->GetDefaultBlendOutTime();
					// Heuristic: auto blend-out is enabled when the last declared section has no outgoing link.
					// Montages with non-linear section graphs where the terminal section is not the last declared
					// one will be not blend out. If more control is needed, PlayMontage will have to expose more options.
					MontageState.bEnableAutoBlendOut = MontageToPlay->CompositeSections.IsEmpty() || MontageToPlay->CompositeSections.Last().NextSectionName == NAME_None;
#if !UE_BUILD_SHIPPING
					MontageState.Debug_MontageName = MontageToPlay->GetFName();
#endif
				
					float RemainingUnscaledMontageSeconds(0.f);

					if (PlayRate > 0.f)
					{
						// playing forwards, so working towards the end of the montage
						RemainingUnscaledMontageSeconds = MontageToPlay->GetPlayLength() - StartingMontagePosition;
					}
					else
					{
						// playing backwards, so working towards the start of the montage
						RemainingUnscaledMontageSeconds = StartingMontagePosition;	
					}

					const float DurationMs = (RemainingUnscaledMontageSeconds / FMath::Abs(PlayRate)) * (1.0 / MontageToPlay->RateScale) * 1000.f;

					if (bUseModifier)
					{
						// The basic modifier samples the mesh on the game thread. An async backend uses the sim-driven one, which doesn't touch the mesh.
						const bool bIsAsync = InMoverComponent->IsBackendAsync();
						TSharedPtr<FAnimRootMotionModifierData> ModifierData = bIsAsync
							? MakeShared<FAnimRootMotionSimDrivenModifierData>()
							: MakeShared<FAnimRootMotionModifierData>();
						ModifierData->MontageState = MontageState;
						ModifierData->DurationMs = DurationMs;
						ModifierData->MoveSettings.MixMode = MixMode;

						const TSubclassOf<UMovementModifierLogic> LogicClass = bIsAsync
							? UAnimRootMotionSimDrivenModifierLogic::StaticClass()
							: UAnimRootMotionModifierLogic::StaticClass();

						// Usually registered already (UCharacterMoverComponent does so on every machine); a duplicate registration is ignored.
						// Remote machines must register it themselves to run the activation.
						InMoverComponent->RegisterModifier(LogicClass);

						InMoverComponent->QueueInstancedMovementModifier(FQueueInstancedMovementModifierParams(LogicClass, ModifierData));
					}
					else
					{
						// Queue a layered move to perform the same anim root motion over the same time span.
						// Use the async variant when the backend runs on a worker thread so that GenerateMove_Async
						// is called instead of the game-thread-only GenerateMove.
						TSharedPtr<FLayeredMove_AnimRootMotion> AnimRootMotionMove = InMoverComponent->IsBackendAsync()
							? MakeShared<FLayeredMove_AnimRootMotion_SimDriven>()
							: MakeShared<FLayeredMove_AnimRootMotion>();
						AnimRootMotionMove->MontageState = MontageState;
						AnimRootMotionMove->DurationMs = DurationMs;
						AnimRootMotionMove->MixMode = MixMode;

						InMoverComponent->QueueLayeredMove(FQueueLayeredMoveParams(AnimRootMotionMove));
					}
				}
			}
		}
	}

	return bDidPlay;
}

void UPlayMoverMontageCallbackProxy::OnMoverMontageEnded(FName IgnoredNotifyName)
{
	// TODO: this is where we'd want to schedule the ending of the associated move, whether the montage instance was interrupted or ended

	UnbindMontageDelegates();
}

void UPlayMoverMontageCallbackProxy::UnbindMontageDelegates()
{
	OnCompleted.RemoveDynamic(this, &UPlayMoverMontageCallbackProxy::OnMoverMontageEnded);
	OnInterrupted.RemoveDynamic(this, &UPlayMoverMontageCallbackProxy::OnMoverMontageEnded);
}


void UPlayMoverMontageCallbackProxy::BeginDestroy()
{
	UnbindMontageDelegates();

	Super::BeginDestroy();
}
