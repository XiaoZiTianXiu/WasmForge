// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

// Shared end-to-end evaluation harness for the coverage tests (Control Rig, Abstract Skeleton, ACL, Performance).
//
// Runs a single UAF anim node tree the way the modifier stack does (FUAFSystemFactoryAsset_AnimNode ->
// FUAFRunAnimNodeComponent), hosted by a UUAFComponent on an actor in a transient Game world, and reads the
// resulting pose back from the actor's USkeletalMeshComponent. Everything it touches is public API, so no
// friendship with the runtime types is needed. Content-independent: it uses /Engine/EngineMeshes/SkeletalCube
// and transient sequences only.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "AnimNode/UAFRunAnimNodeComponent.h"
#include "Animation/AnimData/IAnimationDataController.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "Component/AnimNextComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Module/AnimNextModule.h"
#include "Module/UAFSystemAssetData.h"
#include "StructUtils/InstancedStruct.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimNodes/UAFSequencePlayerNode.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

namespace UE::UAF::Coverage::RigEval
{
	inline USkeletalMesh* LoadCubeMesh()
	{
		return LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube"));
	}

	// Deterministic, slow-moving per-bone animation so that sampling a few 1e-4 s off target stays well under tolerance.
	// Bone i rotates about Z by up to (10 + 5i) degrees and translates by up to (2 + i) cm in X over the clip.
	inline FTransform ExpectedKey(const FTransform& RefLocal, int32 BoneIndex, float Alpha)
	{
		const double Degrees = (10.0 + 5.0 * BoneIndex) * Alpha;
		const FQuat Delta(FVector::UpVector, FMath::DegreesToRadians(Degrees));
		FTransform Result = RefLocal;
		Result.SetRotation((RefLocal.GetRotation() * Delta).GetNormalized());
		Result.SetTranslation(RefLocal.GetTranslation() + FVector((2.0 + BoneIndex) * Alpha, 0.0, 0.0));
		return Result;
	}

	// Creates a transient 1 second, 30 fps sequence animating every bone of InSkeleton (see ExpectedKey).
	// Compresses with the default settings; callers may recompress (BoneCompressionSettings + CacheDerivedDataForCurrentPlatform).
	inline UAnimSequence* MakeAnimatedSequence(USkeleton* InSkeleton, const FName InName = NAME_None)
	{
		UAnimSequence* Sequence = NewObject<UAnimSequence>(GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UAnimSequence::StaticClass(), InName.IsNone() ? FName(TEXT("UAFCovSeq")) : InName), RF_Transient);
		Sequence->SetSkeleton(InSkeleton);

		const FReferenceSkeleton& RefSkeleton = InSkeleton->GetReferenceSkeleton();
		constexpr int32 NumFrames = 30;

		IAnimationDataController& Controller = Sequence->GetController();
		Controller.OpenBracket(NSLOCTEXT("UAFCovRigEval", "InitSequence", "InitSequence"), false);
		Controller.InitializeModel();
		Controller.SetFrameRate(FFrameRate(30, 1), false);
		Controller.SetNumberOfFrames(NumFrames, false);

		for (int32 BoneIndex = 0; BoneIndex < RefSkeleton.GetNum(); ++BoneIndex)
		{
			const FName BoneName = RefSkeleton.GetBoneName(BoneIndex);
			const FTransform RefLocal = RefSkeleton.GetRefBonePose()[BoneIndex];
			TArray<FVector> Positions;
			TArray<FQuat> Rotations;
			TArray<FVector> Scales;
			for (int32 Key = 0; Key <= NumFrames; ++Key)
			{
				const FTransform KeyTransform = ExpectedKey(RefLocal, BoneIndex, float(Key) / float(NumFrames));
				Positions.Add(KeyTransform.GetTranslation());
				Rotations.Add(KeyTransform.GetRotation());
				Scales.Add(KeyTransform.GetScale3D());
			}
			Controller.AddBoneCurve(BoneName, false);
			Controller.SetBoneTrackKeys(BoneName, Positions, Rotations, Scales, false);
		}

		// Imports mark the model populated before closing the bracket - without it the authored tracks never reach the
		// compressed data the samplers read (same as NotifyHandlerTests.cpp)
		Controller.NotifyPopulated();
		Controller.CloseBracket(false);

		// Part of the compression DDC key: keeps these sequences off DDC entries that early (unpopulated-model) runs of
		// this harness left behind with the same key data
		Sequence->CompressionErrorThresholdScale = 0.99f;

