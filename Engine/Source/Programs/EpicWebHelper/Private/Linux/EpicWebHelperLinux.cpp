// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EpicWebHelper.h"

/**
 * WinMain, called when the application is started
 */
int main( int argc, char** argv )
{
	FPlatformMisc::SetGracefulTerminationHandler();

#if WITH_CEF3
	// Structure for passing command-line arguments.
	// The definition of this structure is platform-specific.
	CefMainArgs MainArgs(argc, argv);

	return RunCEFSubProcess(MainArgs);
#else
	return 0;
#endif
}
