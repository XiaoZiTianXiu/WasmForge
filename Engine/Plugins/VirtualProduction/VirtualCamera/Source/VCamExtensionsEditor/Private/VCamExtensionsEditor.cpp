// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetToolsModule.h"
#include "IAssetTools.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"

namespace UE::VCamExtensionsEditor::Private
{
	class FVCamExtensionsEditorModule : public IModuleInterface
	{
	public:
		
		virtual void StartupModule() override
		{
			IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
			AssetTools.RegisterAdvancedAssetCategory("VirtualProduction", NSLOCTEXT("VCamExtensionsEditor", "VirtualProductionCategory", "Virtual Production"));
		}
		
		virtual void ShutdownModule() override
		{
		}
	};
}

IMPLEMENT_MODULE(UE::VCamExtensionsEditor::Private::FVCamExtensionsEditorModule, VCamExtensionsEditor);