// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IAnimationDataControllerModule.h"
#include "AnimDataController.h"
#include "Modules/ModuleManager.h"

class FAnimationDataControllerModule : public IAnimationDataControllerModule
{
	virtual TScriptInterface<IAnimationDataController> GetController(UObject* Outer = GetTransientPackage()) override
	{
		check(Outer);
		UAnimDataController* AnimController = NewObject<UAnimDataController>(Outer);
		return TScriptInterface<IAnimationDataController>(AnimController);
	}
};

IMPLEMENT_MODULE(FAnimationDataControllerModule, AnimationDataController);