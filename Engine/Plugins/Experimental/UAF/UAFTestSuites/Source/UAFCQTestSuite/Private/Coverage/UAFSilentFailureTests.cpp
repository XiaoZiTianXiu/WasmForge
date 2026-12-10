// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// UAF coverage plan: Debugging - silent failures.
// A UAF component on an actor in a transient Game world runs a single sequence player (the Anim Node system,
// FUAFSystemFactoryAsset_AnimNode) on the engine SkeletalCube; the pose is read back from the skeletal mesh component.
// Content-independent. The world is the shared UAFRigEvalHarness.h one.

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "UAFCoverageCommon.h"
#include "UAFRigEvalHarness.h"

#include "CQTest.h"

#include "AnimNode/UAFRunAnimNodeComponent.h"
#include "Animation/AnimData/IAnimationDataController.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "Component/AnimNextComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/EngineTypes.h"
#include "Engine/Engine.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/OutputDevice.h"
#include "Module/UAFSystemAssetData.h"
#include "StructUtils/InstancedStruct.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimNodes/UAFSequencePlayerNode.h"
#include "UAFTestsUtilities.h"
#include "UObject/Package.h"

namespace UE::UAF::Coverage::SilentFailures
{
	using namespace UE::UAF;

	static USkeletalMesh* LoadCubeMesh()
	{
		return LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube"));
	}

	// 1 s, 30 fps; bone i rotates about Z by up to (10 + 5i) degrees and moves (2 + i) cm in X over the clip
	static UAnimSequence* MakeAnimatedSequence(USkeleton* InSkeleton)
	{
		UAnimSequence* Sequence = NewObject<UAnimSequence>(GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UAnimSequence::StaticClass(), TEXT("UAFCovSilentSeq")), RF_Transient);
		Sequence->SetSkeleton(InSkeleton);
		const FReferenceSkeleton& RefSkeleton = InSkeleton->GetReferenceSkeleton();
		constexpr int32 NumFrames = 30;

