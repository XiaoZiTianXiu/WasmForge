// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UniversalObjectLocatorEditorContext.h"
#include "Component/AnimNextComponent.h"
#include "Modules/ModuleManager.h"
#include "AnimNextEditorModule.h"

namespace UE::UAF::Editor
{

class FLocatorContext : public UE::UniversalObjectLocator::ILocatorFragmentEditorContext
{
	// ILocatorFragmentEditorContext interface
	virtual UObject* GetContext(const IPropertyHandle& InPropertyHandle) const override
	{
		// TODO: This needs to defer to project/schedule/workspace defaults similar to SParameterPicker
		return UUAFComponent::StaticClass()->GetDefaultObject();
	}

	virtual bool IsFragmentAllowed(FName InFragmentName) const override
	{
		FAnimNextEditorModule& EditorModule = FModuleManager::GetModuleChecked<FAnimNextEditorModule>("UAFEditor");
		return EditorModule.LocatorFragmentEditorNames.Contains(InFragmentName);
	}
};

}
