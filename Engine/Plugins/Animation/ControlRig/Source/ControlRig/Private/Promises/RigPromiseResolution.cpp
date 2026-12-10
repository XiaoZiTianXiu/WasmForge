// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Promises/RigPromiseResolution.h"

#include "ControlRig.h"
#include "Misc/AssertionMacros.h"
#include "Promises/RigPromise.h"
#include "Promises/RigPromiseStore.h"
#include "Rigs/RigHierarchy.h"
#include "Rigs/RigHierarchyElements.h"
#include "Rigs/RigSpawnKey.h"

namespace UE::ControlRig::Promises
{
	namespace RigPromiseResolutionDetails
	{
		/**
		 * Maps each spawn key and element type to its related elements in the constructed hierarchy.
		 *
		 * Mind a promise covers exactly one element type but the import skeleton node creates elements of various types.
		 */
		[[nodiscard]] static TMap<TPair<FRigSpawnKey, uint8>, TArray<FRigElementKey>> CreateSpawnKeyToElementKeysMap(
			const URigHierarchy& InConstructedHierarchy)
		{
			TMap<TPair<FRigSpawnKey, uint8>, TArray<FRigElementKey>> SpawnedElements;

			for (const FRigBaseElement* const Element : InConstructedHierarchy.GetElements())
			{
				if (!Element || !IsPromisableElementType(Element->GetType()))
				{
					continue;
				}

				const FRigSpawnKey* const SpawnKey = InConstructedHierarchy.FindSpawnKey(Element);
				if (!SpawnKey)
				{
					continue;
				}

				const TPair<FRigSpawnKey, uint8> SpawnKeyAndType(*SpawnKey, static_cast<uint8>(Element->GetType()));

				SpawnedElements.FindOrAdd(SpawnKeyAndType).Add(Element->GetKey());
			}

			return SpawnedElements;
		}

		/** Maps each static element to a promise ID. */
		[[nodiscard]] static TMap<FGuid, FRigElementKey> MapStaticElementsByPromiseID(
			const URigHierarchy& InConstructedHierarchy)
		{
			TMap<FGuid, FRigElementKey> StaticElementsByPromiseID;

			for (const FRigBaseElement* const Element : InConstructedHierarchy.GetElements())
			{
				if (!Element || !IsPromisableElementType(Element->GetType()))
				{
					continue;
				}

				const FRigElementKey ElementKey = Element->GetKey();
				const FGuid StaticElementPromiseID = FindStaticElementPromiseID(InConstructedHierarchy, ElementKey);

				if (StaticElementPromiseID.IsValid())
				{
					StaticElementsByPromiseID.Add(StaticElementPromiseID, ElementKey);
				}
			}

			return StaticElementsByPromiseID;
		}
	}

	FRigPromiseResolution::FRigPromiseResolution(
		const UControlRig& InConstructedRig,
		const FRigPromiseStore& InPromiseStore)
	{
		using namespace UE::ControlRig::Promises::RigPromiseResolutionDetails;

		const URigHierarchy* const ConstructedHierarchy = InConstructedRig.GetHierarchy();
		if (!ConstructedHierarchy)
		{
			return;
		}

		const TMap<TPair<FRigSpawnKey, uint8>, TArray<FRigElementKey>> SpawnedElements =
			CreateSpawnKeyToElementKeysMap(*ConstructedHierarchy);

		const TMap<FGuid, FRigElementKey> StaticElementsByPromiseID =
			MapStaticElementsByPromiseID(*ConstructedHierarchy);

		// A construction drops the prefix's trailing suffix character before it stamps the name.
		const FString& ModulePrefix = InConstructedRig.GetRigModulePrefix();
		const FName RunningModuleName = ModulePrefix.IsEmpty() ? NAME_None : FName(*ModulePrefix.LeftChop(1));

		const int32 NumPromises = InPromiseStore.GetTenablePromises().Num() + InPromiseStore.GetUntenablePromises().Num();
		PromiseKeyToResolutionMap.Reserve(NumPromises);

		const auto ResolvePromise =
			[&SpawnedElements, &StaticElementsByPromiseID, &RunningModuleName, this](
				const FRigPromise& InPromise,
				const bool bInTenable)
			{
				const FRigPromiseKey& PromiseKey = InPromise.Key;

				// A second promise under one key would replace what the first resolved to, so keep the first.
				const bool bKeyAlreadyResolved = PromiseKeyToResolutionMap.Contains(PromiseKey);
				if (!ensureMsgf(!bKeyAlreadyResolved,
					TEXT("Two promises of module '%s' carry the ID %s, so only the first one resolves."),
					*PromiseKey.ModuleName.ToString(),
					*PromiseKey.ID.ToString()))
				{
					return;
				}

				FRigResolvedPromise& Resolved = PromiseKeyToResolutionMap.Add(PromiseKey);
				Resolved.Key = PromiseKey;
				Resolved.bTenable = bInTenable;

				// Static promises have no spawn site. They hold the promise ID in their meta data.
				// Mind a rig module promises no static elements, so a promise ID is sufficient to address static elements.
				if (InPromise.SpawnSites.IsEmpty())
				{
					if (const FRigElementKey* const StaticElementKey = StaticElementsByPromiseID.Find(PromiseKey.ID))
					{
						Resolved.Elements.Add(*StaticElementKey);
					}

					return;
				}

				const FName SpawnModuleName = PromiseKey.ModuleName.IsNone() ?
					RunningModuleName :
					PromiseKey.ModuleName;

				// Only the arm that ran reaches anything, so every site is walked and appended.
				for (const FRigPromiseSpawnSite& SpawnSite : InPromise.SpawnSites)
				{
					const FRigSpawnKey SpawnKey{ SpawnModuleName, SpawnSite.GetCallPath() };
					const TPair<FRigSpawnKey, uint8> SpawnKeyAndType(
						SpawnKey,
						static_cast<uint8>(InPromise.ElementType));

					if (const TArray<FRigElementKey>* const SpawnedKeys = SpawnedElements.Find(SpawnKeyAndType))
					{
						Resolved.Elements.Append(*SpawnedKeys);
					}
				}
			};

		for (const FRigPromise& TenablePromise : InPromiseStore.GetTenablePromises())
		{
			constexpr bool bTenable = true;
			ResolvePromise(TenablePromise, bTenable);
		}

		for (const FRigPromise& UntenablePromise : InPromiseStore.GetUntenablePromises())
		{
			constexpr bool bTenable = false;
			ResolvePromise(UntenablePromise, bTenable);
		}
	}

	const FRigPromiseKey* FRigPromiseResolution::FindPromise(const FRigElementKey& Element) const
	{
		const TTuple<FRigPromiseKey, FRigResolvedPromise>* ResultPtr = Algo::FindByPredicate(PromiseKeyToResolutionMap,
			[&Element](const TTuple<FRigPromiseKey, FRigResolvedPromise>& PromiseKeyToResolutionPair)
			{
				return PromiseKeyToResolutionPair.Value.Elements.Contains(Element);
			});

		return ResultPtr ? &ResultPtr->Key : nullptr;
	}

	const FRigResolvedPromise* FRigPromiseResolution::FindResolvedPromise(const FRigPromise& InPromise) const
	{
		return PromiseKeyToResolutionMap.Find(InPromise.Key);
	}
}
