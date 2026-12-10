// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IDetailCustomization.h"
#include "IDetailChildrenBuilder.h"
#include "IPropertyTypeCustomization.h"

class IPropertyHandle;

namespace UE::RivermaxCore::Utils
{
	RIVERMAXEDITOR_API void SetupDeviceSelectionCustomization(int32 InObjectIndex, const FString& InitialValue, TSharedPtr<IPropertyHandle> PropertyHandle, IDetailLayoutBuilder& DetailBuilder);
	RIVERMAXEDITOR_API void AddInterfaceAddressRow(IDetailChildrenBuilder& ChildBuilder, TSharedRef<IPropertyHandle> InterfaceHandle, const FString& InitialValue, IPropertyTypeCustomizationUtils& CustomizationUtils);
}
