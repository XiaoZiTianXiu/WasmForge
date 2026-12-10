// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"
#include "IPhysicsAssetEditor.h"
#include "Delegates/IDelegateInstance.h"

class FDataflowPhysicsAssetEditorOverride;

class FChaosRigidAssetEditorModule : public IModuleInterface
{
public:

	CHAOSRIGIDASSETEDITOR_API virtual void StartupModule() override;
	CHAOSRIGIDASSETEDITOR_API virtual void ShutdownModule() override;

private:
	TUniquePtr<FDataflowPhysicsAssetEditorOverride> EditorFeature;
	FDelegateHandle AssetMenuExtenderHandle;
	FDelegateHandle DataflowMenusHandle;
};
