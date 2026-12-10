// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Misc/Optional.h"
#include "Promises/RigPromise.h"
#include "Rigs/RigHierarchyDefines.h"

class UControlRig;
struct FRigPromiseStore;

#define UE_API CONTROLRIG_API

namespace UE::ControlRig::Promises
{
	/** The elements one promise covers in one constructed hierarchy. */
	struct FRigResolvedPromise
	{
		/** Returns the element at the index, unset past the end. */
		[[nodiscard]] TOptional<FRigElementKey> FindElement(const int32 InIndex) const
		{
			if (!Elements.IsValidIndex(InIndex))
			{
				return {};
			}

			return Elements[InIndex];
		}

		/** The key of the promise this resolves. */
		FRigPromiseKey Key;

		/** True where the store filed the promise as tenable. */
		bool bTenable = true;

		/** The elements the promise covers, in creation order. Empty where the construction produced none. */
		TArray<FRigElementKey> Elements;
	};

	/** Resolves each promise a store holds to the elements it covers in the constructed hierarchy. */
	class FRigPromiseResolution
	{
	public:
		/**
		 * Constructs the resolution for a control rig.
		 *
		 * @param InConstructedRig	The rig whose last construction produced the hierarchy to resolve against.
		 * @param InPromiseStore	The promises to resolve, not necessarily the rig's own promise store.
		 */
		UE_API FRigPromiseResolution(const UControlRig& InConstructedRig, const FRigPromiseStore& InPromiseStore);

		/** Returns the promise that promised the element, or nullptr if no promise promised the element. */
		[[nodiscard]] UE_API const FRigPromiseKey* FindPromise(const FRigElementKey& Element) const;

		/** Returns the promise's resolution, or nullptr where the store held no promise under its key. */
		[[nodiscard]] UE_API const FRigResolvedPromise* FindResolvedPromise(const FRigPromise& InPromise) const;

		/** Returns the promise keys mapped to their resolution */
		const TMap<FRigPromiseKey, FRigResolvedPromise>& GetPromiseKeyToResolutionMap() const { return PromiseKeyToResolutionMap; }

	private:
		/** The promise keys mapped to their resolution */
		TMap<FRigPromiseKey, FRigResolvedPromise> PromiseKeyToResolutionMap;
	};
}

#undef UE_API
