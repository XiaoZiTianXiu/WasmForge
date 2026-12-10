// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Math/NumericLimits.h"
#include "Misc/MemStack.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimNodeCore/UAFAnimNodeReferenceCollector.h"
#include "UAF/AnimNodeCore/UAFAnimNodeSerialization.h"
#include "UAF/AnimNodeCore/UAFNetArchive.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodeCore/IUAFTransitionNode.h"
#include "UAF/AnimNodes/IUAFAnimNodeTimeline.h"
#include "UAF/AnimNodes/UAFBlendStackNode.h"
#include "UAF/AnimNodes/UAFSequencePlayerNode.h"
#include "UAF/AnimNodes/UAFSimpleTransitionNode.h"
#include "UObject/Class.h"

namespace UE::UAF::AnimNode::Tests
{
	namespace
	{
		// Keep file-local helpers in here. A unity build merges this suite's test files into one
		// translation unit, and anything declared directly in UE::UAF::AnimNode::Tests collides with
		// the sibling files.

		/**
		 * An anim node can only be built and destroyed under a live update context, and the visitor
		 * stacks that interface queries allocate come off the mem stack that UpdateGraph normally marks
		 * for them. The sequence player tolerates a null sequence, which keeps these tests off any asset.
		 */
		struct FSerializationTestScope
		{
			FSerializationTestScope()
				: Mark(FMemStack::Get())
				, Context(nullptr, nullptr, GCReferences, 0.033f)
			{
			}

			FUAFAnimNodePtr MakeSequencePlayer()
			{
				const UAnimSequence* NoSequence = nullptr;
				return MakeAnimNode<FUAFSequencePlayerNode>(Context, NoSequence);
			}

			// What a load or clone reads back. First, so it outlives the nodes the context destroys, which may
			// point into it.
			TArray<TInstancedStruct<FUAFAnimNodeDesc>> RestoredDescs;

			FMemMark Mark;
			FUAFAnimNodeReferenceCollector GCReferences;
			FUAFAnimGraphUpdateContext Context;
		};

		FUAFAnimNodeTimelineState GetTimelineState(const FUAFAnimNodePtr& Node)
		{
			FUAFAnimNodeTimelineState TimelineState;
			CastChecked<IUAFAnimNodeTimeline>(Node.GetReference())->GetTimelineState(TimelineState);
			return TimelineState;
		}

