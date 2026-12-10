// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanAnimatorScriptingSubsystem.h"
#include "MetaHumanAnimatorScriptingUtils.h"

#include "MetaHumanAnimatorScriptingPerformanceInternal.h"
#include "MetaHumanPerformance.h"
#include "MetaHumanPerformanceExportUtils.h"
#include "FrameAnimationData.h"

#include "Animation/AnimSequence.h"
#include "Animation/AnimData/CurveIdentifier.h"
#include "Animation/AnimData/IAnimationDataModel.h"
#include "Animation/Skeleton.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/SkeletalMesh.h"
#include "Features/IModularFeatures.h"
#include "MetaHumanBodyTrackerInterface.h"
#include "HAL/FileManager.h"
#include "Misc/Optional.h"
#include "Misc/PackageName.h"
#include "ReferenceSkeleton.h"
#include "Retargeter/IKRetargeter.h"
#include "ToolsetRegistry/ToolsetLibrary.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

namespace UE::MetaHumanAnimatorScripting::Private
{
	static const TCHAR* FaceArchetypeSkeletonPath = TEXT("/MetaHuman/IdentityTemplate/Face_Archetype_Skeleton.Face_Archetype_Skeleton");
	static const FName BodyFrameSolvedCurveName(TEXT("BodyFrameSolved"));
	static const FName RootBoneName(TEXT("root"));

	static FMetaHumanPerformanceAnimationExportResult MakeFailure(
		EMetaHumanPerformanceAnimationExportErrorCode ErrorCode,
		const FString& ErrorMessage,
		const FString& NextAction)
	{
		FMetaHumanPerformanceAnimationExportResult Result;
		Result.bCompleted = false;
		Result.ErrorCode = ErrorCode;
		Result.ErrorMessage = ErrorMessage;
		Result.NextAction = NextAction;
		UE_LOGF(LogMetaHumanAnimatorScripting, Error, "%ls | NextAction: %ls", *ErrorMessage, *NextAction);
		return Result;
	}

	static FString MakeObjectPath(const FString& PackageName, const FString& ObjectName)
	{
		return PackageName + TEXT(".") + ObjectName;
	}

	static FString MakeCompanionMeshName(const FString& AnimSequenceName)
	{
		FString MeshName = AnimSequenceName;
		MeshName.RemoveFromStart(TEXT("AS_"));
		return TEXT("SK_") + MeshName;
	}

	static FString PackageFilename(const FString& LongPackageName)
	{
		return FPackageName::LongPackageNameToFilename(LongPackageName, FPackageName::GetAssetPackageExtension());
	}

	static void DeletePackageFileIfExists(const FString& LongPackageName)
	{
		const FString Filename = PackageFilename(LongPackageName);
		if (IFileManager::Get().FileExists(*Filename))
		{
			IFileManager::Get().Delete(*Filename, false, true, true);
		}
	}

	static void DeletePartialAsset(UObject* Object)
	{
		if (!IsValid(Object))
		{
			return;
		}

		//~ Mirrors the engine's own DeleteAsset helper (ExportUtils.cpp:124-131): notify the registry, then move the object to the transient package so GC reclaims it.
		UPackage* Package = Object->GetOutermost();
		const FString LongPackageName = Package ? Package->GetName() : FString();

		FAssetRegistryModule::AssetDeleted(Object);
		Object->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional);

