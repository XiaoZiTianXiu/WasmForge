// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "Animation/AnimTypes.h"
#include "AssetRegistry/AssetData.h"
#include "Animation/BuiltInAttributeTypes.h"
#include "Animation/Skeleton.h"
#include "EngineLogs.h"
#include "Logging/LogScopedVerbosityOverride.h"
#include "Misc/CString.h"
#include "Misc/MemStack.h"
#include "Misc/OutputDevice.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Modules/ModuleManager.h"
#include "ReferenceSkeleton.h"
#include "UAFAssetInstance.h"
#include "UAFModifierTreeNodeTestTypes.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonLabelBinding.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonLabelCollection.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetBinding.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetCollection.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimNodeCore/UAFAnimNodeReferenceCollector.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodeCore/UAFAnimTree.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNode.h"
#include "UAF/AnimNodes/UAFAnimTreeNode.h"
#include "UAF/AnimNodes/UAFAssetPlayerNode.h"
#include "UAF/AnimNodes/UAFModifierTreeNode.h"
#include "UAF/AnimNodes/UAFNullPoseNode.h"
#include "UAF/AnimNodes/UAFModifierInputNode.h"
#include "UAF/AnimOpCore/UAFAnimOpListBase.h"
#include "UAF/AnimOpCore/UAFAnimOpNotifyEvaluator.h"
#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"
#include "UAF/AnimOps/UAFBlendTwoAnimOp.h"
#include "UAF/AnimOps/UAFDuplicatePoseAnimOp.h"
#include "UAF/AnimOps/UAFNullAnimOp.h"
#include "UAF/AnimOps/UAFPopAndCachePoseAnimOp.h"
#include "UAF/AnimOps/UAFPopPoseAnimOp.h"
#include "UAF/AnimOps/UAFPushCachedPoseAnimOp.h"
#include "UAF/AnimOps/UAFSkipAnimOp.h"
#include "UAF/ValueRuntime/PoseValueBundle.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

#include <atomic>
#include <catch2/catch_test_macros.hpp>

// ---------------------------------------------------------------------------
// Classification data on UUAFAnimTree
// ---------------------------------------------------------------------------

TEST_CASE("UUAFAnimTree.GetAnimTreePlayerGivesOneNodePerKind", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	// The descs, the Anim Tree node and the Modifier Tree node all read this mapping.
	CHECK(GetAnimTreePlayer(EUAFAnimTreeInputKind::Standalone) == EUAFAnimTreePlayer::AnimTreeNode);
	CHECK(GetAnimTreePlayer(EUAFAnimTreeInputKind::Modifier) == EUAFAnimTreePlayer::ModifierTreeNode);
	CHECK(GetAnimTreePlayer(EUAFAnimTreeInputKind::Invalid) == EUAFAnimTreePlayer::None);
}

TEST_CASE("UUAFAnimTree.InputKindIsSearchableAndDefaultsToStandalone", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	// An asset with no saved InputKind loads with the default value.
	TStrongObjectPtr<UUAFAnimTree> Tree(NewObject<UUAFAnimTree>(GetTransientPackage()));
	CHECK(Tree->InputKind == EUAFAnimTreeInputKind::Standalone);

	// The asset pickers read the input kind from the asset registry and do not load the asset.
	const FProperty* Property = UUAFAnimTree::StaticClass()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(UUAFAnimTree, InputKind));
	REQUIRE(Property != nullptr);
	CHECK(Property->HasAnyPropertyFlags(CPF_AssetRegistrySearchable));
}

TEST_CASE("UUAFAnimTree.GetInputKindReadsTheAssetRegistryTag", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	// Builds the asset registry data of a tree, with an InputKind tag when TagValue is set.
	const auto MakeAssetData = [](const TCHAR* TagValue)
	{
		FAssetDataTagMap Tags;
		if (TagValue != nullptr)
		{
			Tags.Add(GET_MEMBER_NAME_CHECKED(UUAFAnimTree, InputKind), TagValue);
		}

		return FAssetData(FName(TEXT("/Game/Tree")), FName(TEXT("/Game")), FName(TEXT("Tree")), UUAFAnimTree::StaticClass()->GetClassPathName(), MoveTemp(Tags));
	};

	// An asset saved before the InputKind tag existed has no Modifier Input node, so it reads as Standalone.
	CHECK(UUAFAnimTree::GetInputKind(MakeAssetData(nullptr)) == EUAFAnimTreeInputKind::Standalone);

	CHECK(UUAFAnimTree::GetInputKind(MakeAssetData(TEXT("Standalone"))) == EUAFAnimTreeInputKind::Standalone);
	CHECK(UUAFAnimTree::GetInputKind(MakeAssetData(TEXT("Modifier"))) == EUAFAnimTreeInputKind::Modifier);
	CHECK(UUAFAnimTree::GetInputKind(MakeAssetData(TEXT("Invalid"))) == EUAFAnimTreeInputKind::Invalid);

	// A tag value that names no kind plays nowhere.
	// A rename of an enum value can cause this.
	CHECK(UUAFAnimTree::GetInputKind(MakeAssetData(TEXT("NotAKind"))) == EUAFAnimTreeInputKind::Invalid);

	// The tag holds the short name of the value.
	// The asset picker of the Modifier Tree node filters on that name with RequiredAssetDataTags = "InputKind=Modifier".
	CHECK(StaticEnum<EUAFAnimTreeInputKind>()->GetNameStringByValue(static_cast<int64>(EUAFAnimTreeInputKind::Modifier)) == TEXT("Modifier"));
}

// ---------------------------------------------------------------------------
// Test nodes, AnimOps and fixtures for the Modifier Input node and the Modifier Tree node
//
// A test builds its graph from descs, as an asset does.
// The descs live in the fixture or in a tree asset, so they outlive the nodes built from them.
// Every test node writes to a shared log, and a test reads the log to see what happened inside a tree.
// ---------------------------------------------------------------------------

namespace UE::UAF::ModifierTreeTests
{
	static const FName ValueAttributeName(TEXT("Value"));
	static const FName AlphaAttributeName(TEXT("Alpha"));

	// Writes a float attribute of a pose.
	// Does nothing when the pose does not have the attribute.
	static void SetFloatAttribute(FPoseValueBundle& Pose, FName AttributeName, float Value)
	{
		if (TBoundValueMap<FFloatAnimationAttribute>* FloatCurves = Pose.FindFloatCurves())
		{
			const FAttributeSetIndex Index = FloatCurves->GetTypedSet().FindIndex(AttributeName);
			if (Index.IsValid())
			{
				FloatCurves->SetValue(Index, FFloatAnimationAttribute{ Value });
			}
		}
	}

	// Writes known values into a pose.
	// With no input, it pushes a new pose first.
	struct FTestPoseAnimOp : public FUAFAnimOp
	{
		UAF_DECLARE_ANIMOP(FTestPoseAnimOp)

		FTestPoseAnimOp(uint8 InNumInputs, float InValue, float InAlpha)
			: FUAFAnimOp(InNumInputs, 1)
			, Value(InValue)
			, Alpha(InAlpha)
		{
			InitializeAs<FTestPoseAnimOp>();
		}

		virtual void EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator) override
		{
			if (GetNumInputs() == 0)
			{
				FPoseValueBundleStack Bundle(Evaluator.GetActiveNamedSet());
				Bundle.InitPoseWithValueSpace(FValueSpace(EValueSpaceType::Local));
				Evaluator.GetEvaluationStack().Push(FPoseValueBundleCoWRef::MakeFrom(MoveTemp(Bundle)));
			}

			FPoseValueBundle& Pose = FPoseValueBundle::AsMutable(*Evaluator.GetEvaluationStack().PeekMutable());
			SetFloatAttribute(Pose, ValueAttributeName, Value);

			if (Alpha >= 0.0f)
			{
				SetFloatAttribute(Pose, AlphaAttributeName, Alpha);
			}
		}

		// Counts the notify evaluations, so a test can see which AnimOps the notify pass ran.
		virtual void EvaluateNotifies(FUAFAnimOpNotifyEvaluator& /*Evaluator*/) override
		{
			++NumNotifyEvaluations;
		}

		float Value = 0.0f;
		float Alpha = -1.0f;
		int32 NumNotifyEvaluations = 0;
	};

	// Pops the pose of every input and pushes back the pose of the input at KeepInputIndex.
	struct FTestKeepOneAnimOp : public FUAFAnimOp
	{
		UAF_DECLARE_ANIMOP(FTestKeepOneAnimOp)

		FTestKeepOneAnimOp(uint8 InNumInputs = 1, int32 InKeepInputIndex = 0)
			: FUAFAnimOp(InNumInputs, 1)
			, KeepInputIndex(InKeepInputIndex)
		{
			InitializeAs<FTestKeepOneAnimOp>();
		}

		virtual void EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator) override
		{
			const int32 NumPoseInputs = GetNumInputs();

			TArray<FPoseValueBundleCoWRef, TInlineAllocator<4>> Inputs;
			for (int32 InputIndex = 0; InputIndex < NumPoseInputs; ++InputIndex)
			{
				Inputs.Add(Evaluator.GetEvaluationStack().Pop());
			}

			// The stack is last in, first out, so the pose of the first input is the last pose popped.
			Evaluator.GetEvaluationStack().Push(MoveTemp(Inputs[NumPoseInputs - 1 - KeepInputIndex]));
		}

		int32 KeepInputIndex = 0;
	};

	// Only the test leaf implements this interface.
	// An interface query that finds it has reached a test leaf.
	struct ITestLeafInterface
	{
		static constexpr FUAFAnimNodeInterfaceId InterfaceId = FUAFAnimNodeInterfaceId::MakeFromString(TEXT("UE::UAF::ModifierTreeTests::ITestLeafInterface"));

		virtual ~ITestLeafInterface() = default;

		[[nodiscard]] virtual int32 GetTag() const = 0;
	};

	static void RecordUpdate(FUAFAnimGraphUpdateContext& Context, FObservationLog* Log, int32 Tag, const FUAFAnimNode* Node)
	{
		if (Log == nullptr)
		{
			return;
		}

		FNodeObservation& Update = Log->Updates.AddDefaulted_GetRef();
		Update.Tag = Tag;
		Update.Node = Node;
		Update.TotalWeight = Context.GetTotalWeight();
		Update.PlayRate = Context.GetPlayRate();
		Update.VariablesOwner = Context.GetVariablesOwner();

		float TargetPhase = 0.0f;
		if (Context.GetTargetPhase(TargetPhase))
		{
			Update.TargetPhase = TargetPhase;
		}

		if (const FTestScopedData* ScopedData = Context.FindScoped<FTestScopedData>())
		{
			Update.ScopedTag = ScopedData->Tag;
		}

		if (const FUAFHostInputScope* HostScope = Context.FindScoped<FUAFHostInputScope>())
		{
			Update.NumHostInputs = HostScope->IsBarrier() ? 0 : 1;
		}
	}

	class FTestLeafNode : public FUAFAnimNode, public ITestLeafInterface
	{
	public:
		FTestLeafNode(FUAFAnimGraphUpdateContext& Context, const FUAFModifierTreeTestLeafDesc& InDesc)
			: FUAFAnimNode(Context)
			, Desc(InDesc)
			, PoseOp(0, InDesc.Value, InDesc.Alpha)
		{
			InitializeAs<FTestLeafNode>(Context);
			SetPostAnimOp(&PoseOp);

			if (Desc.Log != nullptr)
			{
				Desc.Log->ConstructedTags.Add(Desc.Tag);
				Desc.Log->ConstructionVariablesOwners.Add(Desc.Tag, Context.GetVariablesOwner());
			}
		}

		virtual ~FTestLeafNode() override
		{
			if (Desc.Log != nullptr)
			{
				Desc.Log->DestroyedTags.Add(Desc.Tag);
			}
		}

		virtual void* GetInterface(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeVisitorStack& VisitorStack) override
		{
			if (Id == ITestLeafInterface::InterfaceId)
			{
				return static_cast<ITestLeafInterface*>(this);
			}

			return FUAFAnimNode::GetInterface(Id, VisitorStack);
		}

		virtual int32 GetTag() const override
		{
			return Desc.Tag;
		}

		const FUAFModifierTreeTestLeafDesc& Desc;
		FTestPoseAnimOp PoseOp;

	protected:
		virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override
		{
			RecordUpdate(Context, Desc.Log, Desc.Tag, this);
		}
	};

	class FTestModifierNode : public FUAFModifierAnimNode
	{
	public:
		FTestModifierNode(FUAFAnimGraphUpdateContext& Context, const FUAFModifierTreeTestModifierDesc& InDesc)
			: FUAFModifierAnimNode(Context)
			, Desc(InDesc)
			, PoseOp(1, InDesc.Value, InDesc.Alpha)
		{
			InitializeAs<FTestModifierNode>(Context);
			InitializeModifier(Context, InDesc);
			SetPostAnimOp(&PoseOp);

			ScopedData.Tag = InDesc.ScopedTagToPush;

			if (Desc.Log != nullptr)
			{
				Desc.Log->ConstructedTags.Add(Desc.Tag);
				Desc.Log->ConstructionVariablesOwners.Add(Desc.Tag, Context.GetVariablesOwner());
			}
		}

		virtual ~FTestModifierNode() override
		{
			if (Desc.Log != nullptr)
			{
				Desc.Log->DestroyedTags.Add(Desc.Tag);
			}
		}

		const FUAFModifierTreeTestModifierDesc& Desc;
		FTestPoseAnimOp PoseOp;
		FTestScopedData ScopedData;

	protected:
		virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override
		{
			RecordUpdate(Context, Desc.Log, Desc.Tag, this);

			if (Desc.PlayRateToPush != 1.0f)
			{
				Context.PushPlayRate(Desc.PlayRateToPush);
			}

			if (Desc.ScopedTagToPush != INDEX_NONE)
			{
				Context.PushScoped(&ScopedData);
			}

			if (Desc.TargetPhaseToSet >= 0.0f)
			{
				// Save the target phase of an outer sync leader.
				// PostUpdate restores it, as FUAFScalePlayRateNode does.
				float OuterTargetPhase = 0.0f;
				bHadOuterTargetPhase = Context.GetTargetPhase(OuterTargetPhase);
				RestoreTargetPhase = OuterTargetPhase;
				Context.SetTargetPhase(Desc.TargetPhaseToSet);
			}
		}

		virtual void PostUpdate(FUAFAnimGraphUpdateContext& Context) override
		{
			if (Desc.Log != nullptr)
			{
				Desc.Log->PostUpdateVariablesOwners.Add(Desc.Tag, Context.GetVariablesOwner());
			}

			if (Desc.TargetPhaseToSet >= 0.0f)
			{
				Context.ClearTargetPhase();
				if (bHadOuterTargetPhase)
				{
					Context.SetTargetPhase(RestoreTargetPhase);
				}
			}

			if (Desc.ScopedTagToPush != INDEX_NONE)
			{
				Context.PopScoped(&ScopedData);
			}

			if (Desc.PlayRateToPush != 1.0f)
			{
				Context.PopPlayRate();
			}
		}

	private:
		float RestoreTargetPhase = 0.0f;
		bool bHadOuterTargetPhase = false;
	};

	class FTestBlendNode : public FUAFAnimNode
	{
	public:
		FTestBlendNode(FUAFAnimGraphUpdateContext& Context, const FUAFModifierTreeTestBlendDesc& InDesc)
			: FUAFAnimNode(Context)
			, Desc(InDesc)
		{
			InitializeAs<FTestBlendNode>(Context);

			for (const TInstancedStruct<FUAFAnimNodeDesc>& Input : InDesc.Inputs)
			{
				AddChild(Input.IsValid() ? Input.Get().CreateInstance(Context) : MakeAnimNode<FUAFNullPoseNode>(Context));
			}

			RefreshPostAnimOp();

			if (Desc.Log != nullptr)
			{
				Desc.Log->ConstructedTags.Add(Desc.Tag);
			}
		}

		virtual ~FTestBlendNode() override
		{
			if (Desc.Log != nullptr)
			{
				Desc.Log->DestroyedTags.Add(Desc.Tag);
			}
		}

		virtual float GetChildBlendWeight(int32 ChildIndex) const override
		{
			return Desc.Weights.IsValidIndex(ChildIndex) ? Desc.Weights[ChildIndex] : 1.0f;
		}

		const FUAFModifierTreeTestBlendDesc& Desc;
		FTestKeepOneAnimOp PostOp;

	protected:
		virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override
		{
			RecordUpdate(Context, Desc.Log, Desc.Tag, this);
		}

	private:
		void RefreshPostAnimOp()
		{
			const int32 NumChildren = GetNumChildren();
			PostOp = FTestKeepOneAnimOp(static_cast<uint8>(NumChildren), FMath::Clamp(Desc.KeepInputIndex, 0, FMath::Max(NumChildren - 1, 0)));
			SetPostAnimOp(&PostOp);
		}
	};
}

