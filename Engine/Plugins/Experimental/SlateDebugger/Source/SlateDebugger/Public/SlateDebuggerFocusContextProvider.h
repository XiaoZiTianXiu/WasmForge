// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "CoreMinimal.h"
#include "Features/IModularFeature.h"
#include "NavLogTypes.h"

/**
 * Adds framework context (input mode, active root, ...) to the Slate debugger's focus records.
 * Register an implementation with IModularFeatures under GetModularFeatureName() and unregister it
 * before the owning module unloads. The recorder calls every registered provider on the game thread,
 * once per FocusReceived record, and only while recording with context capture on.
 */
class ISlateDebuggerFocusContextProvider : public IModularFeature
{
public:
	static FName GetModularFeatureName()
	{
		static const FName FeatureName(TEXT("SlateDebuggerFocusContextProvider"));
		return FeatureName;
	}

	virtual ~ISlateDebuggerFocusContextProvider() = default;

	/** Appends this provider's context for the user that received focus. Set Source on every entry. */
	virtual void GatherFocusContext(int32 UserIndex, TArray<FNavLogContextEntry>& OutContext) const = 0;
};
