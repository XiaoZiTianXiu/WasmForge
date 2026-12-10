// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Coverage tests for UAF robustness under engine stress conditions (Performance / GC).

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "UAFCoverageCommon.h"
#include "UAFRigEvalHarness.h"

#include "CQTest.h"

#include "AnimNextTest.h"
#include "Module/UAFWeakSystemReference.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

TEST_CLASS(FUAFPerformanceTests, "Animation.UAF.Coverage.Performance")
{
	AFTER_EACH()
	{
		UE::UAF::Tests::FUtils::CleanupAfterTests();
	}

	// CovID: G4-157 - Forced GC every frame while 20 UAF characters evaluate: no crash/use-after-free, poses stay valid.
	// Equivalent of gc.CollectGarbageEveryFrame 1: a full CollectGarbage runs between every world tick.
	TEST_METHOD(ForcedGarbageCollectionEveryFrame_TwentyCharacters)
	{
		using namespace UE::UAF;
		using namespace UE::UAF::Coverage::RigEval;

		USkeletalMesh* Mesh = LoadCubeMesh();
		ASSERT_THAT(IsNotNull(Mesh, TEXT("SkeletalCube must load")));

		// Each component's AssetData (a UPROPERTY) holds the desc that holds its sequence. It is cleared once the system is
		// allocated, so only the running system instances (the UAF system pool's reference collector) can keep the sequences alive.
		const FStructProperty* AssetDataProperty = CastField<FStructProperty>(UUAFComponent::StaticClass()->FindPropertyByName(TEXT("AssetData")));
		ASSERT_THAT(IsTrue(AssetDataProperty != nullptr && AssetDataProperty->Struct == FInstancedStruct::StaticStruct(), TEXT("UUAFComponent has a reflected AssetData instanced struct")));
		CA_ASSUME(AssetDataProperty != nullptr);

		TArray<TWeakObjectPtr<UAnimSequence>> WeakSequences;
		FEvalWorld EvalWorld;
		ASSERT_THAT(IsTrue(EvalWorld.Init(TEXT("UAFCovForcedGC"))));

		constexpr int32 NumCharacters = 20;
		constexpr int32 NumFrames = 45; // 1.5 s of a looping 1 s clip, so the final pose is well away from the ref pose
		constexpr float Dt = UE::UAF::Coverage::DefaultTickDelta;

		TArray<FAnimatedActor> Characters;
		for (int32 Index = 0; Index < NumCharacters; ++Index)
		{
			UAnimSequence* Sequence = MakeAnimatedSequence(Mesh->GetSkeleton(), *FString::Printf(TEXT("UAFCovGCSeq_%d"), Index));
			WeakSequences.Add(Sequence);
			Characters.Add(EvalWorld.Spawn(Mesh, MakeSequencePlayer(Sequence, 0.0f)));
			ASSERT_THAT(IsNotNull(Characters.Last().UAF, TEXT("Character spawned")));
			ASSERT_THAT(IsTrue(Characters.Last().UAF->GetSystemReference().IsValid(), FString::Printf(TEXT("Character %d: system allocated"), Index)));
			AssetDataProperty->ContainerPtrToValuePtr<TInstancedStruct<FUAFSystemFactoryAsset>>(Characters.Last().UAF)->Reset();
			ASSERT_THAT(IsFalse(Characters.Last().UAF->GetAssetData().IsValid(), FString::Printf(TEXT("Character %d: component no longer references its desc"), Index)));
		}

		int32 GCCount = 0;
		EvalWorld.Tick(NumFrames, Dt, [&GCCount](int32)
		{
			CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
			++GCCount;
		});
		ASSERT_THAT(AreEqual(NumFrames, GCCount, TEXT("A GC ran after every frame")));

		for (int32 Index = 0; Index < NumCharacters; ++Index)
		{
			ASSERT_THAT(IsTrue(WeakSequences[Index].IsValid(), FString::Printf(TEXT("Character %d: its sequence is kept alive by the running system"), Index)));
			ASSERT_THAT(IsTrue(IsValid(Characters[Index].UAF) && Characters[Index].UAF->GetSystemReference().IsValid(), FString::Printf(TEXT("Character %d: system still live"), Index)));
		}

		// Every character played the same clip from 0 at the same rate, so every pose is the clip pose at some frame time
		const FReferenceSkeleton& RefSkeleton = Mesh->GetRefSkeleton();
		const TArray<FTransform> FirstPose = Characters[0].GetLocalPose();
		const FCoveragePoseDelta VsRef = ComparePoses(FirstPose, RefSkeleton.GetRefBonePose());
		ASSERT_THAT(IsTrue(!VsRef.bSizeMismatch && !VsRef.bHasNaN && VsRef.MaxRotationDeg > 1.0, FString(TEXT("Character 0 is animated (not ref pose): ")) + ToString(VsRef)));

		double BestError = TNumericLimits<double>::Max();
		for (int32 Frame = 0; Frame <= NumFrames + 1; ++Frame)
		{
			const double Time = FMath::Fmod(Frame * double(Dt), 1.0);
			const FCoveragePoseDelta Delta = ComparePoses(FirstPose, ExpectedPose(RefSkeleton, Time));
			BestError = FMath::Min(BestError, Delta.MaxTranslation + Delta.MaxRotationDeg);
		}
		ASSERT_THAT(IsTrue(BestError < 0.1, FString::Printf(TEXT("Character 0 pose equals the clip pose at a frame time (best error %.5f)"), BestError)));

		for (int32 Index = 1; Index < NumCharacters; ++Index)
		{
			const FCoveragePoseDelta Delta = ComparePoses(Characters[Index].GetLocalPose(), FirstPose);
			ASSERT_THAT(IsTrue(!Delta.bSizeMismatch && !Delta.bHasNaN && Delta.MaxTranslation < 1.0e-3 && Delta.MaxRotationDeg < 1.0e-3,
				FString::Printf(TEXT("Character %d pose is valid and matches character 0: %s"), Index, *ToString(Delta))));
		}
	}
};

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