UE::UAF::FUAFAnimNodePtr FUAFModifierTreeTestLeafDesc::CreateInstance(UE::UAF::FUAFAnimGraphUpdateContext& Context) const
{
	return UE::UAF::MakeAnimNode<UE::UAF::ModifierTreeTests::FTestLeafNode>(Context, *this);
}

UE::UAF::FUAFAnimNodePtr FUAFModifierTreeTestModifierDesc::CreateInstance(UE::UAF::FUAFAnimGraphUpdateContext& Context) const
{
	return UE::UAF::MakeAnimNode<UE::UAF::ModifierTreeTests::FTestModifierNode>(Context, *this);
}

UE::UAF::FUAFAnimNodePtr FUAFModifierTreeTestBlendDesc::CreateInstance(UE::UAF::FUAFAnimGraphUpdateContext& Context) const
{
	return UE::UAF::MakeAnimNode<UE::UAF::ModifierTreeTests::FTestBlendNode>(Context, *this);
}

namespace UE::UAF::ModifierTreeTests
{
	static TInstancedStruct<FUAFAnimNodeDesc> MakeLeafDesc(FObservationLog& Log, int32 Tag, float Value = 0.0f, float Alpha = -1.0f)
	{
		TInstancedStruct<FUAFAnimNodeDesc> Result;
		Result.InitializeAs<FUAFModifierTreeTestLeafDesc>();

		FUAFModifierTreeTestLeafDesc& Leaf = Result.GetMutable<FUAFModifierTreeTestLeafDesc>();
		Leaf.Tag = Tag;
		Leaf.Value = Value;
		Leaf.Alpha = Alpha;
		Leaf.Log = &Log;

		return Result;
	}

	static TInstancedStruct<FUAFAnimNodeDesc> MakeModifierDesc(FObservationLog& Log, int32 Tag, const TInstancedStruct<FUAFAnimNodeDesc>& Input, float Value = 1.0f, float Alpha = -1.0f)
	{
		TInstancedStruct<FUAFAnimNodeDesc> Result;
		Result.InitializeAs<FUAFModifierTreeTestModifierDesc>();

		FUAFModifierTreeTestModifierDesc& Modifier = Result.GetMutable<FUAFModifierTreeTestModifierDesc>();
		Modifier.Tag = Tag;
		Modifier.Value = Value;
		Modifier.Alpha = Alpha;
		Modifier.Input = Input;
		Modifier.Log = &Log;

		return Result;
	}

	static TInstancedStruct<FUAFAnimNodeDesc> MakeBlendDesc(FObservationLog& Log, int32 Tag, const TArray<TInstancedStruct<FUAFAnimNodeDesc>>& Inputs, const TArray<float>& Weights = {}, int32 KeepInputIndex = 0)
	{
		TInstancedStruct<FUAFAnimNodeDesc> Result;
		Result.InitializeAs<FUAFModifierTreeTestBlendDesc>();

		FUAFModifierTreeTestBlendDesc& Blend = Result.GetMutable<FUAFModifierTreeTestBlendDesc>();
		Blend.Tag = Tag;
		Blend.Inputs = Inputs;
		Blend.Weights = Weights;
		Blend.KeepInputIndex = KeepInputIndex;
		Blend.Log = &Log;

		return Result;
	}

	static TInstancedStruct<FUAFAnimNodeDesc> MakeModifierInputDesc()
	{
		TInstancedStruct<FUAFAnimNodeDesc> Result;
		Result.InitializeAs<FUAFModifierInputNodeDesc>();

		return Result;
	}

	static TInstancedStruct<FUAFAnimNodeDesc> MakeAnimTreeDesc(UUAFAnimTree* Tree)
	{
		TInstancedStruct<FUAFAnimNodeDesc> Result;
		Result.InitializeAs<FUAFAnimTreeNodeDesc>();
		Result.GetMutable<FUAFAnimTreeNodeDesc>().AnimTree = Tree;

		return Result;
	}

	static TInstancedStruct<FUAFAnimNodeDesc> MakeHostDesc(UObject* AnimTree, const TInstancedStruct<FUAFAnimNodeDesc>& Input, float Alpha = 1.0f, EUAFOverlayDisabledMode DisabledMode = EUAFOverlayDisabledMode::SkipAnimOp)
	{
		TInstancedStruct<FUAFAnimNodeDesc> Result;
		Result.InitializeAs<FUAFModifierTreeNodeDesc>();

		FUAFModifierTreeNodeDesc& Host = Result.GetMutable<FUAFModifierTreeNodeDesc>();
		Host.AnimTree.SetConstantValue(AnimTree);
		Host.Input = Input;
		Host.Alpha.SetConstantValue(Alpha);
		Host.DisabledMode = DisabledMode;

		// A linear blend keeps the fade deterministic, with no dependency on the engine-wide default.
		Host.BlendSettings.BlendOption = EAlphaBlendOption::Linear;

		return Result;
	}

	// Returns the root node of the tree that a host plays.
	// The host holds the Anim Tree node as its child, and the Anim Tree node holds the root.
	static FUAFAnimNode* GetTreeRoot(const FUAFAnimNode* Host)
	{
		const FUAFAnimNode* TreeNode = Host != nullptr && Host->HasChildren() ? Host->GetChildAt(0).GetReference() : nullptr;
		return TreeNode != nullptr && TreeNode->GetNumChildren() == 1 ? TreeNode->GetChildAt(0).GetReference() : nullptr;
	}

	static FUAFModifierInputNode* AsModifierInput(FUAFAnimNode* Node)
	{
		return static_cast<FUAFModifierInputNode*>(Node);
	}

	// Expands each list AnimOp into the AnimOps it holds, at every depth.
	static void FlattenInto(const FUAFAnimOp* AnimOp, TArray<const FUAFAnimOp*>& OutAnimOps)
	{
		if (AnimOp != nullptr && AnimOp->GetStruct() == FUAFAnimOpListBase::StaticStruct())
		{
			TArray<const FUAFAnimOp*> NestedAnimOps;
			static_cast<const FUAFAnimOpListBase*>(AnimOp)->GetAnimOps(NestedAnimOps);

			for (const FUAFAnimOp* NestedAnimOp : NestedAnimOps)
			{
				FlattenInto(NestedAnimOp, OutAnimOps);
			}
		}
		else
		{
			OutAnimOps.Add(AnimOp);
		}
	}

	// Returns the top-level AnimOps that an evaluation runs.
	// ForEachExecutedAnimOp is the walk of the evaluation loops, so the result follows the jumps of the skip AnimOps.
	// The skip AnimOps do nothing themselves, so the result leaves them out.
	static TArray<FUAFAnimOp*> GetExecutedAnimOps(const TArray<FUAFAnimOp*>& AnimOps)
	{
		TArray<FUAFAnimOp*> Result;
		ForEachExecutedAnimOp(AnimOps, [&Result](FUAFAnimOp& AnimOp)
		{
			Result.Add(&AnimOp);
		});
		return Result;
	}

	// Returns the skip AnimOps of a top-level list, each with its index.
	static TArray<TPair<int32, const FUAFSkipAnimOp*>> GetSkipAnimOps(const TArray<FUAFAnimOp*>& AnimOps)
	{
		TArray<TPair<int32, const FUAFSkipAnimOp*>> Result;
		for (int32 AnimOpIndex = 0; AnimOpIndex < AnimOps.Num(); ++AnimOpIndex)
		{
			if (AnimOps[AnimOpIndex]->IsSkipAnimOp())
			{
				Result.Emplace(AnimOpIndex, static_cast<const FUAFSkipAnimOp*>(AnimOps[AnimOpIndex]));
			}
		}
		return Result;
	}

	static TArray<const FUAFAnimOp*> Flatten(const TArray<FUAFAnimOp*>& AnimOps)
	{
		TArray<const FUAFAnimOp*> Result;
		for (const FUAFAnimOp* AnimOp : AnimOps)
		{
			FlattenInto(AnimOp, Result);
		}
		return Result;
	}

	static TArray<const UScriptStruct*> GetStructs(const TArray<const FUAFAnimOp*>& AnimOps)
	{
		TArray<const UScriptStruct*> Result;
		for (const FUAFAnimOp* AnimOp : AnimOps)
		{
			Result.Add(AnimOp != nullptr ? AnimOp->GetStruct() : nullptr);
		}
		return Result;
	}

	static int32 CountStruct(const TArray<const FUAFAnimOp*>& AnimOps, const UScriptStruct* Struct)
	{
		return Algo::Count(GetStructs(AnimOps), Struct);
	}

	// Reads a property of an AnimOp by name.
	// See UAFOverlayModifierAnimNodeTests.cpp.
	template<typename ValueType>
	static ValueType ReadAnimOpProperty(const FUAFAnimOp& AnimOp, const TCHAR* PropertyName, ValueType Fallback)
	{
		const UScriptStruct* Struct = AnimOp.GetStruct();
		const FProperty* Property = Struct != nullptr ? Struct->FindPropertyByName(FName(PropertyName)) : nullptr;
		if (Property == nullptr)
		{
			return Fallback;
		}

		return *Property->ContainerPtrToValuePtr<ValueType>(&AnimOp);
	}

	// Returns the first AnimOp of the specified struct.
	static const FUAFAnimOp* FindAnimOp(const TArray<const FUAFAnimOp*>& AnimOps, const UScriptStruct* Struct)
	{
		const FUAFAnimOp* const* Found = AnimOps.FindByPredicate([Struct](const FUAFAnimOp* AnimOp) { return AnimOp != nullptr && AnimOp->GetStruct() == Struct; });
		return Found != nullptr ? *Found : nullptr;
	}

	// Counts the log lines with a given text while this object is in scope.
	class FScopedLogCounter : public FOutputDevice
	{
	public:
		explicit FScopedLogCounter(const TCHAR* InText)
			: Text(InText)
		{
			// GLog can buffer lines.
			// Flush the lines of earlier tests before the count starts.
			GLog->Flush();
			GLog->AddOutputDevice(this);
		}

		virtual ~FScopedLogCounter() override
		{
			GLog->RemoveOutputDevice(this);
		}

		virtual void Serialize(const TCHAR* Message, ELogVerbosity::Type Verbosity, const FName& Category) override
		{
			if (FCString::Strstr(Message, *Text) != nullptr)
			{
				++NumLines;
			}
		}

		virtual bool CanBeUsedOnAnyThread() const override
		{
			return true;
		}

		int32 GetNumLines() const
		{
			GLog->Flush();
			return NumLines;
		}

	private:
		FString Text;
		std::atomic<int32> NumLines = 0;
	};

	// Owns a graph built from RootDesc, the tree assets it plays and the log its test nodes write to.
	// Build, change and release nodes only inside a live update context.
	struct FHostTestGraph
	{
		FObservationLog Log;
		FUAFAssetInstance Instance;
		FUAFAnimNodeReferenceCollector GCReferences;
		TArray<TStrongObjectPtr<UUAFAnimTree>> Trees;
		TInstancedStruct<FUAFAnimNodeDesc> RootDesc;
		FUAFAnimNodePtr Root;

		// When true, every update runs with no variables owner.
		// A context owner is allowed to do this.
		bool bHasNullVariablesOwner = false;

		~FHostTestGraph()
		{
			// A release of the last reference outside a live update context asserts.
			// This guard covers a test that returns early, also when a REQUIRE throws.
			if (Root.IsValid())
			{
				Destroy();
			}
		}

		FUAFAssetInstance* GetVariablesOwner()
		{
			return bHasNullVariablesOwner ? nullptr : &Instance;
		}

