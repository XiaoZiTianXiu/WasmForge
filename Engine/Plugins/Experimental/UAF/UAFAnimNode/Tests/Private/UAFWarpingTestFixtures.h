// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Animation/AnimRootMotionProvider.h"
#include "Animation/BuiltInAttributeTypes.h"
#include "Animation/Skeleton.h"
#include "BoneIndices.h"
#include "Module/AnimNextModule.h"
#include "Module/AnimNextModuleInitMethod.h"
#include "Module/AnimNextModuleInstance.h"
#include "Module/UAFMeshTransformComponent.h"
#include "ReferenceSkeleton.h"
#include "Templates/Function.h"
#include "UAFAnimNodeTests.h"
#include "UAFAssetInstance.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonLabelBinding.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetBinding.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetCollection.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeReferenceCollector.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodes/IUAFAnimNodeTimeline.h"
#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"
#include "UAF/AnimOps/UAFOffsetRootBoneAnimOp.h"
#include "UAF/Attributes/AttributeBindingIndex.h"
#include "UAF/ValueRuntime/AttributeMappingKey.h"
#include "UAF/ValueRuntime/PoseValueBundle.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

namespace UE::UAF::WarpingTests
{
	// The mesh and the simulated root differ in rotation and translation, so a test can tell them apart.
	inline const FTransform MeshTransform(FQuat(FVector::UpVector, 0.5), FVector(100.0, 200.0, 0.0));
	inline const FTransform SimulatedRoot(FQuat(FVector::UpVector, 0.8), FVector(120.0, 190.0, 0.0));
	inline constexpr float DeltaTime = 1.0f / 30.0f;
	inline constexpr double Tolerance = 1.e-3;

	// Produces one output, so a parent AnimOp has a pose to read.
	class FTestLeafNode : public FUAFAnimNode
	{
	public:
		explicit FTestLeafNode(FUAFAnimGraphUpdateContext& Context)
			: FUAFAnimNode(Context)
		{
			InitializeAs<FTestLeafNode>(Context);
			SetPostAnimOp(&PostOp);
		}

		Tests::FUAFDummyPostAnimOp PostOp;
	};

	// A leaf that reports a fixed timeline, for nodes that read time from their child.
	class FTestTimelineLeafNode : public FUAFAnimNode, public IUAFAnimNodeTimeline
	{
	public:
		explicit FTestTimelineLeafNode(FUAFAnimGraphUpdateContext& Context)
			: FUAFAnimNode(Context)
		{
			InitializeAs<FTestTimelineLeafNode>(Context);
			SetPostAnimOp(&PostOp);
		}

		// IUAFAnimNodeTimeline impl
		virtual void GetTimelineState(FUAFAnimNodeTimelineState& OutTimelineState) const override
		{
			OutTimelineState.CurrentTime = CurrentTime;
			OutTimelineState.Duration = 1.0f;
		}

		virtual void* GetInterface(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeVisitorStack& VisitorStack) override
		{
			if (Id == IUAFAnimNodeTimeline::InterfaceId)
			{
				return static_cast<IUAFAnimNodeTimeline*>(this);
			}
			return FUAFAnimNode::GetInterface(Id, VisitorStack);
		}

		float CurrentTime = 0.0f;
		Tests::FUAFDummyPostAnimOp PostOp;
	};

	// Owns a node graph and the instance it runs against.
	// Nodes resolve module components only when that instance is a module instance.
	// Anim nodes must be created, updated and destroyed inside a live update context, so each step opens one.
	struct FNodeTestGraph
	{
		TStrongObjectPtr<UUAFSystem> System;
		TSharedPtr<FAnimNextModuleInstance> ModuleInstance;
		FUAFAssetInstance PlainInstance;
		FUAFAnimNodeReferenceCollector GCReferences;
		FUAFAnimNodePtr Root;

		// Without a module instance, nodes find no components.
		explicit FNodeTestGraph(bool bInWithModuleInstance = true)
		{
			if (bInWithModuleInstance)
			{
				// Nodes only read module components, so the module never initializes.
				System.Reset(NewObject<UUAFSystem>(GetTransientPackage()));
				ModuleInstance = MakeShared<FAnimNextModuleInstance>(System.Get(), nullptr, EAnimNextModuleInitMethod::None);
			}
		}

		~FNodeTestGraph()
		{
			// Releasing the last reference outside a live update context asserts.
			if (Root.IsValid())
			{
				Destroy();
			}
		}

		[[nodiscard]] FUAFAssetInstance* GetInstance()
		{
			return ModuleInstance.IsValid() ? static_cast<FUAFAssetInstance*>(ModuleInstance.Get()) : &PlainInstance;
		}

