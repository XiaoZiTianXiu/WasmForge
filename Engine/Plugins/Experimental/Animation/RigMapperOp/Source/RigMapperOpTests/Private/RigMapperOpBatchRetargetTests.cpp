// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/AnimCurveTypes.h"
#include "Animation/AnimData/CurveIdentifier.h"
#include "Animation/AnimData/IAnimationDataController.h"
#include "Animation/AnimData/IAnimationDataModel.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Curves/RichCurve.h"
#include "Engine/SkeletalMesh.h"
#include "HAL/FileManager.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "ReferenceSkeleton.h"
#include "RetargetEditor/IKRetargetBatchOperation.h"
#include "RetargetEditor/IKRetargeterController.h"
#include "Retargeter/IKRetargeter.h"
#include "Retargeter/RetargetOps/CurveRemapOp.h"
#include "Retargeter/RetargetOps/PinBoneOp.h"
#include "Rig/IKRigDefinition.h"
#include "RigEditor/IKRigController.h"
#include "RigMapperDefinition.h"
#include "RigMapperOp.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

/**
 * The RigMapper retarget op end to end: a batch retarget of an animation, through an IK Retargeter whose op stack holds
 * the op, writes the curves its definition maps. The characters are the small ones the IK Rig scripting tests use
 * (IKRigScriptingTestUtils.h, which is private to IKRigEditor), built in memory so the test needs no content.
 */
namespace UE::RigMapperOp::Tests
{
	static const TCHAR* MountName = TEXT("/RigMapperOpTests/");
	static const TCHAR* MountPath = TEXT("/RigMapperOpTests");
	static const FName SourceCurveName = TEXT("SourceCurve");
	static const FName TargetCurveName = TEXT("TargetCurve");

	// One frame at 30 fps: a key at each end.
	static constexpr float FirstKeyTime = 0.0f;
	static constexpr float LastKeyTime = 1.0f / 30.0f;
	static constexpr float FirstSourceValue = 0.2f;
	static constexpr float LastSourceValue = 0.8f;
	static constexpr double MappingWeight = 0.5;
	static constexpr float ValueTolerance = 1.e-3f;

	/** A folder that exists only for the test, for the copies a batch retarget makes. */
	struct FScopedTestMount
	{
		UE_NONCOPYABLE(FScopedTestMount);

		FScopedTestMount()
			: Directory(FPaths::ConvertRelativePathToFull(FPaths::AutomationTransientDir() / TEXT("RigMapperOpTests")))
		{
			IFileManager::Get().MakeDirectory(*Directory, true);
			FPackageName::RegisterMountPoint(MountName, Directory);
		}

		~FScopedTestMount()
		{
			FPackageName::UnRegisterMountPoint(MountName, Directory);
			IFileManager::Get().DeleteDirectory(*Directory, /*bRequireExists=*/false, /*bTree=*/true);
		}

		const FString Directory;
	};

	/** Root > Pelvis > (Spine > Head, Thigh > Foot), with an IK Rig. */
	struct FTestCharacter
	{
		FTestCharacter()
		{
			Skeleton.Reset(NewObject<USkeleton>(GetTransientPackage(), NAME_None, RF_Transient));
			Mesh.Reset(NewObject<USkeletalMesh>(GetTransientPackage(), NAME_None, RF_Transient));
			{
				FReferenceSkeletonModifier Modifier(Mesh->GetRefSkeleton(), Skeleton.Get());
				Modifier.Add(FMeshBoneInfo(TEXT("Root"), TEXT("Root"), INDEX_NONE), FTransform::Identity);
				Modifier.Add(FMeshBoneInfo(TEXT("Pelvis"), TEXT("Pelvis"), 0), FTransform(FVector(0.0, 0.0, 100.0)));
				Modifier.Add(FMeshBoneInfo(TEXT("Spine"), TEXT("Spine"), 1), FTransform(FVector(0.0, 0.0, 20.0)));
				Modifier.Add(FMeshBoneInfo(TEXT("Head"), TEXT("Head"), 2), FTransform(FVector(0.0, 0.0, 40.0)));
				Modifier.Add(FMeshBoneInfo(TEXT("Thigh"), TEXT("Thigh"), 1), FTransform(FVector(0.0, 10.0, -5.0)));
				Modifier.Add(FMeshBoneInfo(TEXT("Foot"), TEXT("Foot"), 4), FTransform(FVector(0.0, 0.0, -95.0)));
			}
			Mesh->SetSkeleton(Skeleton.Get());
			Skeleton->MergeAllBonesToBoneTree(Mesh.Get(), false);

			IKRig.Reset(NewObject<UIKRigDefinition>(GetTransientPackage(), NAME_None, RF_Transient));
			if (const UIKRigController* RigController = UIKRigController::GetController(IKRig.Get()))
			{
				RigController->SetSkeletalMesh(Mesh.Get());
				RigController->SetRetargetRoot(TEXT("Pelvis"));
				RigController->SetRootMotionBone(TEXT("Root"));
			}
		}

