// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Features/IModularFeature.h"
#include "Internationalization/Text.h"
#include "UObject/NameTypes.h"

class SDockTab;
class FSpawnTabArgs;

/**
 * Modular feature interface for registering external tabs in the TEDS Debugger.
 *
 * Modules that want to add a tab to the TEDS Debugger implement this interface
 * and register via IModularFeatures::Get().RegisterModularFeature() at startup.
 * The TEDS Debugger queries all implementations during construction and creates
 * tab spawners for each.
 *
 * If the debugger is not loaded (module disabled), registration is a harmless no-op.
 * If a provider is not loaded when the debugger restores a saved layout, the tab
 * is silently skipped (FTabManager handles missing spawners gracefully).
 */
class ITedsDebuggerTabProvider : public IModularFeature
{
public:
	static FName GetModularFeatureName()
	{
		static const FName Name(TEXT("TedsDebuggerTabProvider"));
		return Name;
	}

	virtual ~ITedsDebuggerTabProvider() = default;

	/** Unique tab identifier. Must be stable across sessions (used in saved layouts). */
	virtual FName GetTabId() const = 0;

	/** Display name shown in the debugger's tab menu. */
	virtual FText GetDisplayName() const = 0;

	/** Optional tooltip for the tab menu entry. */
	virtual FText GetTooltip() const { return FText::GetEmpty(); }

	/** Spawn the tab content. Called by the debugger's local FTabManager. */
	virtual TSharedRef<SDockTab> SpawnTab(const FSpawnTabArgs& Args) const = 0;
};
