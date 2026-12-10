// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DataIngestCoreError.h"

FAssetCreationError::FAssetCreationError(FText InMessage, EAssetCreationError InError)
	: Message(MoveTemp(InMessage))
	, Error(InError)
{
}

const FText& FAssetCreationError::GetMessage() const
{
	return Message;
}

EAssetCreationError FAssetCreationError::GetError() const
{
	return Error;
}