		IAnimationDataController& Controller = Sequence->GetController();
		Controller.OpenBracket(NSLOCTEXT("UAFCovSilent", "InitSequence", "InitSequence"), false);
		Controller.InitializeModel();
		Controller.SetFrameRate(FFrameRate(30, 1), false);
		Controller.SetNumberOfFrames(NumFrames, false);
		for (int32 BoneIndex = 0; BoneIndex < RefSkeleton.GetNum(); ++BoneIndex)
		{
			const FTransform RefLocal = RefSkeleton.GetRefBonePose()[BoneIndex];
			TArray<FVector> Positions;
			TArray<FQuat> Rotations;
			TArray<FVector> Scales;
			for (int32 Key = 0; Key <= NumFrames; ++Key)
			{
				const float Alpha = float(Key) / float(NumFrames);
				const FQuat Delta(FVector::UpVector, FMath::DegreesToRadians((10.0 + 5.0 * BoneIndex) * Alpha));
				Positions.Add(RefLocal.GetTranslation() + FVector((2.0 + BoneIndex) * Alpha, 0.0, 0.0));
				Rotations.Add((RefLocal.GetRotation() * Delta).GetNormalized());
				Scales.Add(RefLocal.GetScale3D());
			}
			Controller.AddBoneCurve(RefSkeleton.GetBoneName(BoneIndex), false);
			Controller.SetBoneTrackKeys(RefSkeleton.GetBoneName(BoneIndex), Positions, Rotations, Scales, false);
		}
		// Without NotifyPopulated the authored tracks never reach the compressed data (and a bad result is cached in the DDC)
		Controller.NotifyPopulated();
		Controller.CloseBracket(false);
		Sequence->CompressionErrorThresholdScale = 0.98f;
		Sequence->CacheDerivedDataForCurrentPlatform();
		Sequence->WaitOnExistingCompression();
		return Sequence;
	}

	static TInstancedStruct<FUAFAnimNodeDesc> MakeSequencePlayer(UAnimSequence* InSequence)
	{
		TInstancedStruct<FUAFAnimNodeDesc> DescStruct;
		DescStruct.InitializeAs<FUAFSequencePlayerNodeDesc>();
		FUAFSequencePlayerNodeDesc& Desc = DescStruct.GetMutable<FUAFSequencePlayerNodeDesc>();
		Desc.Sequence = InSequence;
		Desc.LoopMode = EAnimAssetLoopMode::ForceLoop;
		Desc.StartTime = 0.5f;
		return DescStruct;
	}

	// Largest per-bone distance of a mesh component's local pose from the reference pose (cm, degrees)
	static FVector2D DistanceFromRefPose(const USkeletalMeshComponent* InMesh)
	{
		const FReferenceSkeleton& RefSkeleton = InMesh->GetSkeletalMeshAsset()->GetRefSkeleton();
		const TArray<FTransform>& ComponentSpace = InMesh->GetComponentSpaceTransforms();
		FVector2D Max(0.0, 0.0);
		for (int32 BoneIndex = 0; BoneIndex < ComponentSpace.Num() && BoneIndex < RefSkeleton.GetNum(); ++BoneIndex)
		{
			const int32 Parent = RefSkeleton.GetParentIndex(BoneIndex);
			const FTransform Local = Parent == INDEX_NONE ? ComponentSpace[BoneIndex] : ComponentSpace[BoneIndex].GetRelativeTransform(ComponentSpace[Parent]);
			const FTransform& Ref = RefSkeleton.GetRefBonePose()[BoneIndex];
			Max.X = FMath::Max(Max.X, (Local.GetTranslation() - Ref.GetTranslation()).Size());
			Max.Y = FMath::Max(Max.Y, FMath::RadiansToDegrees(Local.GetRotation().AngularDistance(Ref.GetRotation())));
		}
		return Max;
	}

	using UE::UAF::Coverage::RigEval::FEvalWorld;
	using UE::UAF::Coverage::FLogCapture;

	// Adds a skeletal mesh component to the actor; the first one becomes the root
	static USkeletalMeshComponent* AddMesh(AActor* InActor, USkeletalMesh* InMesh, FName InName, bool bInEnableAnimation)
	{
		USkeletalMeshComponent* Mesh = NewObject<USkeletalMeshComponent>(InActor, InName);
		Mesh->SetSkeletalMesh(InMesh);
		// Like a real character the mesh ticks; with Enable Animation on it owns its pose
		Mesh->bEnableAnimation = bInEnableAnimation;
		if (InActor->GetRootComponent() == nullptr)
		{
			InActor->SetRootComponent(Mesh);
		}
		else
		{
			Mesh->SetupAttachment(InActor->GetRootComponent());
		}
		Mesh->RegisterComponent();
		return Mesh;
	}

	// Adds a UAF component running a single anim node tree, writing to InOutputComponent (null: the actor's mesh)
	static UUAFComponent* AddUAF(AActor* InActor, const TInstancedStruct<FUAFAnimNodeDesc>& InRoot, USkeletalMeshComponent* InOutputComponent)
	{
		UUAFComponent* UAF = NewObject<UUAFComponent>(InActor, TEXT("UAF"));
		UAF->SetAsset(TInstancedStruct<FUAFSystemFactoryAsset>::Make<FUAFSystemFactoryAsset_AnimNode>(FUAFAnimNodeDescEx::Make(InRoot, {}), NAME_None));
		if (InOutputComponent)
		{
			// OutputComponent is EditDefaultsOnly; author it the way the Details panel would (reflection)
			if (const FStructProperty* Property = FindFProperty<FStructProperty>(UUAFComponent::StaticClass(), TEXT("OutputComponent")))
			{
				FComponentReference* Reference = Property->ContainerPtrToValuePtr<FComponentReference>(UAF);
				Reference->OverrideComponent = InOutputComponent;
				Reference->ComponentProperty = InOutputComponent->GetFName();
			}
		}
		UAF->RegisterComponent();
		static_cast<UActorComponent*>(UAF)->Activate();
		return UAF;
	}

	// A bone moved by UAF is more than 2 degrees or 0.5 cm away from the reference pose half way through the clip
	static bool IsAnimatedByUAF(const FVector2D& InDistance)
	{
		return InDistance.Y > 2.0 || InDistance.X > 0.5;
	}

	static bool IsAtRefPose(const FVector2D& InDistance)
	{
		return InDistance.Y < 0.01 && InDistance.X < 0.001;
	}

