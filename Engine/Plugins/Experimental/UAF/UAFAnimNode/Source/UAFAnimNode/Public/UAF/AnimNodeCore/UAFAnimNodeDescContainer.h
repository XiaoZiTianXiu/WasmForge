// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Serialization/Archive.h"
#include "StructUtils/InstancedStruct.h"
#include "Templates/Function.h"
#include "Templates/TypeHash.h"
#include "UObject/Class.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeTypeId.h"
#include "UAF/AnimNodeCore/UAFNetArchive.h"

#include <type_traits>

#define UE_API UAFANIMNODE_API

struct FAnimNextEvaluationTask;

namespace UE::UAF
{
	namespace Private
	{
		// Holds the desc of a TUAFAnimNodeDescContainer. The container lists it as a base before the wrapped node type, so
		// the desc is built before the wrapped node and destroyed after it, and the wrapped node can read its desc from
		// its constructor through to its destructor. A member of the container would die before the wrapped node.
		template <class DescType>
		struct TUAFAnimNodeDescStorage
		{
			TUAFAnimNodeDescStorage() = default;

			explicit TUAFAnimNodeDescStorage(const DescType& InDesc)
				: ContainedDesc(InDesc)
			{
			}

			DescType ContainedDesc;
		};
	}

	// A templated Node subclass which is used to wrap an AnimNode instance together with it's Desc data
	// for cases when nodes are dynamically constructed from code and it's inconvenient to manage the Desc lifetime.
	// The desc lives for the whole life of the wrapped node, including its destructor.
	// requires BaseNodeType to:
	//  - type def DescType as the type of Desc it is initialized with, default constructible
	//  - have a constructor which takes a Context and a const BaseNodeType::DescType& as input
	// and, when it declares UAF_DECLARE_ANIMNODE to take part in snapshots, to:
	//  - have an EForceInit constructor
	//  - have SetDesc(const BaseNodeType::DescType&), which points a clone at the desc copy read back here.
	//    Required even when empty, so adding a desc pointer to a node cannot silently leave a clone of it
	//    reading nothing.
	template <class BaseNodeType>
	class TUAFAnimNodeDescContainer : private Private::TUAFAnimNodeDescStorage<typename BaseNodeType::DescType>, public BaseNodeType
	{
		using FDescStorage = Private::TUAFAnimNodeDescStorage<typename BaseNodeType::DescType>;

		static_assert(std::is_base_of_v<FUAFAnimNode, BaseNodeType>,
			"TUAFAnimNodeDescContainer can only wrap an FUAFAnimNode derived type.");

	public:
		// Whether the wrapped type opted into snapshots with UAF_DECLARE_ANIMNODE. If not, the container
		// writes no desc and names no type, so cloning refuses it.
		static constexpr bool bWrappedTypeIsSerializable = requires { BaseNodeType::AnimNodeTypeId; };

		// What UAF_DECLARE_ANIMNODE gives a concrete node, written out because that macro hashes a literal
		// and every instantiation would share one id. Distinct from the wrapped type's id, because a
		// container owns the desc its wrapped node reads and so restores differently.
		static constexpr FUAFAnimNodeTypeId AnimNodeTypeId = []()
		{
			if constexpr (bWrappedTypeIsSerializable)
			{
				return FUAFAnimNodeTypeId(
					HashCombineFast(BaseNodeType::AnimNodeTypeId.GetUID(), FUAFAnimNodeTypeId::MakeFromString(TEXT("TUAFAnimNodeDescContainer")).GetUID()),
					TEXT("TUAFAnimNodeDescContainer"));
			}
			else
			{
				return FUAFAnimNodeTypeId();
			}
		}();

		virtual FUAFAnimNodeTypeId GetTypeId() const override { return AnimNodeTypeId; }

		UE_NONCOPYABLE(TUAFAnimNodeDescContainer);

		// The desc starts default constructed, NetSerialize reads the captured one over it
		explicit TUAFAnimNodeDescContainer(EForceInit)
			: FDescStorage()
			, BaseNodeType(ForceInit)
		{
		}

		// Forward the additional arguments to the wrapped node. A modifier receives its child through these arguments.
		template<typename... ArgTypes>
		TUAFAnimNodeDescContainer(FUAFAnimGraphUpdateContext& Context, const BaseNodeType::DescType& InDesc, ArgTypes&&... Args)
			: FDescStorage(InDesc)
			, BaseNodeType(Context, FDescStorage::ContainedDesc, Forward<ArgTypes>(Args)...)
		{
			this->template InitializeAs<TUAFAnimNodeDescContainer>(Context);
		}