		// Makes a tree asset with TreeOutput as its output.
		// A compile sets the input kind of a real asset, and a test sets it directly.
		UUAFAnimTree* MakeTree(const TInstancedStruct<FUAFAnimNodeDesc>& TreeOutput, EUAFAnimTreeInputKind InputKind = EUAFAnimTreeInputKind::Modifier)
		{
			UUAFAnimTree* Tree = NewObject<UUAFAnimTree>(GetTransientPackage());
			Tree->NodeDesc = FUAFAnimNodeDescEx::Make(TreeOutput, {});
			Tree->InputKind = InputKind;

			Trees.Emplace(Tree);
			return Tree;
		}

		void Build()
		{
			FUAFAnimGraphUpdateContext Context(nullptr, GetVariablesOwner(), GCReferences, 0.0f);
			Root = RootDesc.Get().CreateInstance(Context);
		}

		// Runs one update pass and returns the AnimOps the graph queued.
		TArray<FUAFAnimOp*> Update(float DeltaTime = 0.0f)
		{
			Log.ResetUpdates();

			FUAFAnimGraphUpdateContext Context(nullptr, GetVariablesOwner(), GCReferences, DeltaTime);
			return UpdateGraph(Context, *Root);
		}

		void Destroy()
		{
			FUAFAnimGraphUpdateContext Context(nullptr, GetVariablesOwner(), GCReferences, 0.0f);
			Root = nullptr;
		}

		FUAFModifierTreeNodeDesc& GetRootHostDesc()
		{
			return RootDesc.GetMutable<FUAFModifierTreeNodeDesc>();
		}

		// Returns the root as a Modifier Tree node.
		// The cast uses the interface of the Modifier Tree node, so it returns nullptr for any other node.
		FUAFModifierTreeNode* GetRootHost() const
		{
			return Cast<FUAFModifierTreeNode>(Root.GetReference());
		}

		// Returns the PoseOp of the leaf with the tag that updated last.
		const FUAFAnimOp* FindLeafPoseOp(int32 Tag) const
		{
			const FNodeObservation* Update = Log.FindUpdate(Tag);
			return Update != nullptr ? &static_cast<const FTestLeafNode*>(Update->Node)->PoseOp : nullptr;
		}

		const FUAFAnimOp* FindModifierPoseOp(int32 Tag) const
		{
			const FNodeObservation* Update = Log.FindUpdate(Tag);
			return Update != nullptr ? &static_cast<const FTestModifierNode*>(Update->Node)->PoseOp : nullptr;
		}
	};

	// A live evaluator over a skeleton with one bone.
	// Its set holds the Value and the Alpha float attributes.
	struct FValueEvaluatorFixture
	{
		TStrongObjectPtr<UAbstractSkeletonSetCollection> SetCollection;
		TStrongObjectPtr<USkeleton> Skeleton;
		TStrongObjectPtr<UAbstractSkeletonSetBinding> Binding;
		TStrongObjectPtr<UAbstractSkeletonLabelBinding> LabelBinding;
		TUniquePtr<FUAFAnimOpValueEvaluator> Evaluator;

		bool Setup()
		{
			SetCollection.Reset(NewObject<UAbstractSkeletonSetCollection>(GetTransientPackage(), NAME_None, RF_Transient));
			Skeleton.Reset(NewObject<USkeleton>(GetTransientPackage(), NAME_None, RF_Transient));

			{
				FReferenceSkeletonModifier Modifier(Skeleton.Get());
				Modifier.Add(FMeshBoneInfo(TEXT("Root"), TEXT("Root"), INDEX_NONE), FTransform::Identity);
			}

			Binding.Reset(NewObject<UAbstractSkeletonSetBinding>(GetTransientPackage(), NAME_None, RF_Transient));
			Binding->SetSetCollection(SetCollection.Get());
			if (!Binding->SetSkeleton(Skeleton.Get()))
			{
				return false;
			}

			Binding->AddBoneToSet(TEXT("Root"), FUAFSetGuid());
			Binding->AddAttributeToSet(ValueAttributeName, FFloatAnimationAttribute::StaticStruct(), FUAFSetGuid());
			Binding->AddAttributeToSet(AlphaAttributeName, FFloatAnimationAttribute::StaticStruct(), FUAFSetGuid());

			LabelBinding.Reset(NewObject<UAbstractSkeletonLabelBinding>(GetTransientPackage(), NAME_None, RF_Transient));

			TOptional<FUAFAnimOpValueEvaluationContext> RootContext = FUAFAnimOpValueEvaluationContext::Create(Binding.Get(), LabelBinding.Get(), nullptr, NAME_None);
			if (!RootContext.IsSet())
			{
				return false;
			}

			Evaluator = MakeUnique<FUAFAnimOpValueEvaluator>(nullptr, MoveTemp(*RootContext), 0);
			return true;
		}

		// Runs the AnimOps and returns the Value attribute of the only pose they leave.
		// Returns an unset value for the empty pose.
		// EvaluateAnimOpValues is the loop that EvaluateValues uses, so the skip AnimOps jump as they do in a game.
		TOptional<float> Evaluate(const TArray<FUAFAnimOp*>& AnimOps)
		{
			EvaluateAnimOpValues(*Evaluator, AnimOps);

			REQUIRE(Evaluator->GetEvaluationStack().Num() == 1);
			const FPoseValueBundleCoWRef Result = Evaluator->GetEvaluationStack().Pop();
			const FPoseValueBundle& Pose = Result.Get();
			if (Pose.IsEmpty())
			{
				return TOptional<float>();
			}

			const TBoundValueMap<FFloatAnimationAttribute>* FloatCurves = Pose.FindFloatCurves();
			REQUIRE(FloatCurves != nullptr);

			const FAttributeSetIndex Index = FloatCurves->GetTypedSet().FindIndex(ValueAttributeName);
			REQUIRE(Index.IsValid());

			return FloatCurves->GetValue(Index).Value;
		}
	};

	// Host [ Tree: Modifier(2, Value 1) [ ModifierInput ] ] with Input = Leaf(1, Value 0)
	// The input pose carries 0 and the tree output carries 1, so the host output carries the tree weight.
	static void BuildModifiedInputGraph(FHostTestGraph& Graph, float Alpha, EUAFOverlayDisabledMode DisabledMode = EUAFOverlayDisabledMode::SkipAnimOp)
	{
		UUAFAnimTree* Tree = Graph.MakeTree(MakeModifierDesc(Graph.Log, 2, MakeModifierInputDesc(), 1.0f));
		Graph.RootDesc = MakeHostDesc(Tree, MakeLeafDesc(Graph.Log, 1, 0.0f), Alpha, DisabledMode);
	}
}

// ---------------------------------------------------------------------------
// Modifier Input without a host, and trees that an Anim Tree node cannot play
// ---------------------------------------------------------------------------

TEST_CASE("FUAFModifierInputNode.NoScopePushesTheEmptyPoseAndWarnsOnce", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	FScopedLogCounter WarningCounter(TEXT("found no Modifier Tree node"));

	FHostTestGraph Graph;
	Graph.RootDesc = MakeModifierInputDesc();
	Graph.Build();

	const TArray<FUAFAnimOp*> FirstAnimOps = Graph.Update();
	const TArray<FUAFAnimOp*> SecondAnimOps = Graph.Update();

	REQUIRE(FirstAnimOps.Num() == 1);
	REQUIRE(SecondAnimOps.Num() == 1);
	CHECK(FirstAnimOps[0] == FUAFNullAnimOp::Get());
	CHECK(SecondAnimOps[0] == FUAFNullAnimOp::Get());
	CHECK(AsModifierInput(Graph.Root.GetReference())->GetInput() == nullptr);

	// A Modifier Input node with no host never finds one later, so one warning is enough.
	CHECK_EQUAL(WarningCounter.GetNumLines(), 1);
}

TEST_CASE("FUAFAnimTreeNode.ModifierTreeInTheHostInputIsNotBuilt", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	FScopedLogCounter WarningCounter(TEXT("An Anim Tree node cannot play its anim tree"));

	// Host(Input = AnimTree(Tree2)) [ Tree1: ModifierInput ], Tree2: ModifierInput
	// A modifier tree holds only modifiers, so an Anim Tree node can only be outside it.
	// Here the Anim Tree node is in the host input.
	// Tree2 is a modifier tree, and an unhosted Anim Tree node does not play a modifier tree.
	// So the Modifier Input node of Tree2 is never built and cannot read an input.
	FHostTestGraph Graph;
	UUAFAnimTree* InnerTree = Graph.MakeTree(MakeModifierInputDesc());
	UUAFAnimTree* OuterTree = Graph.MakeTree(MakeModifierInputDesc());
	Graph.RootDesc = MakeHostDesc(OuterTree, MakeAnimTreeDesc(InnerTree));
	Graph.Build();

	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();

	REQUIRE(AnimOps.Num() == 1);
	CHECK(AnimOps[0] == FUAFNullAnimOp::Get());

	FUAFAnimNode* InnerTreeNode = Graph.GetRootHost()->GetTreeInput();
	REQUIRE(InnerTreeNode != nullptr);
	REQUIRE(InnerTreeNode->GetNumChildren() == 1);
	CHECK(Cast<FUAFModifierInputNode>(InnerTreeNode->GetChildAt(0).GetReference()) == nullptr);
	CHECK_EQUAL(WarningCounter.GetNumLines(), 1);
}

TEST_CASE("FUAFModifierInputNode.BuildsThePublishedDescInItsConstructor", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	FHostTestGraph Graph;
	UUAFAnimTree* Tree = Graph.MakeTree(MakeModifierInputDesc());
	Graph.RootDesc = MakeHostDesc(Tree, MakeLeafDesc(Graph.Log, 1));
	Graph.Build();

	// The host pushes its scope around the build of its tree, so the input exists before the first update.
	FUAFModifierInputNode* ModifierInput = AsModifierInput(GetTreeRoot(Graph.Root.GetReference()));
	REQUIRE(ModifierInput != nullptr);
	CHECK_EQUAL(Graph.Log.CountConstructed(1), 1);
	REQUIRE(ModifierInput->GetInput() != nullptr);
	CHECK(Cast<ITestLeafInterface>(ModifierInput->GetInput()) != nullptr);
	CHECK(Graph.GetRootHost()->GetTreeInput() == ModifierInput->GetInput());

	Graph.Update();

	// An update keeps the same input instance.
	FUAFAnimNode* FirstInput = ModifierInput->GetInput();
	Graph.Update();
	CHECK_EQUAL(Graph.Log.CountConstructed(1), 1);
	CHECK(ModifierInput->GetInput() == FirstInput);
}

TEST_CASE("FUAFModifierInputNode.SpawnedInputUpdatesInTheSameFrame", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	FHostTestGraph Graph;
	UUAFAnimTree* Tree = Graph.MakeTree(MakeModifierInputDesc());
	Graph.RootDesc = MakeHostDesc(Tree, MakeLeafDesc(Graph.Log, 1));
	Graph.Build();

	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();

	CHECK_EQUAL(Graph.Log.CountUpdates(1), 1);
	REQUIRE(AnimOps.Num() == 1);
	CHECK(AnimOps[0] == Graph.FindLeafPoseOp(1));
}

TEST_CASE("FUAFModifierInputNode.SpawnedInputUsesTheHostVariablesOwner", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	FHostTestGraph Graph;
	BuildModifiedInputGraph(Graph, 1.0f);
	Graph.Build();
	Graph.Update();

	const FNodeObservation* InputUpdate = Graph.Log.FindUpdate(1);
	const FNodeObservation* TreeUpdate = Graph.Log.FindUpdate(2);
	REQUIRE(InputUpdate != nullptr);
	REQUIRE(TreeUpdate != nullptr);

	// The tree reads its own variables, and the input reads the variables of the host.
	CHECK(InputUpdate->VariablesOwner == &Graph.Instance);
	CHECK(TreeUpdate->VariablesOwner != &Graph.Instance);
	CHECK(TreeUpdate->VariablesOwner != nullptr);
}

TEST_CASE("FUAFModifierInputNode.SpawnedInputSeesThePlayRateAndScopesOfTheTree", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	// The Modifier Input node gives its input only the variables owner and the weight of the host.
	// Every other context state flows from the tree around it, also the target phase that a sync leader sets.
	FHostTestGraph Graph;
	TInstancedStruct<FUAFAnimNodeDesc> TreeOutput = MakeModifierDesc(Graph.Log, 2, MakeModifierInputDesc());
	TreeOutput.GetMutable<FUAFModifierTreeTestModifierDesc>().PlayRateToPush = 2.0f;
	TreeOutput.GetMutable<FUAFModifierTreeTestModifierDesc>().ScopedTagToPush = 7;
	TreeOutput.GetMutable<FUAFModifierTreeTestModifierDesc>().TargetPhaseToSet = 0.25f;

	UUAFAnimTree* Tree = Graph.MakeTree(TreeOutput);
	Graph.RootDesc = MakeHostDesc(Tree, MakeLeafDesc(Graph.Log, 1));
	Graph.Build();
	Graph.Update();

	const FNodeObservation* InputUpdate = Graph.Log.FindUpdate(1);
	REQUIRE(InputUpdate != nullptr);
	CHECK_EQUAL(InputUpdate->PlayRate, 2.0f);
	CHECK_EQUAL(InputUpdate->ScopedTag, 7);
	REQUIRE(InputUpdate->TargetPhase.IsSet());
	CHECK(FMath::IsNearlyEqual(*InputUpdate->TargetPhase, 0.25f));
}

TEST_CASE("FUAFModifierInputNode.NullHostOwnerSkipsTheVariablesOwnerPush", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	// The context does not accept a null variables owner, so the input keeps the variables owner of the tree.
	FHostTestGraph Graph;
	Graph.bHasNullVariablesOwner = true;
	BuildModifiedInputGraph(Graph, 1.0f);
	Graph.Build();
	Graph.Update();

	const FNodeObservation* InputUpdate = Graph.Log.FindUpdate(1);
	const FNodeObservation* TreeUpdate = Graph.Log.FindUpdate(2);
	REQUIRE(InputUpdate != nullptr);
	REQUIRE(TreeUpdate != nullptr);
	CHECK(InputUpdate->VariablesOwner == TreeUpdate->VariablesOwner);
}

