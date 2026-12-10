// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Promises/RigPromise.h"

#define UE_API CONTROLRIGEDITOR_API

struct FRigVMByteCode;

namespace UE::ControlRigEditor::Promises
{
	/**
	 * The result of one byte-code promise derivation.
	 * Mostly a place holder to return a more detailed report in the future (e.g. which count shapes went unrecognised)
	 */
	struct FRigPromiseByteCodeDerivationResult
	{
		/**
		 * One promise per element a construction can spawn, with alternatives already merged.
		 *
		 * A merged promise carries no identity yet: it names the branch it merged over, and the caller
		 * keys it once it has consulted the store.
		 */
		TArray<FRigPromise> Promises;

		/**
		 * One entry per node which removes an element, in the order the walk reached them.
		 *
		 * A removal can take away the element a spawn on the same path promised, and no promise covers that.
		 * The byte code holds no value for whether the node executes or which element it takes. A report to
		 * the user resolves the case.
		 */
		TArray<FSoftObjectPath> RemoveNodes;

		/**
		 * One entry per node which imports a skeleton, in the order the walk reached them.
		 *
		 * One import adds every source bone, so a second adds the same bones again under corrected names.
		 * The byte code holds no value for whether the node executes or which bones it produces. A report to
		 * the user resolves the case.
		 */
		TArray<FSoftObjectPath> ImportNodes;
	};

	/**
	 * Derives a promise for every element a construction event can spawn.
	 *
	 * The byte code holds every site a construction event can reach, so a site inside a branch no run
	 * took is derived like any other. Reads no hierarchy, so nothing here depends on a rig having constructed.
	 */
	class FRigPromiseByteCodeDerivation
	{
	public:
		UE_NONCOPYABLE(FRigPromiseByteCodeDerivation)

		UE_API explicit FRigPromiseByteCodeDerivation(const FRigVMByteCode& InByteCode UE_LIFETIMEBOUND);

		[[nodiscard]] UE_API FRigPromiseByteCodeDerivationResult Compute() const;

	private:
		/** The first instruction of each construction event. An element the editor imports for a rig carries one of these. */
		[[nodiscard]] TArray<int32> CollectConstructionEntryInstructions() const;

		const FRigVMByteCode& ByteCode;
	};
}

#undef UE_API
