// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "AnimNotifyState_EarlyOutContextualAnimWindow.generated.h"

class UContextualAnimSceneActorComponent;

#define UE_API CONTEXTUALANIMATION_API

/** Notify used to allow player to early out from a contextual anim. Usually used at the end of the animations to improve responsivess */
UCLASS(MinimalAPI, meta = (DisplayName = "Early Out Contextual Anim"))
class UAnimNotifyState_EarlyOutContextualAnimWindow : public UAnimNotifyState
{
	GENERATED_BODY()

public:

	/** Whether to force all the actors in the interaction to exit the interaction or only us */
	UPROPERTY(EditAnywhere, Category = Config)
	bool bStopEveryone = false;

	UE_API UAnimNotifyState_EarlyOutContextualAnimWindow(const FObjectInitializer& ObjectInitializer);

	UE_API virtual void NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration, const FAnimNotifyEventReference& EventReference) override;
	UE_API virtual void NotifyTick(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float FrameDeltaTime, const FAnimNotifyEventReference& EventReference) override;
	UE_API virtual void NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
	UE_API virtual FString GetNotifyName_Implementation() const override;

private:

	/** Cached component pointers keyed by notify instance ID to avoid FindComponentByClass every tick. */
	TMap<int32, TWeakObjectPtr<UContextualAnimSceneActorComponent>> CachedSceneActorComponentMap;
};

#undef UE_API
