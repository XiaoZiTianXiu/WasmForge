// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ScreenshotFunctionalTest.h"
#include "EditorFunctionalTest.generated.h"

/** Editor-only version of functional test actor, tests that call editor-only blueprints must inherit from this class */
UCLASS(Blueprintable, MinimalAPI)
class AEditorFunctionalTest : public AFunctionalTest
{
	GENERATED_BODY()

	virtual bool IsEditorOnly() const override
	{
		return true;
	}

	virtual bool IsEditorOnlyLoadedInPIE() const override
	{
		return true;
	}
};

/** Editor-only version of screenshot functional test */
UCLASS(Blueprintable, MinimalAPI)
class AEditorScreenshotFunctionalTest : public AScreenshotFunctionalTest
{
	GENERATED_BODY()

	virtual bool IsEditorOnly() const override
	{
		return true;
	}

	virtual bool IsEditorOnlyLoadedInPIE() const override
	{
		return true;
	}
};