		TStrongObjectPtr<USkeleton> Skeleton;
		TStrongObjectPtr<USkeletalMesh> Mesh;
		TStrongObjectPtr<UIKRigDefinition> IKRig;
	};

	/** A retargeter from one test character to another, with no ops. */
	struct FTestRetargeter
	{
		FTestRetargeter()
		{
			Retargeter.Reset(NewObject<UIKRetargeter>(GetTransientPackage(), NAME_None, RF_Transient));
			Controller = UIKRetargeterController::GetController(Retargeter.Get());
			if (Controller)
			{
				Controller->SetIKRig(ERetargetSourceOrTarget::Source, Source.IKRig.Get());
				Controller->SetIKRig(ERetargetSourceOrTarget::Target, Target.IKRig.Get());
			}
		}

		FTestCharacter Source;
		FTestCharacter Target;
		TStrongObjectPtr<UIKRetargeter> Retargeter;
		UIKRetargeterController* Controller = nullptr;
	};

	/**
	 * A batch that runs makes the target mesh the retarget source of each copy, which the engine refuses (with an
	 * ensure) for a transient mesh. Clears the flag for the scope of the run.
	 */
	struct FScopedNonTransientMesh
	{
		UE_NONCOPYABLE(FScopedNonTransientMesh);

		explicit FScopedNonTransientMesh(USkeletalMesh* InMesh)
			: Mesh(InMesh)
		{
			Mesh->ClearFlags(RF_Transient);
		}

		~FScopedNonTransientMesh()
		{
			Mesh->SetFlags(RF_Transient);
		}

		USkeletalMesh* Mesh;
	};

	/** TargetCurve = MappingWeight * SourceCurve. */
	static URigMapperDefinition* MakeDefinition()
	{
		URigMapperDefinition* Definition = NewObject<URigMapperDefinition>(GetTransientPackage(), NAME_None, RF_Transient);
		Definition->Inputs = { SourceCurveName.ToString() };

		FRigMapperWsFeature Scaled(TEXT("ScaledSource"));
		Scaled.Inputs.Add(SourceCurveName.ToString(), MappingWeight);
		Definition->Features.WeightedSums.Add(Scaled);

		Definition->Outputs.Add(TargetCurveName.ToString(), TEXT("ScaledSource"));
		return Definition;
	}

	/** A one-frame animation that moves the pelvis and carries SourceCurve. */
	static UAnimSequence* MakeSequenceWithSourceCurve(USkeleton* InSkeleton)
	{
		UAnimSequence* Sequence = NewObject<UAnimSequence>(GetTransientPackage(), NAME_None, RF_Transient);
		Sequence->SetSkeleton(InSkeleton);

		const TArray<FVector3f> Positions = { FVector3f(0.0f, 0.0f, 100.0f), FVector3f(0.0f, 0.0f, 101.0f) };
		const TArray<FQuat4f> Rotations = { FQuat4f::Identity, FQuat4f::Identity };
		const TArray<FVector3f> Scales = { FVector3f::OneVector, FVector3f::OneVector };
		const FAnimationCurveIdentifier CurveId(SourceCurveName, ERawCurveTrackTypes::RCT_Float);
		const TArray<FRichCurveKey> CurveKeys = { FRichCurveKey(FirstKeyTime, FirstSourceValue), FRichCurveKey(LastKeyTime, LastSourceValue) };

		IAnimationDataController& DataController = Sequence->GetController();
		DataController.OpenBracket(NSLOCTEXT("RigMapperOpTests", "MakeSequence", "Create sequence"), false);
		DataController.InitializeModel();
		DataController.SetFrameRate(FFrameRate(30, 1), false);
		DataController.SetNumberOfFrames(1, false);
		DataController.AddBoneCurve(TEXT("Pelvis"), false);
		DataController.SetBoneTrackKeys(TEXT("Pelvis"), Positions, Rotations, Scales, false);
		DataController.AddCurve(CurveId, AACF_DefaultCurve, false);
		DataController.SetCurveKeys(CurveId, CurveKeys, false);
		DataController.NotifyPopulated();
		DataController.CloseBracket(false);
		return Sequence;
	}

