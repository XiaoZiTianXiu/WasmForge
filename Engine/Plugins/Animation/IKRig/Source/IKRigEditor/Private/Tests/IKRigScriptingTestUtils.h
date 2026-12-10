// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/AnimBlueprint.h"
#include "Animation/AnimBlueprintGeneratedClass.h"
#include "Animation/AnimData/IAnimationDataController.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "Blueprint/ScriptExceptionCapture.h"
#include "Engine/SkeletalMesh.h"
#include "Factories/AnimBlueprintFactory.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "ReferenceSkeleton.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

#include "RetargetEditor/IKRetargeterController.h"
#include "Retargeter/IKRetargeter.h"
#include "Rig/IKRigDefinition.h"
#include "RigEditor/IKRigController.h"

// Helpers shared by the IK Rig scripting tests. Everything is built in memory, so nothing is written to the project.

namespace UE::IKRigEditor::Tests
{
	// Calls Func inside a script frame, the way a Python or Blueprint call arrives, and returns the script errors it raised
	// (empty if there were none). RaiseScriptError reports nothing when it is called without a script frame.
	inline FString CaptureScriptErrors(TFunction<void()>&& Func)
	{
		FScopedScriptExceptionCapture Capture;
		FScopedScriptExceptionCapture::CallWithinScriptContext(MoveTemp(Func));
		return Capture.GetCapturedMessage();
	}

	// Asserts that Raised is empty. It does not use TestEqual on the raised text: the text of a failed assertion goes through the same
	// expected-message matching as the logs (FAutomationTestBase::AddError), so a failure that quoted a raised message would be dropped by
	// the patterns ExpectRefusalWarnings registers and would never show.
	inline bool TestRaisedNothing(FAutomationTestBase& Test, const TCHAR* What, const FString& Raised)
	{
		const bool bRaisedNothing = Raised.IsEmpty();
		Test.TestTrue(What, bRaisedNothing);
		if (!bRaisedNothing)
		{
			Test.AddInfo(FString::Printf(TEXT("%s, but it raised: %s"), What, *Raised));
		}
		return bRaisedNothing;
	}

	// A refusal logs a warning for native callers (LogIKRigEditor), and inside a script frame RaiseScriptError logs another
	// (LogScript). Register them all as expected so that the tests also pass in a project that elevates log warnings to errors. The count is -1
	// because how often each one shows up is not what the tests are about. The patterns also apply to the text of a failed assertion, so do not
	// quote a raised message in one (see TestRaisedNothing).
	inline void ExpectRefusalWarnings(FAutomationTestBase& Test)
	{
		static const TCHAR* const Warnings[] =
		{
			// the script errors, named for the function that raises them
			TEXT("AddBoneSetting: "), TEXT("AddRetargetOp: "), TEXT("GetCurrentRetargetPose: "), TEXT("AutoAlignAllBones: "),
			TEXT("SetRetargetRoot: "), TEXT("SetRootMotionBone: "), TEXT("SnapBoneToGround: "), TEXT("RunBatchRetarget: "),
			// the warnings the same refusals log for native callers
			TEXT("Bone settings refused by solver"), TEXT("Specified retarget op type was not found"), TEXT("Could not add retarget operation"),
			TEXT("Cannot set the pelvis bone"), TEXT("Cannot set the root motion bone"), TEXT("The current retarget pose, "),
			TEXT("Cannot auto align bones"), TEXT("Cannot snap bone to ground"), TEXT("Batch retarget aborted"),
		};
		for (const TCHAR* Warning : Warnings)
		{
			Test.AddExpectedMessagePlain(Warning, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
		}
	}

	// Writes a pose name straight onto the asset, the way Python's set_editor_property (or an old asset) can,
	// so that the name no longer matches any pose in the map.
	inline bool SetCurrentRetargetPoseName(UIKRetargeter* Retargeter, const ERetargetSourceOrTarget SourceOrTarget, const FName PoseName)
	{
		const FName PropertyName = SourceOrTarget == ERetargetSourceOrTarget::Source ? FName(TEXT("CurrentSourceRetargetPose")) : FName(TEXT("CurrentTargetRetargetPose"));
		const FNameProperty* Property = CastField<FNameProperty>(UIKRetargeter::StaticClass()->FindPropertyByName(PropertyName));
		if (!Property)
		{
			return false;
		}

		Property->SetPropertyValue_InContainer(Retargeter, PoseName);
		return true;
	}

	// A small humanoid-ish hierarchy: Root > Pelvis > (Spine > Head, Thigh > Foot). The foot sits on the ground (Z = 0) in the reference pose.
	struct FTestCharacter
	{
		TStrongObjectPtr<USkeleton> Skeleton;
		TStrongObjectPtr<USkeletalMesh> Mesh;
		TStrongObjectPtr<UIKRigDefinition> IKRig;
		UIKRigController* RigController = nullptr;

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
			RigController = UIKRigController::GetController(IKRig.Get());
			if (RigController)
			{
				RigController->SetSkeletalMesh(Mesh.Get());
				RigController->SetRetargetRoot(TEXT("Pelvis"));
				RigController->SetRootMotionBone(TEXT("Root"));
			}
		}
	};