TEST_CASE("FUAFModifierTreeNode.VariablesOwnerIsRestoredAfterTheInputAndAfterTheHost", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	// Blend(9) [ H(Input = I1) [ T: Modifier(2) [ ModifierInput ] ], Leaf(5) ]
	// A binding resolves against the current variables owner.
	// So each node must see the variables owner of the asset that holds its desc.
	FHostTestGraph Graph;
	UUAFAnimTree* Tree = Graph.MakeTree(MakeModifierDesc(Graph.Log, 2, MakeModifierInputDesc()));
	Graph.RootDesc = MakeBlendDesc(Graph.Log, 9, { MakeHostDesc(Tree, MakeLeafDesc(Graph.Log, 1)), MakeLeafDesc(Graph.Log, 5) });
	Graph.Build();
	Graph.Update();

	const FNodeObservation* OuterBlendUpdate = Graph.Log.FindUpdate(9);
	const FNodeObservation* TreeUpdate = Graph.Log.FindUpdate(2);
	const FNodeObservation* InputUpdate = Graph.Log.FindUpdate(1);
	const FNodeObservation* SiblingUpdate = Graph.Log.FindUpdate(5);
	REQUIRE(OuterBlendUpdate != nullptr);
	REQUIRE(TreeUpdate != nullptr);
	REQUIRE(InputUpdate != nullptr);
	REQUIRE(SiblingUpdate != nullptr);
	CHECK(OuterBlendUpdate->VariablesOwner == &Graph.Instance);

	// The tree reads its own instance.
	// The graph instance hosts the tree instance, so the tree reaches the graph variables that other assets can see.
	FUAFAssetInstance* TreeInstance = TreeUpdate->VariablesOwner;
	REQUIRE(TreeInstance != nullptr);
	CHECK(TreeInstance != &Graph.Instance);
	CHECK(TreeInstance->GetAssetObject() == Tree);
	CHECK(TreeInstance->GetHost() == &Graph.Instance);

	// The input reads the graph instance, also in its constructor.
	// A node reads the variables owner in its constructor to resolve its components and to find an asset already in use.
	CHECK(InputUpdate->VariablesOwner == &Graph.Instance);
	REQUIRE(Graph.Log.ConstructionVariablesOwners.Contains(1));
	CHECK(Graph.Log.ConstructionVariablesOwners[1] == &Graph.Instance);

	// The Modifier Input node restores the tree instance after its input.
	// The graph instance is back after the host.
	REQUIRE(Graph.Log.PostUpdateVariablesOwners.Contains(2));
	CHECK(Graph.Log.PostUpdateVariablesOwners[2] == TreeInstance);
	CHECK(SiblingUpdate->VariablesOwner == &Graph.Instance);
}

TEST_CASE("FUAFModifierTreeNode.PassThroughInputUsesTheHostVariablesOwner", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	// Blend(9) [ H(no tree, Input = I1), Leaf(5) ]
	FHostTestGraph Graph;
	Graph.RootDesc = MakeBlendDesc(Graph.Log, 9, { MakeHostDesc(nullptr, MakeLeafDesc(Graph.Log, 1)), MakeLeafDesc(Graph.Log, 5) });
	Graph.Build();
	Graph.Update();

	const FNodeObservation* InputUpdate = Graph.Log.FindUpdate(1);
	const FNodeObservation* SiblingUpdate = Graph.Log.FindUpdate(5);
	REQUIRE(InputUpdate != nullptr);
	REQUIRE(SiblingUpdate != nullptr);
	CHECK(InputUpdate->VariablesOwner == &Graph.Instance);
	REQUIRE(Graph.Log.ConstructionVariablesOwners.Contains(1));
	CHECK(Graph.Log.ConstructionVariablesOwners[1] == &Graph.Instance);
	CHECK(SiblingUpdate->VariablesOwner == &Graph.Instance);
}

TEST_CASE("FUAFModifierTreeNode.NestedTreeInstanceIsHostedByTheOuterTreeInstance", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	// H1(Input = I1) [ T1: Modifier(4) [ H2(Input = Modifier(3) [ ModifierInput#a ]) [ T2: Modifier(6) [ ModifierInput#b ] ] ] ]
	// The input of H2 is in T1, so the input of H2 reads the instance of T1, not the graph instance.
	FHostTestGraph Graph;
	UUAFAnimTree* InnerTree = Graph.MakeTree(MakeModifierDesc(Graph.Log, 6, MakeModifierInputDesc()));
	UUAFAnimTree* OuterTree = Graph.MakeTree(MakeModifierDesc(Graph.Log, 4, MakeHostDesc(InnerTree, MakeModifierDesc(Graph.Log, 3, MakeModifierInputDesc()))));
	Graph.RootDesc = MakeHostDesc(OuterTree, MakeLeafDesc(Graph.Log, 1));
	Graph.Build();
	Graph.Update();

	const FNodeObservation* OuterTreeUpdate = Graph.Log.FindUpdate(4);
	const FNodeObservation* InnerTreeUpdate = Graph.Log.FindUpdate(6);
	const FNodeObservation* InnerInputUpdate = Graph.Log.FindUpdate(3);
	REQUIRE(OuterTreeUpdate != nullptr);
	REQUIRE(InnerTreeUpdate != nullptr);
	REQUIRE(InnerInputUpdate != nullptr);

	FUAFAssetInstance* OuterInstance = OuterTreeUpdate->VariablesOwner;
	FUAFAssetInstance* InnerInstance = InnerTreeUpdate->VariablesOwner;
	REQUIRE(OuterInstance != nullptr);
	REQUIRE(InnerInstance != nullptr);
	CHECK(OuterInstance->GetAssetObject() == OuterTree);
	CHECK(OuterInstance->GetHost() == &Graph.Instance);
	CHECK(InnerInstance->GetAssetObject() == InnerTree);
	CHECK(InnerInstance->GetHost() == OuterInstance);

	CHECK(InnerInputUpdate->VariablesOwner == OuterInstance);
	REQUIRE(Graph.Log.ConstructionVariablesOwners.Contains(3));
	CHECK(Graph.Log.ConstructionVariablesOwners[3] == OuterInstance);
}

TEST_CASE("FUAFModifierTreeNode.InputThatPlaysTheAssetOfTheHostIsNotBuilt", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	// AnimTree(A) [ A: H(Input = AnimTree(A)) [ T: Modifier(2) [ ModifierInput ] ] ]
	// The Modifier Input node builds the input under the instance of A.
	// So the input finds A in use and does not build A again.
	// Otherwise each new A would build a new H, and the build would not end.
	FHostTestGraph Graph;
	UUAFAnimTree* Tree = Graph.MakeTree(MakeModifierDesc(Graph.Log, 2, MakeModifierInputDesc()));
	UUAFAnimTree* OuterTree = Graph.MakeTree(MakeLeafDesc(Graph.Log, 8), EUAFAnimTreeInputKind::Standalone);
	OuterTree->NodeDesc = FUAFAnimNodeDescEx::Make(MakeHostDesc(Tree, MakeAnimTreeDesc(OuterTree)), {});
	Graph.RootDesc = MakeAnimTreeDesc(OuterTree);
	Graph.Build();
	Graph.Update();

	CHECK_EQUAL(Graph.Log.CountConstructed(2), 1);

	FUAFModifierTreeNode* Host = Cast<FUAFModifierTreeNode>(Graph.Root->GetChildAt(0).GetReference());
	REQUIRE(Host != nullptr);
	REQUIRE(Host->GetTreeInput() != nullptr);

	// The input is the Anim Tree node of A.
	// It holds the null pose node in place of a second host.
	const FUAFAnimNode* Input = Host->GetTreeInput();
	REQUIRE(Input->GetNumChildren() == 1);
	CHECK(Cast<FUAFModifierTreeNode>(Input->GetChildAt(0).GetReference()) == nullptr);
}

TEST_CASE("FUAFModifierTreeNode.TreeThatPlaysItselfIsNotBuilt", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	// H1(Input = I1) [ T: Modifier(2) [ H2(Input = ModifierInput) [ T ] ] ]
	// H2 is built under the instance of T, so H2 finds T in use and passes its input through.
	// The Anim Tree node would also refuse T and build the null pose node.
	// H2 checks first, so it passes its input through without a build.
	FScopedLogCounter WarningCounter(TEXT("is already in use higher in the graph"));

	FHostTestGraph Graph;
	UUAFAnimTree* Tree = Graph.MakeTree(MakeLeafDesc(Graph.Log, 8));
	Tree->NodeDesc = FUAFAnimNodeDescEx::Make(MakeModifierDesc(Graph.Log, 2, MakeHostDesc(Tree, MakeModifierInputDesc())), {});
	Graph.RootDesc = MakeHostDesc(Tree, MakeLeafDesc(Graph.Log, 1));
	Graph.Build();
	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();
	Graph.Update();

	CHECK_EQUAL(Graph.Log.CountConstructed(2), 1);
	CHECK(Graph.GetRootHost()->IsPlayingTree());

	FUAFAnimNode* TreeModifier = GetTreeRoot(Graph.Root.GetReference());
	REQUIRE(TreeModifier != nullptr);
	REQUIRE(TreeModifier->GetNumChildren() == 1);
	FUAFModifierTreeNode* InnerHost = Cast<FUAFModifierTreeNode>(TreeModifier->GetChildAt(0).GetReference());
	REQUIRE(InnerHost != nullptr);
	CHECK_FALSE(InnerHost->IsPlayingTree());

	// The Modifier Input node that H2 passes through reads the input of H1.
	CHECK_EQUAL(Graph.Log.CountConstructed(1), 1);
	REQUIRE(AnimOps.Num() == 2);
	CHECK(AnimOps[0] == Graph.FindLeafPoseOp(1));
	CHECK(AnimOps[1] == Graph.FindModifierPoseOp(2));

	// H2 checks the tree only when its asset changes, so a second update does not warn again.
	CHECK_EQUAL(WarningCounter.GetNumLines(), 1);
}

TEST_CASE("FUAFAnimTreeNode.TreeThatItCannotPlayIsNotBuilt", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	// Only a Modifier Tree node can play a modifier tree, and no node can play an invalid tree.
	// The Anim Tree node builds nothing from the tree, outputs the empty pose and warns once.
	for (const EUAFAnimTreeInputKind InputKind : { EUAFAnimTreeInputKind::Modifier, EUAFAnimTreeInputKind::Invalid })
	{
		FScopedLogCounter WarningCounter(TEXT("An Anim Tree node cannot play its anim tree"));

		FHostTestGraph Graph;
		UUAFAnimTree* Tree = Graph.MakeTree(MakeLeafDesc(Graph.Log, 1), InputKind);
		Graph.RootDesc = MakeAnimTreeDesc(Tree);
		Graph.Build();

		const TArray<FUAFAnimOp*> FirstAnimOps = Graph.Update();
		const TArray<FUAFAnimOp*> SecondAnimOps = Graph.Update();

		REQUIRE(FirstAnimOps.Num() == 1);
		REQUIRE(SecondAnimOps.Num() == 1);
		CHECK(FirstAnimOps[0] == FUAFNullAnimOp::Get());
		CHECK(SecondAnimOps[0] == FUAFNullAnimOp::Get());
		CHECK_EQUAL(Graph.Log.CountConstructed(1), 0);
		CHECK_EQUAL(WarningCounter.GetNumLines(), 1);
	}
}

TEST_CASE("FUAFAnimTreeNode.UnhostedStandaloneTreePushesNoScope", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	// A tree with no Modifier Input node reads no host scope, so the Anim Tree node pushes none.
	FHostTestGraph Graph;
	UUAFAnimTree* Tree = Graph.MakeTree(MakeLeafDesc(Graph.Log, 1), EUAFAnimTreeInputKind::Standalone);
	Graph.RootDesc = MakeAnimTreeDesc(Tree);
	Graph.Build();
	Graph.Update();

	const FNodeObservation* LeafUpdate = Graph.Log.FindUpdate(1);
	REQUIRE(LeafUpdate != nullptr);
	CHECK_EQUAL(LeafUpdate->NumHostInputs, INDEX_NONE);
}

TEST_CASE("FUAFAnimTreeNode.ModifierTreeOnItsOwnProducesTheEmptyPose", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	// The Anim Tree node does not build the tree, so the Modifier Input node does not warn about a missing host.
	FScopedLogCounter WarningCounter(TEXT("An Anim Tree node cannot play its anim tree"));
	FScopedLogCounter ModifierInputWarningCounter(TEXT("found no Modifier Tree node"));

	FHostTestGraph Graph;
	UUAFAnimTree* Tree = Graph.MakeTree(MakeModifierInputDesc());
	Graph.RootDesc = MakeAnimTreeDesc(Tree);
	Graph.Build();

	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();

	REQUIRE(AnimOps.Num() == 1);
	CHECK(AnimOps[0] == FUAFNullAnimOp::Get());
	CHECK_EQUAL(WarningCounter.GetNumLines(), 1);
	CHECK_EQUAL(ModifierInputWarningCounter.GetNumLines(), 0);
}

namespace UE::UAF::ModifierTreeTests
{
	// Whether code with no special access can build a node with these arguments.
	// A new-expression does not need the protected destructor of an anim node, so only the access to the constructor decides.
	template<typename NodeType, typename... ArgTypes>
	concept CCanNewWith = requires(ArgTypes&&... Args) { new NodeType(Forward<ArgTypes>(Args)...); };

	// Whether code with no special access can make a value of this type with no arguments.
	template<typename ValueType>
	concept CCanMakeDefault = requires { ValueType(); } || requires { ValueType{}; };
}

TEST_CASE("FUAFAnimTreeNode.OnlyTheModifierTreeNodeCanBuildAHostedTree", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	// A hosted Anim Tree node plays a modifier tree, and the Modifier Input node of that tree reads the input of the nearest host.
	// Only the Modifier Tree node may build one, so other code must not make the key or call the constructor with the bool.
	// The public constructor must stay reachable, so that the two checks after it fail only through access.
	STATIC_REQUIRE(CCanNewWith<FUAFAnimTreeNode, FUAFAnimGraphUpdateContext&, const UUAFAnimTree*>);
	STATIC_REQUIRE_FALSE(CCanNewWith<FUAFAnimTreeNode, FUAFAnimGraphUpdateContext&, const UUAFAnimTree*, bool>);
	STATIC_REQUIRE_FALSE(CCanMakeDefault<FUAFAnimTreeNode::FHostedModifierTreeKey>);
}

// ---------------------------------------------------------------------------
// Modifier Tree node: output modes and evaluation
// ---------------------------------------------------------------------------

