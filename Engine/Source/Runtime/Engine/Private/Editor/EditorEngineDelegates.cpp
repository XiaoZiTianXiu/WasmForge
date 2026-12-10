// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Editor/EditorEngineDelegates.h"

#if WITH_EDITOR

namespace UE::Editor::PIE
{
	FOnPIEEvent OnStart;
	FOnPIEEvent OnPreBegin;
	FOnPIEEvent OnBegin;
	FOnPIEEvent OnPostStarted;
	FOnPIEStartupFailed OnStartupFailed;
	FOnPIEEvent OnPreEnd;
	FOnPIEEvent OnEnd;
	FOnPIEEvent OnShutdown;
	FOnPIEEvent OnPause;
	FOnPIEEvent OnResume;
	FOnPIEEvent OnSingleStep;
	FOnPIEEvent OnPreSwitchPIEandSIE;
	FOnPIEEvent OnSwitchPIEandSIE;
	FSimpleMulticastDelegate OnCancel;
}

#endif // WITH_EDITOR
