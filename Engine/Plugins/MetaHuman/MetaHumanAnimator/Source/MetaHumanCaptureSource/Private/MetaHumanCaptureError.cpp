// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanCaptureError.h"

PRAGMA_DISABLE_DEPRECATION_WARNINGS

FMetaHumanCaptureError::FMetaHumanCaptureError() : Code(EMetaHumanCaptureError::InvalidErrorCode)
{

}

FMetaHumanCaptureError::FMetaHumanCaptureError(EMetaHumanCaptureError InCode, FString InMessage) :
	Code(InCode), Message(MoveTemp(InMessage))
{
}

const FString& FMetaHumanCaptureError::GetMessage() const
{
	return Message;
}

EMetaHumanCaptureError FMetaHumanCaptureError::GetCode() const
{
	return Code;
}

PRAGMA_ENABLE_DEPRECATION_WARNINGS