TEST_CASE("FUAFModifierTreeNode.FullWeightOutputsTheTree", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	FMemMark MemMark(FMemStack::Get());
	FValueEvaluatorFixture Evaluator;
	REQUIRE(Evaluator.Setup());

	FHostTestGraph Graph;
	BuildModifiedInputGraph(Graph, 1.0f);
	Graph.Build();

	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();

	// At full weight, the host makes no input copy and no blend.
	REQUIRE(AnimOps.Num() == 2);
	CHECK(AnimOps[0] == Graph.FindLeafPoseOp(1));
	CHECK(AnimOps[1] == Graph.FindModifierPoseOp(2));

	const TOptional<float> Value = Evaluator.Evaluate(AnimOps);
	REQUIRE(Value.IsSet());
	CHECK(FMath::IsNearlyEqual(*Value, 1.0f));
}

TEST_CASE("FUAFModifierTreeNode.PartialWeightBlendsTheInputCopyAgainstTheTreeOutput", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	FMemMark MemMark(FMemStack::Get());
	FValueEvaluatorFixture Evaluator;
	REQUIRE(Evaluator.Setup());

	// At 0.5 both blend orders give the same pose.
	// At 0.25 an inverted blend gives 0.75, so the test catches it.
	FHostTestGraph Graph;
	BuildModifiedInputGraph(Graph, 0.25f);
	Graph.Build();

	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();
	const TArray<const FUAFAnimOp*> FlatAnimOps = Flatten(AnimOps);

	// The input runs first, then the Modifier Input node copies and caches it, and then the tree runs.
	// Last, the host pushes the cached copy and blends.
	const TArray<const UScriptStruct*> ExpectedStructs = {
		FUAFAnimOp::StaticStruct(),
		FUAFDuplicatePoseAnimOp::StaticStruct(),
		FUAFPopAndCachePoseAnimOp::StaticStruct(),
		FUAFAnimOp::StaticStruct(),
		FUAFPushCachedPoseAnimOp::StaticStruct(),
		FUAFBlendTwoAnimOp::StaticStruct(),
	};
	CHECK((GetStructs(FlatAnimOps) == ExpectedStructs));

	// The blend pops B, the input copy, first.
	// Its alpha is the weight of B.
	const FUAFAnimOp* BlendAnimOp = FindAnimOp(FlatAnimOps, FUAFBlendTwoAnimOp::StaticStruct());
	REQUIRE(BlendAnimOp != nullptr);
	CHECK(FMath::IsNearlyEqual(ReadAnimOpProperty<float>(*BlendAnimOp, TEXT("DesiredInterpolationAlpha"), -1.0f), 0.75f));
	CHECK_EQUAL(ReadAnimOpProperty<uint8>(*BlendAnimOp, TEXT("BlendOption"), MAX_uint8), static_cast<uint8>(EAlphaBlendOption::Linear));

	// lerp(P_in, P_out, w) = lerp(0, 1, 0.25)
	const TOptional<float> Value = Evaluator.Evaluate(AnimOps);
	REQUIRE(Value.IsSet());
	CHECK(FMath::IsNearlyEqual(*Value, 0.25f, 0.001f));
}

TEST_CASE("FUAFModifierTreeNode.CurveKeepsBothPoses", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	FMemMark MemMark(FMemStack::Get());
	FValueEvaluatorFixture Evaluator;
	REQUIRE(Evaluator.Setup());

	TStrongObjectPtr<UAbstractSkeletonLabelCollection> Collection(NewObject<UAbstractSkeletonLabelCollection>());
	REQUIRE(Collection->AddLabel(AlphaAttributeName, FFloatAnimationAttribute::StaticStruct()));
	REQUIRE(Collection->GetLabels().Num() == 1);

	// The input carries the curve at 0.25 and the tree output carries it at 0.9.
	// The host must read the curve from the input copy, input B of the blend, and that gives 0.25.
	// A read from the tree output gives 0.9.
	FHostTestGraph Graph;
	UUAFAnimTree* Tree = Graph.MakeTree(MakeModifierDesc(Graph.Log, 2, MakeModifierInputDesc(), 1.0f, 0.9f));
	Graph.RootDesc = MakeHostDesc(Tree, MakeLeafDesc(Graph.Log, 1, 0.0f, 0.25f));
	Graph.GetRootHostDesc().AlphaInputType = EAnimAlphaInputType::Curve;
	Graph.GetRootHostDesc().AlphaAttribute.LabelReference = FUAFLabelReference(Collection.Get(), Collection->GetLabels()[0].Guid);
	Graph.Build();

	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();
	const TArray<const FUAFAnimOp*> FlatAnimOps = Flatten(AnimOps);

	// The curve is unknown during the update, so both poses must exist.
	CHECK_FALSE(Graph.GetRootHost()->GetOverlayWeight().IsSet());
	CHECK_EQUAL(CountStruct(FlatAnimOps, FUAFPopAndCachePoseAnimOp::StaticStruct()), 1);
	CHECK_EQUAL(CountStruct(FlatAnimOps, FUAFPushCachedPoseAnimOp::StaticStruct()), 1);

	const FUAFAnimOp* BlendAnimOp = FindAnimOp(FlatAnimOps, FUAFBlendTwoAnimOp::StaticStruct());
	REQUIRE(BlendAnimOp != nullptr);
	CHECK_EQUAL(ReadAnimOpProperty<FName>(*BlendAnimOp, TEXT("AlphaSourceCurveName"), NAME_None), AlphaAttributeName);
	CHECK_EQUAL(ReadAnimOpProperty<int8>(*BlendAnimOp, TEXT("AlphaCurveInputIndex"), INDEX_NONE), 1);

	const TOptional<float> Value = Evaluator.Evaluate(AnimOps);
	REQUIRE(Value.IsSet());
	CHECK(FMath::IsNearlyEqual(*Value, 0.25f, 0.001f));
}

TEST_CASE("FUAFModifierTreeNode.UnsetCurveAttributeOutputsTheInput", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	FMemMark MemMark(FMemStack::Get());
	FValueEvaluatorFixture Evaluator;
	REQUIRE(Evaluator.Setup());

	// The host warns about the unset label.
	// This test sets up the unset label on purpose, so keep the warning out of the log.
	FLogScopedVerbosityOverride AnimLogSuppressor(&LogAnimation, ELogVerbosity::Error);

	// The host uses Curve mode with no attribute label.
	// The blend then falls back to its alpha, and the alpha is the weight of the input copy.
	// The alpha must be 1, so that the host outputs its input, as an inactive overlay does.
	// The input carries 0 and the tree output carries 1.
	FHostTestGraph Graph;
	BuildModifiedInputGraph(Graph, 1.0f);
	Graph.GetRootHostDesc().AlphaInputType = EAnimAlphaInputType::Curve;
	Graph.Build();

	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();

	const FUAFAnimOp* BlendAnimOp = FindAnimOp(Flatten(AnimOps), FUAFBlendTwoAnimOp::StaticStruct());
	REQUIRE(BlendAnimOp != nullptr);
	CHECK_EQUAL(ReadAnimOpProperty<FName>(*BlendAnimOp, TEXT("AlphaSourceCurveName"), NAME_None), FName(NAME_None));
	CHECK_EQUAL(ReadAnimOpProperty<float>(*BlendAnimOp, TEXT("DesiredInterpolationAlpha"), -1.0f), 1.0f);

	const TOptional<float> Value = Evaluator.Evaluate(AnimOps);
	REQUIRE(Value.IsSet());
	CHECK(FMath::IsNearlyEqual(*Value, 0.0f, 0.001f));
}

TEST_CASE("FUAFModifierTreeNode.ZeroWeightSkipRunsOnlyTheInput", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	FMemMark MemMark(FMemStack::Get());
	FValueEvaluatorFixture Evaluator;
	REQUIRE(Evaluator.Setup());

	FHostTestGraph Graph;
	BuildModifiedInputGraph(Graph, 0.0f, EUAFOverlayDisabledMode::SkipAnimOp);
	Graph.Build();

	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();

	// The list holds every AnimOp: the entry skip of the host, the input, the exit skip of the Modifier Input, the tree.
	// The entry skip lands on the input, and the exit skip jumps over the tree to the end.
	REQUIRE(AnimOps.Num() == 4);
	CHECK(AnimOps[0]->IsSkipAnimOp());
	CHECK(AnimOps[1] == Graph.FindLeafPoseOp(1));
	CHECK(AnimOps[2]->IsSkipAnimOp());
	CHECK(AnimOps[3] == Graph.FindModifierPoseOp(2));
	CHECK_EQUAL(static_cast<const FUAFSkipAnimOp*>(AnimOps[0])->GetNumAnimOpsToSkip(), 0);
	CHECK_EQUAL(static_cast<const FUAFSkipAnimOp*>(AnimOps[2])->GetNumAnimOpsToSkip(), 1);

	// Only the input runs.
	const TArray<FUAFAnimOp*> ExecutedAnimOps = GetExecutedAnimOps(AnimOps);
	REQUIRE(ExecutedAnimOps.Num() == 1);
	CHECK(ExecutedAnimOps[0] == Graph.FindLeafPoseOp(1));

	const TOptional<float> Value = Evaluator.Evaluate(AnimOps);
	REQUIRE(Value.IsSet());
	CHECK(FMath::IsNearlyEqual(*Value, 0.0f));
}

TEST_CASE("FUAFModifierTreeNode.ZeroWeightSkipStillUpdatesTheTree", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	FHostTestGraph Graph;
	BuildModifiedInputGraph(Graph, 0.0f, EUAFOverlayDisabledMode::SkipAnimOp);
	Graph.Build();
	Graph.Update();

	// The tree and the input update also when the host skips.
	// Only the AnimOps of the tree do not run.
	CHECK_EQUAL(Graph.Log.CountUpdates(2), 1);
	CHECK_EQUAL(Graph.Log.CountUpdates(1), 1);
}

TEST_CASE("FUAFModifierTreeNode.ZeroWeightEvaluateAndDiscardOutputsTheInput", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	FMemMark MemMark(FMemStack::Get());
	FValueEvaluatorFixture Evaluator;
	REQUIRE(Evaluator.Setup());

	FHostTestGraph Graph;
	BuildModifiedInputGraph(Graph, 0.0f, EUAFOverlayDisabledMode::EvaluateAndDiscard);
	Graph.Build();

	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();

	// The tree emits all its AnimOps.
	// Then the host pops the tree output and pushes the cached input copy.
	const TArray<const UScriptStruct*> ExpectedStructs = {
		FUAFAnimOp::StaticStruct(),
		FUAFDuplicatePoseAnimOp::StaticStruct(),
		FUAFPopAndCachePoseAnimOp::StaticStruct(),
		FUAFAnimOp::StaticStruct(),
		FUAFPopPoseAnimOp::StaticStruct(),
		FUAFPushCachedPoseAnimOp::StaticStruct(),
	};
	CHECK((GetStructs(Flatten(AnimOps)) == ExpectedStructs));

	const TOptional<float> Value = Evaluator.Evaluate(AnimOps);
	REQUIRE(Value.IsSet());
	CHECK(FMath::IsNearlyEqual(*Value, 0.0f));
}

// ---------------------------------------------------------------------------
// Modifier Tree node: weights
// ---------------------------------------------------------------------------

TEST_CASE("FUAFModifierTreeNode.TreeWeightIsHostTimesW", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	FHostTestGraph Graph;
	BuildModifiedInputGraph(Graph, 0.25f);
	Graph.Build();
	Graph.Update();

	const FNodeObservation* TreeUpdate = Graph.Log.FindUpdate(2);
	REQUIRE(TreeUpdate != nullptr);
	CHECK(FMath::IsNearlyEqual(TreeUpdate->TotalWeight, 0.25f));
}

TEST_CASE("FUAFModifierTreeNode.InputWeightIsTheHostWeight", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	// Blend(Host 0.5, Leaf 0.5), Host(w) [ Tree: Modifier [ ModifierInput ] ]
	// The input reaches the host output with 1 - w through the host blend, and with w through the tree.
	// A modifier does not change the weight.
	// So the input weight is the host weight 0.5 for every w, and the tree weight is 0.5 * w.
	struct FWeightRow
	{
		float Alpha;
		EUAFOverlayDisabledMode DisabledMode;
	};

	const FWeightRow Rows[] = {
		{ 1.0f, EUAFOverlayDisabledMode::SkipAnimOp },
		{ 0.25f, EUAFOverlayDisabledMode::SkipAnimOp },
		{ 0.0f, EUAFOverlayDisabledMode::SkipAnimOp },
		{ 0.0f, EUAFOverlayDisabledMode::EvaluateAndDiscard },
	};

	for (const FWeightRow& Row : Rows)
	{
		CAPTURE(Row.Alpha, static_cast<int32>(Row.DisabledMode));

		FHostTestGraph Graph;
		UUAFAnimTree* Tree = Graph.MakeTree(MakeModifierDesc(Graph.Log, 2, MakeModifierInputDesc()));
		Graph.RootDesc = MakeBlendDesc(Graph.Log, 9, { MakeHostDesc(Tree, MakeLeafDesc(Graph.Log, 1), Row.Alpha, Row.DisabledMode), MakeLeafDesc(Graph.Log, 4) }, { 0.5f, 0.5f });
		Graph.Build();
		Graph.Update();

		const FNodeObservation* TreeUpdate = Graph.Log.FindUpdate(2);
		const FNodeObservation* InputUpdate = Graph.Log.FindUpdate(1);
		REQUIRE(TreeUpdate != nullptr);
		REQUIRE(InputUpdate != nullptr);
		CHECK(FMath::IsNearlyEqual(TreeUpdate->TotalWeight, 0.5f * Row.Alpha));
		CHECK(FMath::IsNearlyEqual(InputUpdate->TotalWeight, 0.5f));
	}
}

TEST_CASE("FUAFModifierTreeNode.NestedInputWeightIsTheOuterHostWeight", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	// H1(w = 0.5, Input = I1) [ T1: H2(w = 0.5, Input = ModifierInput#a) [ T2: Modifier(6) [ ModifierInput#b ] ] ]
	// H2 updates at 0.5 and T2 updates at 0.25.
	// ModifierInput#b gives ModifierInput#a the weight of H2, and ModifierInput#a gives I1 the weight of H1.
	FHostTestGraph Graph;
	UUAFAnimTree* InnerTree = Graph.MakeTree(MakeModifierDesc(Graph.Log, 6, MakeModifierInputDesc()));
	UUAFAnimTree* OuterTree = Graph.MakeTree(MakeHostDesc(InnerTree, MakeModifierInputDesc(), 0.5f));
	Graph.RootDesc = MakeHostDesc(OuterTree, MakeLeafDesc(Graph.Log, 1), 0.5f);
	Graph.Build();
	Graph.Update();

	const FNodeObservation* InnerTreeUpdate = Graph.Log.FindUpdate(6);
	const FNodeObservation* InputUpdate = Graph.Log.FindUpdate(1);
	REQUIRE(InnerTreeUpdate != nullptr);
	REQUIRE(InputUpdate != nullptr);
	CHECK(FMath::IsNearlyEqual(InnerTreeUpdate->TotalWeight, 0.25f));
	CHECK(FMath::IsNearlyEqual(InputUpdate->TotalWeight, 1.0f));
}

