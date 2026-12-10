// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Network/Error.h"

namespace UE::CaptureManager
{

FCaptureProtocolError::FCaptureProtocolError()
    : Message("")
    , Code(0)
{
}

FCaptureProtocolError::FCaptureProtocolError(FString InMessage, int32 InCode)
    : Message(MoveTemp(InMessage))
    , Code(InCode)
{
}

const FString& FCaptureProtocolError::GetMessage() const
{
    return Message;
}

int32 FCaptureProtocolError::GetCode() const
{
    return Code;
}

}