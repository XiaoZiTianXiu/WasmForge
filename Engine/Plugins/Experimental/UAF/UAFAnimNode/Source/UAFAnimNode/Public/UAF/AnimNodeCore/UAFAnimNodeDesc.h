// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescInterfaceId.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"

#if WITH_EDITORONLY_DATA
#include "StructUtils/InstancedStruct.h"
#endif

#include "UAFAnimNodeDesc.generated.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	struct FUAFAnimNodeDesc;
	struct IUAFAnimNodeDescValidationSink;

	/**
	 * Descriptors that an interface query has yet to look at.
	 *
	 * A descriptor that wraps another adds what it wraps here rather than answering for it. FindInterface
	 * pops the stack until it finds the interface or runs out of descriptors.
	 *
	 * This uses a heap fallback where FUAFAnimNodeVisitorStack uses TMemStackAllocator, because descriptor queries
	 * run in editor and UI code outside of any FMemMark scope.
	 */
	using FUAFAnimNodeDescVisitorStack = TArray<FUAFAnimNodeDesc*, TInlineAllocator<8>>;

	/**
	 * FUAFAnimNodeDesc
	 *
	 * Base struct for anim node shared data description.
	 * Node data must live at least as long as node instances that use it.
	 */
	USTRUCT(meta=(ShowTooltip=true, Hidden, PythonType))
	struct FUAFAnimNodeDesc
	{
		GENERATED_BODY()

		virtual ~FUAFAnimNodeDesc() = default;

		// Makes a new node instance from this node data.
		//
		// This function must always give a valid node. It must never return null, even when the data is
		// incomplete or incorrect. Instead, return MakeAnimNode<FUAFNullPoseNode>(Context), and write a log
		// message or fail an ensure if the condition is an error.
		//
		// The node can keep a reference to this desc, so the caller must keep the desc alive while the node lives.
		// A caller that cannot keep it can give it to MakeAnimNodeWithDesc, which keeps it with the node.
		[[nodiscard]] UE_API virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context) const;

		// Returns a pointer to the specified interface from this descriptor or from a descriptor it wraps,
		// or nullptr when none of them implements it
		template<typename InterfaceType> [[nodiscard]] InterfaceType* FindInterface();
		template<typename InterfaceType> [[nodiscard]] const InterfaceType* FindInterface() const;

		/**
		 * Returns a pointer to the specified interface when this descriptor implements it, or nullptr.
		 *
		 * Add the descriptors this one wraps to VisitorStack instead of answering on their behalf. A
		 * descriptor that answers for what it wraps makes Cast report an interface it does not implement,
		 * and a caller that writes back through that answer replaces the wrong descriptor.
		 *
		 * The stack is last in, first out. A descriptor that wraps several descriptors adds them in reverse
		 * order, so that they are queried in the order they are declared.
		 *
		 * Use an interface when a wrapper must forward the query to what it wraps. Use a virtual function on
		 * this struct when only the descriptor itself can answer, as Upgrade and Validate do.
		 */
		[[nodiscard]] virtual void* GetInterface(FUAFAnimNodeDescInterfaceId Id, FUAFAnimNodeDescVisitorStack& VisitorStack);

#if WITH_EDITORONLY_DATA
		/**
		 * The descriptor that replaces this one when old content loads, or an invalid struct to keep this one.
		 *
		 * A descriptor cannot change its own type, because the type lives in the TInstancedStruct that holds
		 * it. So the descriptor names its replacement, and whoever owns that TInstancedStruct performs the
		 * swap. UUAFAnimTreeEdGraphNode does that for an authored node, and the walks in UAFAnimNodeDescUpgrade.h
		 * do it for a stored tree. A cook loads through the editor, so cooked data is already upgraded, and the
		 * runtime never calls this.
		 *
		 * ConnectedInputNames lists pose inputs that the owner still holds and this descriptor no longer
		 * declares. A graph node reads them from links on pins it kept across the type change, because
		 * AllocateDefaultPins only runs on a reconstruct. A stored tree passes none: its children live in
		 * the descriptor, where an implementation reads them for itself. They are already upgraded by then,
		 * because the walk asks children before their parent.
		 *
		 * Can be called more than once for the same saved descriptor. A FUAFAnimNodeDescEx saves its baked node
		 * as well as its authored halves, each copy converts itself when it loads, and only the result from the
		 * authored halves is kept. So return the same result each time, and have no side effects such as a log
		 * line or an ensure. The one exception is state that the replacement owns and releases when it is
		 * destroyed, such as a pending deferred refresh that a descriptor carries over to its replacement. A
		 * replacement is not asked again, so an implementation cannot rely on a chain of upgrades.
		 * Return an invalid struct when this descriptor holds nothing to convert, so that a resaved asset loads
		 * without a change.
		 *
		 * A stored tree calls this during load, from the serialization of the struct that holds it: from
		 * PostSerialize, or from ImportTextItem for text. In the editor that can be on the async loading
		 * thread, and the objects this descriptor references may not have finished loading or run PostLoad.
		 * So decide from this descriptor's own members only. Do not read a referenced asset, for example to
		 * find out what kind of rig it holds, and do not touch state that the game thread owns.
		 */
		[[nodiscard]] virtual TInstancedStruct<FUAFAnimNodeDesc> Upgrade(TConstArrayView<FName> ConnectedInputNames) const;

		/**
		 * Reports everything wrong with this descriptor's own settings. Called once per compile for each enabled
		 * node that the compile reaches from the output.
		 *
		 * Override this when a descriptor can hold a combination that only it can judge, such as a Control
		 * Rig node holding a rig of the wrong kind. Pin connections, cycles and node types are the graph's
		 * own business, and it checks those without asking the descriptor.
		 *
		 * A descriptor that reads an asset here must cope with an unloaded one, because a compile does not
		 * load anything on its behalf.
		 */
		virtual void Validate(IUAFAnimNodeDescValidationSink& Sink) const
		{
		}

		/**
		 * Called after an editor action gave this descriptor a new asset and kept its other settings.
		 *
		 * The editor factory builds this descriptor as a copy of the one it replaces, and takes from the new asset
		 * only the values that differ from their defaults. So a value that the previous asset derived can survive
		 * where the new asset derives the default, for example an empty list. Override this to rebuild the data
		 * that this descriptor derives from its asset.
		 */
		virtual void PostAssetReplaced()
		{
		}

		/**
		 * The name of the anim tree graph node holding this descriptor, which the node keeps in step with its own, so a
		 * compiled tree says which node each descriptor came from. Building nodes from a descriptor names each node
		 * after it, made unique when taken. Python reads and writes it as node_name; the details panel does not show it.
		 */
		UPROPERTY(meta = (PythonReadWrite))
		FName NodeName;