// ---------------------------------------------------------------------------
// Modifier Tree node: nested hosts
// ---------------------------------------------------------------------------

TEST_CASE("FUAFModifierTreeNode.NestedHostsEvaluateEveryWeightRow", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	// H1(Input = I1, Value 0) [ T1: H2(Input = ModifierInput#a) [ T2: Modifier(Value 1) [ ModifierInput#b ] ] ]
	// Only T2 modifies the pose, so H2 outputs w2 and H1 outputs w1 * w2.
	// Skip and Discard both have a weight of 0.
	struct FHostRow
	{
		const TCHAR* Name;
		float Alpha;
		EUAFOverlayDisabledMode DisabledMode;
	};

	const FHostRow Rows[] = {
		{ TEXT("Full"), 1.0f, EUAFOverlayDisabledMode::SkipAnimOp },
		{ TEXT("Partial"), 0.25f, EUAFOverlayDisabledMode::SkipAnimOp },
		{ TEXT("Skip"), 0.0f, EUAFOverlayDisabledMode::SkipAnimOp },
		{ TEXT("Discard"), 0.0f, EUAFOverlayDisabledMode::EvaluateAndDiscard },
	};

	FMemMark MemMark(FMemStack::Get());

	for (const FHostRow& OuterRow : Rows)
	{
		for (const FHostRow& InnerRow : Rows)
		{
			const FString RowName = FString::Printf(TEXT("H1 %s, H2 %s"), OuterRow.Name, InnerRow.Name);
			INFO(TCHAR_TO_UTF8(*RowName));

			FValueEvaluatorFixture Evaluator;
			REQUIRE(Evaluator.Setup());

			FScopedLogCounter MissingPoseCounter(TEXT("No pose is cached under"));
			FScopedLogCounter DuplicateWriteCounter(TEXT("has already been written this frame"));

			FHostTestGraph Graph;
			UUAFAnimTree* InnerTree = Graph.MakeTree(MakeModifierDesc(Graph.Log, 6, MakeModifierInputDesc(), 1.0f));
			UUAFAnimTree* OuterTree = Graph.MakeTree(MakeHostDesc(InnerTree, MakeModifierInputDesc(), InnerRow.Alpha, InnerRow.DisabledMode));
			Graph.RootDesc = MakeHostDesc(OuterTree, MakeLeafDesc(Graph.Log, 1, 0.0f), OuterRow.Alpha, OuterRow.DisabledMode);
			Graph.Build();

			// UpdateGraph has an ensure that one pose remains, and Evaluate has a REQUIRE for it.
			const TArray<FUAFAnimOp*> AnimOps = Graph.Update();
			CHECK_EQUAL(Graph.Log.CountConstructed(1), 1);

			const TOptional<float> Value = Evaluator.Evaluate(AnimOps);
			REQUIRE(Value.IsSet());
			CHECK(FMath::IsNearlyEqual(*Value, OuterRow.Alpha * InnerRow.Alpha, 0.001f));
			CHECK_EQUAL(MissingPoseCounter.GetNumLines(), 0);
			CHECK_EQUAL(DuplicateWriteCounter.GetNumLines(), 0);
		}
	}
}

TEST_CASE("FUAFModifierTreeNode.CurveModeWeightsAreTheHostWeight", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	TStrongObjectPtr<UAbstractSkeletonLabelCollection> Collection(NewObject<UAbstractSkeletonLabelCollection>());
	REQUIRE(Collection->AddLabel(AlphaAttributeName, FFloatAnimationAttribute::StaticStruct()));
	REQUIRE(Collection->GetLabels().Num() == 1);

	// Blend(Host 0.5, Leaf 0.5), Host(Curve) [ Tree: Modifier [ ModifierInput ] ]
	// The curve is unknown during the update, so the tree updates at the host weight.
	// The input gets the host weight, as in every other mode.
	FHostTestGraph Graph;
	UUAFAnimTree* Tree = Graph.MakeTree(MakeModifierDesc(Graph.Log, 2, MakeModifierInputDesc()));
	TInstancedStruct<FUAFAnimNodeDesc> HostDesc = MakeHostDesc(Tree, MakeLeafDesc(Graph.Log, 1));
	HostDesc.GetMutable<FUAFModifierTreeNodeDesc>().AlphaInputType = EAnimAlphaInputType::Curve;
	HostDesc.GetMutable<FUAFModifierTreeNodeDesc>().AlphaAttribute.LabelReference = FUAFLabelReference(Collection.Get(), Collection->GetLabels()[0].Guid);
	Graph.RootDesc = MakeBlendDesc(Graph.Log, 9, { HostDesc, MakeLeafDesc(Graph.Log, 4) }, { 0.5f, 0.5f });
	Graph.Build();
	Graph.Update();

	const FNodeObservation* TreeUpdate = Graph.Log.FindUpdate(2);
	const FNodeObservation* InputUpdate = Graph.Log.FindUpdate(1);
	REQUIRE(TreeUpdate != nullptr);
	REQUIRE(InputUpdate != nullptr);
	CHECK(FMath::IsNearlyEqual(TreeUpdate->TotalWeight, 0.5f));
	CHECK(FMath::IsNearlyEqual(InputUpdate->TotalWeight, 0.5f));
}

TEST_CASE("FUAFModifierTreeNode.NestedSkipAnimOpEmitsOnePose", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	// H1(w = 0, Skip, Input = I1) [ T1: Modifier(4) [ H2(w = 0, Skip, Input = ModifierInput#a) [ T2: Modifier(6) [ ModifierInput#b ] ] ] ]
	// H2 is in the skipped tree of H1, so the skips of H2 never run.
	// The entry skip of H1 lands on I1, and the exit skip of ModifierInput#a jumps to the end.
	// So only I1 runs and the evaluation leaves one pose.
	FHostTestGraph Graph;
	UUAFAnimTree* InnerTree = Graph.MakeTree(MakeModifierDesc(Graph.Log, 6, MakeModifierInputDesc()));
	UUAFAnimTree* OuterTree = Graph.MakeTree(MakeModifierDesc(Graph.Log, 4, MakeHostDesc(InnerTree, MakeModifierInputDesc(), 0.0f)));
	Graph.RootDesc = MakeHostDesc(OuterTree, MakeLeafDesc(Graph.Log, 1), 0.0f);
	Graph.Build();

	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();

	// Both trees still update.
	CHECK_EQUAL(Graph.Log.CountUpdates(4), 1);
	CHECK_EQUAL(Graph.Log.CountUpdates(6), 1);

	const TArray<FUAFAnimOp*> ExecutedAnimOps = GetExecutedAnimOps(AnimOps);
	REQUIRE(ExecutedAnimOps.Num() == 1);
	CHECK(ExecutedAnimOps[0] == Graph.FindLeafPoseOp(1));

	// H1 and H2 each have two skips: an entry skip and the exit skip of their Modifier Input node.
	CHECK_EQUAL(GetSkipAnimOps(AnimOps).Num(), 4);
}

TEST_CASE("FUAFModifierTreeNode.InterfaceQueryReachesTheTreeInput", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	FHostTestGraph Graph;
	BuildModifiedInputGraph(Graph, 1.0f);
	Graph.Build();

	// The input exists as soon as the host exists.
	// So an interface query right after the build reaches the input.
	ITestLeafInterface* FoundAfterBuild = Graph.Root->FindInterface<ITestLeafInterface>();
	REQUIRE(FoundAfterBuild != nullptr);
	CHECK_EQUAL(FoundAfterBuild->GetTag(), 1);

	Graph.Update();

	ITestLeafInterface* Found = Graph.Root->FindInterface<ITestLeafInterface>();
	REQUIRE(Found != nullptr);
	CHECK(Found == FoundAfterBuild);
	CHECK(Found == Cast<ITestLeafInterface>(Graph.GetRootHost()->GetTreeInput()));

	// The host is a modifier, so a StopAtNonModifier search walks past it.
	CHECK(Graph.Root->IsModifier());
	CHECK(Graph.Root->FindInterface<ITestLeafInterface>(EUAFAnimNodeSearchMode::StopAtNonModifier) == Found);
}

TEST_CASE("FUAFModifierTreeNode.DestructionReleasesTheTreeInputWithNoEnsure", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	// The host holds the tree input outside its children.
	// A release in the host destructor fails an ensure when the update context processes its destruction queue.
	// An ensure fails this test.
	FHostTestGraph Graph;
	BuildModifiedInputGraph(Graph, 0.5f);
	Graph.Build();
	Graph.Update();

	REQUIRE(Graph.GetRootHost()->GetTreeInput() != nullptr);

	Graph.Destroy();

	CHECK_EQUAL(Graph.Log.CountConstructed(1), 1);
	CHECK_EQUAL(Graph.Log.CountDestroyed(1), 1);
	CHECK_EQUAL(Graph.Log.CountDestroyed(2), 1);
}

// ---------------------------------------------------------------------------
// Modifier Tree node: nesting
// ---------------------------------------------------------------------------

TEST_CASE("FUAFModifierTreeNode.NestingTwoLevels", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	// H1(Input = I1) [ T1: H2(Input = ModifierInput#a) [ T2: Modifier [ ModifierInput#b ] ] ]
	// ModifierInput#b finds H2, pushes the scope of H1 again, and builds ModifierInput#a.
	// ModifierInput#a finds H1 and builds I1.
	FHostTestGraph Graph;
	UUAFAnimTree* InnerTree = Graph.MakeTree(MakeModifierDesc(Graph.Log, 6, MakeModifierInputDesc()));
	UUAFAnimTree* OuterTree = Graph.MakeTree(MakeHostDesc(InnerTree, MakeModifierInputDesc()));
	Graph.RootDesc = MakeHostDesc(OuterTree, MakeLeafDesc(Graph.Log, 1));
	Graph.Build();

	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();

	CHECK_EQUAL(Graph.Log.CountConstructed(1), 1);

	const FNodeObservation* InputUpdate = Graph.Log.FindUpdate(1);
	REQUIRE(InputUpdate != nullptr);
	CHECK(InputUpdate->VariablesOwner == &Graph.Instance);

	// H1 found no scope above it, so ModifierInput#a puts a barrier around I1.
	CHECK_EQUAL(InputUpdate->NumHostInputs, 0);

	REQUIRE(AnimOps.Num() == 2);
	CHECK(AnimOps[0] == Graph.FindLeafPoseOp(1));
	CHECK(AnimOps[1] == Graph.FindModifierPoseOp(6));
}

TEST_CASE("FUAFModifierTreeNode.NestedTreeSwapRebuildsTheOuterInput", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	// H1(Input = I1) [ T1: H2(Input = ModifierInput#a) [ T2: Modifier(6) [ ModifierInput#b ] ] ]
	// H2 swaps T2 for T3 during the update of H1.
	// The Modifier Input node of T3 builds a new ModifierInput#a.
	// The new ModifierInput#a claims the scope of H1 when it is built and again when it updates, and it builds a new I1.
	FHostTestGraph Graph;
	UUAFAnimTree* InnerTree = Graph.MakeTree(MakeModifierDesc(Graph.Log, 6, MakeModifierInputDesc()));
	UUAFAnimTree* SwappedInnerTree = Graph.MakeTree(MakeModifierDesc(Graph.Log, 7, MakeModifierInputDesc()));
	UUAFAnimTree* OuterTree = Graph.MakeTree(MakeHostDesc(InnerTree, MakeModifierInputDesc()));
	Graph.RootDesc = MakeHostDesc(OuterTree, MakeLeafDesc(Graph.Log, 1));
	Graph.Build();
	Graph.Update();

	FUAFAnimNode* FirstInput = Graph.GetRootHost()->GetTreeInput();
	REQUIRE(FirstInput != nullptr);
	CHECK_EQUAL(Graph.Log.CountConstructed(1), 1);

	// H2 reads its desc from T1, so a change to that desc stands in for a binding.
	const_cast<TInstancedStruct<FUAFAnimNodeDesc>&>(OuterTree->NodeDesc.Get()).GetMutable<FUAFModifierTreeNodeDesc>().AnimTree.SetConstantValue(SwappedInnerTree);
	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();

	// I1 is inside the subtree that H2 rebuilt, so I1 restarts, and H1 follows the new I1 instance.
	CHECK_EQUAL(Graph.Log.CountConstructed(1), 2);
	CHECK_EQUAL(Graph.Log.CountDestroyed(1), 1);
	FUAFAnimNode* SecondInput = Graph.GetRootHost()->GetTreeInput();
	REQUIRE(SecondInput != nullptr);
	CHECK(SecondInput != FirstInput);
	CHECK(Graph.Root->FindInterface<ITestLeafInterface>() == Cast<ITestLeafInterface>(SecondInput));

	REQUIRE(AnimOps.Num() == 2);
	CHECK(AnimOps[0] == Graph.FindLeafPoseOp(1));
	CHECK(AnimOps[1] == Graph.FindModifierPoseOp(7));
}

TEST_CASE("FUAFModifierTreeNode.NestingThreeLevels", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	// H1(Input = I1) [ T1: H2(Input = ModifierInput#a) [ T2: H3(Input = ModifierInput#b) [ T3: ModifierInput#c ] ] ]
	FHostTestGraph Graph;
	UUAFAnimTree* Tree3 = Graph.MakeTree(MakeModifierInputDesc());
	UUAFAnimTree* Tree2 = Graph.MakeTree(MakeHostDesc(Tree3, MakeModifierInputDesc()));
	UUAFAnimTree* Tree1 = Graph.MakeTree(MakeHostDesc(Tree2, MakeModifierInputDesc()));
	Graph.RootDesc = MakeHostDesc(Tree1, MakeLeafDesc(Graph.Log, 1));
	Graph.Build();

	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();

	CHECK_EQUAL(Graph.Log.CountConstructed(1), 1);

	const FNodeObservation* InputUpdate = Graph.Log.FindUpdate(1);
	REQUIRE(InputUpdate != nullptr);
	CHECK(InputUpdate->VariablesOwner == &Graph.Instance);

	// H1 found no scope above it, so ModifierInput#a puts a barrier around I1.
	CHECK_EQUAL(InputUpdate->NumHostInputs, 0);

	REQUIRE(AnimOps.Num() == 1);
	CHECK(AnimOps[0] == Graph.FindLeafPoseOp(1));
}

