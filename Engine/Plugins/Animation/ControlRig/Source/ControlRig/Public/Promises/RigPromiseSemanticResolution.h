// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Rigs/RigHierarchyDefines.h"

struct FRigPromiseStore;

#define UE_API CONTROLRIG_API

namespace UE::ControlRig::Promises
{
	class FRigPromiseResolution;

	/** 
	 * Resolves a promise semantically by the promise label only. 
	 * E.g. "spine<2>" resolves the third element of a promise labeled "spine".
	 */
	class FRigPromiseSemanticResolution
	{
	public:
		UE_NONCOPYABLE(FRigPromiseSemanticResolution)

		UE_API FRigPromiseSemanticResolution(
			const FRigPromiseStore& InPromiseStore UE_LIFETIMEBOUND,
			const FRigPromiseResolution& InResolution UE_LIFETIMEBOUND);

		/** The constructor holds both by reference, so a temporary dangles before Resolve runs. */
		FRigPromiseSemanticResolution(FRigPromiseStore&&, const FRigPromiseResolution&) = delete;
		FRigPromiseSemanticResolution(const FRigPromiseStore&, FRigPromiseResolution&&) = delete;

		/**
		 * Returns the elements the address selects, empty where it selects none.
		 *
		 * Examples:
		 * - 'my_label' returns the promised elements if exactly one element is promised
		 * - 'my_label<>' returns all promised elements
		 * - 'my_label<0>' returns the first element
		 * - 'my_label<-1>' returns the last element
		 * - 'my_label<-2>' returns the second last element
		 * 
		 * A promise in a modular rig needs to be addressed by the module name + label, so that two instances 
		 * of one module can be clearly addressed. Example: "arm_l/bone_ctrl<>", "arm_r/bone_ctrl<>".
		 */
		[[nodiscard]] UE_API TArray<FRigElementKey> Resolve(const FString& InAddress) const;

		/**
		 * Returns the element label of the promise that promised the label, for example "spine<1>",
		 * or an unset optional if the element couldn't be found.
		 *
		 * When a new element is added, its promised element label will only be available once the rig was compiled.
		 */
		UE_API TOptional<FString> FindPromisedElementLabel(
			const FRigElementKey& Element,
			const bool bConsiderUntenablePromises) const;

	private:
		/** The store being resolved */
		const FRigPromiseStore& PromiseStore;

		/** The actual resolution */
		const FRigPromiseResolution& Resolution;
	};
}

#undef UE_API
