// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Coverage tests for UAFACLPlugin: the UAF-format ACL decompression specializations.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "CQTest.h"
#include "UAFRigEvalHarness.h"

#include "AnimNextTest.h"
#include "AnimBoneCompressionCodec_ACL.h"
#include "AnimBoneCompressionCodec_ACLCustom.h"
#include "AnimBoneCompressionCodec_ACLSafe.h"
#include "AnimBoneCompressionCodec_ACLDatabase.h"
#include "Animation/AnimBoneCompressionSettings.h"
#include "Animation/AnimCompressionTypes.h"
#include "Misc/ScopeExit.h"
#include "Modules/ModuleManager.h"
#include "UObject/StrongObjectPtr.h"
#include "UAFTestsUtilities.h"

namespace UE::UAF::Coverage::ACL
{
	using FDecompressionFun = UAnimBoneCompressionCodec_ACLBase::FDecompressionFun;

	// The UAF slot of a codec class' decompression table
	template<typename CodecType>
	FDecompressionFun& UAFSlot()
	{
		return CodecType::DecompressionFunMap[static_cast<uint8>(EAnimationPoseFormatType::UAF)];
	}

	// Compresses InSequence with a fresh settings object holding a single codec of the given class
	template<typename CodecType>
	UAnimBoneCompressionCodec* CompressWith(UAnimSequence* InSequence)
	{
		UAnimBoneCompressionSettings* Settings = NewObject<UAnimBoneCompressionSettings>(InSequence, NAME_None, RF_Transient);
		CodecType* Codec = NewObject<CodecType>(Settings, NAME_None, RF_Transient);
		Settings->Codecs.Add(Codec);
		InSequence->BoneCompressionSettings = Settings;
		InSequence->CacheDerivedDataForCurrentPlatform();
		InSequence->WaitOnExistingCompression();
		return Codec;
	}

	// Engine (AnimBP-path) sample that best matches a UAF pose evaluated within [InTime, InTime + InSlack]
	inline RigEval::FCoveragePoseDelta BestEngineDelta(const UAnimSequence* InSequence, const TArray<FTransform>& InUAFPose, double InTime, double InStep, int32 InSteps)
	{
		RigEval::FCoveragePoseDelta Best;
		Best.MaxTranslation = TNumericLimits<double>::Max();
		for (int32 Step = 0; Step <= InSteps; ++Step)
		{
			const RigEval::FCoveragePoseDelta Delta = RigEval::ComparePoses(InUAFPose, RigEval::SampleEngine(InSequence, InTime + Step * InStep, /*bUseRawData*/ false));
			if (Delta.bSizeMismatch)
			{
				return Delta;
			}
			if (Delta.MaxTranslation + Delta.MaxRotationDeg < Best.MaxTranslation + Best.MaxRotationDeg)
			{
				Best = Delta;
			}
		}
		return Best;
	}
}