	static const FFloatCurve* FindCurve(const UAnimSequence& InSequence, const FName InCurveName)
	{
		return InSequence.GetDataModel()->FindFloatCurve(FAnimationCurveIdentifier(InCurveName, ERawCurveTrackTypes::RCT_Float));
	}

	/** Batch retargets InSource through the fixture's retargeter. The copy, named with InSuffix; null if there is none. */
	static UAnimSequence* RunBatchRetarget(
		FAutomationTestBase& InTest, const FTestRetargeter& InFixture, UAnimSequence* InSource, const TCHAR* InSuffix)
	{
		FIKRetargetBatchOperationInputs Inputs;
		Inputs.AssetsToRetarget = { FAssetData(InSource) };
		Inputs.SourceMesh = InFixture.Source.Mesh.Get();
		Inputs.TargetMesh = InFixture.Target.Mesh.Get();
		Inputs.IKRetargetAsset = InFixture.Retargeter.Get();
		Inputs.TargetPath = MountPath;
		Inputs.Suffix = InSuffix;
		Inputs.bIncludeReferencedAssets = false;

		const TArray<FIKRetargetBatchAssetResult> Results = UIKRetargetBatchOperation::RunBatchRetargetWithResults(Inputs);
		if (!InTest.TestEqual(*FString::Printf(TEXT("Batch%s gives one result"), InSuffix), Results.Num(), 1))
		{
			return nullptr;
		}
		if (!InTest.TestTrue(*FString::Printf(TEXT("Batch%s retargets the animation: %s"), InSuffix, *Results[0].Reason),
			Results[0].Status == EIKRetargetBatchAssetStatus::Retargeted))
		{
			return nullptr;
		}
		UAnimSequence* Copy = Cast<UAnimSequence>(Results[0].RetargetedAsset.GetAsset());
		InTest.TestNotNull(*FString::Printf(TEXT("Batch%s makes a copy of the animation"), InSuffix), Copy);
		return Copy;
	}

	/** The curve InCurveName of InSequence holds InFirstValue and InLastValue at the two keys. */
	static void CheckCurveValues(
		FAutomationTestBase& InTest, const UAnimSequence& InSequence, const FName InCurveName, float InFirstValue, float InLastValue, const TCHAR* InWhat)
	{
		const FFloatCurve* Curve = FindCurve(InSequence, InCurveName);
		if (!InTest.TestNotNull(*FString::Printf(TEXT("%s: the copy has %s"), InWhat, *InCurveName.ToString()), Curve))
		{
			return;
		}
		InTest.TestEqual(*FString::Printf(TEXT("%s: %s at the first key"), InWhat, *InCurveName.ToString()),
			Curve->FloatCurve.Eval(FirstKeyTime), InFirstValue, ValueTolerance);
		InTest.TestEqual(*FString::Printf(TEXT("%s: %s at the last key"), InWhat, *InCurveName.ToString()),
			Curve->FloatCurve.Eval(LastKeyTime), InLastValue, ValueTolerance);
	}

