// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "CoreTypes.h"
#include "MarkingMenuTypes.h"
#include "Modules/ModuleInterface.h"
#include "Templates/SharedPointer.h"
#include "ToolMenuOwner.h"
#include "UObject/NameTypes.h"

class IMarkingMenuContextProvider;

/** Public entry point of the Marking Menus framework. Integrations register providers and triggers here. */
class IMarkingMenusModule : public IModuleInterface
{
public:
	/** Loads the module if needed. */
	MARKINGMENUS_API static IMarkingMenusModule& Get();

	MARKINGMENUS_API static bool IsAvailable();

	/**
	 * Registers a provider under a unique name. Re-registering a name replaces the previous provider.
	 * Providers with equal match depth are ordered by InPriority (higher wins).
	 */
	virtual void RegisterContextProvider(FName InProviderName, TSharedRef<IMarkingMenuContextProvider> InProvider, int32 InPriority, FToolMenuOwner InOwner) = 0;

	/** Registers a trigger under InTrigger.Name. Re-registering a name replaces the previous trigger. */
	virtual void RegisterTrigger(const FMarkingMenuTrigger& InTrigger, FToolMenuOwner InOwner) = 0;

	/**
	 * Suggests InBindingContextName for InMenuName: the customization panel lists that context's commands first
	 * when the user fills a slot of a menu. Two owners may suggest the same context; it stays until both are unregistered.
	 */
	virtual void RegisterSuggestedCommandContext(FName InMenuName, FName InBindingContextName, FToolMenuOwner InOwner) = 0;

	/**
	 * Makes the submenu entry InEntryName of InMenuName open the marking menu InTargetMenuName, the way a user's Marking
	 * Menu entry does: the target opens with the current context and its own customization. Add the entry as a ToolMenus
	 * submenu entry; its own submenu content is never used. Re-registering replaces the target. The target should have a
	 * trigger: the customization panel only steps into targets that have one, as for a user's Marking Menu entry.
	 */
	virtual void RegisterSubMenuTarget(FName InMenuName, FName InEntryName, FName InTargetMenuName, FToolMenuOwner InOwner) = 0;

	/** Removes every provider, trigger, suggested command context and submenu target registered with InOwner. */
	virtual void UnregisterOwner(FToolMenuOwner InOwner) = 0;

	/** The marking menu that the submenu entry InEntryName of InMenuName opens, or NAME_None when none is registered. */
	virtual FName FindSubMenuTarget(FName InMenuName, FName InEntryName) const = 0;

	/** Every registered trigger, in registration order. */
	virtual TArray<FMarkingMenuTrigger> GetTriggers() const = 0;

	/** The binding contexts suggested for InMenuName, in registration order, without duplicates. */
	virtual TArray<FName> GetSuggestedCommandContexts(FName InMenuName) const = 0;

	/** The provider registered under InProviderName, or null. */
	virtual TSharedPtr<const IMarkingMenuContextProvider> FindContextProvider(FName InProviderName) const = 0;

	/** The name of every registered provider, sorted with FName::LexicalLess. */
	virtual TArray<FName> GetContextProviderNames() const = 0;
};
