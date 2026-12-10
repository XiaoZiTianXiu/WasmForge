// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Coverage tests for Abstract Skeleton bindings / attribute sets as seen through a running UAF component.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "CQTest.h"
#include "UAFRigEvalHarness.h"

#include "AnimNextTest.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonLabelBinding.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetBinding.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonUtils.h"
#include "UObject/StrongObjectPtr.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetCollection.h"
#include "UAF/AnimNodes/UAFApplyAdditiveNode.h"
#include "UAF/AnimNodes/UAFBlendLayerNode.h"
#include "UAF/BlendMask/UAFAbstractBlendMask.h"
#include "UAF/BlendMask/UAFSkeletonBlendMask.h"
#include "UAFLayeringCommonTypes.h"

TEST_CLASS(FUAFAbstractSkeletonTests, "Animation.UAF.Coverage.AbstractSkeleton")
{
	AFTER_EACH()
	{
		UE::UAF::Tests::FUtils::CleanupAfterTests();
	}

	// CovID: G4-055 - Empty Set/Label Binding on the UAF component builds defaults from the skeleton; Attribute Set None = everything
	TEST_METHOD(EmptyBindingsUseSkeletonDefaults_AllBonesAnimated)
	{
		using namespace UE::UAF;
		using namespace UE::UAF::Coverage::RigEval;

		USkeletalMesh* Mesh = LoadCubeMesh();
		ASSERT_THAT(IsNotNull(Mesh, TEXT("SkeletalCube must load")));
		USkeleton* Skeleton = Mesh->GetSkeleton();
		TStrongObjectPtr<UAnimSequence> Sequence(MakeAnimatedSequence(Skeleton, TEXT("UAFCovASDefaults")));

		// The defaults the runtime falls back to must exist for the skeleton
		UAbstractSkeletonSetBinding* DefaultSetBinding = nullptr;
		UAbstractSkeletonLabelBinding* DefaultLabelBinding = nullptr;
		AbstractSkeleton::FUtils::GetOrCreateDefaultBindings(Skeleton, DefaultSetBinding, DefaultLabelBinding);
		ASSERT_THAT(IsNotNull(DefaultSetBinding, TEXT("A default Set Binding is built from the skeleton")));
		ASSERT_THAT(IsNotNull(DefaultLabelBinding, TEXT("A default Label Binding is built from the skeleton")));
		ASSERT_THAT(IsTrue(DefaultSetBinding->GetSkeleton().Get() == Skeleton, TEXT("The default Set Binding targets the mesh skeleton")));

		constexpr float SampleTime = 0.5f;
		FEvalWorld EvalWorld;
		ASSERT_THAT(IsTrue(EvalWorld.Init(TEXT("UAFCovASDefaults"))));
		const FAnimatedActor Animated = EvalWorld.Spawn(Mesh, MakeSequencePlayer(Sequence.Get(), SampleTime), NAME_None);
		ASSERT_THAT(IsNotNull(Animated.UAF));
		ASSERT_THAT(IsTrue(Animated.UAF->GetSetBinding() == nullptr && Animated.UAF->GetLabelBinding() == nullptr, TEXT("The component has no authored bindings")));

		EvalWorld.Tick(3, 1.0e-4f);

		// Every bone (Attribute Set None = everything) carries the sequence pose, not the bind pose
		const TArray<FTransform> Pose = Animated.GetLocalPose();
		const TArray<FTransform> Expected = ExpectedPose(Mesh->GetRefSkeleton(), SampleTime);
		const FCoveragePoseDelta Delta = ComparePoses(Pose, Expected);
		ASSERT_THAT(IsTrue(!Delta.bSizeMismatch && !Delta.bHasNaN && Delta.MaxTranslation < 0.05 && Delta.MaxRotationDeg < 0.1,
			FString(TEXT("All bones follow the sequence through the default bindings: ")) + ToString(Delta)));
	}

	// CovID: G4-057 - Run Anim Node Attribute Set naming a missing set logs a warning and outputs the bind pose
	// Docs mismatch: DOC-303/345 say the warning names the set; the real warning (UAFAnimNodeUpdate.cpp EvaluateValues)
	// is the generic "Value evaluation could not resolve its named set, the bind pose will be used." and is logged every frame.
	TEST_METHOD(UnknownAttributeSetWarnsAndOutputsBindPose)
	{
		using namespace UE::UAF;
		using namespace UE::UAF::Coverage::RigEval;

		USkeletalMesh* Mesh = LoadCubeMesh();
		ASSERT_THAT(IsNotNull(Mesh, TEXT("SkeletalCube must load")));
		TStrongObjectPtr<UAnimSequence> Sequence(MakeAnimatedSequence(Mesh->GetSkeleton(), TEXT("UAFCovASUnknownSet")));

		TestRunner->AddExpectedMessagePlain(TEXT("Value evaluation could not resolve its named set, the bind pose will be used."), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);

		FEvalWorld EvalWorld;
		ASSERT_THAT(IsTrue(EvalWorld.Init(TEXT("UAFCovASUnknownSet"))));
		const FAnimatedActor Animated = EvalWorld.Spawn(Mesh, MakeSequencePlayer(Sequence.Get(), 0.5f), TEXT("UpperBodyX"));
		const FAnimatedActor Control = EvalWorld.Spawn(Mesh, MakeSequencePlayer(Sequence.Get(), 0.5f), NAME_None);
		ASSERT_THAT(IsNotNull(Animated.UAF));
		ASSERT_THAT(IsNotNull(Control.UAF));

		EvalWorld.Tick(3, 1.0e-4f);

		// The same clip with the default (None) attribute set does animate, so the bind pose below comes from the unknown set
		const FCoveragePoseDelta ControlVsRef = ComparePoses(Control.GetLocalPose(), Mesh->GetRefSkeleton().GetRefBonePose());
		ASSERT_THAT(IsTrue(!ControlVsRef.bSizeMismatch && ControlVsRef.MaxRotationDeg > 1.0, FString(TEXT("Control: the clip animates with attribute set None: ")) + ToString(ControlVsRef)));

		const TArray<FTransform> Pose = Animated.GetLocalPose();
		const FCoveragePoseDelta Delta = ComparePoses(Pose, Mesh->GetRefSkeleton().GetRefBonePose());
		ASSERT_THAT(IsTrue(!Delta.bSizeMismatch && !Delta.bHasNaN && Delta.MaxTranslation < 1.0e-3 && Delta.MaxRotationDeg < 1.0e-3,
			FString(TEXT("An unknown attribute set yields the bind pose: ")) + ToString(Delta)));
	}

	// CovID: G4-056 - Set/label bindings resolve through the UAF component: two meshes sharing one skeleton, each with its
	// own component Set Binding, evaluate the same attribute set against their own binding
	TEST_METHOD(SetBindingResolvesThroughEachComponent)
	{
		using namespace UE::UAF;
		using namespace UE::UAF::Coverage::RigEval;

		USkeletalMesh* Mesh = LoadCubeMesh();
		ASSERT_THAT(IsNotNull(Mesh, TEXT("SkeletalCube must load")));
		USkeleton* Skeleton = Mesh->GetSkeleton();
		const FReferenceSkeleton& RefSkeleton = Mesh->GetRefSkeleton();
		ASSERT_THAT(IsTrue(RefSkeleton.GetNum() >= 2, TEXT("SkeletalCube has at least two bones")));
		const FName BoneA = RefSkeleton.GetBoneName(0);
		const FName BoneB = RefSkeleton.GetBoneName(1);

		TStrongObjectPtr<UAnimSequence> Sequence(MakeAnimatedSequence(Skeleton, TEXT("UAFCovASComponentBinding")));

		TStrongObjectPtr<UAbstractSkeletonSetCollection> Collection(NewObject<UAbstractSkeletonSetCollection>(GetTransientPackage(), NAME_None, RF_Transient));
		const FUAFSetGuid UpperGuid = Collection->AddSet(TEXT("CovUpper"));
		ASSERT_THAT(IsTrue(Collection->HasSet(TEXT("CovUpper")), TEXT("Set added")));

		// Binding A puts bone 0 in CovUpper, binding B puts bone 1 in CovUpper
		auto MakeBinding = [&](FName InBone) -> UAbstractSkeletonSetBinding*
		{
			UAbstractSkeletonSetBinding* Binding = NewObject<UAbstractSkeletonSetBinding>(GetTransientPackage(), NAME_None, RF_Transient);
			Binding->AddDefaultAttributes();
			Binding->SetSetCollection(Collection.Get());
			Binding->SetSkeleton(Skeleton);
			Binding->AddBoneToSet(InBone, UpperGuid);
			return Binding;
		};
		TStrongObjectPtr<UAbstractSkeletonSetBinding> BindingA(MakeBinding(BoneA));
		TStrongObjectPtr<UAbstractSkeletonSetBinding> BindingB(MakeBinding(BoneB));
		ASSERT_THAT(IsTrue(BindingA->IsBoneInSet(BoneA, UpperGuid) && !BindingA->IsBoneInSet(BoneB, UpperGuid), TEXT("Binding A: only bone 0 in CovUpper")));
		ASSERT_THAT(IsTrue(BindingB->IsBoneInSet(BoneB, UpperGuid) && !BindingB->IsBoneInSet(BoneA, UpperGuid), TEXT("Binding B: only bone 1 in CovUpper")));

		// SetBinding is an EditDefaultsOnly UPROPERTY with no setter, as authored in a Blueprint's component defaults
		const FObjectProperty* SetBindingProperty = CastField<FObjectProperty>(UUAFComponent::StaticClass()->FindPropertyByName(TEXT("SetBinding")));
		ASSERT_THAT(IsNotNull(SetBindingProperty, TEXT("UUAFComponent::SetBinding is reflected")));

		FEvalWorld EvalWorld;
		ASSERT_THAT(IsTrue(EvalWorld.Init(TEXT("UAFCovASComponentBinding"))));
		const TInstancedStruct<FUAFAnimNodeDesc> Player = MakeSequencePlayer(Sequence.Get(), 0.5f);
		const FAnimatedActor ActorA = EvalWorld.Spawn(Mesh, Player, TEXT("CovUpper"), [&](UUAFComponent* InComponent) { SetBindingProperty->SetObjectPropertyValue_InContainer(InComponent, BindingA.Get()); });
		const FAnimatedActor ActorB = EvalWorld.Spawn(Mesh, Player, TEXT("CovUpper"), [&](UUAFComponent* InComponent) { SetBindingProperty->SetObjectPropertyValue_InContainer(InComponent, BindingB.Get()); });
		ASSERT_THAT(IsTrue(ActorA.UAF != nullptr && ActorA.UAF->GetSetBinding() == BindingA.Get(), TEXT("Component A holds binding A")));
		ASSERT_THAT(IsTrue(ActorB.UAF != nullptr && ActorB.UAF->GetSetBinding() == BindingB.Get(), TEXT("Component B holds binding B")));

		EvalWorld.Tick(3, 1.0e-4f);

		const TArray<FTransform> Expected = ExpectedPose(RefSkeleton, 0.5);
		const TArray<FTransform>& RefPose = RefSkeleton.GetRefBonePose();
		const TArray<FTransform> PoseA = ActorA.GetLocalPose();
		const TArray<FTransform> PoseB = ActorB.GetLocalPose();
		ASSERT_THAT(IsTrue(PoseA.Num() >= 2 && PoseB.Num() >= 2, TEXT("Both meshes produced a pose")));

		auto RotDelta = [](const FTransform& A, const FTransform& B) { return FMath::RadiansToDegrees(A.GetRotation().GetNormalized().AngularDistance(B.GetRotation().GetNormalized())); };
		ASSERT_THAT(IsTrue(RotDelta(PoseA[0], Expected[0]) < 0.1, FString::Printf(TEXT("Mesh A animates bone 0 (in its CovUpper): %.4f deg from clip"), RotDelta(PoseA[0], Expected[0]))));
		ASSERT_THAT(IsTrue(RotDelta(PoseA[1], RefPose[1]) < 0.01, FString::Printf(TEXT("Mesh A leaves bone 1 (not in its CovUpper) at bind pose: %.4f deg"), RotDelta(PoseA[1], RefPose[1]))));
		ASSERT_THAT(IsTrue(RotDelta(PoseB[1], Expected[1]) < 0.1, FString::Printf(TEXT("Mesh B animates bone 1 (in its CovUpper): %.4f deg from clip"), RotDelta(PoseB[1], Expected[1]))));
		ASSERT_THAT(IsTrue(RotDelta(PoseB[0], RefPose[0]) < 0.01, FString::Printf(TEXT("Mesh B leaves bone 0 (not in its CovUpper) at bind pose: %.4f deg"), RotDelta(PoseB[0], RefPose[0]))));
	}

	// CovID: G4-059 - Abstract blend mask acceptance: Blend Layer accepts it, Layer Stack layer + Apply Additive refuse it,
	// a set added to the mask's collection starts at weight 0
	TEST_METHOD(AbstractBlendMaskAcceptanceRules)
	{
		using namespace UE::UAF;

		TStrongObjectPtr<UAbstractSkeletonSetCollection> Collection(NewObject<UAbstractSkeletonSetCollection>(GetTransientPackage(), NAME_None, RF_Transient));
		TStrongObjectPtr<UUAFAbstractBlendMask> Mask(NewObject<UUAFAbstractBlendMask>(GetTransientPackage(), NAME_None, RF_Transient));
		Mask->SetSetCollection(Collection.Get());

		// Blend Layer: FBindableObject filtered on UUAFBlendMask, which an abstract mask is
		const FUAFBlendLayerNodeDesc BlendLayer;
		ASSERT_THAT(IsTrue(BlendLayer.BlendMask.GetObjectClass() != nullptr && Mask->IsA(BlendLayer.BlendMask.GetObjectClass()), TEXT("Blend Layer accepts an Abstract blend mask")));

		// Layer Stack layer properties: FBindableObject filtered on UUAFSkeletonBlendMask
		const FUAFLayerProperties LayerProperties;
		ASSERT_THAT(IsTrue(LayerProperties.BlendMask.GetObjectClass() == UUAFSkeletonBlendMask::StaticClass(), TEXT("Layer Stack mask is filtered on Skeleton blend masks")));
		ASSERT_THAT(IsFalse(Mask->IsA(LayerProperties.BlendMask.GetObjectClass()), TEXT("Layer Stack refuses an Abstract blend mask")));

		// Apply Additive: a hard TObjectPtr<UUAFSkeletonBlendMask>
		const FObjectProperty* AdditiveMask = CastField<FObjectProperty>(FUAFApplyAdditiveNodeDesc::StaticStruct()->FindPropertyByName(TEXT("BlendMask")));
		ASSERT_THAT(IsNotNull(AdditiveMask, TEXT("Apply Additive has a BlendMask property")));
		ASSERT_THAT(IsFalse(Mask->IsA(AdditiveMask->PropertyClass), TEXT("Apply Additive refuses an Abstract blend mask")));

		// New set weights start at 0
		const FUAFSetGuid NewSet = Collection->AddSet(TEXT("CovNewSet"));
		const FUAFNamedSetWeight* Weight = static_cast<const UUAFAbstractBlendMask*>(Mask.Get())->FindSetWeight(NewSet);
		ASSERT_THAT(IsNotNull(Weight, TEXT("The mask tracks the set added to its collection")));
		ASSERT_THAT(IsTrue(Weight->Weight == 0.0f, FString::Printf(TEXT("A new set's weight starts at 0, got %f"), Weight->Weight)));
	}
};

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
