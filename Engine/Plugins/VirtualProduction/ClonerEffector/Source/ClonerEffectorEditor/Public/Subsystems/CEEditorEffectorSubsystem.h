// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EditorSubsystem.h"
#include "Templates/SharedPointer.h"
#include "UObject/WeakObjectPtr.h"
#include "CEEditorEffectorSubsystem.generated.h"

struct FCEEditorEffectorMenuContext;
struct FCEEditorEffectorMenuOptions;
class UToolMenu;

/** Singleton class that handles editor operations for effectors */
UCLASS(MinimalAPI)
class UCEEditorEffectorSubsystem : public UEditorSubsystem
{
	GENERATED_BODY()

public:
	UCEEditorEffectorSubsystem();

	/** Get this subsystem instance */
	CLONEREFFECTOREDITOR_API static UCEEditorEffectorSubsystem* Get();

	/** Fills a menu based on context objects and menu options */
	CLONEREFFECTOREDITOR_API void FillEffectorMenu(UToolMenu* InMenu, const FCEEditorEffectorMenuContext& InContext, const FCEEditorEffectorMenuOptions& InOptions);
};