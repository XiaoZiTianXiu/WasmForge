// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/IDelegateInstance.h"
#include "Modules/ModuleInterface.h"
#include "Templates/SharedPointer.h"

class IAssetTypeActions;

class FContextualAnimationEditorModule : public IModuleInterface
{
public:

	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	static FContextualAnimationEditorModule& Get();

private:

	FDelegateHandle MovieSceneAnimNotifyTrackEditorHandle;

	TSharedPtr<IAssetTypeActions> ContextualAnimAssetActions;
};
