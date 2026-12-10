// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BehaviorTree/BlackboardAssetProvider.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(BlackboardAssetProvider)


//----------------------------------------------------------------------//
// UBlackboardAssetProvider
//----------------------------------------------------------------------//

#if WITH_EDITOR
IBlackboardAssetProvider::FBlackboardOwnerChanged IBlackboardAssetProvider::OnBlackboardOwnerChanged;
#endif

UBlackboardAssetProvider::UBlackboardAssetProvider(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

