// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "CoreTypes.h"
#include "Delegates/Delegate.h"
#include "Internationalization/Text.h"
#include "Templates/Function.h"
#include "Templates/UniquePtr.h"
#include "UObject/NameTypes.h"

namespace UE::WidgetFinder
{
	class IStore;

	/** Creates a fresh storage backend instance. The caller owns it and must Open() it. */
	using FBackendFactory = TFunction<TUniquePtr<IStore>()>;

	/**
	 * Everything a module supplies to register a storage backend. A struct so new fields can be added without
	 * breaking every backend's registration call.
	 */
	struct FBackendDescriptor
	{
		/** Stable id the tool selects a backend by. */
		FName Id;

		/** Human-readable name shown in the backend picker. */
		FText DisplayName;

		/**
		 * Higher wins when choosing the default: the service starts the highest-priority backend that
		 * actually opens, falling back down the list. Equal priorities break by registration order.
		 */
		int32 Priority = 0;

		/** Creates a fresh instance of this backend. */
		FBackendFactory Factory;
	};

	/**
	 * Registry of storage backends. Game thread only.
	 *
	 * Backends (SQLite, TEDS) live in their own modules and self-register a factory here from StartupModule,
	 * keyed by a stable id, so the tool creates the active one as an IStore and never depends on a concrete backend.
	 */
	class WIDGETFINDERCORE_API FBackendRegistry
	{
	public:
		/** Singleton accessor. */
		static FBackendRegistry& Get();

		/** Register a backend, replacing any already under this Id. No-op if Id is None or Factory is unset. */
		void RegisterBackend(FBackendDescriptor Backend);

		/** Remove a previously registered backend, from the owning module's ShutdownModule. */
		void UnregisterBackend(FName Id);

		/** True if a backend with this id is registered. */
		bool HasBackend(FName Id) const;

		/** Ids of all registered backends, highest priority first, ties in registration order. */
		TArray<FName> GetBackendIds() const;

		/** Human-readable name for a backend id, or empty text if it isn't registered. */
		FText GetDisplayName(FName Id) const;

		/** Create a fresh instance of the backend with this id, or null if it isn't registered. */
		[[nodiscard]] TUniquePtr<IStore> CreateBackend(FName Id) const;

		/** Fired when a backend is registered or unregistered, so the backend picker can refresh. */
		FSimpleMulticastDelegate::RegistrationType& OnBackendsChanged() { return BackendsChangedEvent; }

	private:
		FBackendRegistry() = default;

		struct FBackendEntry
		{
			FName Id;
			FText DisplayName;
			int32 Priority = 0;
			FBackendFactory Factory;
		};

		/** Kept in registration order; the getters sort by priority on demand, keeping ties deterministic. */
		TArray<FBackendEntry> Backends;

		FSimpleMulticastDelegate BackendsChangedEvent;
	};
}
