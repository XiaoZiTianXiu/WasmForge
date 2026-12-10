// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"

namespace UE::SemanticSearch
{
	class ISemanticSearchEditorIntegrationsModule : public IModuleInterface
	{
	public:
		static ISemanticSearchEditorIntegrationsModule& Get()
		{
			static const FName ModuleName = "SemanticSearchEditorIntegrations";
			return FModuleManager::LoadModuleChecked<ISemanticSearchEditorIntegrationsModule>(ModuleName);
		}
	};
}
