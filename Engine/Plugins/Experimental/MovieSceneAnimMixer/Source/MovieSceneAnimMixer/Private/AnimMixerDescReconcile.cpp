// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimMixerDescReconcile.h"

#include "AnimMixerNodes/MovieSceneAnimBusReadNode.h"
#include "AnimMixerNodes/MovieSceneAnimMixerContainerNode.h"
#include "AnimMixerNodes/MovieSceneAnimMixerScopeNode.h"
#include "AnimMixerNodes/MovieSceneAnimMixerOpNode.h"
#include "AnimMixerNodes/MovieSceneDeadBlendTransitionNode.h"
#include "AnimMixerNodes/MovieSceneLegacyEvalTaskNode.h"
#include "AnimMixerNodes/MovieSceneSequencerPlayerNode.h"
#include "AnimMixerOps/MovieSceneAnimMixerBlendOps.h"
#include "AnimMixerOps/MovieSceneAnimMixerRootMotionOps.h"
#include "BindableValue/UAFBindableTypes.h"
#include "CoreGlobals.h"
#include "Misc/Optional.h"
#include "MovieSceneAnimMixerModule.h"
#include "Param/ParamType.h"
#include "StructUtils/InstancedStruct.h"
#include "StructUtils/PropertyBag.h"
#include "Templates/UniquePtr.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNodeDesc.h"
#include "UObject/UObjectBaseUtility.h"
#include "UObject/UnrealType.h"

#include <atomic>

namespace UE::MovieScene::DescReconcile
{

static void CopyValues(FDescStruct& Old, const FDescStruct& New);

/** How a description type is reconciled in place, and where its nested descriptions live. */
struct FDescTypeEntry
{
	FCopyValuesFn CopyFn = nullptr;

	/** Null when the shared bases below describe the type, which covers a leaf as well. */
	FGetChildSlotsFn SlotsFn = nullptr;

	/** Null when the type's shape is its child slots alone. */
	FShapeMatchesFn ShapeFn = nullptr;
};

/** The slots a type inherits from a shared base, for anything that does not report its own. */
static void GetBaseChildSlots(const UScriptStruct* Type, UE::UAF::FUAFAnimNodeDesc& Desc, FChildSlots& OutSlots)
{
	if (Type->IsChildOf(FMovieSceneAnimMixerContainerDesc::StaticStruct()))
	{
		FMovieSceneAnimMixerContainerDesc& Container = static_cast<FMovieSceneAnimMixerContainerDesc&>(Desc);
		for (FMovieSceneAnimMixerContainerSlot& Slot : Container.Slots)
		{
			OutSlots.Add(&Slot.Desc);
		}
	}
	else if (Type->IsChildOf(FMovieSceneAnimMixerCombineDesc::StaticStruct()))
	{
		FMovieSceneAnimMixerCombineDesc& Combine = static_cast<FMovieSceneAnimMixerCombineDesc&>(Desc);
		OutSlots.Add(&Combine.Base);
		OutSlots.Add(&Combine.Layer);
	}
	else if (Type->IsChildOf(UE::UAF::FUAFModifierAnimNodeDesc::StaticStruct()))
	{
		UE::UAF::FUAFModifierAnimNodeDesc& Modifier = static_cast<UE::UAF::FUAFModifierAnimNodeDesc&>(Desc);
		OutSlots.Add(&Modifier.Input);
	}
}

static TOptional<FDescTypeEntry> FindDescTypeEntry(const UScriptStruct* Type);

/** A bindable field found on a description, and the name its value is stored under. */
struct FBoundValue
{
	FBindableValueBase* Field = nullptr;

	/** The field's constant, which is what is written to the store. */
	const FProperty* Constant = nullptr;

