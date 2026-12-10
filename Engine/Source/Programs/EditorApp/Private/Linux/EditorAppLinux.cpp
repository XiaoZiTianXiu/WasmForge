// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EditorAppMain.h"
#include "LaunchEngineLoop.h"
#include "UnixCommonStartup.h"

int main(int argc, char* argv[])
{
	// As the engine's own Linux launcher: the common Unix startup, then the engine's exit handling.
	return CommonUnixMain(argc, argv, &RunEditorApp, &FEngineLoop::AppExit);
}
