// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "Engine/DeveloperSettings.h"
#include "EditorKeyboardShortcutSettings.generated.h"

UCLASS(config=EditorKeyBindings, meta=(DisplayName="Keyboard Shortcuts"))
class UEditorKeyboardShortcutSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	virtual bool SupportsAutoRegistration() const override { return false;}
};


