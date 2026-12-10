// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PixelStreaming2InputEnums.h"
#include "IPixelStreaming2InputMessage.h"

#include "Containers/Array.h"
#include "HAL/Platform.h"

namespace UE::PixelStreaming2Input
{

	class FInputMessage : public IPixelStreaming2InputMessage
	{
	public:
		// Internal use constructor taking an ID. Sets Structure to []
		FInputMessage(const FString& InName, uint8 InId);

		// Constructor taking an ID and a Structure
		FInputMessage(const FString& InName, uint8 InId, TArray<EPixelStreaming2MessageTypes> InStructure);

		virtual ~FInputMessage() = default;

		FString								 GetName() const override { return Name; }
		uint8								 GetID() const override { return Id; }
		TArray<EPixelStreaming2MessageTypes> GetStructure() const override { return Structure; }

	private:
		FString								 Name;
		uint8								 Id;
		TArray<EPixelStreaming2MessageTypes> Structure;
	};

} // namespace UE::PixelStreaming2Input