// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/DisplayClusterSceneComponentSyncParent.h"
#include "GameFramework/Actor.h"

#include "Misc/DisplayClusterHelpers.h"
#include "Misc/DisplayClusterLog.h"


UDisplayClusterSceneComponentSyncParent::UDisplayClusterSceneComponentSyncParent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}


//////////////////////////////////////////////////////////////////////////////////////////////
// IDisplayClusterClusterSyncObject
//////////////////////////////////////////////////////////////////////////////////////////////
bool UDisplayClusterSceneComponentSyncParent::IsDirty() const
{
	USceneComponent* const pParent = GetAttachParent();
	if (IsValid(pParent))
	{
		const bool bIsDirty = (LastSyncLoc != pParent->GetRelativeLocation() || LastSyncRot != pParent->GetRelativeRotation() || LastSyncScale != pParent->GetRelativeScale3D());
		UE_LOGF(LogDisplayClusterGame, Verbose, "SYNC_PARENT: %ls dirty state is %ls", *GetSyncId(), *DisplayClusterHelpers::str::BoolToStr(bIsDirty));
		return bIsDirty;
	}

	return false;
}

void UDisplayClusterSceneComponentSyncParent::ClearDirty()
{
	USceneComponent* const pParent = GetAttachParent();
	if (IsValid(pParent))
	{
		LastSyncLoc   = pParent->GetRelativeLocation();
		LastSyncRot   = pParent->GetRelativeRotation();
		LastSyncScale = pParent->GetRelativeScale3D();
	}
}


//////////////////////////////////////////////////////////////////////////////////////////////
// UDisplayClusterSceneComponentSync
//////////////////////////////////////////////////////////////////////////////////////////////
FString UDisplayClusterSceneComponentSyncParent::GenerateSyncId()
{
	return FString::Printf(TEXT("SP_%s"), *GetAttachParent()->GetFullName());
}

FTransform UDisplayClusterSceneComponentSyncParent::GetSyncTransform() const
{
	return GetAttachParent()->GetRelativeTransform();
}

void UDisplayClusterSceneComponentSyncParent::SetSyncTransform(const FTransform& t)
{
	GetAttachParent()->SetRelativeTransform(t);
}
