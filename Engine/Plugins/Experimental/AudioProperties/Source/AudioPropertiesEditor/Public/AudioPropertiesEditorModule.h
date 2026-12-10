// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/Color.h"
#include "Modules/ModuleInterface.h"
#include "Templates/SharedPointer.h"

class IAudioPropertiesDetailsInjector;
class FAudioPropertiesSheetBuilderInstantiator;
class FAudioPropertiesDetailsInjectorBuilder;

namespace AudioPropertiesEditorModule
{
	inline constexpr FColor AssetColor = FColor(201, 29, 85);
}

class FAudioPropertiesEditorModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

private:
	TSharedPtr<FAudioPropertiesSheetBuilderInstantiator> PropertiesSheetBuilder = nullptr;
	
	TSharedPtr<FAudioPropertiesDetailsInjectorBuilder> DetailsInjectorBuilder = nullptr;
};