// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_EDITOR

#include "Delegates/Delegate.h"

class FText;

/**
 * Editor-triggered events that the Engine module itself needs to observe or broadcast.
 *
 * UE 5.9 has the UE::Editor::PIE part of //UE6/Main CL 55522778 (plus OnStartupFailed from CL 59509143). FEditorDelegates'
 * PIE members in UnrealEd's Editor.h refer to these, so the FEditorDelegates and UE::Editor::PIE spellings are the same
 * delegates.
 */

namespace UE::Editor::PIE
{
	/** PIE event delegate (Params: bool bIsSimulating). */
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnPIEEvent, const bool);
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnPIEStartupFailed, const FText&);

	/** Sent when a PIE session has been requested to Start. */
	extern ENGINE_API FOnPIEEvent OnStart;
	/** Sent when a PIE session is beginning (before we decide if PIE can run). */
	extern ENGINE_API FOnPIEEvent OnPreBegin;
	/** Sent when a PIE session is beginning (but hasn't actually started yet). */
	extern ENGINE_API FOnPIEEvent OnBegin;
	/** Sent when a PIE session has fully started and after BeginPlay() has been called. */
	extern ENGINE_API FOnPIEEvent OnPostStarted;
	/** Sent when PIE initialization or startup fails, before the failed session is cleaned up. */
	extern ENGINE_API FOnPIEStartupFailed OnStartupFailed;
	/** Sent when a PIE session is ending, before anything else happens. */
	extern ENGINE_API FOnPIEEvent OnPreEnd;
	/** Sent when a PIE session is ending. */
	extern ENGINE_API FOnPIEEvent OnEnd;
	/** Sent when a PIE session has completely shutdown. */
	extern ENGINE_API FOnPIEEvent OnShutdown;
	/** Sent when a PIE session is paused. */
	extern ENGINE_API FOnPIEEvent OnPause;
	/** Sent when a PIE session is resumed. */
	extern ENGINE_API FOnPIEEvent OnResume;
	/** Sent when a PIE session is single-stepped. */
	extern ENGINE_API FOnPIEEvent OnSingleStep;
	/** Sent just before the user switches between PIE and SIE (passes whether currently in SIE). */
	extern ENGINE_API FOnPIEEvent OnPreSwitchPIEandSIE;
	/** Sent after the user switches between PIE and SIE (passes whether currently in SIE). */
	extern ENGINE_API FOnPIEEvent OnSwitchPIEandSIE;
	/** Sent when a PIE session is cancelled. */
	extern ENGINE_API FSimpleMulticastDelegate OnCancel;
}

#endif // WITH_EDITOR
