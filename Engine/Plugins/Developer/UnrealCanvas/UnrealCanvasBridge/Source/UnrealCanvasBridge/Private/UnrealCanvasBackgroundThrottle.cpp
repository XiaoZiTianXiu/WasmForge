// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// UnrealCanvas.ThrottleInBackground: whether the editor may slow down while another app is in front. The panel's browser
// is pumped from the engine tick, so a throttled editor (a few ticks a second) answers each of the page's requests
// that slowly. Unreal's own preference, Use Less CPU when in Background, is shared by every editor of an engine
// install, so an app that is only the panel (UnrealCanvasApp) has no setting of its own without this one, which the
// panel's settings set.

#include "UnrealCanvasBackgroundThrottle.h"

#include "Delegates/IDelegateInstance.h"
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/CoreDelegates.h"
#include "Misc/DelayedAutoRegister.h"

namespace UE::UnrealCanvasBridge::BackgroundThrottle
{
	static bool GThrottleInBackground = true;

	static FAutoConsoleVariableRef CVarThrottleInBackground(
		TEXT("UnrealCanvas.ThrottleInBackground"),
		GThrottleInBackground,
		TEXT("1 lets the editor's Use Less CPU when in Background preference slow it down while another app is in front. ")
		TEXT("0 keeps it at full rate there, so the panel's work (captures, agent tools) is not held to a few requests a second. ")
		TEXT("An editor that renders offscreen never slows down, since it can never be in front."));

	/** Until when (FPlatformTime::Seconds) KeepFullRateFor holds the editor at full rate. */
	static double GFullRateUntil = 0.0;

	static bool ShouldKeepFullRate()
	{
		return !GThrottleInBackground || FPlatformTime::Seconds() < GFullRateUntil
			|| (FSlateApplication::IsInitialized() && FSlateApplication::Get().IsRenderingOffScreen());
	}

	void KeepFullRateFor(double Seconds)
	{
		GFullRateUntil = FMath::Max(GFullRateUntil, FPlatformTime::Seconds() + Seconds);
	}

	// The opt-out reads the cvar each time, so it is registered once the editor exists, however early the value was
	// set (an ini, the command line). It is removed at engine pre-exit, while GEditor is still up, so the editor never
	// calls into this module after it is gone.
	static FDelegateHandle GOptOutHandle;
	static FDelayedAutoRegisterHelper GOptOutRegistration(EDelayedRegisterRunPhase::EndOfEngineInit, []()
	{
		if (!GEditor)
		{
			return;
		}
		UEditorEngine::FShouldDisableCPUThrottling OptOut = UEditorEngine::FShouldDisableCPUThrottling::CreateStatic(&ShouldKeepFullRate);
		GOptOutHandle = OptOut.GetHandle();
		GEditor->ShouldDisableCPUThrottlingDelegates.Add(MoveTemp(OptOut));
		FCoreDelegates::OnEnginePreExit.AddLambda([]()
		{
			if (GEditor)
			{
				GEditor->ShouldDisableCPUThrottlingDelegates.RemoveAll([](const UEditorEngine::FShouldDisableCPUThrottling& Delegate)
				{
					return Delegate.GetHandle() == GOptOutHandle;
				});
			}
		});
	});
}
