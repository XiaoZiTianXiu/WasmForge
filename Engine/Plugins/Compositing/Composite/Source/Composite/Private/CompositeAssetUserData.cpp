// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CompositeAssetUserData.h"

#include "Components/PrimitiveComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CompositeAssetUserData)

void UCompositeAssetUserData::PostEditChangeOwner(const FPropertyChangedEvent& PropertyChangedEvent)
{
	if (UPrimitiveComponent* Outer = GetTypedOuter<UPrimitiveComponent>())
	{
		OnPostEditChangeOwner.ExecuteIfBound(*Outer);
	}
}
