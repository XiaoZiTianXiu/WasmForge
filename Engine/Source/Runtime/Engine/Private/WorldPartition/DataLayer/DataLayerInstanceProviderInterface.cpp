// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WorldPartition/DataLayer/DataLayerInstanceProviderInterface.h"
#include "WorldPartition/DataLayer/ExternalDataLayerInstance.h"
#include "WorldPartition/DataLayer/ExternalDataLayerAsset.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DataLayerInstanceProviderInterface)

UDataLayerInstanceProvider::UDataLayerInstanceProvider(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{}

const UExternalDataLayerAsset* IDataLayerInstanceProvider::GetRootExternalDataLayerAsset() const
{
	const UExternalDataLayerInstance* ExternalDataLayerInstance = GetRootExternalDataLayerInstance();
	return ExternalDataLayerInstance ? ExternalDataLayerInstance->GetExternalDataLayerAsset() : nullptr;
}