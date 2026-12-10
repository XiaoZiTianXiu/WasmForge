// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimModifier/UAFSynchronizationModifier.h"
#include "Animation/AnimSequence.h"
#include "UAF/Synchronization/UAFSynchronizationData.h"

void UUAFSynchronizationModifier::OnApply_Implementation(UAnimSequence* AnimationSequence)
{
	using namespace UE::UAF;
	
	Super::OnApply_Implementation(AnimationSequence);

	UUAFSynchronizationData* SyncData = nullptr;
	if (UAnimMetaData* MetaData = AnimationSequence->FindMetaDataByClass(UUAFSynchronizationData::StaticClass()))
	{
		SyncData = Cast<UUAFSynchronizationData>(MetaData);
	}
	else
	{
		SyncData = NewObject<UUAFSynchronizationData>(AnimationSequence);
		AnimationSequence->AddMetaData(SyncData);
	}

	if (Settings)
	{
		SyncData->BuildSyncData(Settings);
	}
}

void UUAFSynchronizationModifier::OnRevert_Implementation(UAnimSequence* AnimationSequence)
{
	using namespace UE::UAF;
	
	Super::OnRevert_Implementation(AnimationSequence);

	while (UAnimMetaData* MetaData = AnimationSequence->FindMetaDataByClass(UUAFSynchronizationData::StaticClass()))
	{
		AnimationSequence->RemoveMetaData(MetaData);
	}
}

int32 UUAFSynchronizationModifier::GetNativeClassRevision() const
{
	return 1;
}