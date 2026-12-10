// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimMixerNodes/MovieSceneAnimMixerContainerNode.h"
#include "AnimMixerDescReconcile.h"
#include "AnimMixerNodes/MovieSceneAnimMixerScopeNode.h"

#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimOpCore/UAFAnimOp.h"

#include <atomic>

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieSceneAnimMixerContainerNode)

FMovieSceneAnimMixerContainerSlot::FMovieSceneAnimMixerContainerSlot()
{
	// Slots are built from Sequencer's evaluation and reconciled from wherever a tree's consumer
	// updates, so this has to be safe from more than one thread.
	static std::atomic<uint64> NextSerial{ 1 };
	Serial = NextSerial.fetch_add(1, std::memory_order_relaxed);
}

UE::UAF::FUAFAnimNodePtr FMovieSceneAnimMixerContainerDesc::CreateInstance(UE::UAF::FUAFAnimGraphUpdateContext& Context) const
{
	return UE::UAF::MakeAnimNode<UE::MovieScene::FMovieSceneAnimMixerContainerNode>(Context, *this);
}

namespace UE::MovieScene
{

FMovieSceneAnimMixerContainerNode::FMovieSceneAnimMixerContainerNode(
	UE::UAF::FUAFAnimGraphUpdateContext& Context,
	const FMovieSceneAnimMixerContainerDesc& InDesc)
	: UE::UAF::FUAFAnimNode(Context)
	, Desc(InDesc)
{
	InitializeAs<FMovieSceneAnimMixerContainerNode>(Context);

	ChildSections.Reserve(InDesc.Slots.Num());
	ChildSerials.Reserve(InDesc.Slots.Num());
	for (const FMovieSceneAnimMixerContainerSlot& Slot : InDesc.Slots)
	{
		AddChild(Slot.Desc.IsValid()
			? Slot.Desc.Get<UE::UAF::FUAFAnimNodeDesc>().CreateInstance(Context)
			: nullptr);
		ChildSections.Add(Slot.Section);
		ChildSerials.Add(Slot.Serial);
	}
}

void FMovieSceneAnimMixerContainerNode::ReconcileChildren(UE::UAF::FUAFAnimGraphUpdateContext& Context)
{
	using namespace UE::UAF;

	const TArray<FMovieSceneAnimMixerContainerSlot>& Slots = Desc.Slots;

	// Detaching and reattaching invalidates interface caches and rebuilds clusters, so an arrangement
	// that has not moved is left alone.
	bool bAlreadyInOrder = ChildSections.Num() == Slots.Num() && ChildSerials.Num() == Slots.Num();
	for (int32 Index = 0; bAlreadyInOrder && Index < Slots.Num(); ++Index)
	{
		bAlreadyInOrder = ChildSections[Index] == Slots[Index].Section
			&& ChildSerials[Index] == Slots[Index].Serial;
	}

	if (bAlreadyInOrder)
	{
		return;
	}

	// A node may only be attached to a parent while it has none, so every child comes off before any
	// goes back on.
	const int32 NumDetached = GetNumChildren();
	TArray<FUAFAnimNodePtr> Detached;
	Detached.Reserve(NumDetached);
	for (int32 Index = 0; Index < NumDetached; ++Index)
	{
		Detached.Add(GetChildAt(Index));
		SetChildAt(Index, nullptr);
	}

	TArray<FObjectKey> DetachedSections = MoveTemp(ChildSections);
	TArray<uint64> DetachedSerials = MoveTemp(ChildSerials);
	TBitArray<> Reused(false, NumDetached);

	ChildSections.Reset();
	ChildSections.Reserve(Slots.Num());
	ChildSerials.Reset();
	ChildSerials.Reserve(Slots.Num());

	for (int32 Index = 0; Index < Slots.Num(); ++Index)
	{
		const FMovieSceneAnimMixerContainerSlot& Slot = Slots[Index];

		// A section that is still playing keeps the node it had, wherever it has ended up in the order.
		// Sections can repeat within a container, so the first not already taken is the match.
		FUAFAnimNodePtr Child;
		for (int32 Candidate = 0; Candidate < NumDetached; ++Candidate)
		{
			// The description has to be the same object as well as the same section. A section whose
			// description was replaced needs a node built against the replacement, or the node it kept
			// would go on reading a description that has been destroyed.
			if (!Reused[Candidate]
				&& DetachedSections[Candidate] == Slot.Section
				&& DetachedSerials.IsValidIndex(Candidate)
				&& DetachedSerials[Candidate] == Slot.Serial
				&& Detached[Candidate].IsValid())
			{
				Reused[Candidate] = true;
				Child = MoveTemp(Detached[Candidate]);
				break;
			}
		}

		if (!Child.IsValid() && Slot.Desc.IsValid())
		{
			Child = Slot.Desc.Get<UE::UAF::FUAFAnimNodeDesc>().CreateInstance(Context);
		}

		if (Index < GetNumChildren())
		{
			SetChildAt(Index, Child);
		}
		else
		{
			AddChild(MoveTemp(Child));
		}

		ChildSections.Add(Slot.Section);
		ChildSerials.Add(Slot.Serial);
	}

	// Trailing slots that no section claimed. Their nodes are released here, inside the update, which
	// is the only place a node may be torn down.
	for (int32 Index = GetNumChildren() - 1; Index >= Slots.Num(); --Index)
	{
		RemoveChildAt(Index);
	}
}

void FMovieSceneAnimMixerContainerNode::PreUpdate(UE::UAF::FUAFAnimGraphUpdateContext& Context)
{
	UE::UAF::FUAFAnimNode::PreUpdate(Context);

	// Containers nest within a tree and all of them carry the same clock, so the outermost is the only
	// one that has anything to change.
	const float SequenceDeltaTime = Desc.SequenceDeltaTime.GetValue(UE::MovieScene::FAnimMixerValueStore::FindVariables(Context));

	bPushedDeltaTime = Context.GetUpdateDeltaTime() != SequenceDeltaTime;
	if (bPushedDeltaTime)
	{
		GraphClock.UpdateDeltaTime = Context.GetUpdateDeltaTime();
		GraphClock.DeltaTime = Context.GetDeltaTime();
		Context.PushScoped(&GraphClock);
		Context.PushDeltaTime(SequenceDeltaTime);
	}

	ReconcileChildren(Context);
}

void FMovieSceneAnimMixerContainerNode::PostUpdate(UE::UAF::FUAFAnimGraphUpdateContext& Context)
{
	UE::UAF::FUAFAnimNode::PostUpdate(Context);

	if (bPushedDeltaTime)
	{
		Context.PopDeltaTime();
		Context.PopScoped(&GraphClock);
		bPushedDeltaTime = false;
	}
}

#if DO_CHECK
uint32 FMovieSceneAnimMixerContainerNode::ValidateAnimOps(uint32 NumAnimOpInputs)
{
	// Each contribution carries the operation that blends it into what is beneath, so the run as a
	// whole leaves one pose behind and the container itself contributes nothing.
	ensureMsgf(GetPreAnimOp() == nullptr, TEXT("FMovieSceneAnimMixerContainerNode does not use a PreAnimOp."));
	ensureMsgf(GetPostAnimOp() == nullptr,
		TEXT("FMovieSceneAnimMixerContainerNode must not declare a PostAnimOp; its contributions produce the output."));

	return NumAnimOpInputs;
}
#endif

#if UAF_TRACE_ENABLED
FString FMovieSceneAnimMixerContainerNode::GetDebugName() const
{
	return TEXT("Anim Mixer Container");
}

UStruct* FMovieSceneAnimMixerContainerNode::GetDebugStruct() const
{
	return FMovieSceneAnimMixerContainerDesc::StaticStruct();
}
#endif

} // namespace UE::MovieScene

UE_MOVIESCENE_REGISTER_MIXER_DESC(FMovieSceneAnimMixerContainerDesc)
