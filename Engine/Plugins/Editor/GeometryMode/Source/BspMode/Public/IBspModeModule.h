// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Modules/ModuleInterface.h"
#include "UObject/NameTypes.h"

class FText;

struct FSlateBrush;

class IBspModeModule : public IModuleInterface
{
public:
	virtual void RegisterBspBuilderType( class UClass* InBuilderClass, const FText& InBuilderName, const FText& InBuilderTooltip, const FSlateBrush* InBuilderIcon ) = 0;
	UE_DEPRECATED(5.8, "Use the FName variant of UnregisterBspBuilderType")
	virtual void UnregisterBspBuilderType( class UClass* InBuilderClass ) { }
	virtual void UnregisterBspBuilderType( FName InBuilderClassName ) = 0;
};