		void SetMeshTransform(const FTransform& InMeshTransform)
		{
			ModuleInstance->GetOrAddComponent<FUAFMeshTransformComponent>().SetMeshTransform(InMeshTransform);
		}

		void Build(TFunctionRef<FUAFAnimNodePtr(FUAFAnimGraphUpdateContext&)> InMakeRoot)
		{
			FUAFAnimGraphUpdateContext Context(nullptr, GetInstance(), GCReferences, 0.0f);
			Root = InMakeRoot(Context);
		}

		TArray<FUAFAnimOp*> Update(float InDeltaTime = 0.0f)
		{
			FUAFAnimGraphUpdateContext Context(nullptr, GetInstance(), GCReferences, InDeltaTime);
			return UpdateGraph(Context, *Root);
		}

		void Destroy()
		{
			FUAFAnimGraphUpdateContext Context(nullptr, GetInstance(), GCReferences, 0.0f);
			Root = nullptr;
		}
	};

	// Returns the AnimOp a node installed, or nullptr when it installed another type.
	// Takes a raw pointer, so tests can watch nested nodes without holding a reference past teardown.
	template<typename AnimOpType>
	[[nodiscard]] AnimOpType* GetInstalledAnimOp(FUAFAnimNode* InNode)
	{
		FUAFAnimOp* AnimOp = InNode != nullptr ? InNode->GetPostAnimOp() : nullptr;
		if (AnimOp == nullptr || AnimOp->GetStruct() != AnimOpType::StaticStruct())
		{
			return nullptr;
		}
		return static_cast<AnimOpType*>(AnimOp);
	}

	template<typename AnimOpType>
	[[nodiscard]] AnimOpType* GetInstalledAnimOp(const FUAFAnimNodePtr& InNode)
	{
		return GetInstalledAnimOp<AnimOpType>(InNode.GetReference());
	}

	// Gives an Offset Root Bone node a simulated root, as a prior evaluation would.
	// Returns false when the node holds no Offset Root Bone AnimOp.
	[[nodiscard]] inline bool SetSimulatedRoot(FUAFAnimNode* InOffsetRootBone, const FTransform& InRoot)
	{
		FUAFOffsetRootBoneAnimOp* AnimOp = GetInstalledAnimOp<FUAFOffsetRootBoneAnimOp>(InOffsetRootBone);
		if (AnimOp == nullptr)
		{
			return false;
		}
		AnimOp->bIsFirstUpdate = false;
		AnimOp->bOffsetApplied = true;
		AnimOp->SimulatedTranslation = InRoot.GetTranslation();
		AnimOp->SimulatedRotation = InRoot.GetRotation();
		return true;
	}

	// The pose an AnimOp leaves behind.
	struct FEvaluatedPose
	{
		FTransform RootMotion = FTransform::Identity;
		FTransform RootBone = FTransform::Identity;
	};

	// A live evaluator over a one bone skeleton whose set carries the root motion attribute.
	// Callers can drop the root motion attribute or add float attributes before Setup.
	// The schema bakes in at Setup.
	// Pushing a pose allocates from the thread's MemStack, so callers hold an FMemMark.
	struct FRootMotionPoseFixture
	{
		TArray<FName> FloatAttributeNames;
		bool bBindRootMotion = true;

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
				Modifier.Add(FMeshBoneInfo("Root", TEXT("Root"), INDEX_NONE), FTransform::Identity);
			}

			Binding.Reset(NewObject<UAbstractSkeletonSetBinding>(GetTransientPackage(), NAME_None, RF_Transient));
			Binding->SetSetCollection(SetCollection.Get());
			if (!Binding->SetSkeleton(Skeleton.Get()))
			{
				return false;
			}

			Binding->AddBoneToSet("Root", FUAFSetGuid());
			if (bBindRootMotion)
			{
				Binding->AddAttributeToSet(UE::Anim::IAnimRootMotionProvider::AttributeName, FTransformAnimationAttribute::StaticStruct(), FUAFSetGuid());
			}
			for (const FName AttributeName : FloatAttributeNames)
			{
				Binding->AddAttributeToSet(AttributeName, FFloatAnimationAttribute::StaticStruct(), FUAFSetGuid());
			}

			LabelBinding.Reset(NewObject<UAbstractSkeletonLabelBinding>(GetTransientPackage(), NAME_None, RF_Transient));

			TOptional<FUAFAnimOpValueEvaluationContext> RootContext = FUAFAnimOpValueEvaluationContext::Create(Binding.Get(), LabelBinding.Get(), nullptr, NAME_None);
			if (!RootContext.IsSet())
			{
				return false;
			}