	// A retargeter that goes from one test character to another. It has no ops until you add some.
	struct FTestRetargeter
	{
		FTestCharacter Source;
		FTestCharacter Target;
		TStrongObjectPtr<UIKRetargeter> Retargeter;
		UIKRetargeterController* Controller = nullptr;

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
	};

	// A retargeter whose characters both have a Spine chain and a Leg chain, mapped by the default op stack, so that it can auto align bones.
	// The two characters are the same, so a fully aligned pose has no rotation offsets.
	struct FAlignableRetargeter : FTestRetargeter
	{
		FAlignableRetargeter()
		{
			for (FTestCharacter* Character : { &Source, &Target })
			{
				if (Character->RigController)
				{
					Character->RigController->AddRetargetChain(TEXT("Spine"), TEXT("Spine"), TEXT("Head"), NAME_None);
					Character->RigController->AddRetargetChain(TEXT("Leg"), TEXT("Thigh"), TEXT("Foot"), NAME_None);
				}
			}

			if (Controller)
			{
				Controller->AddDefaultOps();
			}
		}
	};

	// An Animation Blueprint for the skeleton, made the way the editor makes one, so it is compiled and has a generated class
	// (the batch retarget skips an Animation Blueprint that has none, such as a bare NewObject<UAnimBlueprint>).
	// It is not standalone, so it goes away with the last reference to it.
	inline UAnimBlueprint* MakeAnimBlueprint(USkeleton* Skeleton)
	{
		UAnimBlueprintFactory* Factory = NewObject<UAnimBlueprintFactory>();
		Factory->ParentClass = UAnimInstance::StaticClass();
		Factory->TargetSkeleton = Skeleton;
		const FName Name = MakeUniqueObjectName(GetTransientPackage(), UAnimBlueprint::StaticClass(), TEXT("IKRigTestAnimBlueprint"));
		UAnimBlueprint* Blueprint = Cast<UAnimBlueprint>(Factory->FactoryCreateNew(UAnimBlueprint::StaticClass(), GetTransientPackage(), Name, RF_Transient, nullptr, GWarn));
		if (Blueprint)
		{
			Blueprint->ClearFlags(RF_Standalone);
			Blueprint->SetFlags(RF_Transient);
		}
		return Blueprint;
	}

	inline UAnimSequence* MakeSequence(USkeleton* Skeleton)
	{
		UAnimSequence* Sequence = NewObject<UAnimSequence>(GetTransientPackage(), NAME_None, RF_Transient);
		Sequence->SetSkeleton(Skeleton);

		const TArray<FVector3f> Positions = { FVector3f(0.0f, 0.0f, 100.0f), FVector3f(0.0f, 0.0f, 101.0f) };
		const TArray<FQuat4f> Rotations = { FQuat4f::Identity, FQuat4f::Identity };
		const TArray<FVector3f> Scales = { FVector3f::OneVector, FVector3f::OneVector };

		IAnimationDataController& DataController = Sequence->GetController();
		DataController.OpenBracket(NSLOCTEXT("IKRigScriptingTests", "MakeSequence", "Create sequence"), false);
		DataController.InitializeModel();
		DataController.SetFrameRate(FFrameRate(30, 1), false);
		DataController.SetNumberOfFrames(1, false);
		DataController.AddBoneCurve(TEXT("Pelvis"), false);
		DataController.SetBoneTrackKeys(TEXT("Pelvis"), Positions, Rotations, Scales, false);
		DataController.NotifyPopulated();
		DataController.CloseBracket(false);
		return Sequence;
	}

	// Mounts a folder that only exists for the test so that a batch which does duplicate assets has somewhere safe to put them.
	struct FScopedTestMount
	{
		FString MountName = TEXT("/IKRigScriptingTests/");
		FString Directory = FPaths::ConvertRelativePathToFull(FPaths::AutomationTransientDir() / TEXT("IKRigScriptingTests"));

		FScopedTestMount()
		{
			IFileManager::Get().MakeDirectory(*Directory, true);
			FPackageName::RegisterMountPoint(MountName, Directory);
		}

		~FScopedTestMount()
		{
			FPackageName::UnRegisterMountPoint(MountName, Directory);
			IFileManager::Get().DeleteDirectory(*Directory, false, true);
		}
	};
}

#endif // WITH_DEV_AUTOMATION_TESTS
