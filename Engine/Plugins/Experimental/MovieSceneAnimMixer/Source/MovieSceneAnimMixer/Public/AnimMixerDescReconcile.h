// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimMixerComponentTypes.h"
#include "CoreTypes.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"

#include <type_traits>

struct FMovieSceneAnimMixerContainerSlot;

namespace UE::MovieScene
{
struct FAnimMixerValueStore;
}

namespace UE::MovieScene::DescReconcile
{

using FDescStruct = TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>;
using FChildSlots = TArray<FDescStruct*, TInlineAllocator<2>>;

using FCopyValuesFn = void (*)(const UScriptStruct*, UE::UAF::FUAFAnimNodeDesc&, const UE::UAF::FUAFAnimNodeDesc&);
using FGetChildSlotsFn = void (*)(UE::UAF::FUAFAnimNodeDesc&, FChildSlots&);
using FShapeMatchesFn = bool (*)(const UE::UAF::FUAFAnimNodeDesc&, const UE::UAF::FUAFAnimNodeDesc&);

/**
 * Returns where the value store of one contribution is kept, or null to leave its values unbound.
 *
 * Slot is the container slot the contribution fills, or null for the values of the tree itself, which sit
 * above every contribution.
 */
using FFindValueStoreFn = TFunctionRef<TSharedPtr<FAnimMixerValueStore>*(const FMovieSceneAnimMixerContainerSlot* Slot)>;

/**
 * Collects the nested description slots of a description.
 *
 * A type that declares GetMixerChildSlots reports its own. Otherwise the shared bases decide: a
 * combiner carries a base and a layer, a container carries a slot per contribution, a modifier
 * carries a single input, and anything else is a leaf.
 */
MOVIESCENEANIMMIXER_API void GetChildSlots(
	const UScriptStruct* Type,
	UE::UAF::FUAFAnimNodeDesc& Desc,
	FChildSlots& OutSlots);

/**
 * Passing no slot accessor leaves the shared bases to decide, which covers a leaf as well. Passing
 * no shape function makes the type's shape its child slots alone.
 */
MOVIESCENEANIMMIXER_API void RegisterDescType(
	const UScriptStruct* Type,
	FCopyValuesFn CopyFn,
	FGetChildSlotsFn SlotsFn = nullptr,
	FShapeMatchesFn ShapeFn = nullptr);

/**
 * Points every per-frame value in a tree at its contribution's value store, and wraps each contribution
 * that has one in a node putting the store in scope. Values are the bindable fields found by reflection,
 * named by property path with a suffix for repeats; a store is kept while its values keep the same shape.
 */
MOVIESCENEANIMMIXER_API void BindMixerTreeValues(FDescStruct& Tree, FFindValueStoreFn FindValueStore);

MOVIESCENEANIMMIXER_API void UnregisterDescType(const UScriptStruct* Type);

/**
 * Overwrites one description with another of the same type, leaving its nested descriptions where
 * they are.
 *
 * The whole description is assigned so that a field added later is carried over without this having
 * to name it. The child slots are moved aside first and moved back afterwards, and because moving a
 * TInstancedStruct transfers its memory rather than relocating it, the nested descriptions keep the
 * addresses their nodes are holding.
 */
template<typename DescType>
void CopyDescValues(const UScriptStruct* Type, UE::UAF::FUAFAnimNodeDesc& OldDesc, const UE::UAF::FUAFAnimNodeDesc& NewDesc)
{
	FChildSlots Slots;
	GetChildSlots(Type, OldDesc, Slots);

	TArray<FDescStruct, TInlineAllocator<2>> SavedChildren;
	SavedChildren.Reserve(Slots.Num());
	for (FDescStruct* Slot : Slots)
	{
		SavedChildren.Emplace(MoveTemp(*Slot));
	}

	static_cast<DescType&>(OldDesc) = static_cast<const DescType&>(NewDesc);

	GetChildSlots(Type, OldDesc, Slots);
	for (int32 Index = 0; Index < Slots.Num(); ++Index)
	{
		*Slots[Index] = MoveTemp(SavedChildren[Index]);
	}
}

namespace Private
{

/**
 * Picks how a type reports its nested descriptions.
 *
 * A type whose children the shared bases cannot describe - a novel arity, or an extra slot alongside
 * an inherited one - declares its own:
 *
 *   void GetMixerChildSlots(UE::MovieScene::DescReconcile::FChildSlots& OutSlots)
 *   {
 *       OutSlots.Add(&First);
 *       OutSlots.Add(&Second);
 *   }
 *
 * Registration rejects a type that carries nested descriptions it does not account for, because
 * reconciling one in place would move the descriptions its live nodes are reading.
 */
template<typename DescType>
constexpr FGetChildSlotsFn SelectChildSlotsFn()
{
	if constexpr (requires (DescType& Desc, FChildSlots& Slots) { Desc.GetMixerChildSlots(Slots); })
	{
		return [](UE::UAF::FUAFAnimNodeDesc& Desc, FChildSlots& OutSlots)
		{
			static_cast<DescType&>(Desc).GetMixerChildSlots(OutSlots);
		};
	}
	else
	{
		return nullptr;
	}
}

/**
 * Picks how a type decides that two of its descriptions have the same shape.
 *
 * A type whose node bakes some of its values in at construction, and so cannot take a new value of
 * them through a copy, declares which values those are:
 *
 *   bool MixerShapeMatches(const FMyDesc& Other) const
 *   {
 *       return Duration == Other.Duration;
 *   }
 *
 * Two descriptions the function tells apart are treated as different shapes, so the node built from
 * the old one is replaced rather than left reading values it will never act on.
 */
template<typename DescType>
constexpr FShapeMatchesFn SelectShapeMatchesFn()
{
	if constexpr (requires (const DescType& Desc) { requires std::is_convertible_v<decltype(Desc.MixerShapeMatches(Desc)), bool>; })
	{
		return [](const UE::UAF::FUAFAnimNodeDesc& Old, const UE::UAF::FUAFAnimNodeDesc& New)
		{
			return static_cast<const DescType&>(Old).MixerShapeMatches(static_cast<const DescType&>(New));
		};
	}
	else
	{
		return nullptr;
	}
}

} // namespace Private

/**
 * Declares that a description type can be updated in place rather than rebuilt.
 *
 * A plugin contributing its own description type has to call this, or a tree containing one is
 * replaced wholesale every evaluation and the nodes beneath it lose their accumulated state. Pair it
 * with UnregisterDescType when the module shuts down, since the registry holds function pointers into
 * the module that registered them.
 */
template<typename DescType>
void RegisterDescType()
{
	RegisterDescType(
		DescType::StaticStruct(),
		&CopyDescValues<DescType>,
		Private::SelectChildSlotsFn<DescType>(),
		Private::SelectShapeMatchesFn<DescType>());
}

template<typename DescType>
void UnregisterDescType()
{
	UnregisterDescType(DescType::StaticStruct());
}

namespace Private
{

/** A registration recorded before reflection is up, to be applied once it is. */
struct FPendingDescRegistration
{
	UScriptStruct* (*GetType)() = nullptr;
	FCopyValuesFn CopyFn = nullptr;
	FGetChildSlotsFn SlotsFn = nullptr;
	FShapeMatchesFn ShapeFn = nullptr;
};

MOVIESCENEANIMMIXER_API void EnqueueDescRegistration(const FPendingDescRegistration& Registration);

} // namespace Private

/**
 * Registers a description type from a static initializer.
 *
 * The registration is only recorded here, because a static initializer runs before there is any
 * reflection to validate the type against. It is applied the first time the registry is read.
 */
template<typename DescType>
struct TAutoRegisterDescType
{
	TAutoRegisterDescType()
	{
		Private::EnqueueDescRegistration(Private::FPendingDescRegistration{
			&DescType::StaticStruct,
			&CopyDescValues<DescType>,
			Private::SelectChildSlotsFn<DescType>(),
			Private::SelectShapeMatchesFn<DescType>() });
	}
};

} // namespace UE::MovieScene::DescReconcile

