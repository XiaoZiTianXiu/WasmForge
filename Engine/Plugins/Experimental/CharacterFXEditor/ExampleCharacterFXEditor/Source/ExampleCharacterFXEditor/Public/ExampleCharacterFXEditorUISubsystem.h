// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "BaseCharacterFXEditorModeUILayer.h"
#include "ExampleCharacterFXEditorUISubsystem.generated.h"

UCLASS()
class UExampleCharacterFXEditorUISubsystem : public UBaseCharacterFXEditorUISubsystem
{
	GENERATED_BODY()

protected:

	virtual FName GetModuleName() const override
	{
		return FName("ExampleCharacterFXEditor");
	}
};
