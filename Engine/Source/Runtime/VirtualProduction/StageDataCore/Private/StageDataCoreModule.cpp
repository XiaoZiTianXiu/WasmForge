// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modules/ModuleInterface.h"

#include "IStageDataProvider.h"
#include "Modules/ModuleManager.h"

/** Name of the DataProvider modular feature */
FName IStageDataProvider::ModularFeatureName = "ModularFeature_StageDataProvider";


IMPLEMENT_MODULE(FDefaultModuleImpl, StageDataCore);

