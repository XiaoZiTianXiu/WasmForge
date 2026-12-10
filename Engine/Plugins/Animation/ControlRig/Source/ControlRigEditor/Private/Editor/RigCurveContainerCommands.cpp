// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Editor/RigCurveContainerCommands.h"

#define LOCTEXT_NAMESPACE "CurveContainerCommands"

void FCurveContainerCommands::RegisterCommands()
{
	UI_COMMAND( AddCurve, "Add Curve", "Add a curve to the ControlRig", EUserInterfaceActionType::Button, FInputChord());
}

#undef LOCTEXT_NAMESPACE
