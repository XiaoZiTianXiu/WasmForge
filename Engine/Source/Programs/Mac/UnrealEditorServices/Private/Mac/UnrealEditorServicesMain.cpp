// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Apple/ScopeAutoreleasePool.h"
#include "CoreMinimal.h"
#include "RequiredProgramMainCPPInclude.h"
#include "Modules/ModuleManager.h"
#include "UnrealEditorServicesAppDelegate.h"
#include "Misc/CommandLine.h"
#include "Mac/MacSystemIncludes.h"

IMPLEMENT_APPLICATION(UnrealEditorServices, "UnrealEditorServices");

int main(int argc, char *argv[])
{
	FCommandLine::Set(TEXT(""));
	FPlatformProcess::SetCurrentWorkingDirectoryToBaseDir();
	SCOPED_AUTORELEASE_POOL;
	[NSApplication sharedApplication];
	[NSApp setDelegate:[FUnrealEditorServicesAppDelegate new]];
	[NSApp run];
	return 0;
}
