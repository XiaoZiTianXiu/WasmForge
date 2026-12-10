// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RetargetAnimInstance.h"
#include "RetargetInstanceProxy.h"

///////////////////////////////////
/// Anim Instance 
///////////////////////////////////

#include UE_INLINE_GENERATED_CPP_BY_NAME(RetargetAnimInstance)

void URetargetAnimInstance::UpdateCustomRetargetProfile(const FRetargetProfile &InRetargetProfile)
{
	FRetargetAnimInstanceProxy& Proxy = GetProxyOnGameThread<FRetargetAnimInstanceProxy>();
	Proxy.RetargetNode->CustomRetargetProfile = InRetargetProfile;
}

FRetargetProfile URetargetAnimInstance::GetRetargetProfile()
{
	FRetargetAnimInstanceProxy& Proxy = GetProxyOnGameThread<FRetargetAnimInstanceProxy>();
	FRetargetProfile OutProfile = Proxy.RetargetNode->CustomRetargetProfile;
	return OutProfile;
}

void URetargetAnimInstance::NativeInitializeAnimation()
{
	FRetargetAnimInstanceProxy& Proxy = GetProxyOnGameThread<FRetargetAnimInstanceProxy>();
	Proxy.Initialize(this);
}

void URetargetAnimInstance::ConfigureAnimInstance(UIKRetargeter* InIKRetargetAsset, TWeakObjectPtr<USkeletalMeshComponent> InSourceMeshComponent, FRetargetProfile InRetargetProfile)
{
	FRetargetAnimInstanceProxy& Proxy = GetProxyOnGameThread<FRetargetAnimInstanceProxy>();
	Proxy.ConfigureAnimInstanceProxy(InIKRetargetAsset, InSourceMeshComponent, InRetargetProfile);
}

FAnimInstanceProxy* URetargetAnimInstance::CreateAnimInstanceProxy()
{
	return new FRetargetAnimInstanceProxy(this, &RetargetNode);
}