	FName Name;
};

using FBoundValues = TArray<FBoundValue, TInlineAllocator<8>>;

static FName MakeUniqueValueName(const FBoundValues& Values, FName Name)
{
	auto IsTaken = [&Values](FName Candidate)
	{
		return Values.ContainsByPredicate([Candidate](const FBoundValue& Value) { return Value.Name == Candidate; });
	};

	FName Candidate = Name;
	for (int32 Suffix = 1; IsTaken(Candidate); ++Suffix)
	{
		Candidate = FName(*FString::Printf(TEXT("%s_%d"), *Name.ToString(), Suffix));
	}
	return Candidate;
}

/** Finds the bindable fields of a struct, and of the structs nested in it, but not of nested descriptions. */
static void CollectBindableValues(const UStruct* Struct, void* Memory, const FString& Prefix, FBoundValues& OutValues)
{
	static const FName ConstantValueName("ConstantValue");

	for (FProperty* Property = Struct->PropertyLink; Property; Property = Property->PropertyLinkNext)
	{
		const FStructProperty* StructProperty = CastField<FStructProperty>(Property);
		if (StructProperty == nullptr || StructProperty->Struct == nullptr || StructProperty->Struct == FInstancedStruct::StaticStruct())
		{
			continue;
		}

		for (int32 Index = 0; Index < Property->ArrayDim; ++Index)
		{
			void* ValueMemory = StructProperty->ContainerPtrToValuePtr<void>(Memory, Index);

			FString Path = Prefix + Property->GetName();
			if (Property->ArrayDim > 1)
			{
				Path.Appendf(TEXT("_%d"), Index);
			}

			if (!StructProperty->Struct->IsChildOf(FBindableValueBase::StaticStruct()))
			{
				CollectBindableValues(StructProperty->Struct, ValueMemory, Path + TEXT("_"), OutValues);
				continue;
			}

			// A field that is already bound keeps following its own source. Only a field whose constant has
			// the type it resolves to can have that constant stored for it.
			FBindableValueBase* Field = static_cast<FBindableValueBase*>(ValueMemory);
			const FProperty* Constant = StructProperty->Struct->FindPropertyByName(ConstantValueName);
			if (!Field->HasBinding()
				&& Constant != nullptr
				&& FBindableValueBase::GetBindableValueType(StructProperty->Struct, Field) == FAnimNextParamType::FromProperty(Constant))
			{
				OutValues.Add(FBoundValue{ Field, Constant, MakeUniqueValueName(OutValues, FName(*Path)) });
			}
		}
	}
}

/** Gathers the values of one contribution and its nested contributions; a container slot naming a section starts a new one. */
static void CollectContribution(
	FDescStruct& Node,
	FBoundValues& OutValues,
	TArray<TPair<FDescStruct*, const FMovieSceneAnimMixerContainerSlot*>>& OutNested)
{
	if (!Node.IsValid())
	{
		return;
	}

	const UScriptStruct* Type = Node.GetScriptStruct();
	UE::UAF::FUAFAnimNodeDesc& Desc = Node.GetMutable<UE::UAF::FUAFAnimNodeDesc>();

	CollectBindableValues(Type, &Desc, FString(), OutValues);

	FChildSlots Slots;
	GetChildSlots(Type, Desc, Slots);

	const FMovieSceneAnimMixerContainerDesc* Container = Type->IsChildOf(FMovieSceneAnimMixerContainerDesc::StaticStruct())
		? static_cast<const FMovieSceneAnimMixerContainerDesc*>(&Desc)
		: nullptr;

	for (int32 Index = 0; Index < Slots.Num(); ++Index)
	{
		const FMovieSceneAnimMixerContainerSlot* Slot =
			Container && Container->Slots.IsValidIndex(Index) ? &Container->Slots[Index] : nullptr;

		if (Slot && Slot->Section != FObjectKey())
		{
			OutNested.Emplace(Slots[Index], Slot);
		}
		else
		{
			CollectContribution(*Slots[Index], OutValues, OutNested);
		}
	}
}

/** Writes one contribution's values to its store, keeping the store while it holds the same values. */
static bool BindValues(TConstArrayView<FBoundValue> Values, TSharedPtr<FAnimMixerValueStore>& InOutStore)
{
	TArray<FPropertyBagPropertyDesc, TInlineAllocator<8>> Descs;
	Descs.Reserve(Values.Num());
	for (const FBoundValue& Value : Values)
	{
		Descs.Emplace(Value.Name, Value.Constant);
	}

	// Kept in place when it already matches, since a consumer that has not reconciled yet may still read it
	if (!InOutStore.IsValid() || !InOutStore->HasValues(Descs))
	{
		InOutStore = FAnimMixerValueStore::Make(Descs);
		if (!InOutStore.IsValid())
		{
			return false;
		}
	}

	// The constant is left as it is, so a node with no store in scope still reads the right value. Only a
	// value that was written is bound.
	for (const FBoundValue& Value : Values)
	{
		if (InOutStore->SetValue(Value.Name, *Value.Constant, Value.Constant->ContainerPtrToValuePtr<void>(Value.Field)))
		{
			Value.Field->SetBinding(InOutStore->MakeBinding(Value.Name));
		}
	}

	return true;
}

/** Binds one contribution and the contributions nested beneath it, wrapping each that has a store. */
static void BindContribution(FDescStruct& Node, const FMovieSceneAnimMixerContainerSlot* Slot, FFindValueStoreFn FindValueStore)
{
	if (!Node.IsValid())
	{
		return;
	}

	FBoundValues Values;
	TArray<TPair<FDescStruct*, const FMovieSceneAnimMixerContainerSlot*>> Nested;
	CollectContribution(Node, Values, Nested);

	if (TSharedPtr<FAnimMixerValueStore>* Store = FindValueStore(Slot))
	{
		if (Values.IsEmpty())
		{
			Store->Reset();
		}
		else if (BindValues(Values, *Store))
		{
			FMovieSceneAnimMixerScopeDesc ScopeDesc;
			ScopeDesc.Values = *Store;
			ScopeDesc.Input = MoveTemp(Node);

			Node.InitializeAs<FMovieSceneAnimMixerScopeDesc>(MoveTemp(ScopeDesc));
		}
	}

	// A TInstancedStruct move transfers its memory in place, so the nested slots found above keep their addresses after the wrap
	for (const TPair<FDescStruct*, const FMovieSceneAnimMixerContainerSlot*>& Contribution : Nested)
	{
		BindContribution(*Contribution.Key, Contribution.Value, FindValueStore);
	}
}

void BindMixerTreeValues(FDescStruct& Tree, FFindValueStoreFn FindValueStore)
{
	BindContribution(Tree, nullptr, FindValueStore);
}

void GetChildSlots(const UScriptStruct* Type, UE::UAF::FUAFAnimNodeDesc& Desc, FChildSlots& OutSlots)
{
	OutSlots.Reset();

	if (TOptional<FDescTypeEntry> Entry = FindDescTypeEntry(Type))
	{
		if (Entry->SlotsFn)
		{
			Entry->SlotsFn(Desc, OutSlots);
			return;
		}
	}

	GetBaseChildSlots(Type, Desc, OutSlots);
}

/**
 * Counts the nested descriptions a type declares directly on itself.
 *
 * Skips anything reached through an array or map. A default instance holds none of those, so they
 * take no part in the comparison the caller makes.
 */
static int32 CountDeclaredDescSlots(const UStruct* Struct)
{
	int32 Count = 0;
	for (const FProperty* Property = Struct->PropertyLink; Property; Property = Property->PropertyLinkNext)
	{
		if (const FStructProperty* StructProperty = CastField<FStructProperty>(Property))
		{
			if (StructProperty->Struct == FInstancedStruct::StaticStruct())
			{
				++Count;
			}
			// A bindable value holds its binding in an instanced struct, which is not a nested description
			else if (StructProperty->Struct && !StructProperty->Struct->IsChildOf(FBindableValueBase::StaticStruct()))
			{
				Count += CountDeclaredDescSlots(StructProperty->Struct);
			}
		}
	}

	return Count;
}

/**
 * Checks that a type accounts for every nested description it carries.
 *
 * A type reporting fewer slots than it holds is reconciled as though the ones it left out were plain
 * values, which moves them and leaves the nodes reading them pointing at freed memory. Refusing the
 * registration costs the accumulated state under that type and nothing else.
 */
static bool ValidateDescType(const UScriptStruct* Type, FGetChildSlotsFn SlotsFn)
{
	const int32 DeclaredDirect = CountDeclaredDescSlots(Type);

	FInstancedStruct Default;
	Default.InitializeAs(Type);

	UE::UAF::FUAFAnimNodeDesc& Desc = Default.GetMutable<UE::UAF::FUAFAnimNodeDesc>();

	FChildSlots Reported;
	if (SlotsFn)
	{
		SlotsFn(Desc, Reported);
	}
	else
	{
		GetBaseChildSlots(Type, Desc, Reported);
	}

	if (Reported.Num() != DeclaredDirect)
	{
		UE_LOGF(LogMovieSceneAnimMixer, Error,
			"Anim mixer description type %ls carries %d nested descriptions but reports %d, so it cannot be "
			"reconciled in place. Declare GetMixerChildSlots on it to report every nested description. Trees "
			"containing it will be rebuilt each evaluation.",
			*Type->GetName(), DeclaredDirect, Reported.Num());
		return false;
	}

	return true;
}

/**
 * One published state of the registry. Never changed once published.
 *
 * Reconciling runs wherever a tree's consumer updates, which for a UAF module is an animation
 * worker, while modules register their types on the game thread as they load. Every change builds
 * a new snapshot and publishes it through one atomic pointer, so a reader on any thread keeps using
 * whichever snapshot it loaded. Retired snapshots are kept for the process lifetime; there are only
 * ever a handful.
 */
struct FRegistrySnapshot
{
	TMap<const UScriptStruct*, FDescTypeEntry> Entries;
};

static std::atomic<const FRegistrySnapshot*>& GetCurrentSnapshot()
{
	static std::atomic<const FRegistrySnapshot*> Current{ nullptr };
	return Current;
}

/** Owns every snapshot published so far. Game thread only. */
static TArray<TUniquePtr<FRegistrySnapshot>>& GetPublishedSnapshots()
{
	static TArray<TUniquePtr<FRegistrySnapshot>> Snapshots;
	return Snapshots;
}

/** Written by static initializers as modules load and drained on the game thread. */
static TArray<Private::FPendingDescRegistration>& GetPendingRegistrations()
{
	static TArray<Private::FPendingDescRegistration> Pending;
	return Pending;
}

namespace Private
{

void EnqueueDescRegistration(const FPendingDescRegistration& Registration)
{
	GetPendingRegistrations().Add(Registration);
}

} // namespace Private

/** Applies a change on top of the current snapshot and publishes the result. Game thread only. */
template<typename ModifyFn>
static void PublishRegistryChange(ModifyFn&& Modify)
{
	check(IsInGameThread());

	TUniquePtr<FRegistrySnapshot> Next = MakeUnique<FRegistrySnapshot>();
	if (const FRegistrySnapshot* Current = GetCurrentSnapshot().load(std::memory_order_acquire))
	{
		Next->Entries = Current->Entries;
	}

	Modify(Next->Entries);

	GetCurrentSnapshot().store(Next.Get(), std::memory_order_release);
	GetPublishedSnapshots().Add(MoveTemp(Next));
}

static void AddDescTypeEntry(TMap<const UScriptStruct*, FDescTypeEntry>& Entries, const UScriptStruct* Type, FCopyValuesFn CopyFn, FGetChildSlotsFn SlotsFn, FShapeMatchesFn ShapeFn)
{
	if (Type && CopyFn && ValidateDescType(Type, SlotsFn))
	{
		Entries.Add(Type, FDescTypeEntry{ CopyFn, SlotsFn, ShapeFn });
	}
}

/**
 * Applies the registrations recorded by static initializers.
 *
 * Drained on the game thread whenever the registry is read from there, rather than once at startup,
 * so that a module loaded later has its types picked up as well.
 */
static void FlushPendingRegistrations()
{
	TArray<Private::FPendingDescRegistration>& Pending = GetPendingRegistrations();
	if (Pending.IsEmpty())
	{
		return;
	}

	const TArray<Private::FPendingDescRegistration> Draining = MoveTemp(Pending);
	PublishRegistryChange([&Draining](TMap<const UScriptStruct*, FDescTypeEntry>& Entries)
	{
		for (const Private::FPendingDescRegistration& Registration : Draining)
		{
			AddDescTypeEntry(Entries, Registration.GetType(), Registration.CopyFn, Registration.SlotsFn, Registration.ShapeFn);
		}
	});
}

/** Returned by value so the caller never depends on which snapshot the entry came from. */
static TOptional<FDescTypeEntry> FindDescTypeEntry(const UScriptStruct* Type)
{
	// A worker cannot apply registrations, so a late-loading module's types become visible the
	// next time the game thread reads, which it does every evaluation as it builds trees.
	if (IsInGameThread())
	{
		FlushPendingRegistrations();
	}

	if (const FRegistrySnapshot* Snapshot = GetCurrentSnapshot().load(std::memory_order_acquire))
	{
		if (const FDescTypeEntry* Entry = Snapshot->Entries.Find(Type))
		{
			return *Entry;
		}
	}

	return TOptional<FDescTypeEntry>();
}

void RegisterDescType(const UScriptStruct* Type, FCopyValuesFn CopyFn, FGetChildSlotsFn SlotsFn, FShapeMatchesFn ShapeFn)
{
	PublishRegistryChange([Type, CopyFn, SlotsFn, ShapeFn](TMap<const UScriptStruct*, FDescTypeEntry>& Entries)
	{
		AddDescTypeEntry(Entries, Type, CopyFn, SlotsFn, ShapeFn);
	});
}

void UnregisterDescType(const UScriptStruct* Type)
{
	if (!Type)
	{
		return;
	}

	// Anything still pending for this type would otherwise be applied after it has gone.
	GetPendingRegistrations().RemoveAll([Type](const Private::FPendingDescRegistration& Registration)
	{
		return Registration.GetType() == Type;
	});

	PublishRegistryChange([Type](TMap<const UScriptStruct*, FDescTypeEntry>& Entries)
	{
		Entries.Remove(Type);
	});
}

/** Whether two trees describe the same arrangement, and so whether one can be reconciled into the other. */
static bool ShapeMatches(const FDescStruct& Old, const FDescStruct& New)
{
	const UScriptStruct* Type = Old.GetScriptStruct();
	if (!Type || Type != New.GetScriptStruct())
	{
		return false;
	}

	const TOptional<FDescTypeEntry> Entry = FindDescTypeEntry(Type);
	if (!Entry)
	{
		return false;
	}

	// A value the node bakes in at construction is part of the shape, because a copy would never reach it.
	if (Entry->ShapeFn
		&& !Entry->ShapeFn(Old.Get<UE::UAF::FUAFAnimNodeDesc>(), New.Get<UE::UAF::FUAFAnimNodeDesc>()))
	{
		return false;
	}

	// A container is allowed to differ, because its contributions are matched by section rather than
	// by position and its node brings its children into line with whatever it ends up holding.
	if (Type->IsChildOf(FMovieSceneAnimMixerContainerDesc::StaticStruct()))
	{
		return true;
	}

	FChildSlots OldSlots;
	FChildSlots NewSlots;
	GetChildSlots(Type, const_cast<FDescStruct&>(Old).GetMutable<UE::UAF::FUAFAnimNodeDesc>(), OldSlots);
	GetChildSlots(Type, const_cast<FDescStruct&>(New).GetMutable<UE::UAF::FUAFAnimNodeDesc>(), NewSlots);

	if (OldSlots.Num() != NewSlots.Num())
	{
		return false;
	}

	for (int32 Index = 0; Index < OldSlots.Num(); ++Index)
	{
		const bool bOldSet = OldSlots[Index]->IsValid();
		if (bOldSet != NewSlots[Index]->IsValid())
		{
			return false;
		}

		if (bOldSet && !ShapeMatches(*OldSlots[Index], *NewSlots[Index]))
		{
			return false;
		}
	}

	return true;
}

/**
 * Brings a container's contributions into line with a freshly built one.
 *
 * Contributions are matched by section, and a surviving one is moved rather than copied. Moving a
 * TInstancedStruct transfers its memory rather than relocating it, so the description a live node is
 * reading keeps its address even though the array around it has been rebuilt.
 */
static void CopyContainerSlots(FMovieSceneAnimMixerContainerDesc& Old, const FMovieSceneAnimMixerContainerDesc& New)
{
	Old.SequenceDeltaTime = New.SequenceDeltaTime;

	TArray<FMovieSceneAnimMixerContainerSlot> Surviving = MoveTemp(Old.Slots);
	TBitArray<> Claimed(false, Surviving.Num());

	Old.Slots.Reset();
	Old.Slots.Reserve(New.Slots.Num());

	for (const FMovieSceneAnimMixerContainerSlot& NewSlot : New.Slots)
	{
		int32 Match = INDEX_NONE;
		for (int32 Index = 0; Index < Surviving.Num(); ++Index)
		{
			if (!Claimed[Index]
				&& Surviving[Index].Section == NewSlot.Section
				&& Surviving[Index].Instance == NewSlot.Instance
				&& ShapeMatches(Surviving[Index].Desc, NewSlot.Desc))
			{
				Match = Index;
				break;
			}
		}

		FMovieSceneAnimMixerContainerSlot Slot;
		Slot.Section = NewSlot.Section;
		Slot.Instance = NewSlot.Instance;

		if (Match != INDEX_NONE)
		{
			// The description stays the same object, so its serial travels with it. A replaced slot
			// keeps the fresh serial it was constructed with, which is what tells the container node
			// to rebuild that child even if the replacement lands at the old description's address.
			Claimed[Match] = true;
			Slot.Desc = MoveTemp(Surviving[Match].Desc);
			Slot.Serial = Surviving[Match].Serial;
			CopyValues(Slot.Desc, NewSlot.Desc);
		}
		else
		{
			Slot.Desc = NewSlot.Desc;
		}

		Old.Slots.Add(MoveTemp(Slot));
	}
}

/** Copies values down a tree already known to match in shape. */
static void CopyValues(FDescStruct& Old, const FDescStruct& New)
{
	const UScriptStruct* Type = Old.GetScriptStruct();

	UE::UAF::FUAFAnimNodeDesc& OldDesc = Old.GetMutable<UE::UAF::FUAFAnimNodeDesc>();

	if (Type->IsChildOf(FMovieSceneAnimMixerContainerDesc::StaticStruct()))
	{
		CopyContainerSlots(
			static_cast<FMovieSceneAnimMixerContainerDesc&>(OldDesc),
			New.Get<FMovieSceneAnimMixerContainerDesc>());
		return;
	}

	FChildSlots OldSlots;
	FChildSlots NewSlots;
	GetChildSlots(Type, OldDesc, OldSlots);
	GetChildSlots(Type, const_cast<FDescStruct&>(New).GetMutable<UE::UAF::FUAFAnimNodeDesc>(), NewSlots);

	// Deepest first, because overwriting a parent moves its child slots aside and back.
	for (int32 Index = 0; Index < OldSlots.Num(); ++Index)
	{
		if (OldSlots[Index]->IsValid())
		{
			CopyValues(*OldSlots[Index], *NewSlots[Index]);
		}
	}

	FindDescTypeEntry(Type)->CopyFn(Type, OldDesc, New.Get<UE::UAF::FUAFAnimNodeDesc>());
}

} // namespace UE::MovieScene::DescReconcile

namespace UE::MovieScene
{

bool IsReconcilableDescType(const UScriptStruct* DescType)
{
	return DescType != nullptr && DescReconcile::FindDescTypeEntry(DescType).IsSet();
}

bool ReconcileMixerTree(
	const FAnimMixerNodeDescPtr& Hosted,
	const FAnimMixerNodeDescPtr& NewlyBuilt)
{
	if (!Hosted.IsValid() || !NewlyBuilt.IsValid() || !Hosted->IsValid() || !NewlyBuilt->IsValid())
	{
		return false;
	}

	if (!DescReconcile::ShapeMatches(*Hosted, *NewlyBuilt))
	{
		return false;
	}

	DescReconcile::CopyValues(*Hosted, *NewlyBuilt);

	return true;
}

} // namespace UE::MovieScene
