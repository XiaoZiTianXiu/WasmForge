// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"
#include "IDesktopPlatform.h"

enum class EFontImportFlags;

class ISlateFontDialogModule : public IModuleInterface
{
public:
	virtual ~ISlateFontDialogModule() = default;

	virtual bool OpenFontDialog(FString& OutFontName, float& OutHeight, EFontImportFlags& OutFlags) { return false; }
};
