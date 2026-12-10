// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

//
// EpicWebHelper.cpp : Defines the entry point for the browser sub process
//

#include "EpicWebHelper.h"

#include "RequiredProgramMainCPPInclude.h"

#include "CEF3Utils.h"
#include "EpicWebHelperApp.h"

//#define DEBUG_USING_CONSOLE	0

IMPLEMENT_APPLICATION(EpicWebHelper, "EpicWebHelper")

#if WITH_CEF3
int32 RunCEFSubProcess(const CefMainArgs& MainArgs)
{
	bool bLoadedCEF = CEF3Utils::LoadCEF3Modules(false);
	check(bLoadedCEF);

	// Create an App object for handling various render process events, such as message passing
    CefRefPtr<CefApp> App(new FEpicWebHelperApp);

	// Execute the sub-process logic. This will block until the sub-process should exit.
	int32 Result = CefExecuteProcess(MainArgs, App, nullptr);
	CEF3Utils::UnloadCEF3Modules();
	return Result;
}
#endif
