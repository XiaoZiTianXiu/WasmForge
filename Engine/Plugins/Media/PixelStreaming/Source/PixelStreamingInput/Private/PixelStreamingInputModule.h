// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IPixelStreamingInputModule.h"
#include "PixelStreamingInputDevice.h"

namespace UE::PixelStreamingInput
{
	class FPixelStreamingInputModule : public IPixelStreamingInputModule
	{
	public:
		virtual TSharedPtr<IPixelStreamingInputHandler> CreateInputHandler() override;

	private:
		/** IModuleInterface implementation */
		void StartupModule() override;
		void ShutdownModule() override;
		/** End IModuleInterface implementation */

		/** IInputDeviceModule implementation */
		virtual TSharedPtr<IInputDevice> CreateInputDevice(const TSharedRef<FGenericApplicationMessageHandler>& InMessageHandler) override;
		/** End IInputDeviceModule implementation */

		TSharedPtr<FPixelStreamingInputDevice> InputDevice;

		void PopulateProtocol();
	};
} // namespace UE::PixelStreamingInput