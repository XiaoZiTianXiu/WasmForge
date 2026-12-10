// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

template <typename FuncType> class TFunction;

enum class EDelayedRegisterRunPhase : uint8
{
	StartOfEnginePreInit,
	FileSystemReady,
	TaskGraphSystemReady,
	StatSystemReady,
	IniSystemReady,
	EarliestPossiblePluginsLoaded,
	PreRHIInit,
	ShaderTypesReady,
	PreObjectSystemReady,
	ObjectSystemReady,
	DeviceProfileManagerReady,
	EndOfEngineInit,
	// UE59 (FN 59818276): appended so 5.8's values keep their numbers. Only the Unreal Console host runs it, after
	// FCoreDelegates::BroadcastPostEngineInit; FEngineLoop does not.
	PostEngineInit,

	NumRunOncePhases, // Phases before this are run once

	LiveCodingReload,

	NumPhases,
};

struct FDelayedAutoRegisterHelper
{

	CORE_API FDelayedAutoRegisterHelper(EDelayedRegisterRunPhase RunPhase, TFunction<void()> RegistrationFunction, const bool bRerunOnLiveCodingReload = false);

	/** Overload that provides the phase being registered at the time the function is called.  */
	CORE_API FDelayedAutoRegisterHelper(EDelayedRegisterRunPhase RunPhase, TFunction<void(const EDelayedRegisterRunPhase)> RegistrationFunction, const bool bRerunOnLiveCodingReload = false);

	static CORE_API void RunAndClearDelayedAutoRegisterDelegates(EDelayedRegisterRunPhase RunPhase);

	/**
	 * UE59 (FN 59620382, 59818276): the Unreal Console host's registration rules. Off by default, which keeps 5.8's
	 * behaviour exactly. When on: a registration for a phase that already ran, made on the game thread while a module
	 * library loads, is held until the module manager has processed that library's objects; and a run-once phase is
	 * marked run before its functions are called, so one registered by them runs at once. Game thread only; set it before
	 * the first module the host loads on demand.
	 */
	static CORE_API void SetHostRegistrationRules(bool bEnable);
};

