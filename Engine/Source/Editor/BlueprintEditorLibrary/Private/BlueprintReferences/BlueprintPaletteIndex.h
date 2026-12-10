// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "CoreGlobals.h"
#include "HAL/Platform.h"
#include "Math/Vector2D.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"

class FBlueprintActionFilter;
class ITransaction;
class UBlueprint;
class UBlueprintNodeSpawner;
class UClass;
class UEdGraph;
class UEdGraphNode;
class UEdGraphPin;
class UFunction;
class UK2Node;
class UObject;

namespace UE::BlueprintReferences
{
	// Unbinds every engine delegate subscription this module holds; called when the module shuts down.
	void ReleasePaletteSubscriptions();

	// Drops the cached palette of every graph in Blueprint. Call after an edit that changes which members exist.
	void InvalidatePalette(UBlueprint& Blueprint);

	// The "|Token" spelling of a node class the action registry backs with a plain spawner; null for any other class.
	const FString* NodeTokenForClass(const UClass& NodeClass);

	// Spawns the node class a "|Token" names. Null when the token is unknown or the class refuses the graph; bOutRefusedGraph says which.
	UEdGraphNode* CreateFromToken(UEdGraph& Graph, UBlueprint& Blueprint, const FString& Token, FVector2D Location, bool& bOutRefusedGraph);

	namespace Private
	{
		// The one owner every engine delegate binding in this module uses, so a single removal releases them all.
		struct FSubscriptionOwner : TSharedFromThis<FSubscriptionOwner>
		{
		};

		const TSharedRef<FSubscriptionOwner>& SubscriptionOwner();

		/**
		 * Keeps the shared node template cache out of the caller's transaction for the life of the scope. On first use the cache
		 * builds prototype Blueprints and template nodes. Recorded in a transaction, an undo destroys them while the cache still
		 * holds them, and the editor's undo handler then compiles the destroyed prototypes. Hold one around every template
		 * request, filter test and UI spec query; never around a spawn into a user graph, which must stay undoable.
		 */
		class FTemplateCacheScope
		{
		public:
			FTemplateCacheScope()
				: NoTransaction(GUndo, nullptr)
			{
			}

		private:
			TGuardValue<ITransaction*> NoTransaction;
		};

		// A Blueprint created this session may have no action database entry until the next tick; commandlets never tick.
		void EnsureOwnActionsRegistered(UBlueprint* Blueprint);

		/**
		 * Visits every live registry action with the filter for Graph. Own-action registration mutates the
		 * registry, so it happens before iteration. A true return from Visit stops the walk. ContextPins, when given, restrict
		 * the filter to actions that can connect to them.
		 */
		void ForEachRegistryAction(UEdGraph& Graph, UBlueprint& Blueprint, TConstArrayView<UEdGraphPin*> ContextPins,
			TFunctionRef<bool(FBlueprintActionFilter& Filter, UObject* ActionObject, UBlueprintNodeSpawner* NodeSpawner)> Visit);

		inline void ForEachRegistryAction(UEdGraph& Graph, UBlueprint& Blueprint,
			TFunctionRef<bool(FBlueprintActionFilter& Filter, UObject* ActionObject, UBlueprintNodeSpawner* NodeSpawner)> Visit)
		{
			ForEachRegistryAction(Graph, Blueprint, TConstArrayView<UEdGraphPin*>(), Visit);
		}

		// The non-call spawners bound to a factory function, so an async node's identity can be checked against them.
		UBlueprintNodeSpawner* FindFactorySpawner(const UFunction* Function, const UClass* NodeClass);
		int32 FactorySpawnerCount(const UFunction* Function);

		/**
		 * Whether a registry action of NodeClass spawns the handler event Name that borrows Signature: the same name, signature name and
		 * authoritative owner FindSignatureEventSpawner asks of the action's template node. Read-only: it never registers actions, queues
		 * removals or touches a package (template nodes live in the transient template cache), and it leaves out the graph filter, since the node
		 * being read already sits in its graph; creation refuses a registration the graph filters, so a read and a creation agree. A null
		 * NodeClass asks about any registered handler class other than the plain event, which is how a plain handler event learns that creation
		 * would make another class. A registration whose template cannot be built yet is unknown, and an unknown answer is not cached. The
		 * answer is cached until the database or the loaded modules change.
		 */
		bool HasHandlerSpawner(const UClass* NodeClass, const UFunction& Signature, FName Name);

		// The custom-named event registration whose template carries Function's signature under EventName.
		// OutFiltered is set when a registration matches but this graph's filter rejects it, so the caller can refuse instead of making another class.
		// Like the registry walk, it finds nothing for a Blueprint without a generated class; the caller refuses that before asking.
		UBlueprintNodeSpawner* FindSignatureEventSpawner(UEdGraph& Graph, UBlueprint& Blueprint, const UFunction* Function, const FString& EventName, bool& OutFiltered);

		// Resets this unit's caches; used when the subscriptions are released.
		void ResetPaletteCaches();

		// Subscribes the shared cache invalidation (registry entry changes, module changes) if it is not yet; the caches of other units rely on it.
		void EnsureInvalidationSubscribed();

		// How many palette queries a graph cache has answered; for tests.
		int32 PaletteCacheHitCount();
	}
}