		if (!LongPackageName.IsEmpty() && LongPackageName != TEXT("/Engine/Transient") && !LongPackageName.StartsWith(TEXT("/Temp")))
		{
			DeletePackageFileIfExists(LongPackageName);
		}
	}

	static void DeleteExportResidue(const FString& PackagePath, const FString& AssetName, bool bDeleteCompanion)
	{
		const FString SequencePackageName = PackagePath / AssetName;
		if (UObject* SequenceObj = FindObject<UObject>(nullptr, *MakeObjectPath(SequencePackageName, AssetName)))
		{
			DeletePartialAsset(SequenceObj);
		}
		else
		{
			DeletePackageFileIfExists(SequencePackageName);
		}

		//~ Only remove the companion when this invocation did not inherit an existing SK_ package.
		if (bDeleteCompanion)
		{
			const FString MeshName = MakeCompanionMeshName(AssetName);
			const FString MeshPackageName = PackagePath / MeshName;
			if (UObject* MeshObj = FindObject<UObject>(nullptr, *MakeObjectPath(MeshPackageName, MeshName)))
			{
				DeletePartialAsset(MeshObj);
			}
			else
			{
				DeletePackageFileIfExists(MeshPackageName);
			}
		}
	}

	static bool DestinationExists(const FString& PackagePath, const FString& AssetName)
	{
		const FString SequencePackageName = PackagePath / AssetName;
		const FString ObjectPath = MakeObjectPath(SequencePackageName, AssetName);

		if (FindObject<UObject>(nullptr, *ObjectPath) != nullptr)
		{
			return true;
		}

		if (FPackageName::DoesPackageExist(SequencePackageName))
		{
			return true;
		}

		IAssetRegistry& AssetRegistry = FModuleManager::GetModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
		const FAssetData AssetData = AssetRegistry.GetAssetByObjectPath(FSoftObjectPath(ObjectPath));
		return AssetData.IsValid();
	}

	static bool SavePackageWithErrors(UPackage* Package, UObject* Asset)
	{
		if (!IsValid(Package))
		{
			return false;
		}

		const FString Filename = PackageFilename(Package->GetName());

		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Standalone;
		//~ Error defaults to GWarn; unlike the engine auto-save leg we do NOT pass SAVE_NoError, so save failures are reported and the bool return is meaningful.
		return UPackage::SavePackage(Package, Asset, *Filename, SaveArgs);
	}

	static int32 CountProcessedFaceFrames(const UMetaHumanPerformance* Performance, const TRange<FFrameNumber>& ExportFrameRange)
	{
		const int32 ProcessingLimitStartFrame = Performance->GetProcessingLimitFrameRange().GetLowerBoundValue().Value;
		int32 Count = 0;
		const int32 RangeStart = ExportFrameRange.GetLowerBoundValue().Value;
		const int32 RangeEnd = ExportFrameRange.GetUpperBoundValue().Value;
		for (int32 FrameIndex = RangeStart; FrameIndex < RangeEnd; ++FrameIndex)
		{
			const int64 AnimationIndex = static_cast<int64>(FrameIndex) - static_cast<int64>(ProcessingLimitStartFrame);
			if (AnimationIndex >= 0 && AnimationIndex < Performance->AnimationData.Num())
			{
				if (UE::MetaHumanAnimatorScripting::Private::FrameHasFacialControls(Performance->AnimationData[AnimationIndex].AnimationData))
				{
					++Count;
				}
			}
		}
		return Count;
	}

	static bool HasNonEmptyBodyShape(const UMetaHumanPerformance* Performance)
	{
		//~ Preflight of the engine's MakeSMPLFNSkeletalMesh feasibility leg in ExportAnimationSequence: the tracker can only build the source mesh when at least one frame carries a solved SMPL-FN shape.
		for (const FFrameAnimationData& Frame : Performance->AnimationData)
		{
			if (!Frame.SMPLFNShape.IsEmpty())
			{
				return true;
			}
		}
		return false;
	}

	static IMetaHumanBodyTrackerInterface* GetBodyTracker()
	{
		IModularFeatures& ModularFeatures = IModularFeatures::Get();
		if (!ModularFeatures.IsModularFeatureAvailable(IMetaHumanBodyTrackerInterface::GetModularFeatureName()))
		{
			return nullptr;
		}
		return &ModularFeatures.GetModularFeature<IMetaHumanBodyTrackerInterface>(IMetaHumanBodyTrackerInterface::GetModularFeatureName());
	}

	static bool SequenceHasFaceCurves(const IAnimationDataModel* DataModel, const UMetaHumanPerformance* Performance, const TRange<FFrameNumber>& ExportFrameRange)
	{
		if (DataModel == nullptr)
		{
			return false;
		}

		//~ Verifies a face curve from a solved frame actually landed on the baked sequence with keys; the frame-count check alone cannot see a missing-curve failure (neutral-pose calibration rides the same discarded-return path as the body legs, ExportUtils.cpp:2636-2640). A curve alone is not enough: the engine adds each curve as it walks the frames, but writes their keys only after the loop, so a calibration failure on a later frame leaves curves with no keys.
		const int32 ProcessingLimitStartFrame = Performance->GetProcessingLimitFrameRange().GetLowerBoundValue().Value;
		const int32 RangeStart = ExportFrameRange.GetLowerBoundValue().Value;
		const int32 RangeEnd = ExportFrameRange.GetUpperBoundValue().Value;
		for (int32 FrameIndex = RangeStart; FrameIndex < RangeEnd; ++FrameIndex)
		{
			const int64 AnimationIndex = static_cast<int64>(FrameIndex) - static_cast<int64>(ProcessingLimitStartFrame);
			if (AnimationIndex >= 0 && AnimationIndex < Performance->AnimationData.Num())
			{
				const TMap<FString, float>& FaceCurves = Performance->AnimationData[AnimationIndex].AnimationData;
				for (const TPair<FString, float>& CurvePair : FaceCurves)
				{
					if (!UE::MetaHumanAnimatorScripting::Private::IsFacialControlName(CurvePair.Key))
					{
						continue;
					}

					const FAnimationCurveIdentifier CurveId(FName(*CurvePair.Key), ERawCurveTrackTypes::RCT_Float);
					const FFloatCurve* Curve = DataModel->FindFloatCurve(CurveId);
					if (Curve != nullptr && Curve->FloatCurve.GetNumKeys() > 0)
					{
						return true;
					}
				}
			}
		}
		return false;
	}

	static bool SequenceHasBodyTracks(const IAnimationDataModel* DataModel, const USkeleton* BoundSkeleton)
	{
		if (DataModel == nullptr)
		{
			return false;
		}

		//~ Track names are matched against the BOUND skeleton's reference skeleton (Created->GetSkeleton() after the engine SetSkeleton, ExportUtils.cpp:1056) - the TARGET mesh's names on ExistingSkeleton, because RetargetFrame writes TargetRefSkeleton names (MetaHumanBodyAnimRetargeter.cpp:119-131). A naive any-non-root check would pass leftover performer-named tracks after a failed retarget.
		if (BoundSkeleton != nullptr)
		{
			const FReferenceSkeleton& ReferenceSkeleton = BoundSkeleton->GetReferenceSkeleton();
			TArray<FName> BoneTrackNames;
			DataModel->GetBoneTrackNames(BoneTrackNames);
			for (const FName& TrackName : BoneTrackNames)
			{
				if (TrackName != RootBoneName && ReferenceSkeleton.FindBoneIndex(TrackName) != INDEX_NONE)
				{
					return true;
				}
			}
		}

		// The engine writes BodyFrameSolved for every exported frame, 1 where the body was solved and 0 where the frame
		// was filled, so only a key of 1 shows the sequence has any solved body animation.
		const FAnimationCurveIdentifier SolvedCurveId(BodyFrameSolvedCurveName, ERawCurveTrackTypes::RCT_Float);
		const FFloatCurve* SolvedCurve = DataModel->FindFloatCurve(SolvedCurveId);
		if (SolvedCurve == nullptr)
		{
			return false;
		}
		for (const FRichCurveKey& Key : SolvedCurve->FloatCurve.GetConstRefOfKeys())
		{
			if (Key.Value > 0.5f)
			{
				return true;
			}
		}
		return false;
	}

	// Gate idiom: a gate returns a set TOptional (the MakeFailure result) on rejection and an empty TOptional on pass; values that later gates or the verb body consume are produced through Out-params.

	// G1
	static TOptional<FMetaHumanPerformanceAnimationExportResult> GatePerformance(const UMetaHumanPerformance* Performance)
	{
		if (Performance == nullptr)
		{
			return MakeFailure(
				EMetaHumanPerformanceAnimationExportErrorCode::InvalidPerformance,
				TEXT("Performance was null. Pass a valid, loaded MetaHuman Performance asset."),
				TEXT("Pass a valid, loaded MetaHuman Performance asset and retry."));
		}
		const FString AccessError = GetAssetAccessError(Performance, false);
		if (!AccessError.IsEmpty())
		{
			return MakeFailure(
				EMetaHumanPerformanceAnimationExportErrorCode::InvalidPerformance,
				FString::Printf(TEXT("Performance: %s"), *AccessError),
				TEXT("Use a Performance the user can access, or ask the user which Performance to use."));
		}
		return {};
	}

	// G2
	static TOptional<FMetaHumanPerformanceAnimationExportResult> GateProcessedFrames(
		const UMetaHumanPerformance* Performance,
		const FMetaHumanPerformanceAnimationExportOptions& Options,
		TRange<FFrameNumber>& OutExportFrameRange)
	{
		//~ Both-false is a no-op the editor itself refuses (the Create button is disabled when face and body are both off, SMetaHumanPerformanceExportSettings::CanExport); the veneer classifies it instead of producing an empty asset.
		if (!Options.bExportFace && !Options.bExportBody)
		{
			return MakeFailure(
				EMetaHumanPerformanceAnimationExportErrorCode::NothingToExport,
				TEXT("bExportFace and bExportBody are both false, so nothing would be baked."),
				TEXT("Set at least one of bExportFace or bExportBody true and retry."));
		}

		OutExportFrameRange = Performance->GetExportFrameRange(Options.ExportRange);

		//~ The face-frame count runs only when face is requested; a body-only export needs no solved face frames.
		if (Options.bExportFace)
		{
			const int32 ProcessedFaceFrameCount = CountProcessedFaceFrames(Performance, OutExportFrameRange);
			if (ProcessedFaceFrameCount <= 0)
			{
				return MakeFailure(
					EMetaHumanPerformanceAnimationExportErrorCode::NoProcessedFrames,
					TEXT("No solved face animation in the export range. Measured 0 frames with non-tongue facial controls. Process the performance first."),
					TEXT("Process the performance first, then retry."));
			}
		}
		return {};
	}

	// G3
	static TOptional<FMetaHumanPerformanceAnimationExportResult> GateBodyData(const UMetaHumanPerformance* Performance, bool bExportBody)
	{
		if (bExportBody && !Performance->ContainsAnimationDataType(EFrameAnimationDataType::Body))
		{
			return MakeFailure(
				EMetaHumanPerformanceAnimationExportErrorCode::NoBodyData,
				TEXT("bExportBody was requested but the performance contains no solved body data."),
				TEXT("Process body tracking, or retry with bExportBody false."));
		}
		return {};
	}

	// G4
	static TOptional<FMetaHumanPerformanceAnimationExportResult> GateBodyTracker(bool bExportBody)
	{
		if (bExportBody && !IModularFeatures::Get().IsModularFeatureAvailable(IMetaHumanBodyTrackerInterface::GetModularFeatureName()))
		{
			return MakeFailure(
				EMetaHumanPerformanceAnimationExportErrorCode::BodyTrackerUnavailable,
				TEXT("bExportBody was requested but the body tracker plugin is not enabled."),
				TEXT("Enable the body tracker plugin, or retry with bExportBody false. Do not retry in this session if the plugin cannot be enabled."));
		}
		return {};
	}

	// G5
	static TOptional<FMetaHumanPerformanceAnimationExportResult> GateOutputPath(
		const UMetaHumanPerformance* Performance,
		const FMetaHumanPerformanceAnimationExportOptions& Options,
		FString& OutPackagePath,
		FString& OutAssetName,
		FString& OutFullPackageName)
	{
		OutPackagePath = Options.AssetPath;
		OutAssetName = Options.AssetName;
		if (OutPackagePath.IsEmpty())
		{
			OutPackagePath = FPackageName::GetLongPackagePath(Performance->GetPathName());
		}
		if (OutAssetName.IsEmpty())
		{
			OutAssetName = TEXT("AS_") + Performance->GetName();
		}

		OutFullPackageName = OutPackagePath / OutAssetName;

		FText NameReason;
		if (!FName(*OutAssetName).IsValidObjectName(NameReason))
		{
			return MakeFailure(
				EMetaHumanPerformanceAnimationExportErrorCode::InvalidOutputPath,
				FString::Printf(
					TEXT("AssetName is invalid. '%s' is not a valid object name (%s)."),
					*OutAssetName,
					*NameReason.ToString()),
				TEXT("Correct AssetPath or AssetName and retry."));
		}

		FText PathReason;
		if (!FPackageName::IsValidLongPackageName(OutFullPackageName, false, &PathReason))
		{
			return MakeFailure(
				EMetaHumanPerformanceAnimationExportErrorCode::InvalidOutputPath,
				FString::Printf(
					TEXT("AssetPath is invalid. Resolved package '%s' is not a valid long package name (%s)."),
					*OutFullPackageName,
					*PathReason.ToString()),
				TEXT("Correct AssetPath or AssetName and retry."));
		}

		if (!UToolsetLibrary::ValidateAssetPath(OutPackagePath))
		{
			return MakeFailure(
				EMetaHumanPerformanceAnimationExportErrorCode::InvalidOutputPath,
				FString::Printf(
					TEXT("AssetPath is invalid. '%s' is outside this project's valid asset roots."),
					*OutPackagePath),
				TEXT("Correct AssetPath or AssetName and retry."));
		}

		return {};
	}

	// G6
	static TOptional<FMetaHumanPerformanceAnimationExportResult> GateAssetExists(
		const FString& PackagePath,
		const FString& AssetName,
		const FString& FullPackageName)
	{
		if (DestinationExists(PackagePath, AssetName))
		{
			return MakeFailure(
				EMetaHumanPerformanceAnimationExportErrorCode::AssetExists,
				FString::Printf(
					TEXT("Destination occupied at %s. Never overwrites or auto-renames."),
					*MakeObjectPath(FullPackageName, AssetName)),
				TEXT("Retry with a different AssetName, or delete the existing asset first."));
		}
		return {};
	}

	// G7
	static TOptional<FMetaHumanPerformanceAnimationExportResult> GateTargetSkeleton(
		const UMetaHumanPerformance* Performance,
		const FMetaHumanPerformanceAnimationExportOptions& Options,
		TObjectPtr<UObject>& OutTargetSkeletonOrSkeletalMesh,
		EPerformanceExportSkeleton& OutExportSkeleton,
		TObjectPtr<UIKRetargeter>& OutBodyRetargeter)
	{
		OutTargetSkeletonOrSkeletalMesh = nullptr;
		OutExportSkeleton = EPerformanceExportSkeleton::PerformerSkeleton;
		OutBodyRetargeter = nullptr;

		const bool bExportBody = Options.bExportBody;

		// Leg 1: caller supplied a target.
		if (Options.TargetSkeletonOrSkeletalMesh != nullptr)
		{
			//~ Class/skeleton resolution mirrors UMetaHumanPerformanceExportAnimationSettings::GetTargetSkeleton (ExportUtils.cpp:752-764).
			USkeleton* ResolvedSkeleton = Cast<USkeleton>(Options.TargetSkeletonOrSkeletalMesh);
			USkeletalMesh* TargetMesh = nullptr;
			if (ResolvedSkeleton == nullptr)
			{
				TargetMesh = Cast<USkeletalMesh>(Options.TargetSkeletonOrSkeletalMesh);
				if (TargetMesh != nullptr)
				{
					ResolvedSkeleton = TargetMesh->GetSkeleton();
				}
			}

			if (ResolvedSkeleton == nullptr && TargetMesh == nullptr)
			{
				return MakeFailure(
					EMetaHumanPerformanceAnimationExportErrorCode::InvalidTargetSkeleton,
					FString::Printf(
						TEXT("TargetSkeletonOrSkeletalMesh is a %s. It must be a Skeleton or a Skeletal Mesh."),
						*Options.TargetSkeletonOrSkeletalMesh->GetClass()->GetName()),
					TEXT("Pass a Skeleton or Skeletal Mesh asset, or clear TargetSkeletonOrSkeletalMesh to use the default, and retry."));
			}

			if (ResolvedSkeleton == nullptr)
			{
				return MakeFailure(
					EMetaHumanPerformanceAnimationExportErrorCode::InvalidTargetSkeleton,
					TEXT("TargetSkeletonOrSkeletalMesh resolves to no skeleton: the supplied Skeletal Mesh has no Skeleton assigned."),
					TEXT("Pass a Skeletal Mesh with a valid Skeleton, or clear TargetSkeletonOrSkeletalMesh to use the default, and retry."));
			}

			if (bExportBody)
			{
				//~ Body requires a mesh, not a skeleton: FMetaHumanBodyAnimRetargeter::Initialize takes two USkeletalMesh* (MetaHumanBodyAnimRetargeter.cpp:21-25) and the engine's own picker filters skeletons when body is on (ShouldFilterTargetAsset, ExportUtils.cpp:800-807).
				if (TargetMesh == nullptr)
				{
					return MakeFailure(
						EMetaHumanPerformanceAnimationExportErrorCode::InvalidTargetSkeleton,
						TEXT("TargetSkeletonOrSkeletalMesh is a Skeleton, but bExportBody requires a Skeletal Mesh: the body is IK-retargeted onto the target mesh."),
						TEXT("Pass a Skeletal Mesh as TargetSkeletonOrSkeletalMesh, or retry with bExportBody false."));
				}

				OutExportSkeleton = EPerformanceExportSkeleton::ExistingSkeleton;
			}

			//~ Face-only binds the supplied asset as-is (sequence skeleton/preview mesh, ExportUtils.cpp:1045-1060); face curves write by curve name regardless, and the face-archetype load is skipped.
			OutTargetSkeletonOrSkeletalMesh = Options.TargetSkeletonOrSkeletalMesh;
		}
		// Leg 2: null target, the v1 default. Face-only binds the face archetype skeleton; body needs no target here (the engine duplicates the performer source mesh as the target).
		else if (!bExportBody)
		{
			USkeleton* FaceSkeleton = LoadObject<USkeleton>(nullptr, FaceArchetypeSkeletonPath, nullptr, LOAD_NoWarn);
			if (FaceSkeleton == nullptr)
			{
				return MakeFailure(
					EMetaHumanPerformanceAnimationExportErrorCode::MissingTargetSkeleton,
					TEXT("No usable skeleton resolved. Face_Archetype_Skeleton could not be loaded from /MetaHuman/IdentityTemplate."),
					TEXT("Escalate; project MetaHuman content may be incomplete. Do not retry unchanged."));
			}
			OutTargetSkeletonOrSkeletalMesh = FaceSkeleton;
		}

		//~ Body source-mesh feasibility is required on EVERY body path, including ExistingSkeleton: the retargeter Initialize needs SourceSkeletalMesh (ExportUtils.cpp:2838-2846).
		if (bExportBody && !HasNonEmptyBodyShape(Performance))
		{
			return MakeFailure(
				EMetaHumanPerformanceAnimationExportErrorCode::MissingTargetSkeleton,
				TEXT("No usable body source mesh could be resolved: no frame has a non-empty SMPLFNShape."),
				TEXT("Escalate; project content may be incomplete. Do not retry unchanged."));
		}

		// Leg 3: resolve the body retargeter for the ExistingSkeleton bake.
		if (OutExportSkeleton == EPerformanceExportSkeleton::ExistingSkeleton && bExportBody)
		{
			if (Options.BodyRetargeter != nullptr)
			{
				OutBodyRetargeter = Options.BodyRetargeter;
			}
			else
			{
				//~ Default BodyRetargeter is BodyTracker.GetMetaHumanRetargeterAssetPath() (/MetaHumanBodyTracker/SMPLFN/RTG_SMPLFN_MH.RTG_SMPLFN_MH), exactly as the engine factory does (ExportUtils.cpp:828-831). Do not hard-code the path; load through the modular feature so a renamed plugin asset still resolves.
				IMetaHumanBodyTrackerInterface* BodyTracker = GetBodyTracker();
				UIKRetargeter* DefaultRetargeter =
					(BodyTracker != nullptr)
					? LoadObject<UIKRetargeter>(nullptr, *BodyTracker->GetMetaHumanRetargeterAssetPath(), nullptr, LOAD_NoWarn)
					: nullptr;

				if (DefaultRetargeter == nullptr)
				{
					return MakeFailure(
						EMetaHumanPerformanceAnimationExportErrorCode::MissingBodyRetargeter,
						TEXT("A body retarget was requested but no IK retargeter could be resolved: BodyRetargeter was null and the body tracker's default retargeter failed to load."),
						TEXT("Pass an explicit BodyRetargeter, or escalate; the body tracker plugin content may be incomplete. Do not retry unchanged."));
				}

				OutBodyRetargeter = DefaultRetargeter;
			}
		}

		return {};
	}
}

