// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/Blueprint.h"
#include "UserWidgetBlueprint.generated.h"

UCLASS(Abstract, MinimalAPI)
class UUserWidgetBlueprint : public UBlueprint
{
	GENERATED_BODY()

public:
	/** Does the editor support widget from an editor package. */
	virtual bool AllowEditorWidget() const { return false; }

	virtual bool ShouldAutomaticallyRegisterInputOnConstruction() const override { return true; }
};
