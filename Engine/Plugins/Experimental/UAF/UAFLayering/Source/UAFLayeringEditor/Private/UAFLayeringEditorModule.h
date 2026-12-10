// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleManager.h"
#include "IWorkspaceEditorModule.h"
#include "AnimNextRigVMAssetEditorData.h"


namespace UE::UAF::LayeringEditor
{
class FUAFLayeringEditorModule : public IModuleInterface
{

public:
	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

private:
	TSharedRef<SWidget> MakeDocumentWidget(const UE::Workspace::FWorkspaceEditorContext& InContext);
	void GetBreadcrumbTrail(const UE::Workspace::FWorkspaceEditorContext& InContext, TArray<TSharedPtr<UE::Workspace::FWorkspaceBreadcrumb>>& OutBreadcrumbs);
	
	FTopLevelAssetPath LayerStackClassAssetPath;
};
}

