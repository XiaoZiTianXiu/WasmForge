// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LiveLinkFrameTranslator.h"
#include "UObject/UObjectIterator.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(LiveLinkFrameTranslator)

bool ILiveLinkFrameTranslatorWorker::CanTranslate(TSubclassOf<ULiveLinkRole> InToRole) const
{
	TSubclassOf<ULiveLinkRole> ToRole = GetToRole();
	return InToRole.Get() && ToRole.Get() && ToRole->IsChildOf(InToRole.Get());
}


bool ULiveLinkFrameTranslator::CanTranslate(TSubclassOf<ULiveLinkRole> InToRole) const
{
	TSubclassOf<ULiveLinkRole> ToRole = GetToRole();
	return InToRole.Get() && ToRole.Get() && ToRole->IsChildOf(InToRole.Get());
}

