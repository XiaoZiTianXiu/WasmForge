// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AudioMotorModelSlateIMDebugger.h"

FAudioMotorModelSlateIMDebugger::FAudioMotorModelSlateIMDebugger()
	: SlateIMWindow(TEXT("Fort.VehicleAudio.ToggleMotorModelDebuggerWindow"), TEXT(""))
#if WITH_ENGINE    
	, SlateIMViewportWidget(TEXT("Fort.VehicleAudio.ToggleMotorModelDebuggerViewport"), TEXT(""))
#endif
{
}

void FAudioMotorModelSlateIMDebugger::RegisterComponentWithDebugger(UAudioMotorModelComponent* Component)
{
	SlateIMWindow.DebugWidget.RegisterMotorModelComponent(Component);
	SlateIMViewportWidget.DebugWidget.RegisterMotorModelComponent(Component);
}

void FAudioMotorModelSlateIMDebugger::SendAdditionalDebugData(UObject* Object, const FInstancedStruct& InData)
{
	SlateIMWindow.DebugWidget.SendAdditionalDebugData(Object, InData);
	SlateIMViewportWidget.DebugWidget.SendAdditionalDebugData(Object, InData);
}