			Evaluator = MakeUnique<FUAFAnimOpValueEvaluator>(nullptr, MoveTemp(*RootContext), 0);
			return true;
		}

		// Pushes a local space pose with an identity root and identity root motion.
		void PushPose()
		{
			FPoseValueBundleStack Bundle(Evaluator->GetActiveNamedSet());
			Bundle.InitPoseWithValueSpace(FValueSpace(EValueSpaceType::Local));
			Evaluator->GetEvaluationStack().Push(FPoseValueBundleCoWRef::MakeFrom(MoveTemp(Bundle)));

			SetRootBone(FTransform::Identity);
			if (bBindRootMotion)
			{
				SetRootMotion(FTransform::Identity);
			}
		}

		// Evaluates InAnimOp over a fresh pose carrying InRootMotion, then pops the pose.
		// InPrepare edits the pushed pose before the AnimOp runs.
		FEvaluatedPose Evaluate(FUAFAnimOp& InAnimOp, const FTransform& InRootMotion, TFunctionRef<void(FRootMotionPoseFixture&)> InPrepare)
		{
			PushPose();
			if (bBindRootMotion)
			{
				SetRootMotion(InRootMotion);
			}
			InPrepare(*this);
			InAnimOp.EvaluateValues(*Evaluator);

			FEvaluatedPose Result;
			Result.RootBone = GetRootBone();
			if (bBindRootMotion)
			{
				Result.RootMotion = GetRootMotion();
			}
			PopPose();
			return Result;
		}

		FEvaluatedPose Evaluate(FUAFAnimOp& InAnimOp, const FTransform& InRootMotion)
		{
			return Evaluate(InAnimOp, InRootMotion, [](FRootMotionPoseFixture&) {});
		}

		void PopPose()
		{
			static_cast<void>(Evaluator->GetEvaluationStack().Pop());
		}

		[[nodiscard]] FPoseValueBundle& GetPose()
		{
			return FPoseValueBundle::AsMutable(*Evaluator->GetEvaluationStack().PeekMutable());
		}

		void SetRootMotion(const FTransform& InValue)
		{
			FindRootMotionMap()->SetValue(FindRootMotionIndex(), FTransformAnimationAttribute{ InValue });
		}

		[[nodiscard]] FTransform GetRootMotion()
		{
			return FindRootMotionMap()->GetValue(FindRootMotionIndex()).Value;
		}

		void SetRootBone(const FTransform& InValue)
		{
			TBoundValueMap<FBoneTransformAnimationAttribute>* Bones = GetPose().FindBoneTransforms();
			check(Bones != nullptr);
			Bones->SetValue(FindRootBoneIndex(), FBoneTransformAnimationAttribute{ InValue });
		}

		[[nodiscard]] FTransform GetRootBone()
		{
			TBoundValueMap<FBoneTransformAnimationAttribute>* Bones = GetPose().FindBoneTransforms();
			check(Bones != nullptr);
			return Bones->GetValue(FindRootBoneIndex()).Value;
		}

		void SetFloatAttribute(FName InName, float InValue)
		{
			TBoundValueMap<FFloatAnimationAttribute>* FloatCurves = GetPose().FindFloatCurves();
			check(FloatCurves != nullptr);

			const FAttributeSetIndex Index = FloatCurves->GetTypedSet().FindIndex(InName);
			check(Index.IsValid());
			FloatCurves->SetValue(Index, FFloatAnimationAttribute{ InValue });
		}

		// Publishes a named transform outside the bound schema, as pose attribute requests do.
		void SetUnboundTransform(FName InName, const FTransform& InValue)
		{
			GetPose().GetUnboundValueMaps().FindOrAdd<FTransformAnimationAttribute>()->Add(InName, FTransformAnimationAttribute{ InValue });
		}

	private:
		[[nodiscard]] TBoundValueMap<FTransformAnimationAttribute>* FindRootMotionMap()
		{
			TBoundValueMap<FTransformAnimationAttribute>* Transforms = GetPose().GetBoundValueMaps().Find<FTransformAnimationAttribute>(FAttributeMappingKey::MakeFromTo<FTransformAnimationAttribute>());
			check(Transforms != nullptr);
			return Transforms;
		}

		[[nodiscard]] FAttributeSetIndex FindRootMotionIndex() const
		{
			const FTypedSetSchema* TypedSet = Evaluator->GetActiveNamedSet().FindTypedSet<FTransformAnimationAttribute>();
			check(TypedSet != nullptr);
			return TypedSet->FindIndex(UE::Anim::IAnimRootMotionProvider::AttributeName);
		}

		[[nodiscard]] FAttributeSetIndex FindRootBoneIndex() const
		{
			const FTypedSetSchema* TypedSet = Evaluator->GetActiveNamedSet().FindTypedSet<FBoneTransformAnimationAttribute>();
			check(TypedSet != nullptr);
			return TypedSet->GetIndex(FAttributeBindingIndex(FSkeletonPoseBoneIndex(0)));
		}
	};
}
