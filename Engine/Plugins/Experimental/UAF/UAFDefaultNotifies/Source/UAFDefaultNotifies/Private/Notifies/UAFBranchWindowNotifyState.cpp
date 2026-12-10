// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Notifies/UAFBranchWindowNotifyState.h"

#include "Handlers/UAFBranchWindowNotifyHandler.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFBranchWindowNotifyState)

UUAFBranchWindowNotifyState::UUAFBranchWindowNotifyState(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	Handler = GetMutableDefault<UUAFBranchWindowNotifyHandler>();

#if WITH_EDITORONLY_DATA
	NotifyColor = FColor(110, 200, 150, 255);
#endif
}

FString UUAFBranchWindowNotifyState::GetNotifyName_Implementation() const
{
	if (WindowTag.IsValid())
	{
		return WindowTag.ToString();
	}
	return Super::GetNotifyName_Implementation();
}
