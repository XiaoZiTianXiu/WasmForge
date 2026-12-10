// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Animation/AnimData/IAnimationDataController.h"
#include "Modules/ModuleInterface.h"
#include "UObject/Package.h"

class UAnimSequence;
class UAnimSequenceBase;

class IAnimationDataControllerModule : public IModuleInterface
{
public:
	/** Returns UAnimationDataController instance, with optional outer, wrapped in a TScriptInterface of its implement IAnimationDataController interface */
	virtual TScriptInterface<IAnimationDataController> GetController(UObject* Outer = GetTransientPackage()) = 0;
};