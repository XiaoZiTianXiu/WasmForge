// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EditorAppMain.h"
#include "LaunchEngineLoop.h"
#include "Mac/MacProgramDelegate.h"

int main(int argc, char* argv[])
{
	// The Cocoa delegate starts the app and runs the engine's exit handling, as LiveLinkHub's launcher does.
	return [MacProgramDelegate mainWithArgc:argc argv:argv programMain:RunEditorApp programExit:FEngineLoop::AppExit];
}
