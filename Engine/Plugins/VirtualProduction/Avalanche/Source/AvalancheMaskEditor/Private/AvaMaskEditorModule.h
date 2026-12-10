// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"

#include "Framework/Commands/UICommandList.h"
#include "Input/Reply.h"
#include "Templates/SharedPointerFwd.h"

class SWidget;

class FAvalancheMaskEditorModule
	: public IModuleInterface
{
public:	
    // ~Begin IModuleInterface
    virtual void StartupModule() override;
    virtual void ShutdownModule() override;
    // ~End IModuleInterface

    TSharedPtr<FUICommandList> GetCommandList() const;
	
private:
	void RegisterMenus();	
	void ToggleEditorMode();

	TSharedRef<SWidget> GetStatusBarWidgetMenuContent();
	FReply OnToggleMaskModeClicked();
	void OnGetMediaPlateMaterialAssetPaths(TArray<FName>& OutAssetPaths);

private:
	TSharedPtr<FUICommandList> CommandList;
};
