// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AI/Navigation/NavCollisionBase.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(NavCollisionBase)


UNavCollisionBase::FConstructNew UNavCollisionBase::ConstructNewInstanceDelegate;
UNavCollisionBase::FDelegateInitializer UNavCollisionBase::DelegateInitializer;

UNavCollisionBase::FDelegateInitializer::FDelegateInitializer()
{
	UNavCollisionBase::ConstructNewInstanceDelegate.BindLambda([](UObject&) { return nullptr; });
}
	
UNavCollisionBase::UNavCollisionBase(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bIsDynamicObstacle = false;
	bUseSurfaceArea = false;
	bHasConvexGeometry = false;
}