TEST_CASE("FUAFModifierTreeNode.AssetPlayerInTheInputDoesNotBuildAModifierTree", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	// The asset player builds anim trees through the factory that this module registers.
	FModuleManager::Get().LoadModule(TEXT("UAFAnimNode"));

	// H1(Input = AssetPlayer(T2)) [ T1: Modifier(2) [ ModifierInput#a ] ], T2: ModifierInput#x
	// The asset player plays T2 through an unhosted Anim Tree node.
	// An unhosted Anim Tree node does not build a modifier tree, so ModifierInput#x does not exist and cannot read an input.
	FHostTestGraph Graph;
	UUAFAnimTree* PlayedTree = Graph.MakeTree(MakeModifierInputDesc());

	TInstancedStruct<FUAFAnimNodeDesc> AssetPlayerDesc;
	AssetPlayerDesc.InitializeAs<FUAFAssetPlayerNodeDesc>();
	AssetPlayerDesc.GetMutable<FUAFAssetPlayerNodeDesc>().Asset.SetConstantValue(PlayedTree);

	UUAFAnimTree* Tree = Graph.MakeTree(MakeModifierDesc(Graph.Log, 2, MakeModifierInputDesc()));
	Graph.RootDesc = MakeHostDesc(Tree, AssetPlayerDesc);
	Graph.Build();
	Graph.Update();

	CHECK(Graph.GetRootHost()->IsPlayingTree());

	// The asset player made an Anim Tree node, not the null pose node that is its fallback.
	FUAFAnimNode* PlayedTreeNode = Graph.GetRootHost()->GetTreeInput();
	REQUIRE(PlayedTreeNode != nullptr);
	REQUIRE(PlayedTreeNode->GetNumChildren() == 1);

	FUAFAnimNode* PlayedTreeRoot = PlayedTreeNode->GetChildAt(0).GetReference();
	CHECK(Cast<FUAFModifierInputNode>(PlayedTreeRoot) == nullptr);
	CHECK(PlayedTreeRoot->GetPostAnimOp() == FUAFNullAnimOp::Get());
}

TEST_CASE("FUAFModifierTreeNode.TwoSiblingHostsWriteTwoCachedPosesInOnePass", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	FMemMark MemMark(FMemStack::Get());
	FValueEvaluatorFixture Evaluator;
	REQUIRE(Evaluator.Setup());

	FScopedLogCounter DuplicateWriteCounter(TEXT("has already been written this frame"));
	FScopedLogCounter MissingPoseCounter(TEXT("No pose is cached under"));

	// Blend(HostA(w = 0.25), HostB(w = 0.75))
	// The blend keeps the pose of HostA.
	FHostTestGraph Graph;
	UUAFAnimTree* TreeA = Graph.MakeTree(MakeModifierDesc(Graph.Log, 2, MakeModifierInputDesc(), 1.0f));
	UUAFAnimTree* TreeB = Graph.MakeTree(MakeModifierDesc(Graph.Log, 4, MakeModifierInputDesc(), 1.0f));
	Graph.RootDesc = MakeBlendDesc(Graph.Log, 9, {
		MakeHostDesc(TreeA, MakeLeafDesc(Graph.Log, 1, 0.0f), 0.25f),
		MakeHostDesc(TreeB, MakeLeafDesc(Graph.Log, 3, 0.0f), 0.75f) });
	Graph.Build();

	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();
	CHECK_EQUAL(CountStruct(Flatten(AnimOps), FUAFPopAndCachePoseAnimOp::StaticStruct()), 2);

	const TOptional<float> Value = Evaluator.Evaluate(AnimOps);
	REQUIRE(Value.IsSet());
	CHECK(FMath::IsNearlyEqual(*Value, 0.25f, 0.001f));

	CHECK_EQUAL(DuplicateWriteCounter.GetNumLines(), 0);
	CHECK_EQUAL(MissingPoseCounter.GetNumLines(), 0);
}

// ---------------------------------------------------------------------------
// Modifier Tree node: the bindable asset and the runtime guards
// ---------------------------------------------------------------------------

TEST_CASE("FUAFModifierTreeNodeDesc.ReportsItsAnimTreeAsTheAsset", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	// The asset selector of a node and the details panel read the tree through this interface.
	TStrongObjectPtr<UUAFAnimTree> Tree(NewObject<UUAFAnimTree>(GetTransientPackage()));
	FUAFModifierTreeNodeDesc Desc;
	Desc.AnimTree.SetConstantValue(Tree.Get());

	const IUAFAnimNodeDescHasAsset* HasAsset = Cast<IUAFAnimNodeDescHasAsset>(static_cast<const FUAFAnimNodeDesc*>(&Desc));
	REQUIRE(HasAsset != nullptr);
	CHECK(HasAsset->GetAsset() == Tree.Get());
	CHECK(FUAFModifierTreeNodeDesc::StaticStruct()->FindPropertyByName(HasAsset->GetAssetPropertyName()) != nullptr);
}

TEST_CASE("FUAFModifierTreeNode.NullAssetIsAPassThroughModifier", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	FHostTestGraph Graph;
	Graph.RootDesc = MakeHostDesc(nullptr, MakeLeafDesc(Graph.Log, 1));
	Graph.Build();

	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();

	CHECK_FALSE(Graph.GetRootHost()->IsPlayingTree());
	REQUIRE(AnimOps.Num() == 1);
	CHECK(AnimOps[0] == Graph.FindLeafPoseOp(1));

	// A pass-through host wraps its input as any modifier does.
	CHECK(Graph.Root->IsModifier());
	ITestLeafInterface* Found = Graph.Root->FindInterface<ITestLeafInterface>();
	REQUIRE(Found != nullptr);
	CHECK_EQUAL(Found->GetTag(), 1);
}

TEST_CASE("FUAFModifierTreeNode.StandaloneAssetIsAPassThroughModifier", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	FHostTestGraph Graph;
	UUAFAnimTree* Tree = Graph.MakeTree(MakeModifierDesc(Graph.Log, 2, MakeModifierInputDesc()), EUAFAnimTreeInputKind::Standalone);
	Graph.RootDesc = MakeHostDesc(Tree, MakeLeafDesc(Graph.Log, 1));
	Graph.Build();

	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();

	CHECK_FALSE(Graph.GetRootHost()->IsPlayingTree());
	CHECK_EQUAL(Graph.Log.CountConstructed(2), 0);
	REQUIRE(AnimOps.Num() == 1);
	CHECK(AnimOps[0] == Graph.FindLeafPoseOp(1));
}

TEST_CASE("FUAFModifierTreeNode.InvalidAssetIsAPassThroughModifier", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	FHostTestGraph Graph;
	UUAFAnimTree* Tree = Graph.MakeTree(MakeModifierDesc(Graph.Log, 2, MakeLeafDesc(Graph.Log, 8)), EUAFAnimTreeInputKind::Invalid);
	Graph.RootDesc = MakeHostDesc(Tree, MakeLeafDesc(Graph.Log, 1));
	Graph.Build();

	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();

	CHECK_FALSE(Graph.GetRootHost()->IsPlayingTree());
	CHECK_EQUAL(Graph.Log.CountConstructed(2), 0);
	REQUIRE(AnimOps.Num() == 1);
	CHECK(AnimOps[0] == Graph.FindLeafPoseOp(1));
}

TEST_CASE("FUAFModifierTreeNode.ModifierTreeWithoutNodesIsAPassThroughModifier", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	// A cooked build trusts the input kind.
	// The root node type of a tree can fail to load.
	// The tree then keeps the Modifier kind, but it builds no Modifier Input node.
	FScopedLogCounter WarningCounter(TEXT("the anim tree is not a chain of modifiers that ends at one Modifier Input node"));

	FHostTestGraph Graph;
	UUAFAnimTree* Tree = Graph.MakeTree(TInstancedStruct<FUAFAnimNodeDesc>());
	REQUIRE_FALSE(Tree->NodeDesc.IsValid());
	Graph.RootDesc = MakeHostDesc(Tree, MakeLeafDesc(Graph.Log, 1));
	Graph.Build();

	Graph.Update();
	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();

	CHECK_FALSE(Graph.GetRootHost()->IsPlayingTree());
	REQUIRE(AnimOps.Num() == 1);
	CHECK(AnimOps[0] == Graph.FindLeafPoseOp(1));

	// The host builds its input once, so it warns once.
	CHECK_EQUAL(WarningCounter.GetNumLines(), 1);
	CHECK_EQUAL(Graph.Log.CountConstructed(1), 1);

	// A pass-through host wraps its input as any modifier does.
	ITestLeafInterface* Found = Graph.Root->FindInterface<ITestLeafInterface>();
	REQUIRE(Found != nullptr);
	CHECK_EQUAL(Found->GetTag(), 1);
}

TEST_CASE("FUAFModifierTreeNode.BrokenModifierChainIsAPassThroughModifier", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	// A node type inside the chain can also fail to load in a cooked build.
	// The modifier above it then builds the null pose node, and the chain never reaches a Modifier Input.
	FScopedLogCounter WarningCounter(TEXT("the anim tree is not a chain of modifiers that ends at one Modifier Input node"));

	FHostTestGraph Graph;
	UUAFAnimTree* Tree = Graph.MakeTree(MakeModifierDesc(Graph.Log, 2, TInstancedStruct<FUAFAnimNodeDesc>()));
	Graph.RootDesc = MakeHostDesc(Tree, MakeLeafDesc(Graph.Log, 1));
	Graph.Build();

	Graph.Update();
	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();

	CHECK_FALSE(Graph.GetRootHost()->IsPlayingTree());
	REQUIRE(AnimOps.Num() == 1);
	CHECK(AnimOps[0] == Graph.FindLeafPoseOp(1));
	CHECK_EQUAL(Graph.Log.CountUpdates(2), 0);
	CHECK_EQUAL(Graph.Log.CountDestroyed(2), Graph.Log.CountConstructed(2));
	CHECK_EQUAL(WarningCounter.GetNumLines(), 1);
}

TEST_CASE("FUAFModifierTreeNode.AssetThatIsNotAnAnimTreeIsAPassThroughModifier", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	// A binding can give the host any object at runtime, so the host must check the class of the asset.
	FScopedLogCounter WarningCounter(TEXT("the asset is not an anim tree"));
	TStrongObjectPtr<USkeleton> Skeleton(NewObject<USkeleton>(GetTransientPackage()));

	FHostTestGraph Graph;
	Graph.RootDesc = MakeHostDesc(Skeleton.Get(), MakeLeafDesc(Graph.Log, 1));
	Graph.Build();

	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();

	CHECK_FALSE(Graph.GetRootHost()->IsPlayingTree());
	REQUIRE(AnimOps.Num() == 1);
	CHECK(AnimOps[0] == Graph.FindLeafPoseOp(1));
	CHECK_EQUAL(WarningCounter.GetNumLines(), 1);
}

TEST_CASE("FUAFModifierTreeNode.InputKindChangeOnTheSameAssetSwapsTheChild", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	// A recompile can change the input kind of the tree that the host plays, and the asset stays the same.
	// The host reads the input kind in every update.
	// So the host passes its input through while the tree is unusable, and plays the tree again after.
	FHostTestGraph Graph;
	BuildModifiedInputGraph(Graph, 1.0f);
	Graph.Build();
	Graph.Update();

	FUAFModifierTreeNode* Host = Graph.GetRootHost();
	REQUIRE(Host != nullptr);
	REQUIRE(Host->IsPlayingTree());
	UUAFAnimTree* Tree = Graph.Trees[0].Get();

	const EUAFAnimTreeInputKind UnusableKinds[] = { EUAFAnimTreeInputKind::Standalone, EUAFAnimTreeInputKind::Invalid };
	for (const EUAFAnimTreeInputKind UnusableKind : UnusableKinds)
	{
		Tree->InputKind = UnusableKind;
		const TArray<FUAFAnimOp*> PassThroughAnimOps = Graph.Update();

		CHECK_FALSE(Host->IsPlayingTree());
		CHECK(Host->GetTreeInput() == nullptr);
		CHECK_EQUAL(Graph.Log.CountUpdates(2), 0);
		REQUIRE(PassThroughAnimOps.Num() == 1);
		CHECK(PassThroughAnimOps[0] == Graph.FindLeafPoseOp(1));

		Tree->InputKind = EUAFAnimTreeInputKind::Modifier;
		Graph.Update();

		CHECK(Host->IsPlayingTree());
		CHECK(Host->GetTreeInput() != nullptr);
		CHECK_EQUAL(Graph.Log.CountUpdates(2), 1);
	}

	// Each swap builds a new input, and the update context destroys the old one.
	CHECK_EQUAL(Graph.Log.CountConstructed(1), 5);
	CHECK_EQUAL(Graph.Log.CountDestroyed(1), 4);
}

