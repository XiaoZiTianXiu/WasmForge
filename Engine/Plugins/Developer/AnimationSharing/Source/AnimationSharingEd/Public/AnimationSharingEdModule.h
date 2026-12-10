// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"

/**
* The public interface to this module
*/
class FAnimSharingEdModule : public IModuleInterface
{
public:
	FAnimSharingEdModule() {}

	virtual void StartupModule();
	virtual void ShutdownModule();
private:
	class FAssetTypeActions_AnimationSharingSetup* AssetAction;
};
