// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_EDITOR

#include "GPUReshapeCommands.h"

#define LOCTEXT_NAMESPACE "GPUReshape"

void FGPUReshapeCommands::RegisterCommands()
{
	UI_COMMAND(OpenApp, "Open GPU-Reshape", "Open the GPU-Reshape application for debugging/instrumentation (Alt+F12)", EUserInterfaceActionType::Button, FInputChord(EKeys::F12, EModifierKey::Alt));
}

#undef LOCTEXT_NAMESPACE

#endif //WITH_EDITOR
