// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Mac/MacSystemIncludes.h"

using ProgramMainType=int32(*)(const TCHAR *);
using ProgramExitType=void(*)();

@interface MacProgramDelegate : NSObject<NSApplicationDelegate, NSFileManagerDelegate>
{
	// the main function for the program (shared with other platforms)
	ProgramMainType ProgramMain;
	
	// the function to run at exit time, on the game thread (very probagly FEngineLoop::Exit)
	ProgramExitType ProgramExit;
	
	// the commandline made from argv, but a subclass could modify it
	FString SavedCommandLine;
}



-(id)initWithProgramMain:(ProgramMainType)programMain programExit:(ProgramExitType)programExit;

+(int)mainWithArgc:(int)argc argv:(char*[])argv programMain:(ProgramMainType)programMain programExit:(ProgramExitType)programExit;
+(int)mainWithArgc:(int)argc argv:(char*[])argv existingDelegate:(MacProgramDelegate*)delegate;

@end