FMetaHumanPerformanceAnimationExportResult UMetaHumanAnimatorScriptingSubsystem::ExportPerformanceAnimationSequence(
	UMetaHumanPerformance* Performance,
	FMetaHumanPerformanceAnimationExportOptions Options)
{
	using namespace UE::MetaHumanAnimatorScripting::Private;

	// G1
	if (TOptional<FMetaHumanPerformanceAnimationExportResult> Failure = GatePerformance(Performance))
	{
		return MoveTemp(Failure.GetValue());
	}
	check(Performance);

	// G2
	TRange<FFrameNumber> ExportFrameRange;
	if (TOptional<FMetaHumanPerformanceAnimationExportResult> Failure = GateProcessedFrames(Performance, Options, ExportFrameRange))
	{
		return MoveTemp(Failure.GetValue());
	}

	// G3
	if (TOptional<FMetaHumanPerformanceAnimationExportResult> Failure = GateBodyData(Performance, Options.bExportBody))
	{
		return MoveTemp(Failure.GetValue());
	}

	// G4
	if (TOptional<FMetaHumanPerformanceAnimationExportResult> Failure = GateBodyTracker(Options.bExportBody))
	{
		return MoveTemp(Failure.GetValue());
	}

	// G5
	FString PackagePath;
	FString AssetName;
	FString FullPackageName;
	if (TOptional<FMetaHumanPerformanceAnimationExportResult> Failure = GateOutputPath(Performance, Options, PackagePath, AssetName, FullPackageName))
	{
		return MoveTemp(Failure.GetValue());
	}

	// G6
	if (TOptional<FMetaHumanPerformanceAnimationExportResult> Failure = GateAssetExists(PackagePath, AssetName, FullPackageName))
	{
		return MoveTemp(Failure.GetValue());
	}

	// G7
	TObjectPtr<UObject> TargetSkeletonOrSkeletalMesh = nullptr;
	EPerformanceExportSkeleton ExportSkeleton = EPerformanceExportSkeleton::PerformerSkeleton;
	TObjectPtr<UIKRetargeter> BodyRetargeter = nullptr;
	if (TOptional<FMetaHumanPerformanceAnimationExportResult> Failure = GateTargetSkeleton(Performance, Options, TargetSkeletonOrSkeletalMesh, ExportSkeleton, BodyRetargeter))
	{
		return MoveTemp(Failure.GetValue());
	}

	// G6b
	if (Options.bExportBody && ExportSkeleton != EPerformanceExportSkeleton::ExistingSkeleton)
	{
		const FString CompanionMeshName = MakeCompanionMeshName(AssetName);
		if (DestinationExists(PackagePath, CompanionMeshName))
		{
			return MakeFailure(
				EMetaHumanPerformanceAnimationExportErrorCode::AssetExists,
				FString::Printf(
					TEXT("Companion skeletal mesh destination occupied at %s. Never overwrites or auto-renames."),
					*MakeObjectPath(PackagePath / CompanionMeshName, CompanionMeshName)),
				TEXT("Retry with a different AssetName, or delete the existing companion skeletal mesh first."));
		}
	}

	const bool bCompanionExistedBeforeExport = DestinationExists(PackagePath, MakeCompanionMeshName(AssetName));

	// G8
	//~ Settings are constructed fresh per call; UMetaHumanPerformanceExportUtils::GetExportAnimationSequenceSettings mutates the CDO and reads content-browser state - do not call it.
	//~ bAutoSaveAnimSequence stays false at dispatch; the veneer saves after G9 verification so a failed bake never persists.
	UMetaHumanPerformanceExportAnimationSettings* Settings =
		NewObject<UMetaHumanPerformanceExportAnimationSettings>(GetTransientPackage());
	Settings->bShowExportDialog = false;
	Settings->bAutoSaveAnimSequence = false;
	Settings->bFortniteCompatibility = true;
	Settings->ExportRange = Options.ExportRange;
	Settings->bExportFace = Options.bExportFace;
	Settings->bExportBody = Options.bExportBody;
	Settings->ExportSkeleton = ExportSkeleton;
	Settings->BodyRetargeter = BodyRetargeter;
	Settings->BodyUnsolvedBehavior = EBodyUnsolvedFrameBehavior::LastValidFrame;
	Settings->CurveInterpolation = ERichCurveInterpMode::RCIM_Linear;
	Settings->bRemoveRedundantCurveKeys = Options.bRemoveRedundantCurveKeys;
	Settings->AssetName = AssetName;
	Settings->PackagePath = PackagePath;
	Settings->TargetSkeletonOrSkeletalMesh = TargetSkeletonOrSkeletalMesh;
	//~ Head movement is written by the face pass, so the flag is forced false on a body-only bake; setting it with face off would be a silent no-op on the settings object.
	Settings->bEnableHeadMovement =
		Options.bEnableHeadMovement
		&& Options.bExportFace
		&& UMetaHumanPerformanceExportUtils::CanExportHeadMovement(Performance)
		&& Performance->HeadMovementMode != EPerformanceHeadMovementMode::Disabled;

	UAnimSequence* Created = UMetaHumanPerformanceExportUtils::ExportAnimationSequence(Performance, Settings);
	if (Created == nullptr)
	{
		DeleteExportResidue(PackagePath, AssetName, !bCompanionExistedBeforeExport);
		return MakeFailure(
			EMetaHumanPerformanceAnimationExportErrorCode::ExportFailed,
			TEXT("Engine export returned null. Nothing was saved."),
			TEXT("Escalate with the editor log. Unchanged retry fails identically."));
	}

	auto CleanupCreatedExport = [PackagePath, AssetName, Created, bCompanionExistedBeforeExport]()
	{
		DeletePartialAsset(Created);
		DeleteExportResidue(PackagePath, AssetName, !bCompanionExistedBeforeExport);
	};

	// G9
	//~ RecordAnimationSequence's return is discarded by the engine (ExportUtils.cpp:1073); G9 post-verification is the only body-failure signal. Do not remove it.
	const IAnimationDataModel* DataModel = Created->GetDataModel();
	if (DataModel == nullptr)
	{
		CleanupCreatedExport();
		return MakeFailure(
			EMetaHumanPerformanceAnimationExportErrorCode::ExportFailed,
			TEXT("Engine export produced an Animation Sequence with no data model. Nothing was saved."),
			TEXT("Escalate with the editor log. Unchanged retry fails identically."));
	}

	const int32 ExpectedFrameCount = FMath::Max(
		0,
		ExportFrameRange.GetUpperBoundValue().Value - ExportFrameRange.GetLowerBoundValue().Value - 1);
	const int32 ActualFrameCount = DataModel->GetNumberOfFrames();
	if (ActualFrameCount != ExpectedFrameCount)
	{
		CleanupCreatedExport();
		return MakeFailure(
			EMetaHumanPerformanceAnimationExportErrorCode::ExportFailed,
			FString::Printf(
				TEXT("Post-export verification failed: sequence has %d frames, expected %d (export range length minus one). Nothing was saved."),
				ActualFrameCount,
				ExpectedFrameCount),
			TEXT("Escalate with the editor log. Unchanged retry fails identically."));
	}

	if (Options.bExportFace && !SequenceHasFaceCurves(DataModel, Performance, ExportFrameRange))
	{
		CleanupCreatedExport();
		return MakeFailure(
			EMetaHumanPerformanceAnimationExportErrorCode::ExportFailed,
			TEXT("Post-export verification failed: bExportFace was requested but the sequence carries no face blendshape curves from the solved set. Nothing was saved."),
			TEXT("Escalate with the editor log. Unchanged retry fails identically."));
	}

	if (Options.bExportBody && !SequenceHasBodyTracks(DataModel, Created->GetSkeleton()))
	{
		CleanupCreatedExport();
		return MakeFailure(
			EMetaHumanPerformanceAnimationExportErrorCode::ExportFailed,
			TEXT("Post-export verification failed: bExportBody was requested but the sequence has no body bone tracks belonging to the bound skeleton beyond the synthetic root and no BodyFrameSolved curve. Nothing was saved."),
			TEXT("Escalate with the editor log. Unchanged retry fails identically."));
	}

	// G10
	if (!SavePackageWithErrors(Created->GetOutermost(), Created))
	{
		CleanupCreatedExport();
		return MakeFailure(
			EMetaHumanPerformanceAnimationExportErrorCode::SaveFailed,
			TEXT("Created but could not save the Animation Sequence. Partial asset deleted; destination empty."),
			TEXT("Fix the save environment (disk, permissions, source control) and retry unchanged; the destination is empty."));
	}

	//~ G6b rejects an existing SK_ companion on the PerformerSkeleton body path before export; this leg only saves the engine-created package.
	if (Options.bExportBody && ExportSkeleton != EPerformanceExportSkeleton::ExistingSkeleton)
	{
		const FString MeshName = MakeCompanionMeshName(AssetName);
		const FString MeshPackageName = PackagePath / MeshName;
		if (UObject* MeshObj = FindObject<UObject>(nullptr, *MakeObjectPath(MeshPackageName, MeshName)))
		{
			if (!SavePackageWithErrors(MeshObj->GetOutermost(), MeshObj))
			{
				CleanupCreatedExport();
				return MakeFailure(
					EMetaHumanPerformanceAnimationExportErrorCode::SaveFailed,
					TEXT("Created but could not save the companion SK_ skeletal mesh. Partial assets deleted; destination empty."),
					TEXT("Fix the save environment (disk, permissions, source control) and retry unchanged; the destination is empty."));
			}
		}
	}

	FMetaHumanPerformanceAnimationExportResult Result;
	Result.bCompleted = true;
	Result.ErrorCode = EMetaHumanPerformanceAnimationExportErrorCode::None;
	Result.AnimationSequence = Created;
	Result.AnimationSequencePath = Created->GetPathName();
	Result.ExportedFrameCount = ActualFrameCount;
	Result.bFaceExported = Options.bExportFace;
	Result.bBodyExported = Options.bExportBody;
	return Result;
}
