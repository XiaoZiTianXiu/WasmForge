// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "E2E/MTFBuiltInOps.h"
#include "UObject/StrongObjectPtr.h"

// RAII wrapper around UMTFBuiltInServerOps/UMTFBuiltInClientOps SetCVar/GetCVarString.
// Captures the prior value on construction and restores it on destruction.
// Prevents test-side CVar pollution where a SetCVar in one test leaks into subsequent tests.
// Holds the op handler as a TStrongObjectPtr to pin it for the scope - a weak ref could be
// nulled by GC mid-scope, silently skipping restoration and leaving the CVar set to NewValue.
template<typename TOpHandler>
class TMTFScopedCVar
{
public:
	TMTFScopedCVar(TOpHandler* InOpHandler, FString InName, const FString& NewValue)
		: OpHandler(InOpHandler)
		, CVarName(MoveTemp(InName))
	{
		TOpHandler* Resolved = OpHandler.Get();
		if (Resolved == nullptr)
		{
			return;
		}

		PriorValue = Resolved->GetCVarString(CVarName);
		Resolved->SetCVar(CVarName, NewValue);
	}

	~TMTFScopedCVar()
	{
		TOpHandler* Resolved = OpHandler.Get();
		if (Resolved == nullptr)
		{
			return;
		}

		Resolved->SetCVar(CVarName, PriorValue);
	}

	TMTFScopedCVar(const TMTFScopedCVar&) = delete;
	TMTFScopedCVar& operator=(const TMTFScopedCVar&) = delete;

private:
	TStrongObjectPtr<TOpHandler> OpHandler;
	FString CVarName;
	FString PriorValue;
};

using FMTFScopedServerCVar = TMTFScopedCVar<UMTFBuiltInServerOps>;
using FMTFScopedClientCVar = TMTFScopedCVar<UMTFBuiltInClientOps>;
