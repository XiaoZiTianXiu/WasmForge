// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "InputMessage.h"
#include "PixelStreaming2InputEnums.h"

namespace UE::PixelStreaming2Input
{

	FInputMessage::FInputMessage(const FString& InName, uint8 InId)
		: Name(InName)
		,Id(InId)
		, Structure({})
	{
	}

	FInputMessage::FInputMessage(const FString& InName, uint8 InId, TArray<EPixelStreaming2MessageTypes> InStructure)
		: Name(InName)
		, Id(InId)
		, Structure(InStructure)
	{
	}

} // namespace UE::PixelStreaming2Input