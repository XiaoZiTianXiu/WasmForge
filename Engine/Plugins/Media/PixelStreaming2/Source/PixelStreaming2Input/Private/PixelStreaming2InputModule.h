// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IPixelStreaming2InputModule.h"
#include "InputDevice.h"

namespace UE::PixelStreaming2Input
{
	class FPixelStreaming2InputModule : public IPixelStreaming2InputModule
	{
	public:
		virtual TSharedPtr<IPixelStreaming2InputHandler> CreateInputHandler() override;

	private:
		/** IModuleInterface implementation */
		void StartupModule() override;
		void ShutdownModule() override;
		/** End IModuleInterface implementation */

		/** IInputDeviceModule implementation */
		virtual TSharedPtr<IInputDevice> CreateInputDevice(const TSharedRef<FGenericApplicationMessageHandler>& InMessageHandler) override;
		/** End IInputDeviceModule implementation */

		TSharedPtr<FInputDevice> InputDevice;
	};
} // namespace UE::PixelStreaming2Input