TEST_CLASS(FUAFSilentFailureTests, "Animation.UAF.Coverage.Debugging")
{
	// CovID: G4-116 - Enable Animation on the output mesh blocks the UAF pose (mesh stays at its own pose); turning it off restores UAF output
	TEST_METHOD(EnableAnimation_BlocksUAFPose_TurningOffRestores)
	{
		USkeletalMesh* CubeMesh = LoadCubeMesh();
		ASSERT_THAT(IsTrue(CubeMesh != nullptr && CubeMesh->GetSkeleton() != nullptr, TEXT("SkeletalCube failed to load")));
		UAnimSequence* Sequence = MakeAnimatedSequence(CubeMesh->GetSkeleton());

		FEvalWorld World;
		ASSERT_THAT(IsTrue(World.Init(TEXT("UAFCovEnableAnimation"))));
		AActor* Actor = World.World->SpawnActor<AActor>();
		ASSERT_THAT(IsNotNull(Actor));
		USkeletalMeshComponent* Mesh = AddMesh(Actor, CubeMesh, TEXT("Mesh"), /*bEnableAnimation*/ true);
		AddUAF(Actor, MakeSequencePlayer(Sequence), nullptr);

		FLogCapture Capture(NAME_None, ELogVerbosity::Warning);
		World.Tick(6, UE::UAF::Coverage::DefaultTickDelta);
		const FVector2D Blocked = DistanceFromRefPose(Mesh);
		const int32 WarningsWhileBlocked = Capture.CountContaining(TEXT("bEnableAnimation is true"));

		Mesh->bEnableAnimation = false;
		World.Tick(6, UE::UAF::Coverage::DefaultTickDelta);
		const FVector2D Restored = DistanceFromRefPose(Mesh);

		UE_LOGF(LogUAFCoverage, Display, "[UAFCov] EnableAnimation: on -> %.3fcm %.3fdeg from ref (warnings %d); off -> %.3fcm %.3fdeg",
			Blocked.X, Blocked.Y, WarningsWhileBlocked, Restored.X, Restored.Y);
		ASSERT_THAT(IsTrue(IsAtRefPose(Blocked), FString::Printf(TEXT("With Enable Animation on the mesh should not take the UAF pose (%.3fcm %.3fdeg from ref)"), Blocked.X, Blocked.Y)));
		ASSERT_THAT(IsTrue(IsAnimatedByUAF(Restored), FString::Printf(TEXT("With Enable Animation off the UAF pose should be written (%.3fcm %.3fdeg from ref)"), Restored.X, Restored.Y)));
		// DOC-305: the blocked write is reported (RigUnit_AnimNextWriteSkeletalMeshComponentPose.cpp:67, reached by the Anim Node system too)
		ASSERT_THAT(IsTrue(WarningsWhileBlocked > 0, TEXT("No LogAnimation warning containing 'bEnableAnimation is true' while the UAF pose was blocked")));
	}

	// CovID: G4-117 - Output Component selects which skeletal mesh UAF drives: with two meshes and Output Component = mesh B,
	// mesh B animates and mesh A keeps its reference pose
	TEST_METHOD(OutputComponent_DrivesTheSelectedMeshOnly)
	{
		USkeletalMesh* CubeMesh = LoadCubeMesh();
		ASSERT_THAT(IsTrue(CubeMesh != nullptr && CubeMesh->GetSkeleton() != nullptr, TEXT("SkeletalCube failed to load")));
		UAnimSequence* Sequence = MakeAnimatedSequence(CubeMesh->GetSkeleton());

		FEvalWorld World;
		ASSERT_THAT(IsTrue(World.Init(TEXT("UAFCovOutputComponent"))));
		AActor* Actor = World.World->SpawnActor<AActor>();
		ASSERT_THAT(IsNotNull(Actor));
		USkeletalMeshComponent* MeshA = AddMesh(Actor, CubeMesh, TEXT("MeshA"), false);
		USkeletalMeshComponent* MeshB = AddMesh(Actor, CubeMesh, TEXT("MeshB"), false);
		AddUAF(Actor, MakeSequencePlayer(Sequence), MeshB);

		World.Tick(6, UE::UAF::Coverage::DefaultTickDelta);
		const FVector2D DistanceA = DistanceFromRefPose(MeshA);
		const FVector2D DistanceB = DistanceFromRefPose(MeshB);
		UE_LOGF(LogUAFCoverage, Display, "[UAFCov] OutputComponent=MeshB: A %.3fcm %.3fdeg, B %.3fcm %.3fdeg from ref", DistanceA.X, DistanceA.Y, DistanceB.X, DistanceB.Y);
		ASSERT_THAT(IsTrue(IsAnimatedByUAF(DistanceB), FString::Printf(TEXT("Output Component mesh B should animate (%.3fcm %.3fdeg from ref)"), DistanceB.X, DistanceB.Y)));
		ASSERT_THAT(IsTrue(IsAtRefPose(DistanceA), FString::Printf(TEXT("Mesh A is not the Output Component and should keep its ref pose (%.3fcm %.3fdeg from ref)"), DistanceA.X, DistanceA.Y)));
	}
};

} // namespace UE::UAF::Coverage::SilentFailures

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
