// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Notify/UAFNotifyPayload.h"

#include "Animation/AnimSequenceBase.h"
#include "Component/AnimNextComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFNotifyPayload)

float FUAFNotifyPayload::GetNotifyStartTime() const
{
	return NotifyStartTime;
}

void FUAFNotifyPayload::SetNotifyStartTime(float InNotifyStartTime)
{
	NotifyStartTime = InNotifyStartTime;
}

float FUAFNotifyPayload::GetNotifyTotalDuration() const
{
	return NotifyTotalDuration;
}

void FUAFNotifyPayload::SetNotifyTotalDuration(float InNotifyTotalDuration)
{
	NotifyTotalDuration = InNotifyTotalDuration;
}

float FUAFNotifyPayload::GetNotifyActiveTime() const
{
	return NotifyActiveTime;
}

void FUAFNotifyPayload::SetNotifyActiveTime(float InNotifyActiveTime)
{
	NotifyActiveTime = InNotifyActiveTime;
}

float FUAFNotifyPayload::GetCurrentWeight() const
{
	return CurrentWeight;
}

void FUAFNotifyPayload::SetCurrentWeight(float InCurrentWeight)
{
	CurrentWeight = InCurrentWeight;
}

float FUAFNotifyPayload::GetDeltaTime() const
{
	return DeltaTime;
}

void FUAFNotifyPayload::SetDeltaTime(float InDeltaTime)
{
	DeltaTime = InDeltaTime;
}

UAnimSequenceBase* FUAFNotifyPayload::GetAnimation() const
{
	return Animation;
}

void FUAFNotifyPayload::SetAnimation(UAnimSequenceBase* InAnimation)
{
	Animation = InAnimation;
}

UObject* FUAFNotifyPayload::GetNotifyInstance() const
{
	return NotifyInstance;
}

void FUAFNotifyPayload::SetNotifyInstance(UObject* InNotifyInstance)
{
	NotifyInstance = InNotifyInstance;
}

const FAnimNotifyEventReference& FUAFNotifyPayload::GetEventReference() const
{
	return EventReference;
}

void FUAFNotifyPayload::SetEventReference(const FAnimNotifyEventReference& InEventReference)
{
	EventReference = InEventReference;
}

UUAFComponent* FUAFNotifyPayload::GetHostComponent() const
{
	return HostComponent;
}

void FUAFNotifyPayload::SetHostComponent(UUAFComponent* InHostComponent)
{
	HostComponent = InHostComponent;
}

bool FUAFNotifyPayload::GetIsBlendingOut() const
{
	return bIsBlendingOut;
}

void FUAFNotifyPayload::SetIsBlendingOut(bool bInIsBlendingOut)
{
	bIsBlendingOut = bInIsBlendingOut;
}

FAnimNextGraphLODPose* FUAFNotifyPayload::GetEvaluatedPose() const
{
	return EvaluatedPose;
}

void FUAFNotifyPayload::SetEvaluatedPose(FAnimNextGraphLODPose* InEvaluatedPose)
{
	EvaluatedPose = InEvaluatedPose;
}

const UAbstractSkeletonLabelBinding* FUAFNotifyPayload::GetLabelBinding() const
{
	return LabelBinding;
}

void FUAFNotifyPayload::SetLabelBinding(const UAbstractSkeletonLabelBinding* InLabelBinding)
{
	LabelBinding = InLabelBinding;
}

FUAFAssetInstance* FUAFNotifyPayload::GetVariablesOwner() const
{
	return VariablesOwner;
}

void FUAFNotifyPayload::SetVariablesOwner(FUAFAssetInstance* InVariablesOwner)
{
	VariablesOwner = InVariablesOwner;
}

const void* FUAFNotifyPayload::GetInjectionSite() const
{
	return InjectionSite;
}

void FUAFNotifyPayload::SetInjectionSite(const void* InInjectionSite)
{
	InjectionSite = InInjectionSite;
}
