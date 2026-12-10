// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "CoreTypes.h"
#include "StructUtils/InstancedStruct.h"
#include "Templates/NonNullPointer.h"
#include "Templates/Tuple.h"
#include "Templates/UnrealTemplate.h"
#include "UAF/AnimNodeCore/UAFMemoryArchive.h"

#include <type_traits>

#define UE_API UAFANIMNODE_API

class UScriptStruct;

namespace UE::UAF
{
	struct FUAFAnimNodeDesc;

	// Names a desc by its address and the struct it was declared as. The address alone is ambiguous: a desc
	// held as the first member of another desc starts at the same address as its owner.
	using FUAFAnimNodeDescKey = TPair<const FUAFAnimNodeDesc*, const UScriptStruct*>;

	/**
	 * The archive an anim node tree is captured into and restored from.
	 *
	 * Carries the descs the nodes are built from, the tree topology and the state every node writes through
	 * NetSerialize, and keeps the table that lets a node refer to its desc by index.
	 */
	class FUAFNetArchive : public FUAFMemoryArchive
	{
	public:
		/** InAnimNodeBytes must outlive the archive. See FUAFMemoryArchive for how it is written or read */
		FUAFNetArchive(TArray<uint8>& InAnimNodeBytes, bool bInIsSaving)
			: FUAFMemoryArchive(InAnimNodeBytes, bInIsSaving)
		{
		}

		UE_NONCOPYABLE(FUAFNetArchive);

		/**
		 * Gives an index to a desc a node was built from, and to every desc nested inside it. Called from
		 * FUAFAnimNode::NetCollectDescriptors, before the first node record is written.
		 */
		template<typename DescType>
		void CollectDescriptor(const DescType& InDesc)
		{
			static_assert(std::is_base_of_v<FUAFAnimNodeDesc, DescType>, "CollectDescriptor takes an anim node desc");

			CollectDescriptor(*DescType::StaticStruct(), InDesc);
		}

		/**
		 * Writes the index of a desc passed to CollectDescriptor, or on load points InDesc at the desc that
		 * index names. An uninitialized InDesc round trips as uninitialized. On load, an index that does not name
		 * a desc of this type leaves InDesc uninitialized and sets the archive's error flag, so the walk refuses
		 * the node.
		 */
		template<typename DescType>
		void SerializeDescriptor(TNonNullPtr<const DescType>& InDesc)
		{
			static_assert(std::is_base_of_v<FUAFAnimNodeDesc, DescType>, "SerializeDescriptor takes an anim node desc");

			// Get() ensures on an uninitialized pointer, which is a valid state to save, so check first. The local
			// also lets a derived desc pointer bind to the base desc pointer reference.
			const FUAFAnimNodeDesc* Desc = InDesc.IsInitialized() ? InDesc.Get() : nullptr;
			SerializeDescriptor(*DescType::StaticStruct(), Desc);

			if (Desc != nullptr)
			{
				InDesc = static_cast<const DescType*>(Desc);
			}
			else
			{
				InDesc.ResetToUninitialized();
			}
		}

		/**
		 * Writes every collected desc that is not nested inside another collected desc, by value, and
		 * reorders the index table to match what LoadDescriptors rebuilds. Call once, after collecting.
		 */
		UE_API void SerializeDescriptors();

		/**
		 * Reads back what SerializeDescriptors wrote and rebuilds the index table against OutDescs, which must
		 * outlive every node pointed at them. Returns false, leaving OutDescs empty, if any cannot be read.
		 */
		UE_API bool LoadDescriptors(TArray<TInstancedStruct<FUAFAnimNodeDesc>>& OutDescs);

	private:
		UE_API void CollectDescriptor(const UScriptStruct& Struct, const FUAFAnimNodeDesc& Desc);
		UE_API void SerializeDescriptor(const UScriptStruct& Struct, const FUAFAnimNodeDesc*& Desc);

		TArray<FUAFAnimNodeDescKey> Descriptors;
	};
}

#undef UE_API
