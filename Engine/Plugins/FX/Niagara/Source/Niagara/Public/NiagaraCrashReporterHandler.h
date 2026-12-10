// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "HAL/ThreadSingleton.h"
#include "HAL/CriticalSection.h"

class FNiagaraSystemInstance;
class FNiagaraSystemSimulation;
class UNiagaraSystem;

#ifndef WITH_NIAGARA_CRASHREPORTER
	#define WITH_NIAGARA_CRASHREPORTER 1
#endif

#if WITH_NIAGARA_CRASHREPORTER

/** Helper object allowing easy tracking of Niagara code in it's crash reporter integration.  */
class FNiagaraCrashReporterScope
{
private:
	bool bWasEnabled = false;
public:
	explicit FNiagaraCrashReporterScope(const FNiagaraSystemInstance* Inst);
	explicit FNiagaraCrashReporterScope(const FNiagaraSystemSimulation* Sim);
	explicit FNiagaraCrashReporterScope(const UNiagaraSystem* System);
	~FNiagaraCrashReporterScope();
};

#else //WITH_NIAGARA_CRASHREPORTER

class FNiagaraCrashReporterScope
{
public:
	explicit FNiagaraCrashReporterScope(const FNiagaraSystemInstance* Inst) {}
	explicit FNiagaraCrashReporterScope(const FNiagaraSystemSimulation* Sim) {}
	explicit FNiagaraCrashReporterScope(const UNiagaraSystem* System) {}
	~FNiagaraCrashReporterScope() = default;
};

#endif //WITH_NIAGARA_CRASHREPORTER