#endif

	private:
		// Internal implementation of FindInterface call
		[[nodiscard]] UE_API void* FindInterfaceImpl(FUAFAnimNodeDescInterfaceId Id);
	};

	// Casts a descriptor to the specified interface type, returns null if the descriptor doesn't implement it
	// This asks the descriptor alone. Use FindInterface to reach a descriptor it wraps as well
	template<class InterfaceType> [[nodiscard]] InterfaceType* Cast(FUAFAnimNodeDesc* Desc);
	template<class InterfaceType> [[nodiscard]] const InterfaceType* Cast(const FUAFAnimNodeDesc* Desc);

	// Casts a descriptor to the specified interface type, asserts if the descriptor doesn't implement it
	// Like Cast, this asks the descriptor alone
	template<class InterfaceType> [[nodiscard]] InterfaceType* CastChecked(FUAFAnimNodeDesc* Desc);
	template<class InterfaceType> [[nodiscard]] const InterfaceType* CastChecked(const FUAFAnimNodeDesc* Desc);

	//////////////////////////////////////////////////////////////////////////
	// Inline implementation

	template <typename InterfaceType>
	inline InterfaceType* FUAFAnimNodeDesc::FindInterface()
	{
		return static_cast<InterfaceType*>(FindInterfaceImpl(InterfaceType::InterfaceId));
	}

	template <typename InterfaceType>
	inline const InterfaceType* FUAFAnimNodeDesc::FindInterface() const
	{
		return const_cast<FUAFAnimNodeDesc*>(this)->FindInterface<InterfaceType>();
	}

	inline void* FUAFAnimNodeDesc::GetInterface(FUAFAnimNodeDescInterfaceId Id, FUAFAnimNodeDescVisitorStack& VisitorStack)
	{
		return nullptr;
	}

#if WITH_EDITORONLY_DATA
	// Defined outside the class, where TInstancedStruct<FUAFAnimNodeDesc> is a complete type
	inline TInstancedStruct<FUAFAnimNodeDesc> FUAFAnimNodeDesc::Upgrade(TConstArrayView<FName> ConnectedInputNames) const
	{
		return TInstancedStruct<FUAFAnimNodeDesc>();
	}
#endif

	template<class InterfaceType>
	inline InterfaceType* Cast(FUAFAnimNodeDesc* Desc)
	{
		if (Desc == nullptr)
		{
			return nullptr;
		}

		// The descriptors this one wraps are discarded: a cast reports what Desc implements itself
		FUAFAnimNodeDescVisitorStack VisitorStack;
		void* Result = Desc->GetInterface(InterfaceType::InterfaceId, VisitorStack);

		return Result != nullptr ? static_cast<InterfaceType*>(Result) : nullptr;
	}

	template<class InterfaceType>
	inline const InterfaceType* Cast(const FUAFAnimNodeDesc* Desc)
	{
		return Cast<InterfaceType>(const_cast<FUAFAnimNodeDesc*>(Desc));
	}

	template<class InterfaceType>
	inline InterfaceType* CastChecked(FUAFAnimNodeDesc* Desc)
	{
		if (Desc == nullptr)
		{
			return nullptr;
		}

		FUAFAnimNodeDescVisitorStack VisitorStack;
		void* Result = Desc->GetInterface(InterfaceType::InterfaceId, VisitorStack);
		checkf(Result != nullptr, TEXT("Attempted to cast an anim node descriptor to an interface it does not implement."));

		return Result != nullptr ? static_cast<InterfaceType*>(Result) : nullptr;
	}

	template<class InterfaceType>
	inline const InterfaceType* CastChecked(const FUAFAnimNodeDesc* Desc)
	{
		return CastChecked<InterfaceType>(const_cast<FUAFAnimNodeDesc*>(Desc));
	}
}

#undef UE_API
