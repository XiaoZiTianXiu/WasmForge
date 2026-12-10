// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AudioMotorModelComponent.h"
#include "AudioMotorModelSlateIMWindow.h"
#include "IAudioMotorModelDebugger.h"

class FAudioMotorModelSlateIMDebugger : public IAudioMotorModelDebugger
{
public:
	FAudioMotorModelSlateIMDebugger();

	virtual void RegisterComponentWithDebugger(UAudioMotorModelComponent* MotorModelComponent) override;
	virtual void SendAdditionalDebugData(UObject* Object, const FInstancedStruct& InData) override;

private:
	FAudioMotorModelSlateIMWindow SlateIMWindow;
	
#if WITH_ENGINE                                                                      
	FAudioMotorModelSlateIMViewportWidget SlateIMViewportWidget;
#endif
};