		// Compress synchronously so evaluation never sees a stale (pre-key) compression from the async DDC request
		Sequence->CacheDerivedDataForCurrentPlatform();
		Sequence->WaitOnExistingCompression();
		return Sequence;
	}

	inline TInstancedStruct<FUAFAnimNodeDesc> MakeSequencePlayer(UAnimSequence* InSequence, float InStartTime)
	{
		TInstancedStruct<FUAFAnimNodeDesc> DescStruct;
		DescStruct.InitializeAs<FUAFSequencePlayerNodeDesc>();
		FUAFSequencePlayerNodeDesc& Desc = DescStruct.GetMutable<FUAFSequencePlayerNodeDesc>();
		Desc.Sequence = InSequence;
		Desc.LoopMode = EAnimAssetLoopMode::ForceLoop;
		Desc.StartTime = InStartTime;
		return DescStruct;
	}

	// Converts component space transforms back to parent-relative (local) transforms
	inline TArray<FTransform> ToLocal(const FReferenceSkeleton& RefSkeleton, const TArray<FTransform>& ComponentSpace)
	{
		TArray<FTransform> Local;
		Local.SetNum(ComponentSpace.Num());
		for (int32 BoneIndex = 0; BoneIndex < ComponentSpace.Num(); ++BoneIndex)
		{
			const int32 ParentIndex = BoneIndex < RefSkeleton.GetNum() ? RefSkeleton.GetParentIndex(BoneIndex) : INDEX_NONE;
			Local[BoneIndex] = ParentIndex == INDEX_NONE ? ComponentSpace[BoneIndex] : ComponentSpace[BoneIndex].GetRelativeTransform(ComponentSpace[ParentIndex]);
		}
		return Local;
	}

	// Largest translation delta (cm) and rotation delta (deg) between two equally sized poses
	struct FCoveragePoseDelta
	{
		double MaxTranslation = 0.0;
		double MaxRotationDeg = 0.0;
		bool bSizeMismatch = false;
		bool bHasNaN = false;
	};

	inline FCoveragePoseDelta ComparePoses(const TArray<FTransform>& A, const TArray<FTransform>& B)
	{
		FCoveragePoseDelta Delta;
		if (A.Num() != B.Num() || A.IsEmpty())
		{
			Delta.bSizeMismatch = true;
			return Delta;
		}
		for (int32 Index = 0; Index < A.Num(); ++Index)
		{
			Delta.bHasNaN |= A[Index].ContainsNaN() || B[Index].ContainsNaN();
			Delta.MaxTranslation = FMath::Max(Delta.MaxTranslation, (A[Index].GetTranslation() - B[Index].GetTranslation()).Size());
			Delta.MaxRotationDeg = FMath::Max(Delta.MaxRotationDeg, FMath::RadiansToDegrees(A[Index].GetRotation().GetNormalized().AngularDistance(B[Index].GetRotation().GetNormalized())));
		}
		return Delta;
	}

	inline FString ToString(const FCoveragePoseDelta& Delta)
	{
		return FString::Printf(TEXT("maxT=%.5fcm maxR=%.5fdeg sizeMismatch=%d nan=%d"), Delta.MaxTranslation, Delta.MaxRotationDeg, Delta.bSizeMismatch ? 1 : 0, Delta.bHasNaN ? 1 : 0);
	}

	// One animated actor: a SkeletalCube mesh component driven by a UAF component running a single anim node
	struct FAnimatedActor
	{
		AActor* Actor = nullptr;
		USkeletalMeshComponent* Mesh = nullptr;
		UUAFComponent* UAF = nullptr;

		TArray<FTransform> GetLocalPose() const
		{
			if (Mesh == nullptr || Mesh->GetSkeletalMeshAsset() == nullptr)
			{
				return {};
			}
			return ToLocal(Mesh->GetSkeletalMeshAsset()->GetRefSkeleton(), Mesh->GetComponentSpaceTransforms());
		}
	};

	// A transient Game world that ticks UAF components
	struct FEvalWorld
	{
		UWorld* World = nullptr;

		bool Init(const TCHAR* InName)
		{
			World = UWorld::CreateWorld(EWorldType::Game, false, FName(InName));
			if (World == nullptr)
			{
				return false;
			}
			FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
			WorldContext.SetCurrentWorld(World);
			World->InitializeActorsForPlay(FURL());
			World->BeginPlay();
			return true;
		}

		// Spawns an actor whose UAF component runs InAsset. InPreRegister runs on the UAF component before it registers
		// (e.g. to author EditDefaultsOnly bindings through reflection).
		FAnimatedActor SpawnWithAsset(USkeletalMesh* InMesh, TInstancedStruct<FUAFSystemFactoryAsset>&& InAsset, TFunctionRef<void(UUAFComponent*)> InPreRegister)
		{
			FAnimatedActor Result;
			Result.Actor = World->SpawnActor<AActor>();
			if (Result.Actor == nullptr)
			{
				return Result;
			}

			Result.Mesh = NewObject<USkeletalMeshComponent>(Result.Actor, TEXT("Mesh"));
			Result.Mesh->SetSkeletalMesh(InMesh);
			// The mesh must not refresh its own (reference) pose over the one UAF writes
			Result.Mesh->PrimaryComponentTick.bCanEverTick = false;
			// UAF only writes to a mesh that is not driven by its own animation (RigUnit_AnimNextWriteSkeletalMeshComponentPose)
			Result.Mesh->bEnableAnimation = false;
			Result.Actor->SetRootComponent(Result.Mesh);
			Result.Mesh->RegisterComponent();

			Result.UAF = NewObject<UUAFComponent>(Result.Actor, TEXT("UAF"));
			Result.UAF->SetAsset(MoveTemp(InAsset));
			InPreRegister(Result.UAF);
			Result.UAF->RegisterComponent();
			static_cast<UActorComponent*>(Result.UAF)->Activate();
			return Result;
		}

		// Spawns an actor whose UAF component runs a single anim node tree (the modifier-stack style system)
		FAnimatedActor Spawn(USkeletalMesh* InMesh, const TInstancedStruct<FUAFAnimNodeDesc>& InRoot, FName InAttributeSet = NAME_None, TFunctionRef<void(UUAFComponent*)> InPreRegister = [](UUAFComponent*) {})
		{
			return SpawnWithAsset(InMesh, TInstancedStruct<FUAFSystemFactoryAsset>::Make<FUAFSystemFactoryAsset_AnimNode>(FUAFAnimNodeDescEx::Make(InRoot, {}), InAttributeSet), InPreRegister);
		}

		// Spawns an actor whose UAF component runs InSystem
		FAnimatedActor SpawnSystem(USkeletalMesh* InMesh, UUAFSystem* InSystem)
		{
			return SpawnWithAsset(InMesh, TInstancedStruct<FUAFSystemFactoryAsset>::Make<FUAFSystemFactoryAsset_System>(InSystem), [](UUAFComponent*) {});
		}

		void Tick(int32 InFrames, float InDeltaTime, TFunctionRef<void(int32)> InBetweenFrames = [](int32) {})
		{
			for (int32 Frame = 0; Frame < InFrames; ++Frame)
			{
				// Tick functions run at most once per GFrameCounter value and a latent-free test runs inside one engine
				// frame, so advance the counter or every tick after the first is skipped
				++GFrameCounter;
				World->Tick(LEVELTICK_All, InDeltaTime);
				InBetweenFrames(Frame);
			}
		}

		void Teardown()
		{
			if (World != nullptr)
			{
				// Destroy the world first so its simulation actors are removed while the world still has a context
				World->DestroyWorld(false);
				GEngine->DestroyWorldContext(World);
				World = nullptr;
			}
			CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		}

		~FEvalWorld()
		{
			Teardown();
		}
	};

	// Samples the engine (AnimBP) decompression path for every bone at InTime
	inline TArray<FTransform> SampleEngine(const UAnimSequence* InSequence, double InTime, bool bUseRawData)
	{
		const FReferenceSkeleton& RefSkeleton = InSequence->GetSkeleton()->GetReferenceSkeleton();
		TArray<FTransform> Result;
		Result.SetNum(RefSkeleton.GetNum());
		const FAnimExtractContext Context(InTime, false, FDeltaTimeRecord(), true);
		for (int32 BoneIndex = 0; BoneIndex < RefSkeleton.GetNum(); ++BoneIndex)
		{
			InSequence->GetBoneTransform(Result[BoneIndex], FSkeletonPoseBoneIndex(BoneIndex), Context, bUseRawData);
		}
		return Result;
	}

	// The closed-form pose that the keys of MakeAnimatedSequence encode at InTime (exact at keys, linear in between)
	inline TArray<FTransform> ExpectedPose(const FReferenceSkeleton& RefSkeleton, double InTime)
	{
		TArray<FTransform> Result;
		for (int32 BoneIndex = 0; BoneIndex < RefSkeleton.GetNum(); ++BoneIndex)
		{
			Result.Add(ExpectedKey(RefSkeleton.GetRefBonePose()[BoneIndex], BoneIndex, float(InTime)));
		}
		return Result;
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
