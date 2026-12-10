// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "UAFAnimNotify.generated.h"

#define UE_API UAF_API

class UUAFNotifyHandler;
struct FAnimNotifyEvent;

/** 
 * UAF point-notify. ABP UAnimNotify plus a UAF Notify Handler reference.
 * Properties added to this will get automatically reflected in the Handler's RigVM events.
 * BP-Event implementations here will not get fired by UAF. Create a Notify Handler for that.
 */
UCLASS(MinimalAPI, Blueprintable, Const, hidecategories=Object, collapsecategories)
class UUAFAnimNotify : public UAnimNotify
{
	GENERATED_BODY()

public:
	UE_API UUAFAnimNotify(const FObjectInitializer& ObjectInitializer);

	// Handler to associate with this notify by default.
	UPROPERTY(EditDefaultsOnly, Category="Notify Handler")
	TObjectPtr<UUAFNotifyHandler> Handler;

	// Timeline label is the handler asset's name (falls back to class name).
	UE_API virtual FString GetNotifyName_Implementation() const override;
};


/**
 * UAF span-notify. ABP UAnimNotifyState plus a UAF Notify Handler reference.
 * Properties added to this will get automatically reflected in the Handler's RigVM events.
 * BP-Event implementations here will not get fired by UAF. Create a Notify Handler for that.
 */
UCLASS(MinimalAPI, Blueprintable, Const, hidecategories=Object, collapsecategories)
class UUAFAnimNotifyState : public UAnimNotifyState
{
	GENERATED_BODY()

public:
	UE_API UUAFAnimNotifyState(const FObjectInitializer& ObjectInitializer);

	// Handler to associate with this notify by default.
	UPROPERTY(EditDefaultsOnly, Category="Notify Handler")
	TObjectPtr<UUAFNotifyHandler> Handler;

	// Timeline label is the handler asset's name (falls back to class name).
	UE_API virtual FString GetNotifyName_Implementation() const override;
};

namespace UE::UAF::Notify
{
	// True if InEvent is a UAF notify-state whose handler opts into prediction (GetShouldPredictNotify).
	// Use this to filter notify sampling at the source so we never build predicted spans the dispatcher
	// would discard anyway.
	UE_API bool ShouldPredictNotify(const FAnimNotifyEvent& InEvent);

	// True if InEvent is a UAF notify whose handler is immediate (GetIsImmediate).
	UE_API bool IsImmediateNotify(const FAnimNotifyEvent& InEvent);
}

#undef UE_API
