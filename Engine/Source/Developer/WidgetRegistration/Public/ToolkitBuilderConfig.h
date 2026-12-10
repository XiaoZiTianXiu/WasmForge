// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"

#include "ToolkitBuilderConfig.generated.h"

// The actual struct that contains the properties saved for an FEditableToolPalette
USTRUCT()
struct FEditableToolPaletteSettings
{
	GENERATED_BODY()
	
public:
	
	UPROPERTY()
	TArray<FString> PaletteCommandNames;
};

// Interface class for FEditableToolPalette to interact with EditorConfig which is an Editor only module currently
class IEditableToolPaletteConfigManager
{
public:

	virtual FEditableToolPaletteSettings* GetMutablePaletteConfig(const FName& InstanceName) = 0;
	virtual const FEditableToolPaletteSettings* GetConstPaletteConfig(const FName& InstanceName) = 0;
	virtual void SavePaletteConfig(const FName& InstanceName) = 0;
	virtual ~IEditableToolPaletteConfigManager() = default;
};

// Delegate passed into FEditableToolPalette that is used to get the actual config manager instance
DECLARE_DELEGATE_RetVal(IEditableToolPaletteConfigManager*, FGetEditableToolPaletteConfigManager)