/**
 * Declares that a description type can be updated in place, from the file that implements it.
 *
 * Place this beside the type's implementation rather than in a central list, so that a type and its
 * registration cannot drift apart.
 */
#define UE_MOVIESCENE_REGISTER_MIXER_DESC(DescType) \
	static const UE::MovieScene::DescReconcile::TAutoRegisterDescType<DescType> \
		UE_JOIN(GAutoRegisterMixerDesc_, DescType);

namespace UE::MovieScene::DescReconcile
{

/** Reinterprets a description as the requested type, leaving it alone when it already is one. */
template<typename DescType>
DescType& GetOrCreateDesc(TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>& InOutDesc)
{
	if (InOutDesc.GetScriptStruct() != DescType::StaticStruct())
	{
#if DO_CHECK
		// Filling an empty slot is what this is for. Replacing one that already holds a description
		// frees that storage, along with everything nested inside it, while the nodes built from it
		// are still holding references to it.
		ensureMsgf(!InOutDesc.IsValid(),
			TEXT("Reinterpreting the nested description at %p from %s to %s frees its storage in "
				 "place, so any node built from it is left reading released memory. Reallocate the "
				 "section description instead, which leaves the old storage for the nodes still on it."),
			&InOutDesc,
			*InOutDesc.GetScriptStruct()->GetName(),
			*DescType::StaticStruct()->GetName());
#endif

		InOutDesc.InitializeAs<DescType>();
	}
	return InOutDesc.GetMutable<DescType>();
}

/**
 * Returns the description a section contributes, reusing the one it published last evaluation.
 *
 * A section rewrites its values every evaluation. Handing back a fresh description each time would
 * change its address, which is what a live node holds, so the node would be rebuilt and lose
 * whatever it had accumulated.
 *
 * A section that changes what kind of description it contributes gets a new allocation rather than
 * having the existing one reinterpreted. The mixer copies each contribution into the tree it
 * publishes, and the type having changed is what makes a consumer rebuild the nodes beneath it.
 */
template<typename DescType>
DescType& GetOrCreateSectionDesc(FAnimMixerNodeDescPtr& InOutDesc)
{
	if (!InOutDesc.IsValid() || InOutDesc->GetScriptStruct() != DescType::StaticStruct())
	{
		InOutDesc = MakeShared<TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>>();
		InOutDesc->InitializeAs<DescType>();
	}

	return InOutDesc->GetMutable<DescType>();
}

} // namespace UE::MovieScene::DescReconcile

namespace UE::MovieScene
{

/**
 * Reconciles a freshly built mixer tree into the one a consumer hosts, keeping every description at
 * the address it had.
 *
 * A live anim node holds a reference to the description it was built from and re-reads it each
 * update, so replacing the tree wholesale would leave those references dangling and force every node
 * to be rebuilt. Rebuilding is what loses accumulated state: a resolved motion match, a dead blend
 * part way through, a physics simulation mid-step.
 *
 * Returns true when Hosted was updated in place and can keep being used. Returns false when the two
 * trees differ in shape, in which case the caller adopts the new tree and rebuilds its nodes.
 *
 * The mixer publishes a fresh tree every evaluation and never writes to one it has published. Each
 * consumer owns the tree its nodes read and calls this on the thread those nodes update on, so no
 * other thread ever touches the descriptions a node is reading.
 */
MOVIESCENEANIMMIXER_API bool ReconcileMixerTree(
	const FAnimMixerNodeDescPtr& Hosted,
	const FAnimMixerNodeDescPtr& NewlyBuilt);

/** Whether a description type can be updated in place. Trees containing any other type are replaced. */
MOVIESCENEANIMMIXER_API bool IsReconcilableDescType(const UScriptStruct* DescType);


} // namespace UE::MovieScene
