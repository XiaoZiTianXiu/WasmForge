// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IPixelStreaming2InputHandler.h"

#include "InputDevice.h"

IPixelStreaming2InputHandler::IPixelStreaming2InputHandler()
{
    // Register this input handler with the module's input device so that it's ticked
    UE::PixelStreaming2Input::FInputDevice::GetInputDevice()->AddInputHandler(this);
}

IPixelStreaming2InputHandler::~IPixelStreaming2InputHandler()
{
    UE::PixelStreaming2Input::FInputDevice::GetInputDevice()->RemoveInputHandler(this);
}