		// This node owns the desc it reads, so it writes the desc by value. UAF_IMPLEMENT_ANIMNODE_CLONE goes
		// per instantiation, next to the wrapped type's own registration (see UAFSequencePlayerNode.cpp).
		virtual void NetSerialize(FUAFNetArchive& NetAr) override
		{
			BaseNodeType::NetSerialize(NetAr);

			if constexpr (bWrappedTypeIsSerializable)
			{
				// The id above fixes the desc type, so it needs no type token of its own
				BaseNodeType::DescType::StaticStruct()->SerializeItem(NetAr, &this->FDescStorage::ContainedDesc, nullptr);
			}
		}

		virtual void PostNetSerialize(FUAFAnimGraphUpdateContext& Context) override
		{
			if constexpr (bWrappedTypeIsSerializable)
			{
				// Before the wrapped type's PostNetSerialize, so its wiring can read the desc the way the
				// constructor did, and overriding any desc pointer it read out of the archive itself
				this->SetDesc(FDescStorage::ContainedDesc);

				BaseNodeType::PostNetSerialize(Context);

				// Registers AddReferencedObjects below, which keeps the desc read back reachable by GC
				this->template InitializeAs<TUAFAnimNodeDescContainer>(Context);
			}
			else
			{
				BaseNodeType::PostNetSerialize(Context);
			}
		}

		// garbage collection traversal, track any references in Desc
		static void AddReferencedObjects(FUAFAnimNode* This, FReferenceCollector& Collector)
		{
			TUAFAnimNodeDescContainer* That = static_cast<TUAFAnimNodeDescContainer*>(This);
			Collector.AddPropertyReferencesWithStructARO(BaseNodeType::DescType::StaticStruct(), &That->FDescStorage::ContainedDesc);
			BaseNodeType::AddReferencedObjects(This, Collector);
		}
	};
	
	// Make an Anim Node which will keep a copy of it's Desc inline, so the caller doesn't need to manage the Desc lifetime.
	// Forward the additional arguments to the node constructor. A modifier receives its child through these arguments.
	template<class AnimNodeType, typename... ArgTypes>
	inline FUAFAnimNodePtr MakeAnimNodeWithDesc(FUAFAnimGraphUpdateContext& Context, const typename AnimNodeType::DescType& Desc, ArgTypes&&... Args)
	{
		return MakeAnimNode< TUAFAnimNodeDescContainer<AnimNodeType> >(Context, Desc, Forward<ArgTypes>(Args)...);
	}

	// A modifier that owns a desc, and the node made from that desc as its child. For a caller that receives a desc
	// that it cannot keep and whose type it does not know, such as a notify injection site. The template above needs
	// the node type at compile time.
	//
	// The container does nothing else. It has no AnimOp, and it forwards no call to its child. A caller that makes a
	// container knows that the node is wrapped, and uses GetChild to reach it.
	class FUAFAnimNodeDescContainer final : public FUAFModifierAnimNode
	{
	public:
		/** Makes the child with the CreateInstance of InDesc, which must hold a FUAFAnimNodeDesc. */
		UE_API FUAFAnimNodeDescContainer(FUAFAnimGraphUpdateContext& Context, FInstancedStruct&& InDesc);

		/**
		 * Makes the child with MakeNodeCallback, which receives Context and the desc that the container already owns.
		 * This is for a desc that needs more than a context to make its node.
		 * An example is a FUAFNotifyInjectedModifierDesc, which receives the chain below it.
		 * When MakeNodeCallback returns null, the child is the null pose node.
		 */
		UE_API FUAFAnimNodeDescContainer(FUAFAnimGraphUpdateContext& Context, FInstancedStruct&& InDesc,
			TFunctionRef<FUAFAnimNodePtr(FUAFAnimGraphUpdateContext&, const FInstancedStruct&)> MakeNodeCallback);

		// Keeps the objects that the desc references alive
		UE_API static void AddReferencedObjects(FUAFAnimNode* This, FReferenceCollector& Collector);

#if UAF_TRACE_ENABLED
		UE_API virtual FString GetDebugName() const override;
#endif

	private:
		// The node made from the desc can keep a reference into it. Our base releases that node in BeginDestroy, so
		// the update context destroys it before us
		FInstancedStruct Desc;
	};
}

#undef UE_API
