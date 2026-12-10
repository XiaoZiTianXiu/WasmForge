// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WorldPartition/HLOD/Builders/HLODBuilderCustomHLODActor.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(HLODBuilderCustomHLODActor)

UHLODBuilderCustomHLODActorSettings::UHLODBuilderCustomHLODActorSettings(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

UHLODBuilderCustomHLODActor::UHLODBuilderCustomHLODActor(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

TSubclassOf<UHLODBuilderSettings> UHLODBuilderCustomHLODActor::GetSettingsClass() const
{
	return UHLODBuilderCustomHLODActorSettings::StaticClass();
}

TArray<UActorComponent*> UHLODBuilderCustomHLODActor::Build(const FHLODBuildContext& InHLODBuildContext, const TArray<UActorComponent*>& InSourceComponents) const
{
	return {};
}