// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ContentBrowserDataMenuContexts.h"
#include "FileSourceControlContextMenu.h"
#include "Modules/ModuleManager.h"
#include "ToolMenus.h"

class FContentBrowserFileDataSourceModule : public FDefaultModuleImpl
{
public:
	virtual void StartupModule() override
	{
		SCCContextMenu = MakeShared<FFileSourceControlContextMenu>();

		if (UToolMenu* Menu = UToolMenus::Get()->ExtendMenu("ContentBrowser.AssetContextMenu"))
		{
			Menu->AddDynamicSection(TEXT("DynamicSection_FileDataSource_SCC"), FNewToolMenuDelegate::CreateLambda([WeakSCCContextMenu = TWeakPtr<FFileSourceControlContextMenu>(SCCContextMenu)](UToolMenu* InMenu)
			{
				if (TSharedPtr<FFileSourceControlContextMenu> SCCContextMenuPin = WeakSCCContextMenu.Pin())
				{
					FToolMenuSection& Section = InMenu->FindOrAddSection("AssetContextReferences");
					SCCContextMenuPin->MakeContextMenu(Section, InMenu->FindContext<UContentBrowserDataMenuContext_FileMenu>(), InMenu->FindContext<UContentBrowserDataMenuContext_FolderMenu>());
				}
			}));
		}

		if (UToolMenu* Menu = UToolMenus::Get()->ExtendMenu("ContentBrowser.FolderContextMenu"))
		{
			Menu->AddDynamicSection(TEXT("DynamicSection_FileDataSource_SCC"), FNewToolMenuDelegate::CreateLambda([WeakSCCContextMenu = TWeakPtr<FFileSourceControlContextMenu>(SCCContextMenu)](UToolMenu* InMenu)
			{
				if (TSharedPtr<FFileSourceControlContextMenu> SCCContextMenuPin = WeakSCCContextMenu.Pin())
				{
					FToolMenuSection& Section = InMenu->FindOrAddSection("PathContextBulkOperations");
					SCCContextMenuPin->MakeContextMenu(Section, InMenu->FindContext<UContentBrowserDataMenuContext_FileMenu>(), InMenu->FindContext<UContentBrowserDataMenuContext_FolderMenu>());
				}
			}));
		}
	}

	virtual void ShutdownModule() override
	{
		SCCContextMenu.Reset();
	}

private:
	TSharedPtr<FFileSourceControlContextMenu> SCCContextMenu;
};

IMPLEMENT_MODULE(FContentBrowserFileDataSourceModule, ContentBrowserFileDataSource);