TEST_CLASS(FUAFACLTests, "Animation.UAF.Coverage.ACL")
{
	AFTER_EACH()
	{
		UE::UAF::Tests::FUtils::CleanupAfterTests();
	}

	// Compresses with CodecType, evaluates through UAF with the UAFACLPlugin specialization, compares with the engine
	// (AnimBP) decompression, then disables the specialization (as if UAFACLPlugin were off) and checks the generic
	// fallback produces the same pose.
	template<typename CodecType>
	void RunParity(const TCHAR* InLabel)
	{
		using namespace UE::UAF;
		using namespace UE::UAF::Coverage::RigEval;
		using namespace UE::UAF::Coverage::ACL;

		USkeletalMesh* Mesh = LoadCubeMesh();
		ASSERT_THAT(IsNotNull(Mesh, TEXT("SkeletalCube must load")));
		TStrongObjectPtr<UAnimSequence> Sequence(MakeAnimatedSequence(Mesh->GetSkeleton(), FName(FString(TEXT("UAFCovACL_")) + InLabel)));

		UAnimBoneCompressionCodec* Codec = CompressWith<CodecType>(Sequence.Get());
		ASSERT_THAT(IsTrue(Sequence->IsCompressedDataValid(), FString::Printf(TEXT("%s: compressed data is valid"), InLabel)));
		{
			const UAnimSequence::FScopedCompressedAnimSequence Compressed = Sequence->GetCompressedData();
			ASSERT_THAT(IsTrue(Compressed.Get().BoneCompressionCodec != nullptr && Compressed.Get().BoneCompressionCodec->IsA<CodecType>(),
				FString::Printf(TEXT("%s: the sequence was compressed with the requested ACL codec"), InLabel)));
		}

		ASSERT_THAT(IsTrue(UAFSlot<CodecType>() != nullptr, FString::Printf(TEXT("%s: UAFACLPlugin registered a UAF-format decompression specialization"), InLabel)));
		ASSERT_THAT(IsTrue(Codec->SupportsPoseFormat(EAnimationPoseFormatType::UAF), FString::Printf(TEXT("%s: codec reports UAF pose format support"), InLabel)));

		constexpr float SampleTime = 0.51f;
		constexpr float Dt = 1.0e-4f;
		constexpr int32 Frames = 3;

		FEvalWorld EvalWorld;
		ASSERT_THAT(IsTrue(EvalWorld.Init(TEXT("UAFCovACL"))));

		// With the UAF specialization
		const FAnimatedActor Specialized = EvalWorld.Spawn(Mesh, MakeSequencePlayer(Sequence.Get(), SampleTime));
		ASSERT_THAT(IsNotNull(Specialized.UAF));
		EvalWorld.Tick(Frames, Dt);
		const TArray<FTransform> SpecializedPose = Specialized.GetLocalPose();

		const FCoveragePoseDelta VsRef = ComparePoses(SpecializedPose, Mesh->GetRefSkeleton().GetRefBonePose());
		ASSERT_THAT(IsTrue(!VsRef.bSizeMismatch && VsRef.MaxRotationDeg > 1.0, FString::Printf(TEXT("%s: sanity, the decoded pose is animated: %s"), InLabel, *ToString(VsRef))));

		const FCoveragePoseDelta VsEngine = BestEngineDelta(Sequence.Get(), SpecializedPose, SampleTime, Dt, Frames + 1);
		const FCoveragePoseDelta VsRaw = ComparePoses(SpecializedPose, ExpectedPose(Mesh->GetRefSkeleton(), SampleTime));

		// CovID: G4-111 - with the specialization removed, UAF falls back to the generic (AnimBP format) path
		TArray<FTransform> FallbackPose;
		bool bFallbackClaimedUAF = true;
		{
			FDecompressionFun Saved = UAFSlot<CodecType>();
			ON_SCOPE_EXIT { UAFSlot<CodecType>() = Saved; };
			UAFSlot<CodecType>() = nullptr;
			bFallbackClaimedUAF = Codec->SupportsPoseFormat(EAnimationPoseFormatType::UAF);

			const FAnimatedActor Fallback = EvalWorld.Spawn(Mesh, MakeSequencePlayer(Sequence.Get(), SampleTime));
			ASSERT_THAT(IsNotNull(Fallback.UAF));
			EvalWorld.Tick(Frames, Dt);
			FallbackPose = Fallback.GetLocalPose();
		}
		const FCoveragePoseDelta FallbackVsSpecialized = ComparePoses(FallbackPose, SpecializedPose);
		const FCoveragePoseDelta FallbackVsEngine = BestEngineDelta(Sequence.Get(), FallbackPose, SampleTime, Dt, Frames + 1);

		UE_LOGF(LogUAFCoverage, Display, "UAFCov ACL %ls: specialized vs engine %ls | specialized vs keys %ls | fallback vs specialized %ls | fallback vs engine %ls",
			InLabel, *ToString(VsEngine), *ToString(VsRaw), *ToString(FallbackVsSpecialized), *ToString(FallbackVsEngine));

		// The engine reference is UAnimSequence::GetBoneTransform, which decodes one track at a time (DecompressBone); the
		// AnimBP graph path decodes whole poses like UAF does. ACL Custom's single-track decode differs from its full-pose
		// decode by ~0.02deg, so the single-track comparison uses ACL's error budget and the 0.01 parity is asserted against
		// the codec's own AnimBP-format full-pose decode below.
		ASSERT_THAT(IsTrue(!VsEngine.bSizeMismatch && !VsEngine.bHasNaN && VsEngine.MaxTranslation < 0.05 && VsEngine.MaxRotationDeg < 0.05,
			FString::Printf(TEXT("%s: UAF decode matches engine single-bone decompression within ACL error (0.05cm/0.05deg): %s"), InLabel, *ToString(VsEngine))));
		ASSERT_THAT(IsTrue(!VsRaw.bSizeMismatch && VsRaw.MaxTranslation < 0.1 && VsRaw.MaxRotationDeg < 0.2,
			FString::Printf(TEXT("%s: UAF decode is the authored clip within compression error: %s"), InLabel, *ToString(VsRaw))));
		ASSERT_THAT(IsFalse(bFallbackClaimedUAF, FString::Printf(TEXT("%s: without the plugin the codec no longer claims UAF support"), InLabel)));
		ASSERT_THAT(IsTrue(!FallbackVsSpecialized.bSizeMismatch && !FallbackVsSpecialized.bHasNaN && FallbackVsSpecialized.MaxTranslation < 0.01 && FallbackVsSpecialized.MaxRotationDeg < 0.01,
			FString::Printf(TEXT("%s: UAF specialized decode equals the codec AnimBP-format (generic fallback) decode within 0.01cm/0.01deg: %s"), InLabel, *ToString(FallbackVsSpecialized))));
		ASSERT_THAT(IsTrue(Codec->SupportsPoseFormat(EAnimationPoseFormatType::UAF), FString::Printf(TEXT("%s: specialization restored"), InLabel)));
	}

	// CovID: G4-109 - UAFACLPlugin enabled and all ACL codec specializations registered
	TEST_METHOD(PluginLoadedAndAllCodecSpecializationsRegistered)
	{
		using namespace UE::UAF::Coverage::ACL;

		ASSERT_THAT(IsTrue(FModuleManager::Get().IsModuleLoaded(TEXT("UAFACLPlugin")), TEXT("UAFACLPlugin module is loaded")));
		ASSERT_THAT(IsTrue(UAFSlot<UAnimBoneCompressionCodec_ACL>() != nullptr, TEXT("ACL Default has a UAF decoder")));
		ASSERT_THAT(IsTrue(UAFSlot<UAnimBoneCompressionCodec_ACLSafe>() != nullptr, TEXT("ACL Safe has a UAF decoder")));
		ASSERT_THAT(IsTrue(UAFSlot<UAnimBoneCompressionCodec_ACLCustom>() != nullptr, TEXT("ACL Custom has a UAF decoder")));
		ASSERT_THAT(IsTrue(UAFSlot<UAnimBoneCompressionCodec_ACLDatabase>() != nullptr, TEXT("ACL Database has a UAF decoder")));
	}

	// CovID: G4-109, G4-111 - ACL Default decode parity (UAF vs AnimBP) and plugin-off fallback
	TEST_METHOD(DecodeParity_ACLDefault)
	{
		RunParity<UAnimBoneCompressionCodec_ACL>(TEXT("ACLDefault"));
	}

	// CovID: G4-109, G4-111 - ACL Safe decode parity (UAF vs AnimBP) and plugin-off fallback
	TEST_METHOD(DecodeParity_ACLSafe)
	{
		RunParity<UAnimBoneCompressionCodec_ACLSafe>(TEXT("ACLSafe"));
	}

	// CovID: G4-109, G4-111 - ACL Custom decode parity (UAF vs AnimBP) and plugin-off fallback
	TEST_METHOD(DecodeParity_ACLCustom)
	{
		RunParity<UAnimBoneCompressionCodec_ACLCustom>(TEXT("ACLCustom"));
	}
};

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