	/** Lets the next garbage collection reclaim a copy the batch made in the test mount. */
	static void ReleaseCopy(UAnimSequence* InCopy)
	{
		if (!InCopy)
		{
			return;
		}
		if (IAssetRegistry* AssetRegistry = IAssetRegistry::Get())
		{
			AssetRegistry->AssetDeleted(InCopy);
		}
		UPackage* Package = InCopy->GetPackage();
		InCopy->ClearFlags(RF_Standalone | RF_Public);
		Package->SetDirtyFlag(false);
		Package->ClearFlags(RF_Standalone);
		Package->MarkAsGarbage();
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperOpBatchRetargetMapsCurvesTest,
	"RigMapper.RetargetOp.BatchRetargetMapsCurvesThroughTheDefinition",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperOpBatchRetargetMapsCurvesTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapperOp::Tests;

	// Animation compression logs this for a copy of a sequence that was made in memory: it has no import data to load.
	AddExpectedMessagePlain(TEXT("EnsureDependenciesAreLoaded: [ConditionalPostLoad Dependency]"),
		ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);

	FScopedTestMount Mount;
	FTestRetargeter Fixture;
	if (!TestNotNull(TEXT("The retargeter has a controller"), Fixture.Controller))
	{
		return false;
	}
	FScopedNonTransientMesh NonTransientTarget(Fixture.Target.Mesh.Get());

	const TStrongObjectPtr<URigMapperDefinition> Definition(MakeDefinition());
	if (!TestTrue(TEXT("The definition is valid"), Definition->Validate()))
	{
		return false;
	}
	const TStrongObjectPtr<UAnimSequence> Source(MakeSequenceWithSourceCurve(Fixture.Source.Skeleton.Get()));
	if (!TestNotNull(TEXT("The source animation carries the source curve"), FindCurve(*Source, SourceCurveName)))
	{
		return false;
	}

	TArray<UAnimSequence*> Copies;
	ON_SCOPE_EXIT
	{
		for (UAnimSequence* Copy : Copies)
		{
			ReleaseCopy(Copy);
		}
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	};

	// A pin bone op is always ready, with or without chains, so the retargeter can run. The curve remap op is the
	// parent a RigMapper op requires; on its own it copies the source curves across unchanged.
	Fixture.Controller->AddRetargetOp(FIKRetargetPinBoneOp::StaticStruct());
	const int32 RemapOpIndex = Fixture.Controller->AddRetargetOp(FIKRetargetCurveRemapOp::StaticStruct());
	if (!TestTrue(TEXT("A curve remap op was added"), RemapOpIndex != INDEX_NONE))
	{
		return false;
	}

	// Without the RigMapper op: what the mapped results below are measured against.
	UAnimSequence* Unmapped = Copies.Add_GetRef(RunBatchRetarget(*this, Fixture, Source.Get(), TEXT("_Unmapped")));
	if (!Unmapped)
	{
		return false;
	}
	CheckCurveValues(*this, *Unmapped, SourceCurveName, FirstSourceValue, LastSourceValue, TEXT("Without the RigMapper op"));
	TestNull(TEXT("Without the RigMapper op: the copy has no target curve"), FindCurve(*Unmapped, TargetCurveName));

	const int32 MapperOpIndex = Fixture.Controller->AddRetargetOp(
		FIKRetargetRigMapperOp::StaticStruct(), Fixture.Controller->GetOpName(RemapOpIndex));
	if (!TestTrue(TEXT("A RigMapper op was added under the curve remap op"), MapperOpIndex != INDEX_NONE))
	{
		return false;
	}
	UIKRetargetRigMapperOpController* OpController = Cast<UIKRetargetRigMapperOpController>(Fixture.Controller->GetOpController(MapperOpIndex));
	if (!TestNotNull(TEXT("The RigMapper op has its own controller"), OpController))
	{
		return false;
	}

	FIKRetargetRigMapperOpSettings Settings = OpController->GetSettings();
	Settings.Definition = Definition.Get();
	Settings.bCopyAllSourceCurves = false;
	OpController->SetSettings(Settings);
	TestTrue(TEXT("The op controller stored the definition"), OpController->GetSettings().Definition == Definition.Get());

	UAnimSequence* Mapped = Copies.Add_GetRef(RunBatchRetarget(*this, Fixture, Source.Get(), TEXT("_Mapped")));
	if (!Mapped)
	{
		return false;
	}
	CheckCurveValues(*this, *Mapped, TargetCurveName,
		static_cast<float>(MappingWeight) * FirstSourceValue, static_cast<float>(MappingWeight) * LastSourceValue, TEXT("With the RigMapper op"));
	TestNull(TEXT("With the RigMapper op, not copying source curves: the copy has no source curve"), FindCurve(*Mapped, SourceCurveName));

	Settings.bCopyAllSourceCurves = true;
	OpController->SetSettings(Settings);

	UAnimSequence* MappedAndCopied = Copies.Add_GetRef(RunBatchRetarget(*this, Fixture, Source.Get(), TEXT("_MappedAndCopied")));
	if (!MappedAndCopied)
	{
		return false;
	}
	CheckCurveValues(*this, *MappedAndCopied, TargetCurveName,
		static_cast<float>(MappingWeight) * FirstSourceValue, static_cast<float>(MappingWeight) * LastSourceValue, TEXT("Copying source curves"));
	CheckCurveValues(*this, *MappedAndCopied, SourceCurveName, FirstSourceValue, LastSourceValue, TEXT("Copying source curves"));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