TEST_CASE("FUAFModifierTreeNode.PassThroughKeepsItsInputAcrossUnusableAssets", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	// The bound asset changes between assets that the host cannot play.
	// The host passes the same input through for all of these assets.
	// A new input would restart and fire its notifies again.
	FScopedLogCounter WarningCounter(TEXT("A Modifier Tree node cannot play its anim tree"));

	FHostTestGraph Graph;
	UUAFAnimTree* StandaloneTree = Graph.MakeTree(MakeLeafDesc(Graph.Log, 8), EUAFAnimTreeInputKind::Standalone);
	UUAFAnimTree* InvalidTree = Graph.MakeTree(MakeLeafDesc(Graph.Log, 8), EUAFAnimTreeInputKind::Invalid);
	UUAFAnimTree* ModifierTree = Graph.MakeTree(MakeModifierDesc(Graph.Log, 2, MakeModifierInputDesc()));
	Graph.RootDesc = MakeHostDesc(nullptr, MakeLeafDesc(Graph.Log, 1));
	Graph.Build();
	Graph.Update();

	Graph.GetRootHostDesc().AnimTree.SetConstantValue(StandaloneTree);
	Graph.Update();
	Graph.GetRootHostDesc().AnimTree.SetConstantValue(InvalidTree);
	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();

	CHECK_FALSE(Graph.GetRootHost()->IsPlayingTree());
	CHECK_EQUAL(Graph.Log.CountConstructed(1), 1);
	CHECK_EQUAL(Graph.Log.CountDestroyed(1), 0);
	REQUIRE(AnimOps.Num() == 1);
	CHECK(AnimOps[0] == Graph.FindLeafPoseOp(1));

	// Each new asset still reports why the host cannot play it: a standalone tree, then an invalid tree.
	// No tree is a supported state, which logs at Verbose only.
	CHECK_EQUAL(WarningCounter.GetNumLines(), 2);

	// A tree that the host can play replaces the input, and its Modifier Input builds a new one.
	Graph.GetRootHostDesc().AnimTree.SetConstantValue(ModifierTree);
	Graph.Update();

	CHECK(Graph.GetRootHost()->IsPlayingTree());
	CHECK_EQUAL(Graph.Log.CountConstructed(1), 2);
	CHECK_EQUAL(Graph.Log.CountDestroyed(1), 1);
}

TEST_CASE("FUAFModifierTreeNode.BoundAssetChangeRebuildsTheTree", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	// The host reads the AnimTree bindable value in every update.
	// A constant that changes stands in for a binding.
	FHostTestGraph Graph;
	UUAFAnimTree* FirstTree = Graph.MakeTree(MakeModifierDesc(Graph.Log, 2, MakeModifierInputDesc()));
	UUAFAnimTree* SecondTree = Graph.MakeTree(MakeModifierDesc(Graph.Log, 4, MakeModifierInputDesc()));
	UUAFAnimTree* StandaloneTree = Graph.MakeTree(MakeLeafDesc(Graph.Log, 8), EUAFAnimTreeInputKind::Standalone);
	Graph.RootDesc = MakeHostDesc(FirstTree, MakeLeafDesc(Graph.Log, 1));
	Graph.Build();
	Graph.Update();

	// Returns the input of the Modifier Input node of the tree that the host plays now.
	const auto GetSpawnedInput = [&Graph]() -> FUAFAnimNode*
	{
		FUAFAnimNode* TreeRoot = GetTreeRoot(Graph.Root.GetReference());
		return TreeRoot != nullptr ? AsModifierInput(TreeRoot->GetChildAt(0).GetReference())->GetInput() : nullptr;
	};

	CHECK_EQUAL(Graph.Log.CountUpdates(2), 1);
	CHECK_EQUAL(Graph.Log.CountConstructed(1), 1);
	REQUIRE(Graph.GetRootHost()->GetTreeInput() != nullptr);
	CHECK(Graph.GetRootHost()->GetTreeInput() == GetSpawnedInput());

	// A new tree builds a new input, with fresh state.
	Graph.GetRootHostDesc().AnimTree.SetConstantValue(SecondTree);
	Graph.Update();

	CHECK_EQUAL(Graph.Log.CountUpdates(4), 1);
	CHECK_EQUAL(Graph.Log.CountUpdates(2), 0);
	CHECK_EQUAL(Graph.Log.CountDestroyed(2), 1);
	CHECK_EQUAL(Graph.Log.CountConstructed(1), 2);
	CHECK_EQUAL(Graph.Log.CountDestroyed(1), 1);
	CHECK(Graph.GetRootHost()->IsPlayingTree());

	// The host released the old input.
	// The host follows the input of the new tree, and so do interface queries.
	REQUIRE(Graph.GetRootHost()->GetTreeInput() != nullptr);
	CHECK(Graph.GetRootHost()->GetTreeInput() == GetSpawnedInput());
	CHECK(Graph.Root->FindInterface<ITestLeafInterface>() == Cast<ITestLeafInterface>(GetSpawnedInput()));

	// An unusable tree makes the host a pass-through, and the pass-through holds a new input of its own.
	Graph.GetRootHostDesc().AnimTree.SetConstantValue(StandaloneTree);
	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();

	CHECK_FALSE(Graph.GetRootHost()->IsPlayingTree());
	CHECK_EQUAL(Graph.Log.CountConstructed(8), 0);
	CHECK_EQUAL(Graph.Log.CountConstructed(1), 3);
	CHECK_EQUAL(Graph.Log.CountDestroyed(1), 2);
	CHECK(Graph.GetRootHost()->GetTreeInput() == nullptr);
	REQUIRE(AnimOps.Num() == 1);
	CHECK(AnimOps[0] == Graph.FindLeafPoseOp(1));
}

TEST_CASE("FUAFModifierTreeNode.PassThroughHostPushesNoScope", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	// H1(Input = I1) [ T1: H2(no tree, Input = ModifierInput#a) ]
	// H2 holds ModifierInput#a as its input.
	// If H2 published a scope, ModifierInput#a would find it and build itself again as its own input.
	FHostTestGraph Graph;
	UUAFAnimTree* Tree = Graph.MakeTree(MakeHostDesc(nullptr, MakeModifierInputDesc()));
	Graph.RootDesc = MakeHostDesc(Tree, MakeLeafDesc(Graph.Log, 1));
	Graph.Build();

	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();

	CHECK_EQUAL(Graph.Log.CountConstructed(1), 1);
	REQUIRE(AnimOps.Num() == 1);
	CHECK(AnimOps[0] == Graph.FindLeafPoseOp(1));

	FUAFModifierTreeNode* InnerHost = Cast<FUAFModifierTreeNode>(GetTreeRoot(Graph.Root.GetReference()));
	REQUIRE(InnerHost != nullptr);
	CHECK_FALSE(InnerHost->IsPlayingTree());
}

// ---------------------------------------------------------------------------
// Modifier Tree node: a skip inside an outer blend
// ---------------------------------------------------------------------------

TEST_CASE("FUAFModifierTreeNode.InnerSkipJumpsInsideAnOuterBlend", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	FMemMark MemMark(FMemStack::Get());
	FValueEvaluatorFixture Evaluator;
	REQUIRE(Evaluator.Setup());

	// H1(w = 0.25, Input = I1 0) [ T1: Modifier(Value 1) [ H2(w = 0, Skip, Input = ModifierInput#a) [ T2: Modifier(Value 7) [ ModifierInput#b ] ] ] ]
	// Only H2 skips, and its jumps stay inside the tree of H1.
	// I1 and the input copy of H1 run, the T2 modifier does not run, and the T1 modifier runs.
	// So H1 blends 0 towards 1 at 0.25.
	FHostTestGraph Graph;
	UUAFAnimTree* InnerTree = Graph.MakeTree(MakeModifierDesc(Graph.Log, 6, MakeModifierInputDesc(), 7.0f));
	UUAFAnimTree* OuterTree = Graph.MakeTree(MakeModifierDesc(Graph.Log, 4, MakeHostDesc(InnerTree, MakeModifierInputDesc(), 0.0f), 1.0f));
	Graph.RootDesc = MakeHostDesc(OuterTree, MakeLeafDesc(Graph.Log, 1, 0.0f), 0.25f);
	Graph.Build();

	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();

	// The list holds the entry skip of H2 and the exit skip of its Modifier Input node.
	// H1 does not skip.
	const TArray<TPair<int32, const FUAFSkipAnimOp*>> SkipAnimOps = GetSkipAnimOps(AnimOps);
	REQUIRE(SkipAnimOps.Num() == 2);

	// The T2 modifier is in the list, but it does not run.
	CHECK(AnimOps.Contains(Graph.FindModifierPoseOp(6)));
	const TArray<FUAFAnimOp*> ExecutedAnimOps = GetExecutedAnimOps(AnimOps);
	CHECK_FALSE(ExecutedAnimOps.Contains(Graph.FindModifierPoseOp(6)));
	CHECK(ExecutedAnimOps.Contains(Graph.FindLeafPoseOp(1)));
	CHECK(ExecutedAnimOps.Contains(Graph.FindModifierPoseOp(4)));

	// The exit skip of the Modifier Input node of H2 lands on the AnimOp after H2, the T1 modifier.
	const int32 ExitIndex = SkipAnimOps[1].Key;
	CHECK(AnimOps[ExitIndex + 1 + SkipAnimOps[1].Value->GetNumAnimOpsToSkip()] == Graph.FindModifierPoseOp(4));

	const TOptional<float> Value = Evaluator.Evaluate(AnimOps);
	REQUIRE(Value.IsSet());
	CHECK(FMath::IsNearlyEqual(*Value, 0.25f, 0.001f));
}

// ---------------------------------------------------------------------------
// FUAFSkipAnimOp across frames on one graph, notifies
// ---------------------------------------------------------------------------

namespace UE::UAF::ModifierTreeTests
{
	// Evaluates with an evaluator of its own, as each frame of a game does.
	// A shared evaluator would keep the cached poses of the last frame.
	// The caller holds the FMemMark.
	static TOptional<float> EvaluateInNewEvaluator(const TArray<FUAFAnimOp*>& AnimOps)
	{
		FValueEvaluatorFixture Evaluator;
		REQUIRE(Evaluator.Setup());
		return Evaluator.Evaluate(AnimOps);
	}

	// Returns a list with one AnimOp, for comparison with an executed list.
	static TArray<FUAFAnimOp*> MakeAnimOpList(const FUAFAnimOp* AnimOp)
	{
		TArray<FUAFAnimOp*> Result;
		Result.Add(const_cast<FUAFAnimOp*>(AnimOp));
		return Result;
	}
}

TEST_CASE("FUAFModifierTreeNode.RowChangesBetweenFramesOnOneGraph", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	// The frames Skip -> Blend -> Skip -> TreeOutput -> Skip run on one graph.
	// The host and the Modifier Input node reset their skip state every frame.
	// So a frame that does not skip holds no skip AnimOp, and a frame that skips again jumps correctly.
	struct FFrame
	{
		float Alpha;
		int32 NumSkipAnimOps;
		float ExpectedValue;
	};

	const FFrame Frames[] = {
		{ 0.0f, 2, 0.0f },
		{ 0.25f, 0, 0.25f },
		{ 0.0f, 2, 0.0f },
		{ 1.0f, 0, 1.0f },
		{ 0.0f, 2, 0.0f },
	};

	FMemMark MemMark(FMemStack::Get());

	FHostTestGraph Graph;
	BuildModifiedInputGraph(Graph, 0.0f, EUAFOverlayDisabledMode::SkipAnimOp);
	Graph.Build();

	for (int32 FrameIndex = 0; FrameIndex < static_cast<int32>(UE_ARRAY_COUNT(Frames)); ++FrameIndex)
	{
		const FFrame& Frame = Frames[FrameIndex];
		CAPTURE(FrameIndex);

		Graph.GetRootHostDesc().Alpha.SetConstantValue(Frame.Alpha);
		const TArray<FUAFAnimOp*> AnimOps = Graph.Update();

		CHECK_EQUAL(GetSkipAnimOps(AnimOps).Num(), Frame.NumSkipAnimOps);

		const TOptional<float> Value = EvaluateInNewEvaluator(AnimOps);
		REQUIRE(Value.IsSet());
		CHECK(FMath::IsNearlyEqual(*Value, Frame.ExpectedValue, 0.001f));
	}
}

TEST_CASE("FUAFModifierTreeNode.SkipThenPassThroughThenSkip", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	FMemMark MemMark(FMemStack::Get());

	FHostTestGraph Graph;
	BuildModifiedInputGraph(Graph, 0.0f, EUAFOverlayDisabledMode::SkipAnimOp);
	UUAFAnimTree* Tree = Graph.Trees.Last().Get();
	Graph.Build();

	TArray<FUAFAnimOp*> AnimOps = Graph.Update();
	CHECK_EQUAL(GetSkipAnimOps(AnimOps).Num(), 2);
	CHECK((GetExecutedAnimOps(AnimOps) == MakeAnimOpList(Graph.FindLeafPoseOp(1))));

	// The bound asset changes to none.
	// The host passes its input through and leaves no PreAnimOp behind.
	Graph.GetRootHostDesc().AnimTree.SetConstantValue(nullptr);
	AnimOps = Graph.Update();
	CHECK_FALSE(Graph.GetRootHost()->IsPlayingTree());
	CHECK(GetSkipAnimOps(AnimOps).IsEmpty());
	REQUIRE(AnimOps.Num() == 1);
	CHECK(AnimOps[0] == Graph.FindLeafPoseOp(1));

	// The tree comes back with a new input instance, and the host skips again.
	Graph.GetRootHostDesc().AnimTree.SetConstantValue(Tree);
	AnimOps = Graph.Update();
	CHECK(Graph.GetRootHost()->IsPlayingTree());
	CHECK_EQUAL(Graph.Log.CountConstructed(1), 3);
	CHECK_EQUAL(GetSkipAnimOps(AnimOps).Num(), 2);
	CHECK((GetExecutedAnimOps(AnimOps) == MakeAnimOpList(Graph.FindLeafPoseOp(1))));

	const TOptional<float> Value = EvaluateInNewEvaluator(AnimOps);
	REQUIRE(Value.IsSet());
	CHECK(FMath::IsNearlyEqual(*Value, 0.0f));
}

TEST_CASE("FUAFModifierTreeNode.SkippedTreeNotifiesDoNotFire", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierTreeTests;

	// Host(w = 0, Skip) [ Tree: Modifier [ ModifierInput ] ] with Input = Leaf
	// Both pose AnimOps count their notify evaluations.
	FHostTestGraph Graph;
	BuildModifiedInputGraph(Graph, 0.0f, EUAFOverlayDisabledMode::SkipAnimOp);
	Graph.Build();

	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();

	FUAFNotifyEvaluationResult Result;
	EvaluateNotifies(nullptr, AnimOps, Result);

	const FTestPoseAnimOp* InputPoseOp = static_cast<const FTestPoseAnimOp*>(Graph.FindLeafPoseOp(1));
	const FTestPoseAnimOp* TreePoseOp = static_cast<const FTestPoseAnimOp*>(Graph.FindModifierPoseOp(2));
	REQUIRE(InputPoseOp != nullptr);
	REQUIRE(TreePoseOp != nullptr);
	CHECK_EQUAL(InputPoseOp->NumNotifyEvaluations, 1);
	CHECK_EQUAL(TreePoseOp->NumNotifyEvaluations, 0);
}

