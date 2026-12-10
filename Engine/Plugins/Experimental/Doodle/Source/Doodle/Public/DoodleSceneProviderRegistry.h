// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Delegates/Delegate.h"
#include "Templates/Function.h"
#include "UObject/ObjectKey.h"
#include "UObject/WeakInterfacePtr.h"

#define UE_API DOODLE_API

namespace UE::Doodle
{

class IDoodleSceneObjectProvider;

/** Holds a registry of all the doodle scene providers */
class FSceneProviderRegistry
{
public:
	static UE_API FSceneProviderRegistry& Get();
	static UE_API FSceneProviderRegistry* TryGet();
	static void TearDown();

	/** Registers a scene object provider within a given scope. Returns true if the provider was added, or was already in the list. False otherwise. */
	UE_API bool RegisterProvider(const UObject* InScope, const TWeakInterfacePtr<const IDoodleSceneObjectProvider>& InProvider, TFunction<bool()> InIsValidFunc = nullptr);

	/** Unregisters the scene object registered within the given scope */
	UE_API void UnregisterProvider(const UObject* InScope, const TWeakInterfacePtr<const IDoodleSceneObjectProvider>& InProvider);

	/** Invokes the given callable for every provider registered within the given scope */
	UE_API void ForEachProvider(const UObject* InScope, TFunctionRef<void(TWeakInterfacePtr<const IDoodleSceneObjectProvider>)> InCallable);

	/** Sets the active providers for the given scope, replacing the existing active list. */
	UE_API void SetActiveProviders(const UObject* InScope, TConstArrayView<TWeakInterfacePtr<const IDoodleSceneObjectProvider>> InProviders);

	/** Invokes the given callable for every active provider within the given scope */
	UE_API void ForEachActiveProvider(const UObject* InScope, TFunctionRef<void(TWeakInterfacePtr<const IDoodleSceneObjectProvider>)> InCallable);

	/**
	 * Called whenever a provider has registered or unregistered.
	 * Not called when removing stale providers.
	 */
	FSimpleMulticastDelegate::RegistrationType& OnProvidersChanged()
	{
		return OnProvidersChangedDelegate;
	}

	/** Called whenever the set of active providers has changed */
	FSimpleMulticastDelegate::RegistrationType& OnSelectionChanged()
	{
		return OnSelectionChangedDelegate;
	}

private:
	struct FEntry
	{
		bool IsValid() const;
		/** Scope the provider was registered within. */
		FObjectKey Scope;
		/** The registered provider */
		TWeakInterfacePtr<const IDoodleSceneObjectProvider> ProviderWeak;
		/** Custom predicate to determine if provider entry should still be valid */
		TFunction<bool()> IsValidFunc;
		/** Whether this provider's scene is one a canvas should draw into */
		bool bActive = false;
	};
	FEntry* FindEntry(const UObject* InScope, const TWeakInterfacePtr<const IDoodleSceneObjectProvider>& InProvider);

	/** Removes the entries whose scope or provider are invalid, or whose IsValidFunc predicate returns false (if specified) */
	void RemoveStaleEntries();

	/** All the registered providers */
	TArray<FEntry> Entries;

	FSimpleMulticastDelegate OnProvidersChangedDelegate;
	FSimpleMulticastDelegate OnSelectionChangedDelegate;
};

} // UE::Doodle

#undef UE_API
