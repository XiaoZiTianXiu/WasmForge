// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"

class FAutoConsoleCommand;
class FLiveLinkClient;
class SLiveLinkDebugView;

class FLiveLinkDebugCommand
{
public:
	FLiveLinkDebugCommand(FLiveLinkClient& InClient);

private:
	void ShowDebugInfo();
	void HideDebugInfo();

private:
	FLiveLinkClient& Client;

#if !(UE_BUILD_SHIPPING || UE_BUILD_TEST)
	TUniquePtr<FAutoConsoleCommand> CommandShow;
	TUniquePtr<FAutoConsoleCommand> CommandHide;
#endif

	bool bRenderDebugInfo;
	TWeakPtr<SLiveLinkDebugView> DebugViewEditor;
	TWeakPtr<SLiveLinkDebugView> DebugViewGame;
};
