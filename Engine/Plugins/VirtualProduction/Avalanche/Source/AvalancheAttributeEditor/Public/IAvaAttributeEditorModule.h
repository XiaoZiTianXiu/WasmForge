// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleManager.h"
#include "Templates/SharedPointerFwd.h"

class IDetailLayoutBuilder;
class IPropertyHandle;

class IAvaAttributeEditorModule : public IModuleInterface
{
	static constexpr const TCHAR* ModuleName = TEXT("AvalancheAttributeEditor");

public:
	static bool IsLoaded()
	{
		return FModuleManager::Get().IsModuleLoaded(ModuleName);
	}

	static IAvaAttributeEditorModule& Get()
	{
		return FModuleManager::Get().LoadModuleChecked<IAvaAttributeEditorModule>(ModuleName);
	}

	virtual void CustomizeAttributes(const TSharedRef<IPropertyHandle>& InAttributesHandle, IDetailLayoutBuilder& InDetailBuilder) = 0;
};