		TArray<uint8> SaveToBuffer(FUAFAnimNode& Node)
		{
			TArray<uint8> Buffer;
			FUAFNetArchive Writer(Buffer, true);

			SaveAnimNodeState(Writer, Node);
			return Buffer;
		}
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimNodeSerialization_TypeId, "Animation.UAF.AnimNode.Serialization.TypeId", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// The type id is the token a snapshot writes down to name the node it captured, so a node has to
	// report its own rather than inheriting the base's.
	bool FAnimNodeSerialization_TypeId::RunTest(const FString& InParameters)
	{
		FSerializationTestScope Scope;
		const FUAFAnimNodePtr Node = Scope.MakeSequencePlayer();

		TestTrue(TEXT("A sequence player reports its own type id"), Node->GetTypeId() == FUAFSequencePlayerNode::AnimNodeTypeId);
		TestTrue(TEXT("The id is valid, so a snapshot can name this node"), Node->GetTypeId().IsValid());

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimNodeSerialization_RoundTrip, "Animation.UAF.AnimNode.Serialization.RoundTrip", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// State captured from one sequence player has to land on another one and then write back out
	// byte-identically, which is the cheapest check that catches a field NetSerialize forgot.
	bool FAnimNodeSerialization_RoundTrip::RunTest(const FString& InParameters)
	{
		FSerializationTestScope Scope;

		constexpr float CapturedTime = 0.35f;

		TArray<uint8> Buffer;
		{
			const FUAFAnimNodePtr SourceNode = Scope.MakeSequencePlayer();

			FUAFAnimNodeTimelineInitParams InitParams;
			InitParams.Type = EUAFAnimNodeTimelineInitType::Time;
			InitParams.Offset = CapturedTime;
			CastChecked<IUAFAnimNodeTimeline>(SourceNode.GetReference())->SetTimelineInitParams(InitParams);

			if (!TestEqual(TEXT("The source node holds the time it was seeded with"), GetTimelineState(SourceNode).CurrentTime, CapturedTime))
			{
				return false;
			}

			Buffer = SaveToBuffer(*SourceNode);
		}

		TestTrue(TEXT("Saving produced a buffer"), Buffer.Num() > 0);

		const FUAFAnimNodePtr TargetNode = Scope.MakeSequencePlayer();
		if (!TestEqual(TEXT("A fresh node starts at time zero"), GetTimelineState(TargetNode).CurrentTime, 0.0f)
			|| !TestFalse(TEXT("A fresh node has no valid phase"), GetTimelineState(TargetNode).CurrentPhase.IsValid()))
		{
			return false;
		}

		FUAFNetArchive Reader(Buffer, false);
		TestTrue(TEXT("Loading the snapshot succeeds"), LoadAnimNodeState(Reader, *TargetNode, Scope.RestoredDescs));

		const FUAFAnimNodeTimelineState RestoredState = GetTimelineState(TargetNode);
		TestEqual(TEXT("The restored node holds the captured time"), RestoredState.CurrentTime, CapturedTime);

		// The phase became valid on the source when it was seeded, so its validity flag travelling with it
		// is what proves the flag is not lost on the way through
		TestTrue(TEXT("The restored node has a valid phase"), RestoredState.CurrentPhase.IsValid());

		TestTrue(TEXT("Re-saving the restored node reproduces the buffer"), SaveToBuffer(*TargetNode) == Buffer);

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimNodeSerialization_StaleVersionRejected, "Animation.UAF.AnimNode.Serialization.StaleVersionRejected", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// A buffer captured under an older layout has to be rejected whole. Reading it as though it were
	// current produces a plausible tree that is wrong, which is the worst failure available here.
	bool FAnimNodeSerialization_StaleVersionRejected::RunTest(const FString& InParameters)
	{
		FSerializationTestScope Scope;
		const FUAFAnimNodePtr Node = Scope.MakeSequencePlayer();

		TArray<uint8> Buffer = SaveToBuffer(*Node);

		if (!TestTrue(TEXT("The buffer is long enough to hold a version"), Buffer.Num() >= sizeof(uint32)))
		{
			return false;
		}

		AddExpectedError(TEXT("Anim node snapshot is version"), EAutomationExpectedErrorFlags::Contains, 1);

		// The version leads the buffer, so corrupting its first byte stands in for an older capture
		Buffer[0] = static_cast<uint8>(Buffer[0] + 1);

		FUAFNetArchive Reader(Buffer, false);
		TestFalse(TEXT("Loading a stale snapshot fails"), LoadAnimNodeState(Reader, *Node, Scope.RestoredDescs));

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimNodeSerialization_SnapshotCopies, "Animation.UAF.AnimNode.Serialization.SnapshotCopies", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// A snapshot is carried on rig unit pins and can be held in a Blueprint variable, so it has to deep
	// copy through both the C++ operators and the reflection path those two go through.
	bool FAnimNodeSerialization_SnapshotCopies::RunTest(const FString& InParameters)
	{
		FUAFAnimNodeStateSnapshot Source;
		Source.NodeData = { 1, 2, 3, 4 };

		{
			FUAFAnimNodeStateSnapshot Constructed(Source);
			TestTrue(TEXT("Copy construction carries the bytes"), Constructed.NodeData == Source.NodeData);
			TestTrue(TEXT("Copy construction owns its own buffer"), Constructed.NodeData.GetData() != Source.NodeData.GetData());
		}

		{
			FUAFAnimNodeStateSnapshot Assigned;
			Assigned.NodeData = { 9 };
			Assigned = Source;
			TestTrue(TEXT("Copy assignment replaces the bytes"), Assigned.NodeData == Source.NodeData);
			TestTrue(TEXT("Copy assignment owns its own buffer"), Assigned.NodeData.GetData() != Source.NodeData.GetData());
		}

		// CopyScriptStruct is what a rig unit pin and a Blueprint variable assignment go through. A struct
		// that reached it as plain bytes would alias the source's allocation and double free it.
		{
			FUAFAnimNodeStateSnapshot Reflected;
			FUAFAnimNodeStateSnapshot::StaticStruct()->CopyScriptStruct(&Reflected, &Source);

			TestTrue(TEXT("Reflection copy carries the bytes"), Reflected.NodeData == Source.NodeData);
			TestTrue(TEXT("Reflection copy owns its own buffer"), Reflected.NodeData.GetData() != Source.NodeData.GetData());

			// Mutating the source must not reach through into the copy
			Source.NodeData[0] = 42;
			TestEqual(TEXT("Reflection copy is independent of the source"), Reflected.NodeData[0], static_cast<uint8>(1));
		}

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimNodeSerialization_RestoreFromCopiedSnapshot, "Animation.UAF.AnimNode.Serialization.RestoreFromCopiedSnapshot", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// The snapshot a graph restores from is never the one the capture wrote: it has travelled at least
	// one pin copy, and usually a Blueprint variable, to get there.
	bool FAnimNodeSerialization_RestoreFromCopiedSnapshot::RunTest(const FString& InParameters)
	{
		FSerializationTestScope Scope;

		constexpr float CapturedTime = 0.35f;

		FUAFAnimNodeStateSnapshot Captured;
		{
			const FUAFAnimNodePtr SourceNode = Scope.MakeSequencePlayer();

			FUAFAnimNodeTimelineInitParams InitParams;
			InitParams.Type = EUAFAnimNodeTimelineInitType::Time;
			InitParams.Offset = CapturedTime;
			CastChecked<IUAFAnimNodeTimeline>(SourceNode.GetReference())->SetTimelineInitParams(InitParams);

			Captured.NodeData = SaveToBuffer(*SourceNode);
		}

		if (!TestTrue(TEXT("The capture produced a snapshot"), Captured.IsValid()))
		{
			return false;
		}

		// Round trip the snapshot through the reflection copy a pin performs, then drop the original so a
		// restore that read through to the source buffer would read freed memory
		FUAFAnimNodeStateSnapshot Carried;
		FUAFAnimNodeStateSnapshot::StaticStruct()->CopyScriptStruct(&Carried, &Captured);
		Captured.NodeData.Empty();

		const FUAFAnimNodePtr TargetNode = Scope.MakeSequencePlayer();

		FUAFNetArchive Reader(Carried.NodeData, false);
		TestTrue(TEXT("Restoring from the copied snapshot succeeds"), LoadAnimNodeState(Reader, *TargetNode, Scope.RestoredDescs));
		TestEqual(TEXT("The copied snapshot restored the captured time"), GetTimelineState(TargetNode).CurrentTime, CapturedTime);

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimNodeSerialization_DeepClone, "Animation.UAF.AnimNode.Serialization.DeepClone", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// The buffer alone has to be enough: CloneAnimNodeTree consults no desc and no live tree, it reads a
	// node type out of the archive, builds one, and reads its state back.
	bool FAnimNodeSerialization_DeepClone::RunTest(const FString& InParameters)
	{
		FSerializationTestScope Scope;

		constexpr float CapturedTime = 0.35f;

		TArray<uint8> Buffer;
		const FUAFAnimNode* CapturedAddress = nullptr;
		{
			const FUAFAnimNodePtr SourceNode = Scope.MakeSequencePlayer();
			CapturedAddress = SourceNode.GetReference();

			FUAFAnimNodeTimelineInitParams InitParams;
			InitParams.Type = EUAFAnimNodeTimelineInitType::Time;
			InitParams.Offset = CapturedTime;
			CastChecked<IUAFAnimNodeTimeline>(SourceNode.GetReference())->SetTimelineInitParams(InitParams);

			Buffer = SaveToBuffer(*SourceNode);
		}

		FUAFNetArchive Reader(Buffer, false);
		const FUAFAnimNodePtr Clone = CloneAnimNodeTree(Reader, Scope.Context, Scope.RestoredDescs);

		if (!TestTrue(TEXT("The buffer alone produced a tree"), Clone.IsValid()))
		{
			return false;
		}

		TestTrue(TEXT("The clone is a distinct node"), Clone.GetReference() != CapturedAddress);
		TestTrue(TEXT("The clone reports the captured node type"), Clone->GetTypeId() == FUAFSequencePlayerNode::AnimNodeTypeId);
		TestEqual(TEXT("The clone carries the captured time"), GetTimelineState(Clone).CurrentTime, CapturedTime);

		// PostNetSerialize is what re-wires the AnimOp the constructor would have pointed at, so a clone
		// that skipped it would produce no pose at all
		TestTrue(TEXT("The clone has its output AnimOp wired"), Clone->GetPostAnimOp() != nullptr);

		// Capturing the clone has to reproduce the buffer it came from, which is the round trip that
		// catches a property the clone path drops
		TestTrue(TEXT("Re-capturing the clone reproduces the buffer"), SaveToBuffer(*Clone) == Buffer);

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimNodeSerialization_DeepCloneTransition, "Animation.UAF.AnimNode.Serialization.DeepCloneTransition", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// A timed transition holds its source behind a blend out modifier in its source slot, and reads the source
	// back through that modifier. The clone must rebuild the modifier with its flag, and the source under it.
	bool FAnimNodeSerialization_DeepCloneTransition::RunTest(const FString& InParameters)
	{
		FSerializationTestScope Scope;

		constexpr float CapturedSourceTime = 0.35f;
		constexpr float Duration = 0.5f;

		TArray<uint8> Buffer;
		{
			const FUAFAnimNodePtr Source = Scope.MakeSequencePlayer();

			FUAFAnimNodeTimelineInitParams InitParams;
			InitParams.Type = EUAFAnimNodeTimelineInitType::Time;
			InitParams.Offset = CapturedSourceTime;
			CastChecked<IUAFAnimNodeTimeline>(Source.GetReference())->SetTimelineInitParams(InitParams);

			const FUAFAnimNodePtr Transition = MakeAnimNode<FUAFSimpleTransitionNode>(
				Scope.Context, Source, Scope.MakeSequencePlayer(), Duration, EAlphaBlendOption::Linear, EUAFTimedTransitionPhaseSync::None);

			Buffer = SaveToBuffer(*Transition);
		}

		FUAFNetArchive Reader(Buffer, false);
		const FUAFAnimNodePtr Clone = CloneAnimNodeTree(Reader, Scope.Context, Scope.RestoredDescs);

		if (!TestTrue(TEXT("The buffer alone produced a tree"), Clone.IsValid()))
		{
			return false;
		}

		const IUAFTransitionNode* ClonedTransition = Cast<IUAFTransitionNode>(Clone.GetReference());
		if (!TestNotNull(TEXT("The clone is a transition"), ClonedTransition))
		{
			return false;
		}

		const FUAFAnimNodePtr& ClonedSource = ClonedTransition->GetSource();
		if (!TestTrue(TEXT("The clone's source is reachable through the transition"), ClonedSource.IsValid()))
		{
			return false;
		}

		const FUAFAnimNodePtr& ClonedSourceSlot = Clone->GetChildAt(0);
		if (!TestTrue(TEXT("The source slot holds a blend out modifier"),
			ClonedSourceSlot.IsValid() && ClonedSourceSlot->GetTypeId() == FUAFBlendOutModifierNode::AnimNodeTypeId))
		{
			return false;
		}

		const FUAFBlendOutModifierNode* ClonedSourceModifier = static_cast<const FUAFBlendOutModifierNode*>(ClonedSourceSlot.GetReference());
		TestTrue(TEXT("The modifier wraps the source"), ClonedSourceModifier->GetChild() == ClonedSource);
		TestTrue(TEXT("The modifier marks the source as blending out, as captured"), ClonedSourceModifier->IsBlendingOut());
		TestEqual(TEXT("The source carries the captured time"), GetTimelineState(ClonedSource).CurrentTime, CapturedSourceTime);
		TestTrue(TEXT("The clone has a target"), ClonedTransition->GetTarget().IsValid());
		TestFalse(TEXT("The clone is mid-blend, as captured"), ClonedTransition->IsComplete());

		TestTrue(TEXT("Re-capturing the clone reproduces the buffer"), SaveToBuffer(*Clone) == Buffer);

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimNodeSerialization_DeepCloneTransitionWithoutSource, "Animation.UAF.AnimNode.Serialization.DeepCloneTransitionWithoutSource", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// A transition without a source holds no source modifier, so the buffer holds no record for one. The clone
	// must report no source from its empty slot.
	bool FAnimNodeSerialization_DeepCloneTransitionWithoutSource::RunTest(const FString& InParameters)
	{
		FSerializationTestScope Scope;

		TArray<uint8> Buffer;
		{
			// A zero duration snaps to the target, the transition never holds the source
			const FUAFAnimNodePtr Transition = MakeAnimNode<FUAFSimpleTransitionNode>(
				Scope.Context, Scope.MakeSequencePlayer(), Scope.MakeSequencePlayer(), 0.0f, EAlphaBlendOption::Linear, EUAFTimedTransitionPhaseSync::None);

			Buffer = SaveToBuffer(*Transition);
		}

		FUAFNetArchive Reader(Buffer, false);
		const FUAFAnimNodePtr Clone = CloneAnimNodeTree(Reader, Scope.Context, Scope.RestoredDescs);

		if (!TestTrue(TEXT("The buffer alone produced a tree"), Clone.IsValid()))
		{
			return false;
		}

		const IUAFTransitionNode* ClonedTransition = Cast<IUAFTransitionNode>(Clone.GetReference());
		if (!TestNotNull(TEXT("The clone is a transition"), ClonedTransition))
		{
			return false;
		}

		TestFalse(TEXT("The source slot is empty, as captured"), Clone->GetChildAt(0).IsValid());
		TestFalse(TEXT("The clone has no source"), ClonedTransition->GetSource().IsValid());
		TestTrue(TEXT("The clone has a target"), ClonedTransition->GetTarget().IsValid());
		TestTrue(TEXT("The clone is complete, as captured"), ClonedTransition->IsComplete());

		TestTrue(TEXT("Re-capturing the clone reproduces the buffer"), SaveToBuffer(*Clone) == Buffer);

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimNodeSerialization_RebuildFromDesc, "Animation.UAF.AnimNode.Serialization.RebuildFromDesc", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// Build a tree from the desc, load a snapshot into it, and end up with a genuinely new tree carrying the
	// captured state rather than the one that was captured.
	bool FAnimNodeSerialization_RebuildFromDesc::RunTest(const FString& InParameters)
	{
		FSerializationTestScope Scope;

		constexpr float CapturedTime = 0.35f;

		// A desc stands in for what Run Anim Node publishes, so the rebuild goes through CreateInstance
		// exactly as the unit does
		const FUAFSequencePlayerNodeDesc RootDesc;

		TArray<uint8> Buffer;
		const FUAFAnimNode* CapturedAddress = nullptr;
		{
			const FUAFAnimNodePtr SourceNode = RootDesc.CreateInstance(Scope.Context);
			if (!TestTrue(TEXT("The desc built a tree"), SourceNode.IsValid()))
			{
				return false;
			}
			CapturedAddress = SourceNode.GetReference();

			FUAFAnimNodeTimelineInitParams InitParams;
			InitParams.Type = EUAFAnimNodeTimelineInitType::Time;
			InitParams.Offset = CapturedTime;
			CastChecked<IUAFAnimNodeTimeline>(SourceNode.GetReference())->SetTimelineInitParams(InitParams);

			Buffer = SaveToBuffer(*SourceNode);
		}

		// Rebuild from the same desc, which is what the unit does rather than reusing the live tree
		const FUAFAnimNodePtr RebuiltNode = RootDesc.CreateInstance(Scope.Context);
		if (!TestTrue(TEXT("The desc rebuilt a tree"), RebuiltNode.IsValid()))
		{
			return false;
		}

		TestEqual(TEXT("The rebuilt tree starts at time zero, so it is not the captured one"), GetTimelineState(RebuiltNode).CurrentTime, 0.0f);

		FUAFNetArchive Reader(Buffer, false);
		TestTrue(TEXT("Loading the snapshot into the rebuilt tree succeeds"), LoadAnimNodeState(Reader, *RebuiltNode, Scope.RestoredDescs));
		TestEqual(TEXT("The rebuilt tree carries the captured time"), GetTimelineState(RebuiltNode).CurrentTime, CapturedTime);

		// The whole point of rebuilding: this is a different object, reconstructed from the desc, not the
		// node the snapshot was taken from
		TestTrue(TEXT("The rebuilt tree is a distinct node"), RebuiltNode.GetReference() != CapturedAddress);
		TestTrue(TEXT("The rebuilt tree reports the same node type"), RebuiltNode->GetTypeId() == FUAFSequencePlayerNode::AnimNodeTypeId);

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimNodeSerialization_TruncatedBufferRejected, "Animation.UAF.AnimNode.Serialization.TruncatedBufferRejected", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// A buffer that ends mid record leaves every read past the end untouched, so the checks against the live
	// tree end up comparing each value against itself and all pass. Only the archive's error flag catches it.
	bool FAnimNodeSerialization_TruncatedBufferRejected::RunTest(const FString& InParameters)
	{
		FSerializationTestScope Scope;
		const FUAFAnimNodePtr Node = Scope.MakeSequencePlayer();

		// The version, then the desc count, which is zero for a lone sequence player
		constexpr int32 HeaderSize = sizeof(uint32) + sizeof(int32);

		TArray<uint8> Buffer = SaveToBuffer(*Node);
		if (!TestTrue(TEXT("The buffer holds more than its header"), Buffer.Num() > HeaderSize))
		{
			return false;
		}

		// Keeping the header means the version and desc checks pass, so the truncation has to be caught in
		// the node records
		Buffer.SetNum(HeaderSize);

		AddExpectedError(TEXT("Anim node snapshot ran out of data"), EAutomationExpectedErrorFlags::Contains, 2);

		{
			FUAFNetArchive Reader(Buffer, false);
			TestFalse(TEXT("Restoring onto a live tree fails"), LoadAnimNodeState(Reader, *Node, Scope.RestoredDescs));
		}

		{
			FUAFNetArchive Reader(Buffer, false);
			TestFalse(TEXT("Rebuilding a tree fails"), CloneAnimNodeTree(Reader, Scope.Context, Scope.RestoredDescs).IsValid());
		}

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimNodeSerialization_TruncatedChildFlagsRejectedByRestore, "Animation.UAF.AnimNode.Serialization.TruncatedChildFlagsRejectedByRestore", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// A blend stack reserves one child slot and leaves it empty until something plays. A flag that fails to read
	// keeps the live tree's value, so the comparison passes, and an empty slot never recurses into a record whose
	// own error check would notice. Only a check right after the flag catches a buffer cut off there.
	bool FAnimNodeSerialization_TruncatedChildFlagsRejectedByRestore::RunTest(const FString& InParameters)
	{
		FSerializationTestScope Scope;
		const FUAFAnimNodePtr BlendStack = MakeAnimNode<FUAFBlendStackNode>(Scope.Context);

		if (!TestEqual(TEXT("The blend stack holds a single slot"), BlendStack->GetNumChildren(), 1)
			|| !TestFalse(TEXT("The slot is empty"), BlendStack->GetChildAt(0).IsValid()))
		{
			return false;
		}

		// The record ends with the flag for that empty slot, so dropping the last byte cuts the flag in half
		TArray<uint8> Buffer = SaveToBuffer(*BlendStack);
		Buffer.SetNum(Buffer.Num() - 1);

		AddExpectedError(TEXT("ran out of data while reading which children"), EAutomationExpectedErrorFlags::Contains, 1);

		FUAFNetArchive Reader(Buffer, false);
		TestFalse(TEXT("Restoring onto a live tree fails"), LoadAnimNodeState(Reader, *BlendStack, Scope.RestoredDescs));

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimNodeSerialization_TruncatedChildFlagsRejectedByClone, "Animation.UAF.AnimNode.Serialization.TruncatedChildFlagsRejectedByClone", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// The clone reads each child flag into a false default, so a flag past the end of the buffer turns into an
	// empty slot. A transition cut off just before its target's flag would come back as a valid tree that had
	// lost its target.
	bool FAnimNodeSerialization_TruncatedChildFlagsRejectedByClone::RunTest(const FString& InParameters)
	{
		FSerializationTestScope Scope;

		// The version, then the desc count, which is zero for nodes built without a desc
		constexpr int32 HeaderSize = sizeof(uint32) + sizeof(int32);

		TArray<uint8> Buffer;
		int32 TargetRecordSize = 0;
		{
			const FUAFAnimNodePtr Target = Scope.MakeSequencePlayer();
			const FUAFAnimNodePtr Transition = MakeAnimNode<FUAFSimpleTransitionNode>(
				Scope.Context, Scope.MakeSequencePlayer(), Target, 0.5f, EAlphaBlendOption::Linear, EUAFTimedTransitionPhaseSync::None);

			Buffer = SaveToBuffer(*Transition);

			// A record does not depend on its parent, so the target's record alone is what closes the buffer
			const TArray<uint8> TargetBuffer = SaveToBuffer(*Target);
			TargetRecordSize = TargetBuffer.Num() - HeaderSize;

			const bool bBufferEndsWithTarget = Buffer.Num() > TargetRecordSize
				&& FMemory::Memcmp(Buffer.GetData() + Buffer.Num() - TargetRecordSize, TargetBuffer.GetData() + HeaderSize, TargetRecordSize) == 0;
			if (!TestTrue(TEXT("The buffer ends with the target's record"), bBufferEndsWithTarget))
			{
				return false;
			}
		}

		{
			FUAFNetArchive Reader(Buffer, false);
			if (!TestTrue(TEXT("The whole buffer clones"), CloneAnimNodeTree(Reader, Scope.Context, Scope.RestoredDescs).IsValid()))
			{
				return false;
			}
		}

		// Drops the target's record and one byte of the flag in front of it
		Buffer.SetNum(Buffer.Num() - TargetRecordSize - 1);

		AddExpectedError(TEXT("ran out of data while reading which children"), EAutomationExpectedErrorFlags::Contains, 1);

		FUAFNetArchive Reader(Buffer, false);
		TestFalse(TEXT("Rebuilding a tree cut off inside its child flags fails"), CloneAnimNodeTree(Reader, Scope.Context, Scope.RestoredDescs).IsValid());

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimNodeSerialization_ImplausibleChildCountRejected, "Animation.UAF.AnimNode.Serialization.ImplausibleChildCountRejected", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// Rebuilding takes topology from the buffer alone, so a child count read out of it decides how much gets
	// allocated. One the buffer cannot back has to be refused rather than reserved for.
	bool FAnimNodeSerialization_ImplausibleChildCountRejected::RunTest(const FString& InParameters)
	{
		FSerializationTestScope Scope;

		TArray<uint8> Buffer;
		{
			FUAFMemoryArchive Writer(Buffer, true);

			uint32 Version = UAFAnimNodeSnapshotVersion;
			Writer << Version;

			// No descs, so the node records follow straight away
			int32 NumRootDescriptors = 0;
			Writer << NumRootDescriptors;

			// A record names its node type and then how many children follow it
			uint32 ArchivedTypeId = FUAFSequencePlayerNode::AnimNodeTypeId.GetUID();
			Writer << ArchivedTypeId;

			int32 NumChildren = MAX_int32;
			Writer << NumChildren;
		}

		{
			FUAFMemoryArchive Reader(Buffer, false);
			TestTrue(TEXT("A count the buffer can back is accepted"), IsPlausibleSnapshotCount(Reader, 0));
			TestFalse(TEXT("A negative count is refused"), IsPlausibleSnapshotCount(Reader, -1));
			TestFalse(TEXT("A count past the end of the buffer is refused"), IsPlausibleSnapshotCount(Reader, MAX_int32));
		}

		AddExpectedError(TEXT("holds a child count of"), EAutomationExpectedErrorFlags::Contains, 1);

		FUAFNetArchive Reader(Buffer, false);
		TestFalse(TEXT("Rebuilding refuses the count instead of reserving for it"), CloneAnimNodeTree(Reader, Scope.Context, Scope.RestoredDescs).IsValid());

		return true;
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS
