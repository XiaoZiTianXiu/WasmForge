// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/AnimData/IAnimationDataController.h"
#include "Animation/AnimSequence.h"
#include "Animation/PoseAsset.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "IAssetTools.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/NamePermissionList.h"
#include "Misc/ScopeExit.h"
#include "ReferenceSkeleton.h"
#include "StructUtils/PropertyBag.h"
#include "UObject/Package.h"

#include "RetargetEditor/IKRetargeterController.h"
#include "Retargeter/IKRetargeter.h"
#include "Retargeter/RetargetOps/AlignPoleVectorOp.h"
#include "Retargeter/RetargetOps/FKChainsOp.h"
#include "Retargeter/RetargetOps/RunIKRigOp.h"
#include "Retargeter/RetargetOps/StretchChainOp.h"
#include "Rig/IKRigDefinition.h"
#include "RigEditor/IKRigController.h"
#include "RigEditor/IKRigDefinitionFactory.h"

#include "IKRigAssetVisibility.h"
#include "IKRigScriptingTestUtils.h"

// These tests hide one folder of the test mount with the editor's folder permission list, as UEFN hides folders, and check that the controller
// functions a script calls refuse an asset in that folder (or a new asset in it): they raise a script error that names the function and the asset,
// and change nothing. Assets in other folders still work. Everything is built in memory; nothing is saved.

namespace UE::IKRigEditor::Tests::ControllerVisibility
{
	constexpr const TCHAR* HiddenFolder = TEXT("/IKRigScriptingTests/ControllerVisibilityHidden");
	constexpr const TCHAR* VisibleFolder = TEXT("/IKRigScriptingTests/ControllerVisibilityVisible");

	// what a refusal to read an asset says, and what a refusal to create one says
	constexpr const TCHAR* CannotRead = TEXT("not available");
	constexpr const TCHAR* FolderPermissions = TEXT("the folder is not available");

	// The refusals log "<Function>: <reason>" for native callers and raise the same text. Registered as expected so the tests also pass where log
	// warnings are errors. The patterns also apply to the text of a failed assertion, so do not quote a raised message in one.
	inline void ExpectVisibilityWarnings(FAutomationTestBase& Test)
	{
		static const TCHAR* const Warnings[] =
		{
			TEXT("SetIKRig: "), TEXT("SetPreviewMesh: "), TEXT("AssignIKRigToAllOps: "), TEXT("ImportRetargetPoseFromPoseAsset: "),
			TEXT("ImportRetargetPoseFromAnimSequence: "), TEXT("ValidateRetargeter: "), TEXT("SetVariableValueType: "), TEXT("SetVariableContainerType: "),
			TEXT("SetVariableDefaultValue: "), TEXT("SetPropertyOverrideValue: "), TEXT("SetSettings: "), TEXT("SetSkeletalMesh: "),
			TEXT("IsSkeletalMeshCompatible: "), TEXT("ValidateIKRig: "), TEXT("CreateNewIKRigAsset: "), TEXT("ExportRetargetPoseToPoseAsset: "),
		};
		for (const TCHAR* Warning : Warnings)
		{
			Test.AddExpectedMessagePlain(Warning, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
		}
	}

	// For the test's scope: the test mount, and no asset reference filter (the project's filter does not know the mount, and these tests are
	// about folder visibility, not about which assets may reference which).
	struct FScopedVisibilityTestEnvironment
	{
		FScopedTestMount Mount;
		UEditorEngine::FOnMakeAssetReferenceFilter SavedFilter;

		FScopedVisibilityTestEnvironment()
		{
			if (GEditor)
			{
				SavedFilter = GEditor->OnMakeAssetReferenceFilter();
				GEditor->OnMakeAssetReferenceFilter().Unbind();
			}
		}

		~FScopedVisibilityTestEnvironment()
		{
			if (GEditor)
			{
				GEditor->OnMakeAssetReferenceFilter() = SavedFilter;
			}
		}

		FScopedVisibilityTestEnvironment(const FScopedVisibilityTestEnvironment&) = delete;
		FScopedVisibilityTestEnvironment& operator=(const FScopedVisibilityTestEnvironment&) = delete;
	};

	// Hides HiddenFolder for the scope with a deny entry of the tests' own owner in the editor's folder permission list. In a project whose list
	// only allows listed folders, it also allows the test mount's root, so the rest of the mount stays visible (an allow entry added to a list
	// with none would hide every other folder, so it is only added when the list already has some). The entries are removed when the scope
	// ends, however the test returns.
	struct FScopedHiddenFolder
	{
		static FName GetOwnerName()
		{
			return TEXT("IKRigScriptingControllerVisibilityTests");
		}

		bool bAllowedMountRoot = false;

		FScopedHiddenFolder()
		{
			const TSharedRef<FPathPermissionList>& Folders = IAssetTools::Get().GetFolderPermissionList();
			if (Folders->HasAllowListEntries())
			{
				Folders->AddAllowListItem(GetOwnerName(), GetMountRoot());
				bAllowedMountRoot = true;
			}
			Folders->AddDenyListItem(GetOwnerName(), HiddenFolder);
		}

		~FScopedHiddenFolder()
		{
			const TSharedRef<FPathPermissionList>& Folders = IAssetTools::Get().GetFolderPermissionList();
			Folders->RemoveDenyListItem(GetOwnerName(), HiddenFolder);
			if (bAllowedMountRoot)
			{
				Folders->RemoveAllowListItem(GetOwnerName(), GetMountRoot());
			}
		}

		// "/IKRigScriptingTests/..." -> "/IKRigScriptingTests"
		static FString GetMountRoot()
		{
			const FString Folder(HiddenFolder);
			const int32 SecondSlash = Folder.Find(TEXT("/"), ESearchCase::CaseSensitive, ESearchDir::FromStart, 1);
			return SecondSlash != INDEX_NONE ? Folder.Left(SecondSlash) : Folder;
		}

		FScopedHiddenFolder(const FScopedHiddenFolder&) = delete;
		FScopedHiddenFolder& operator=(const FScopedHiddenFolder&) = delete;
	};

	inline bool TestFolderIsHidden(FAutomationTestBase& Test)
	{
		const TSharedRef<FPathPermissionList>& Folders = IAssetTools::Get().GetFolderPermissionList();
		const bool bHidden = !Folders->PassesStartsWithFilter(HiddenFolder);
		const bool bVisible = Folders->PassesStartsWithFilter(VisibleFolder);
		Test.TestTrue(TEXT("The hidden folder is hidden"), bHidden);
		Test.TestTrue(TEXT("The visible folder is visible"), bVisible);
		return bHidden && bVisible;
	}

	// a new asset in a package of its own in InFolder, named after its package
	template<typename AssetType>
	AssetType* NewAssetIn(const TCHAR* InFolder, const TCHAR* InPrefix, const EObjectFlags InFlags = RF_Public)
	{
		const FString Name = FString::Printf(TEXT("%s_%s"), InPrefix, *FGuid::NewGuid().ToString());
		UPackage* Package = CreatePackage(*FString::Printf(TEXT("%s/%s"), InFolder, *Name));
		return NewObject<AssetType>(Package, *Name, InFlags);
	}

	// lets an asset a test created through a function under test go away with the test, clean, so the editor never offers to save it
	inline void ReleaseAsset(UObject* InAsset)
	{
		if (!InAsset)
		{
			return;
		}
		UPackage* Package = InAsset->GetPackage();
		FAssetRegistryModule::AssetDeleted(InAsset);
		InAsset->ClearFlags(RF_Standalone | RF_Public);
		InAsset->MarkAsGarbage();
		if (Package)
		{
			Package->SetDirtyFlag(false);
			Package->MarkAsGarbage();
		}
	}

	// Every property of an asset as text, whether its package is dirty, and the length of the undo queue: what a refusal leaves as it was.
	struct FVisibilityAssetState
	{
		FString Properties;
		bool bDirty = false;
		int32 UndoQueueLength = 0;
	};

	inline FVisibilityAssetState CaptureAssetState(const UObject& InAsset)
	{
		FVisibilityAssetState State;
		for (TFieldIterator<FProperty> PropertyIt(InAsset.GetClass()); PropertyIt; ++PropertyIt)
		{
			State.Properties += PropertyIt->GetName() + TEXT("=");
			PropertyIt->ExportTextItem_InContainer(State.Properties, &InAsset, nullptr, nullptr, PPF_None);
			State.Properties += TEXT("\n");
		}
		const UPackage* Package = InAsset.GetPackage();
		State.bDirty = Package && Package->IsDirty();
		State.UndoQueueLength = GEditor && GEditor->Trans ? GEditor->Trans->GetQueueLength() : 0;
		return State;
	}

	// Makes InCall the way a script does and checks that it raised a script error that names InFunction and InNamed and says InWhy, and that it
	// left InAsset as it was (no property changed, not marked as modified, no undo entry). Returns the raised text.
	inline FString TestRefused(
		FAutomationTestBase& Test,
		const FString& InWhat,
		const TCHAR* InFunction,
		const FString& InNamed,
		const TCHAR* InWhy,
		const UObject& InAsset,
		TFunction<void()>&& InCall)
	{
		if (UPackage* Package = InAsset.GetPackage())
		{
			Package->SetDirtyFlag(false);
		}
		const FVisibilityAssetState Before = CaptureAssetState(InAsset);
		const FString Raised = CaptureScriptErrors(MoveTemp(InCall));
		const FVisibilityAssetState After = CaptureAssetState(InAsset);

		const bool bNamesFunctionAndAsset = Raised.Contains(FString(InFunction) + TEXT(": ")) && Raised.Contains(InNamed) && Raised.Contains(InWhy);
		Test.TestTrue(*FString::Printf(TEXT("%s raises a script error that names %s and the asset and says why"), *InWhat, InFunction), bNamesFunctionAndAsset);
		if (!bNamesFunctionAndAsset)
		{
			Test.AddInfo(FString::Printf(TEXT("%s raised: [%s]"), *InWhat, *Raised));
		}
		Test.TestTrue(*FString::Printf(TEXT("%s leaves %s as it was"), *InWhat, *InAsset.GetName()), After.Properties == Before.Properties);
		Test.TestFalse(*FString::Printf(TEXT("%s does not mark %s as modified"), *InWhat, *InAsset.GetName()), After.bDirty);
		Test.TestEqual(*FString::Printf(TEXT("%s adds no undo entry"), *InWhat), After.UndoQueueLength, Before.UndoQueueLength);
		return Raised;
	}

	// A skeleton and a skeletal mesh in InMeshFolder, with FTestCharacter's bones (Root > Pelvis > (Spine > Head, Thigh > Foot)), and an IK Rig on
	// the mesh in InIKRigFolder, with a Spine and a Leg chain. The IK Rig is transactional, like an asset.
	struct FCharacterInFolder
	{
		TStrongObjectPtr<USkeleton> Skeleton;
		TStrongObjectPtr<USkeletalMesh> Mesh;
		TStrongObjectPtr<UIKRigDefinition> IKRig;
		UIKRigController* RigController = nullptr;

		FCharacterInFolder(const TCHAR* InMeshFolder, const TCHAR* InIKRigFolder)
		{
			Skeleton.Reset(NewAssetIn<USkeleton>(InMeshFolder, TEXT("SKEL")));
			Mesh.Reset(NewAssetIn<USkeletalMesh>(InMeshFolder, TEXT("SK")));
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

			IKRig.Reset(NewAssetIn<UIKRigDefinition>(InIKRigFolder, TEXT("IK"), RF_Public | RF_Transactional));
			RigController = UIKRigController::GetController(IKRig.Get());
			if (RigController)
			{
				RigController->SetSkeletalMesh(Mesh.Get());
				RigController->SetRetargetRoot(TEXT("Pelvis"));
				RigController->SetRootMotionBone(TEXT("Root"));
				RigController->AddRetargetChain(TEXT("Spine"), TEXT("Spine"), TEXT("Head"), NAME_None);
				RigController->AddRetargetChain(TEXT("Leg"), TEXT("Thigh"), TEXT("Foot"), NAME_None);
				IKRig->GetPackage()->SetDirtyFlag(false);
			}
		}
	};

	// A retargeter in the visible folder between two characters in the visible folder, with the default op stack. It is transactional, like an
	// asset, so a refusal that marked it as modified would dirty its package and leave an undo entry.
	struct FRetargeterInFolder
	{
		FCharacterInFolder Source{ VisibleFolder, VisibleFolder };
		FCharacterInFolder Target{ VisibleFolder, VisibleFolder };
		TStrongObjectPtr<UIKRetargeter> Retargeter;
		UIKRetargeterController* Controller = nullptr;

		FRetargeterInFolder()
		{
			Retargeter.Reset(NewAssetIn<UIKRetargeter>(VisibleFolder, TEXT("RTG"), RF_Public | RF_Transactional));
			Controller = UIKRetargeterController::GetController(Retargeter.Get());
			if (Controller)
			{
				Controller->SetIKRig(ERetargetSourceOrTarget::Source, Source.IKRig.Get());
				Controller->SetIKRig(ERetargetSourceOrTarget::Target, Target.IKRig.Get());
				Controller->AddDefaultOps();
				Retargeter->GetPackage()->SetDirtyFlag(false);
			}
		}
	};

	// a one frame animation of InSkeleton, in a package of its own in InFolder
	inline UAnimSequence* NewSequenceIn(const TCHAR* InFolder, USkeleton* InSkeleton)
	{
		UAnimSequence* Sequence = NewAssetIn<UAnimSequence>(InFolder, TEXT("AS"));
		Sequence->SetSkeleton(InSkeleton);
		const TArray<FVector3f> Positions = { FVector3f(0.0f, 0.0f, 100.0f), FVector3f(0.0f, 0.0f, 110.0f) };
		const TArray<FQuat4f> Rotations = { FQuat4f::Identity, FQuat4f::Identity };
		const TArray<FVector3f> Scales = { FVector3f::OneVector, FVector3f::OneVector };
		IAnimationDataController& DataController = Sequence->GetController();
		DataController.OpenBracket(NSLOCTEXT("IKRigScriptingTests", "MakeVisibilitySequence", "Create sequence"), false);
		DataController.InitializeModel();
		DataController.SetFrameRate(FFrameRate(30, 1), false);
		DataController.SetNumberOfFrames(1, false);
		DataController.AddBoneCurve(TEXT("Pelvis"), false);
		DataController.SetBoneTrackKeys(TEXT("Pelvis"), Positions, Rotations, Scales, false);
		DataController.NotifyPopulated();
		DataController.CloseBracket(false);
		return Sequence;
	}

	// an enum with two values, in a package of its own in InFolder
	inline UEnum* NewEnumIn(const TCHAR* InFolder)
	{
		UEnum* Enum = NewAssetIn<UEnum>(InFolder, TEXT("E"));
		TArray<TPair<FName, int64>> Names = {
			{ FName(*(Enum->GetName() + TEXT("::First"))), 0 },
			{ FName(*(Enum->GetName() + TEXT("::Second"))), 1 } };
		Enum->SetEnums(Names, UEnum::ECppForm::EnumClass, UEnum::EUnderlyingType::uint8, EEnumFlags::None, UEnum::EAddMaxKeyIfMissing::Yes);
		return Enum;
	}

	// the controller of the first op of the given controller type in the stack
	template<typename ControllerType>
	ControllerType* FindOpController(UIKRetargeterController& InController)
	{
		for (int32 OpIndex = 0; OpIndex < InController.GetNumRetargetOps(); ++OpIndex)
		{
			if (ControllerType* OpController = Cast<ControllerType>(InController.GetOpController(OpIndex)))
			{
				return OpController;
			}
		}
		return nullptr;
	}

	// adds an op of the given type under the op the add op menu puts it under, if it has one, and returns its controller
	template<typename ControllerType>
	ControllerType* AddOpUnderItsParent(UIKRetargeterController& InController, const UScriptStruct* InOpType)
	{
		const FString OpType = InOpType->GetPathName();
		FName ParentName = NAME_None;
		for (const FIKRetargetOpTypeInfo& Info : InController.GetRetargetOpTypes())
		{
			if (Info.OpType != OpType || Info.ParentOpType.IsEmpty())
			{
				continue;
			}
			for (int32 OpIndex = 0; OpIndex < InController.GetNumRetargetOps() && ParentName.IsNone(); ++OpIndex)
			{
				if (InController.GetOpTypeByName(InController.GetOpName(OpIndex)) == Info.ParentOpType)
				{
					ParentName = InController.GetOpName(OpIndex);
				}
			}
		}
		const int32 OpIndex = InController.AddRetargetOp(InOpType, ParentName);
		return OpIndex == INDEX_NONE ? nullptr : Cast<ControllerType>(InController.GetOpController(OpIndex));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigControllerVisibilitySetIKRigTest, "Animation.IKRig.Scripting.ControllerVisibility.RetargeterSetIKRig", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigControllerVisibilitySetIKRigTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::ControllerVisibility;
	ExpectRefusalWarnings(*this);
	ExpectVisibilityWarnings(*this);

	FScopedVisibilityTestEnvironment Environment;
	FRetargeterInFolder Fixture;
	FCharacterInFolder HiddenCharacter(HiddenFolder, HiddenFolder);
	FCharacterInFolder HiddenMeshCharacter(HiddenFolder, VisibleFolder);
	UIKRetargeterController* Controller = Fixture.Controller;
	const UIKRetargeter* Retargeter = Fixture.Retargeter.Get();
	UIKRigDefinition* HiddenIKRig = HiddenCharacter.IKRig.Get();
	UIKRigDefinition* IKRigWithHiddenMesh = HiddenMeshCharacter.IKRig.Get();
	const USkeletalMesh* HiddenMesh = HiddenMeshCharacter.Mesh.Get();
	if (!TestNotNull(TEXT("Retargeter controller"), Controller) || !Controller || !Retargeter || !HiddenIKRig || !IKRigWithHiddenMesh || !HiddenMesh)
	{
		return false;
	}

	const FScopedHiddenFolder Hidden;
	if (!TestFolderIsHidden(*this))
	{
		return false;
	}

	const ERetargetSourceOrTarget Target = ERetargetSourceOrTarget::Target;
	TestRefused(*this, TEXT("SetIKRig with an IK Rig in a hidden folder"), TEXT("SetIKRig"), HiddenIKRig->GetPathName(), CannotRead, *Retargeter,
		[Controller, HiddenIKRig, Target]() { Controller->SetIKRig(Target, HiddenIKRig); });
	TestRefused(*this, TEXT("SetIKRig with an IK Rig whose preview mesh is in a hidden folder"), TEXT("SetIKRig"), HiddenMesh->GetPathName(), CannotRead, *Retargeter,
		[Controller, IKRigWithHiddenMesh, Target]() { Controller->SetIKRig(Target, IKRigWithHiddenMesh); });
	TestTrue(TEXT("The retargeter keeps its target IK Rig"), Controller->GetIKRig(Target) == Fixture.Target.IKRig.Get());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigControllerVisibilitySetPreviewMeshTest, "Animation.IKRig.Scripting.ControllerVisibility.RetargeterSetPreviewMesh", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigControllerVisibilitySetPreviewMeshTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::ControllerVisibility;
	ExpectRefusalWarnings(*this);
	ExpectVisibilityWarnings(*this);

	FScopedVisibilityTestEnvironment Environment;
	FRetargeterInFolder Fixture;
	FCharacterInFolder HiddenCharacter(HiddenFolder, HiddenFolder);
	UIKRetargeterController* Controller = Fixture.Controller;
	const UIKRetargeter* Retargeter = Fixture.Retargeter.Get();
	USkeletalMesh* HiddenMesh = HiddenCharacter.Mesh.Get();
	if (!TestNotNull(TEXT("Retargeter controller"), Controller) || !Controller || !Retargeter || !HiddenMesh)
	{
		return false;
	}

	const FScopedHiddenFolder Hidden;
	if (!TestFolderIsHidden(*this))
	{
		return false;
	}

	TestRefused(*this, TEXT("SetPreviewMesh with a mesh in a hidden folder"), TEXT("SetPreviewMesh"), HiddenMesh->GetPathName(), CannotRead, *Retargeter,
		[Controller, HiddenMesh]() { Controller->SetPreviewMesh(ERetargetSourceOrTarget::Source, HiddenMesh); });
	TestTrue(TEXT("The retargeter keeps its preview mesh"), Controller->GetPreviewMesh(ERetargetSourceOrTarget::Source) == Fixture.Source.Mesh.Get());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigControllerVisibilityAssignIKRigToAllOpsTest, "Animation.IKRig.Scripting.ControllerVisibility.RetargeterAssignIKRigToAllOps", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigControllerVisibilityAssignIKRigToAllOpsTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::ControllerVisibility;
	ExpectRefusalWarnings(*this);
	ExpectVisibilityWarnings(*this);

	FScopedVisibilityTestEnvironment Environment;
	FRetargeterInFolder Fixture;
	FCharacterInFolder HiddenCharacter(HiddenFolder, HiddenFolder);
	UIKRetargeterController* Controller = Fixture.Controller;
	const UIKRetargeter* Retargeter = Fixture.Retargeter.Get();
	const UIKRigDefinition* HiddenIKRig = HiddenCharacter.IKRig.Get();
	if (!TestNotNull(TEXT("Retargeter controller"), Controller) || !Controller || !Retargeter || !HiddenIKRig)
	{
		return false;
	}

	const FScopedHiddenFolder Hidden;
	if (!TestFolderIsHidden(*this))
	{
		return false;
	}

	TestRefused(*this, TEXT("AssignIKRigToAllOps with an IK Rig in a hidden folder"), TEXT("AssignIKRigToAllOps"), HiddenIKRig->GetPathName(), CannotRead, *Retargeter,
		[Controller, HiddenIKRig]() { Controller->AssignIKRigToAllOps(ERetargetSourceOrTarget::Target, HiddenIKRig); });
	TestTrue(TEXT("No op has the hidden IK Rig"), !Controller->GetAllTargetIKRigs().Contains(HiddenIKRig));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigControllerVisibilityImportRetargetPoseTest, "Animation.IKRig.Scripting.ControllerVisibility.RetargeterImportRetargetPose", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigControllerVisibilityImportRetargetPoseTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::ControllerVisibility;
	ExpectRefusalWarnings(*this);
	ExpectVisibilityWarnings(*this);

	FScopedVisibilityTestEnvironment Environment;
	FRetargeterInFolder Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	const UIKRetargeter* Retargeter = Fixture.Retargeter.Get();
	TStrongObjectPtr<UPoseAsset> HiddenPoseAsset(NewAssetIn<UPoseAsset>(HiddenFolder, TEXT("PA")));
	TStrongObjectPtr<UAnimSequence> HiddenSequence(NewSequenceIn(HiddenFolder, Fixture.Target.Skeleton.Get()));
	UPoseAsset* PoseAsset = HiddenPoseAsset.Get();
	UAnimSequence* Sequence = HiddenSequence.Get();
	if (!TestNotNull(TEXT("Retargeter controller"), Controller) || !Controller || !Retargeter || !PoseAsset || !Sequence)
	{
		return false;
	}
	PoseAsset->SetSkeleton(Fixture.Target.Skeleton.Get());

	const FScopedHiddenFolder Hidden;
	if (!TestFolderIsHidden(*this))
	{
		return false;
	}

	const ERetargetSourceOrTarget Target = ERetargetSourceOrTarget::Target;
	FName ImportedPose = TEXT("NotSet");
	TestRefused(*this, TEXT("ImportRetargetPoseFromPoseAsset with a Pose Asset in a hidden folder"), TEXT("ImportRetargetPoseFromPoseAsset"), PoseAsset->GetPathName(), CannotRead, *Retargeter,
		[Controller, PoseAsset, Target, &ImportedPose]() { ImportedPose = Controller->ImportRetargetPoseFromPoseAsset(PoseAsset, TEXT("Pose"), Target, TEXT("FromPoseAsset")); });
	TestEqual(TEXT("ImportRetargetPoseFromPoseAsset returns None for a Pose Asset in a hidden folder"), ImportedPose, FName(NAME_None));
	ImportedPose = TEXT("NotSet");
	TestRefused(*this, TEXT("ImportRetargetPoseFromAnimSequence with a sequence in a hidden folder"), TEXT("ImportRetargetPoseFromAnimSequence"), Sequence->GetPathName(), CannotRead, *Retargeter,
		[Controller, Sequence, Target, &ImportedPose]() { ImportedPose = Controller->ImportRetargetPoseFromAnimSequence(Sequence, 0, Target, TEXT("FromSequence")); });
	TestEqual(TEXT("ImportRetargetPoseFromAnimSequence returns None for a sequence in a hidden folder"), ImportedPose, FName(NAME_None));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigControllerVisibilityValidateRetargeterTest, "Animation.IKRig.Scripting.ControllerVisibility.RetargeterValidateRetargeter", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigControllerVisibilityValidateRetargeterTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::ControllerVisibility;
	ExpectRefusalWarnings(*this);
	ExpectVisibilityWarnings(*this);

	FScopedVisibilityTestEnvironment Environment;
	FRetargeterInFolder Fixture;
	FRetargeterInFolder WithHiddenPreviewMesh;
	FRetargeterInFolder WithHiddenIKRig;
	FCharacterInFolder HiddenCharacter(HiddenFolder, HiddenFolder);
	UIKRetargeterController* Controller = Fixture.Controller;
	UIKRetargeterController* PreviewMeshController = WithHiddenPreviewMesh.Controller;
	UIKRetargeterController* IKRigController = WithHiddenIKRig.Controller;
	const UIKRetargeter* Retargeter = Fixture.Retargeter.Get();
	const UIKRetargeter* PreviewMeshRetargeter = WithHiddenPreviewMesh.Retargeter.Get();
	const UIKRetargeter* IKRigRetargeter = WithHiddenIKRig.Retargeter.Get();
	USkeletalMesh* HiddenMesh = HiddenCharacter.Mesh.Get();
	UIKRigDefinition* HiddenIKRig = HiddenCharacter.IKRig.Get();
	if (!TestNotNull(TEXT("Retargeter controller"), Controller) || !Controller || !PreviewMeshController || !IKRigController || !HiddenMesh || !HiddenIKRig
		|| !Retargeter || !PreviewMeshRetargeter || !IKRigRetargeter)
	{
		return false;
	}

	// a retargeter that stores a preview mesh in the hidden folder, and one whose source IK Rig is in it (set before the folder is hidden)
	PreviewMeshController->SetPreviewMesh(ERetargetSourceOrTarget::Target, HiddenMesh);
	IKRigController->SetIKRig(ERetargetSourceOrTarget::Source, HiddenIKRig);

	const FScopedHiddenFolder Hidden;
	if (!TestFolderIsHidden(*this))
	{
		return false;
	}

	FIKRetargeterValidationReport Report;
	TestRefused(*this, TEXT("ValidateRetargeter with a source mesh in a hidden folder"), TEXT("ValidateRetargeter"), HiddenMesh->GetPathName(), CannotRead, *Retargeter,
		[Controller, HiddenMesh, &Report]() { Report = Controller->ValidateRetargeter(HiddenMesh, nullptr); });
	TestFalse(TEXT("The report of a refused check is not ready"), Report.bIsReady);
	TestTrue(TEXT("The report of a refused check gives no mesh"), Report.SourceSkeletalMesh == nullptr && Report.TargetSkeletalMesh == nullptr);
	TestTrue(TEXT("The report of a refused check says why"), Report.Errors.ContainsByPredicate([](const FString& InError) { return InError.Contains(CannotRead); }));

	TestRefused(*this, TEXT("ValidateRetargeter on a retargeter whose preview mesh is in a hidden folder"), TEXT("ValidateRetargeter"), HiddenMesh->GetPathName(), CannotRead,
		*PreviewMeshRetargeter, [PreviewMeshController, &Report]() { Report = PreviewMeshController->ValidateRetargeter(); });
	TestFalse(TEXT("The report for a hidden preview mesh is not ready"), Report.bIsReady);

	TestRefused(*this, TEXT("ValidateRetargeter on a retargeter whose IK Rig is in a hidden folder"), TEXT("ValidateRetargeter"), HiddenIKRig->GetPathName(), CannotRead,
		*IKRigRetargeter, [IKRigController, &Report]() { Report = IKRigController->ValidateRetargeter(); });
	TestFalse(TEXT("The report for a hidden IK Rig is not ready"), Report.bIsReady);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigControllerVisibilityVariablesTest, "Animation.IKRig.Scripting.ControllerVisibility.RetargeterVariablesAndOverrides", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigControllerVisibilityVariablesTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::ControllerVisibility;
	ExpectRefusalWarnings(*this);
	ExpectVisibilityWarnings(*this);

	FScopedVisibilityTestEnvironment Environment;
	FRetargeterInFolder Fixture;
	FCharacterInFolder HiddenCharacter(HiddenFolder, HiddenFolder);
	TStrongObjectPtr<UEnum> HiddenEnumHolder(NewEnumIn(HiddenFolder));
	UIKRetargeterController* Controller = Fixture.Controller;
	const UIKRetargeter* Retargeter = Fixture.Retargeter.Get();
	UEnum* HiddenEnum = HiddenEnumHolder.Get();
	const USkeletalMesh* HiddenMesh = HiddenCharacter.Mesh.Get();
	const UIKRigDefinition* HiddenIKRig = HiddenCharacter.IKRig.Get();
	if (!TestNotNull(TEXT("Retargeter controller"), Controller) || !Controller || !Retargeter || !HiddenEnum || !HiddenMesh || !HiddenIKRig)
	{
		return false;
	}

	// a variable of each kind, and an override of the Run IK Rig op's IK Rig
	const FName Choice = Controller->AddNewVariable(TEXT("Choice"));
	const FName Lookup = Controller->AddNewVariable(TEXT("Lookup"));
	const FName MeshVariable = Controller->AddNewVariable(TEXT("PreviewMeshPath"));
	const FName RigVariable = Controller->AddNewVariable(TEXT("RigObject"));
	TestTrue(TEXT("A soft mesh variable"), Controller->SetVariableValueType(MeshVariable, EPropertyBagPropertyType::SoftObject, USkeletalMesh::StaticClass()));
	TestTrue(TEXT("An IK Rig object variable"), Controller->SetVariableValueType(RigVariable, EPropertyBagPropertyType::Object, UIKRigDefinition::StaticClass()));
	FName RunIKRigOp = NAME_None;
	for (int32 OpIndex = 0; OpIndex < Controller->GetNumRetargetOps(); ++OpIndex)
	{
		const FIKRetargetOpBase* Op = Controller->GetRetargetOpByIndex(OpIndex);
		if (Op && Op->GetType() == FIKRetargetRunIKRigOp::StaticStruct())
		{
			RunIKRigOp = Op->GetName();
		}
	}
	const FName Set = Controller->AddNewRetargetOverrideSet(TEXT("Overrides"));
	TestTrue(TEXT("The Run IK Rig op's IK Rig can be overridden"), Controller->AddPropertyOverrideToOp(Set, RunIKRigOp, TEXT("IKRigAsset")));

	const FScopedHiddenFolder Hidden;
	if (!TestFolderIsHidden(*this))
	{
		return false;
	}

	bool bReturned = true;
	// a type object in the hidden folder, as the variable's type or as a map's key type
	bReturned = true;
	TestRefused(*this, TEXT("SetVariableValueType with an enum in a hidden folder"), TEXT("SetVariableValueType"), HiddenEnum->GetPathName(), CannotRead, *Retargeter,
		[Controller, Choice, HiddenEnum, &bReturned]() { bReturned = Controller->SetVariableValueType(Choice, EPropertyBagPropertyType::Enum, HiddenEnum); });
	TestFalse(TEXT("SetVariableValueType returns false when it refuses"), bReturned);
	bReturned = true;
	TestRefused(*this, TEXT("SetVariableContainerType with a map key enum in a hidden folder"), TEXT("SetVariableContainerType"), HiddenEnum->GetPathName(), CannotRead, *Retargeter,
		[Controller, Lookup, HiddenEnum, &bReturned]() { bReturned = Controller->SetVariableContainerType(Lookup, EPropertyBagContainerType::Map, EPropertyBagPropertyType::Enum, HiddenEnum); });
	TestFalse(TEXT("SetVariableContainerType returns false when it refuses"), bReturned);

	// a default value or override that names an asset in the hidden folder: a loaded one, or a path with no asset (refused from the path alone,
	// before the import would try to load it; an existing unloaded asset would need a saved package, which these tests do not make)
	const FString NotLoadedPath = FString::Printf(TEXT("%s/SK_NotThere.SK_NotThere"), HiddenFolder);
	bReturned = true;
	TestRefused(*this, TEXT("SetVariableDefaultValue with a soft path to a mesh in a hidden folder"), TEXT("SetVariableDefaultValue"), HiddenMesh->GetPathName(), CannotRead, *Retargeter,
		[Controller, MeshVariable, HiddenMesh, &bReturned]() { bReturned = Controller->SetVariableDefaultValue(MeshVariable, HiddenMesh->GetPathName()); });
	TestFalse(TEXT("SetVariableDefaultValue (mesh) returns false when it refuses"), bReturned);
	bReturned = true;
	TestRefused(*this, TEXT("SetVariableDefaultValue with a soft path to nothing in a hidden folder"), TEXT("SetVariableDefaultValue"), NotLoadedPath, CannotRead, *Retargeter,
		[Controller, MeshVariable, NotLoadedPath, &bReturned]() { bReturned = Controller->SetVariableDefaultValue(MeshVariable, NotLoadedPath); });
	TestFalse(TEXT("SetVariableDefaultValue (path to nothing) returns false when it refuses"), bReturned);
	bReturned = true;
	TestRefused(*this, TEXT("SetVariableDefaultValue with an IK Rig in a hidden folder"), TEXT("SetVariableDefaultValue"), HiddenIKRig->GetPathName(), CannotRead, *Retargeter,
		[Controller, RigVariable, HiddenIKRig, &bReturned]() { bReturned = Controller->SetVariableDefaultValue(RigVariable, HiddenIKRig->GetPathName()); });
	TestFalse(TEXT("SetVariableDefaultValue (IK Rig) returns false when it refuses"), bReturned);
	bReturned = true;
	TestRefused(*this, TEXT("SetPropertyOverrideValue with an IK Rig in a hidden folder"), TEXT("SetPropertyOverrideValue"), HiddenIKRig->GetPathName(), CannotRead, *Retargeter,
		[Controller, Set, RunIKRigOp, HiddenIKRig, &bReturned]() { bReturned = Controller->SetPropertyOverrideValue(Set, RunIKRigOp, TEXT("IKRigAsset"), HiddenIKRig->GetPathName()); });
	TestFalse(TEXT("SetPropertyOverrideValue (IK Rig) returns false when it refuses"), bReturned);
	bReturned = true;
	TestRefused(*this, TEXT("SetPropertyOverrideValue with an asset path quoted in a hidden folder"), TEXT("SetPropertyOverrideValue"), NotLoadedPath, CannotRead, *Retargeter,
		[Controller, Set, RunIKRigOp, NotLoadedPath, &bReturned]() { bReturned = Controller->SetPropertyOverrideValue(Set, RunIKRigOp, TEXT("IKRigAsset"), FString::Printf(TEXT("\"%s\""), *NotLoadedPath)); });
	TestFalse(TEXT("SetPropertyOverrideValue (quoted path) returns false when it refuses"), bReturned);
	TestNull(TEXT("Nothing was loaded from the hidden folder"), FindObject<UObject>(nullptr, *NotLoadedPath));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigControllerVisibilityOpControllersTest, "Animation.IKRig.Scripting.ControllerVisibility.OpControllerIKRigs", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigControllerVisibilityOpControllersTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::ControllerVisibility;
	ExpectRefusalWarnings(*this);
	ExpectVisibilityWarnings(*this);

	FScopedVisibilityTestEnvironment Environment;
	FRetargeterInFolder Fixture;
	FCharacterInFolder HiddenCharacter(HiddenFolder, HiddenFolder);
	UIKRetargeterController* Controller = Fixture.Controller;
	const UIKRetargeter* Retargeter = Fixture.Retargeter.Get();
	UIKRigDefinition* HiddenIKRig = HiddenCharacter.IKRig.Get();
	if (!TestNotNull(TEXT("Retargeter controller"), Controller) || !Controller || !Retargeter || !HiddenIKRig)
	{
		return false;
	}
	UIKRetargetRunIKRigController* RunIKRig = FindOpController<UIKRetargetRunIKRigController>(*Controller);
	UIKRetargetFKChainsController* FKChains = FindOpController<UIKRetargetFKChainsController>(*Controller);
	UIKRetargetStretchChainController* StretchChain = AddOpUnderItsParent<UIKRetargetStretchChainController>(*Controller, FIKRetargetStretchChainOp::StaticStruct());
	UIKRetargetAlignPoleVectorController* AlignPoleVector = AddOpUnderItsParent<UIKRetargetAlignPoleVectorController>(*Controller, FIKRetargetAlignPoleVectorOp::StaticStruct());
	if (!TestNotNull(TEXT("Run IK Rig op controller"), RunIKRig) || !RunIKRig || !TestNotNull(TEXT("FK Chains op controller"), FKChains) || !FKChains
		|| !TestNotNull(TEXT("Stretch Chain op controller"), StretchChain) || !StretchChain || !TestNotNull(TEXT("Align Pole Vector op controller"), AlignPoleVector) || !AlignPoleVector)
	{
		return false;
	}

	const FScopedHiddenFolder Hidden;
	if (!TestFolderIsHidden(*this))
	{
		return false;
	}

	const FString HiddenPath = HiddenIKRig->GetPathName();
	TestRefused(*this, TEXT("Run IK Rig SetIKRig with an IK Rig in a hidden folder"), TEXT("SetIKRig"), HiddenPath, CannotRead, *Retargeter,
		[RunIKRig, HiddenIKRig]() { RunIKRig->SetIKRig(HiddenIKRig); });
	TestRefused(*this, TEXT("Stretch Chain SetIKRig with an IK Rig in a hidden folder"), TEXT("SetIKRig"), HiddenPath, CannotRead, *Retargeter,
		[StretchChain, HiddenIKRig]() { StretchChain->SetIKRig(HiddenIKRig); });
	TestRefused(*this, TEXT("Align Pole Vector SetIKRig with an IK Rig in a hidden folder"), TEXT("SetIKRig"), HiddenPath, CannotRead, *Retargeter,
		[AlignPoleVector, HiddenIKRig]() { AlignPoleVector->SetIKRig(HiddenIKRig); });
	TestRefused(*this, TEXT("FK Chains SetSettings with an IK Rig in a hidden folder"), TEXT("SetSettings"), HiddenPath, CannotRead, *Retargeter,
		[FKChains, HiddenIKRig]()
		{
			FIKRetargetFKChainsOpSettings Settings = FKChains->GetSettings();
			Settings.IKRigAsset = HiddenIKRig;
			FKChains->SetSettings(Settings);
		});
	TestRefused(*this, TEXT("Align Pole Vector SetSettings with an IK Rig in a hidden folder"), TEXT("SetSettings"), HiddenPath, CannotRead, *Retargeter,
		[AlignPoleVector, HiddenIKRig]()
		{
			FIKRetargetAlignPoleVectorOpSettings Settings = AlignPoleVector->GetSettings();
			Settings.IKRigAsset = HiddenIKRig;
			AlignPoleVector->SetSettings(Settings);
		});
	TestFalse(TEXT("No op has the hidden IK Rig"), Controller->GetAllTargetIKRigs().Contains(HiddenIKRig));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigControllerVisibilityIKRigMeshTest, "Animation.IKRig.Scripting.ControllerVisibility.IKRigSkeletalMesh", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigControllerVisibilityIKRigMeshTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::ControllerVisibility;
	ExpectRefusalWarnings(*this);
	ExpectVisibilityWarnings(*this);

	FScopedVisibilityTestEnvironment Environment;
	FCharacterInFolder Character(VisibleFolder, VisibleFolder);
	FCharacterInFolder HiddenCharacter(HiddenFolder, HiddenFolder);
	FCharacterInFolder HiddenMeshCharacter(HiddenFolder, VisibleFolder);
	UIKRigController* RigController = Character.RigController;
	UIKRigController* HiddenMeshRigController = HiddenMeshCharacter.RigController;
	const UIKRigDefinition* IKRig = Character.IKRig.Get();
	const UIKRigDefinition* IKRigWithHiddenMesh = HiddenMeshCharacter.IKRig.Get();
	USkeletalMesh* HiddenMesh = HiddenCharacter.Mesh.Get();
	const USkeletalMesh* OwnHiddenMesh = HiddenMeshCharacter.Mesh.Get();
	if (!TestNotNull(TEXT("IK Rig controller"), RigController) || !RigController || !HiddenMeshRigController || !IKRig || !IKRigWithHiddenMesh || !HiddenMesh || !OwnHiddenMesh)
	{
		return false;
	}

	const FScopedHiddenFolder Hidden;
	if (!TestFolderIsHidden(*this))
	{
		return false;
	}

	bool bResult = true;
	TestRefused(*this, TEXT("SetSkeletalMesh with a mesh in a hidden folder"), TEXT("SetSkeletalMesh"), HiddenMesh->GetPathName(), CannotRead, *IKRig,
		[RigController, HiddenMesh, &bResult]() { bResult = RigController->SetSkeletalMesh(HiddenMesh); });
	TestFalse(TEXT("SetSkeletalMesh returns false for a mesh in a hidden folder"), bResult);
	TestTrue(TEXT("The IK Rig keeps its mesh"), RigController->GetSkeletalMesh() == Character.Mesh.Get());

	bResult = true;
	TestRefused(*this, TEXT("IsSkeletalMeshCompatible with a mesh in a hidden folder"), TEXT("IsSkeletalMeshCompatible"), HiddenMesh->GetPathName(), CannotRead, *IKRig,
		[RigController, HiddenMesh, &bResult]() { bResult = RigController->IsSkeletalMeshCompatible(HiddenMesh); });
	TestFalse(TEXT("IsSkeletalMeshCompatible returns false for a mesh in a hidden folder"), bResult);

	FIKRigValidationReport Report;
	TestRefused(*this, TEXT("ValidateIKRig with a mesh in a hidden folder"), TEXT("ValidateIKRig"), HiddenMesh->GetPathName(), CannotRead, *IKRig,
		[RigController, HiddenMesh, &Report]() { Report = RigController->ValidateIKRig(HiddenMesh); });
	TestFalse(TEXT("The report of a refused check is not valid"), Report.bIsValid);
	TestTrue(TEXT("The report of a refused check gives no mesh"), Report.SkeletalMesh == nullptr);

	TestRefused(*this, TEXT("ValidateIKRig on an IK Rig whose mesh is in a hidden folder"), TEXT("ValidateIKRig"), OwnHiddenMesh->GetPathName(), CannotRead, *IKRigWithHiddenMesh,
		[HiddenMeshRigController, &Report]() { Report = HiddenMeshRigController->ValidateIKRig(); });
	TestFalse(TEXT("The report for an IK Rig whose mesh is hidden is not valid"), Report.bIsValid);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigControllerVisibilityNewAssetsTest, "Animation.IKRig.Scripting.ControllerVisibility.NewAssetsInHiddenFolder", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigControllerVisibilityNewAssetsTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::ControllerVisibility;
	ExpectRefusalWarnings(*this);
	ExpectVisibilityWarnings(*this);

	FScopedVisibilityTestEnvironment Environment;
	FRetargeterInFolder Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	const UIKRetargeter* Retargeter = Fixture.Retargeter.Get();
	if (!TestNotNull(TEXT("Retargeter controller"), Controller) || !Controller || !Retargeter)
	{
		return false;
	}

	const FString IKRigName = FString::Printf(TEXT("IK_New_%s"), *FGuid::NewGuid().ToString());
	const FString PoseAssetName = FString::Printf(TEXT("PA_New_%s"), *FGuid::NewGuid().ToString());
	const FString PoseAssetPath = FString::Printf(TEXT("%s/%s"), HiddenFolder, *PoseAssetName);
	UIKRigDefinition* NewIKRig = nullptr;
	UPoseAsset* NewPoseAsset = nullptr;
	ON_SCOPE_EXIT { ReleaseAsset(NewIKRig); ReleaseAsset(NewPoseAsset); };

	const FScopedHiddenFolder Hidden;
	if (!TestFolderIsHidden(*this))
	{
		return false;
	}

	TestRefused(*this, TEXT("CreateNewIKRigAsset in a hidden folder"), TEXT("CreateNewIKRigAsset"), HiddenFolder, FolderPermissions, *Retargeter,
		[&NewIKRig, &IKRigName]() { NewIKRig = UIKRigDefinitionFactory::CreateNewIKRigAsset(FString(HiddenFolder) + TEXT("/"), IKRigName); });
	TestNull(TEXT("CreateNewIKRigAsset in a hidden folder returns None"), NewIKRig);
	TestNull(TEXT("CreateNewIKRigAsset in a hidden folder creates nothing"), FindObject<UIKRigDefinition>(nullptr, *FString::Printf(TEXT("%s/%s.%s"), HiddenFolder, *IKRigName, *IKRigName)));

	TestRefused(*this, TEXT("ExportRetargetPoseToPoseAsset to a hidden folder"), TEXT("ExportRetargetPoseToPoseAsset"), HiddenFolder, FolderPermissions, *Retargeter,
		[Controller, &NewPoseAsset, &PoseAssetPath]() { NewPoseAsset = Controller->ExportRetargetPoseToPoseAsset(UIKRetargeter::GetDefaultPoseName(), ERetargetSourceOrTarget::Target, PoseAssetPath); });
	TestNull(TEXT("ExportRetargetPoseToPoseAsset to a hidden folder returns None"), NewPoseAsset);
	TestNull(TEXT("ExportRetargetPoseToPoseAsset to a hidden folder creates nothing"), FindObject<UPoseAsset>(nullptr, *FString::Printf(TEXT("%s.%s"), *PoseAssetPath, *PoseAssetName)));

	return true;
}

// The visibility helper: a path with no asset is judged by its folder, and a subobject by the asset that owns it
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigControllerVisibilityHelperTest, "Animation.IKRig.Scripting.ControllerVisibility.HelperJudgesPathsAndSubobjects", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigControllerVisibilityHelperTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::ControllerVisibility;
	FScopedVisibilityTestEnvironment Environment;

	const FSoftObjectPath AllowedPath(FString::Printf(TEXT("%s/SK_Allowed.SK_Allowed"), VisibleFolder));
	TestTrue(TEXT("A path with no asset, in a visible folder, is visible"), UE::IKRigEditor::Private::IsAssetVisible(AllowedPath));

	// a subobject of a visible asset is visible, as the asset is
	FCharacterInFolder Character(VisibleFolder, VisibleFolder);
	UIKRigDefinition* IKRig = Character.IKRig.Get();
	if (!TestNotNull(TEXT("IK Rig"), IKRig) || !IKRig)
	{
		return false;
	}
	const UIKRigEffectorGoal* Subobject = NewObject<UIKRigEffectorGoal>(IKRig, NAME_None, RF_Transient);
	TestTrue(TEXT("A subobject of a visible asset is visible"), UE::IKRigEditor::Private::IsAssetVisible(Subobject));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigControllerVisibilityVisibleAssetsTest, "Animation.IKRig.Scripting.ControllerVisibility.VisibleAssetsStillWork", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigControllerVisibilityVisibleAssetsTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::ControllerVisibility;
	ExpectRefusalWarnings(*this);
	ExpectVisibilityWarnings(*this);

	FScopedVisibilityTestEnvironment Environment;
	FRetargeterInFolder Fixture;
	FCharacterInFolder Other(VisibleFolder, VisibleFolder);
	TStrongObjectPtr<UEnum> VisibleEnumHolder(NewEnumIn(VisibleFolder));
	// the retargeter previews Other's mesh once Other's IK Rig is set on it, so the sequence is of Other's skeleton
	TStrongObjectPtr<UAnimSequence> VisibleSequence(NewSequenceIn(VisibleFolder, Other.Skeleton.Get()));
	UIKRetargeterController* Controller = Fixture.Controller;
	UIKRigController* RigController = Fixture.Target.RigController;
	UIKRigDefinition* OtherIKRig = Other.IKRig.Get();
	USkeletalMesh* OtherMesh = Other.Mesh.Get();
	UEnum* VisibleEnum = VisibleEnumHolder.Get();
	UAnimSequence* Sequence = VisibleSequence.Get();
	if (!TestNotNull(TEXT("Retargeter controller"), Controller) || !Controller || !RigController || !OtherIKRig || !OtherMesh || !VisibleEnum || !Sequence)
	{
		return false;
	}
	UIKRetargetRunIKRigController* RunIKRig = FindOpController<UIKRetargetRunIKRigController>(*Controller);
	UIKRetargetFKChainsController* FKChains = FindOpController<UIKRetargetFKChainsController>(*Controller);
	UIKRetargetStretchChainController* StretchChain = AddOpUnderItsParent<UIKRetargetStretchChainController>(*Controller, FIKRetargetStretchChainOp::StaticStruct());
	if (!TestNotNull(TEXT("Run IK Rig op controller"), RunIKRig) || !RunIKRig || !TestNotNull(TEXT("FK Chains op controller"), FKChains) || !FKChains
		|| !TestNotNull(TEXT("Stretch Chain op controller"), StretchChain) || !StretchChain)
	{
		return false;
	}
	FName RunIKRigOp = NAME_None;
	for (int32 OpIndex = 0; OpIndex < Controller->GetNumRetargetOps(); ++OpIndex)
	{
		const FIKRetargetOpBase* Op = Controller->GetRetargetOpByIndex(OpIndex);
		if (Op && Op->GetType() == FIKRetargetRunIKRigOp::StaticStruct())
		{
			RunIKRigOp = Op->GetName();
		}
	}
	const FName Set = Controller->AddNewRetargetOverrideSet(TEXT("Overrides"));
	Controller->AddPropertyOverrideToOp(Set, RunIKRigOp, TEXT("IKRigAsset"));
	const FName Choice = Controller->AddNewVariable(TEXT("Choice"));
	const FName Lookup = Controller->AddNewVariable(TEXT("Lookup"));
	const FName MeshVariable = Controller->AddNewVariable(TEXT("PreviewMeshPath"));
	Controller->SetVariableValueType(MeshVariable, EPropertyBagPropertyType::SoftObject, USkeletalMesh::StaticClass());

	UIKRigDefinition* NewIKRig = nullptr;
	UPoseAsset* NewPoseAsset = nullptr;
	ON_SCOPE_EXIT { ReleaseAsset(NewIKRig); ReleaseAsset(NewPoseAsset); };

	// with a folder hidden, assets in the other folders work as they did
	const FScopedHiddenFolder Hidden;
	if (!TestFolderIsHidden(*this))
	{
		return false;
	}

	const ERetargetSourceOrTarget Target = ERetargetSourceOrTarget::Target;
	FString Raised;
	auto Call = [&Raised](TFunction<void()>&& InCall)
	{
		Raised += CaptureScriptErrors(MoveTemp(InCall));
	};
	bool bResult = false;

	// retargeter controller
	Call([&]() { Controller->SetIKRig(Target, OtherIKRig); });
	TestTrue(TEXT("SetIKRig takes a visible IK Rig"), Controller->GetIKRig(Target) == OtherIKRig);
	Call([&]() { Controller->SetPreviewMesh(Target, OtherMesh); });
	TestTrue(TEXT("SetPreviewMesh takes a visible mesh"), Controller->GetPreviewMesh(Target) == OtherMesh);
	Call([&]() { Controller->AssignIKRigToAllOps(Target, OtherIKRig); });
	TestTrue(TEXT("AssignIKRigToAllOps assigns a visible IK Rig"), Controller->GetAllTargetIKRigs().Contains(OtherIKRig));
	FName Imported = NAME_None;
	Call([&]() { Imported = Controller->ImportRetargetPoseFromAnimSequence(Sequence, 0, Target, TEXT("FromSequence")); });
	TestFalse(TEXT("ImportRetargetPoseFromAnimSequence imports from a visible sequence"), Imported.IsNone());
	Call([&]() { NewPoseAsset = Controller->ExportRetargetPoseToPoseAsset(Imported, Target, FString::Printf(TEXT("%s/PA_Exported_%s"), VisibleFolder, *FGuid::NewGuid().ToString())); });
	TestNotNull(TEXT("ExportRetargetPoseToPoseAsset exports to a visible folder"), NewPoseAsset);
	if (NewPoseAsset)
	{
		Call([&]() { Imported = Controller->ImportRetargetPoseFromPoseAsset(NewPoseAsset, NewPoseAsset->GetPoseNameByIndex(0), Target, TEXT("FromPoseAsset")); });
		TestFalse(TEXT("ImportRetargetPoseFromPoseAsset imports from a visible Pose Asset"), Imported.IsNone());
	}
	Call([&]() { Controller->ValidateRetargeter(); });
	Call([&]() { bResult = Controller->SetVariableValueType(Choice, EPropertyBagPropertyType::Enum, VisibleEnum); });
	TestTrue(TEXT("SetVariableValueType takes a visible enum"), bResult);
	Call([&]() { bResult = Controller->SetVariableContainerType(Lookup, EPropertyBagContainerType::Map, EPropertyBagPropertyType::Enum, VisibleEnum); });
	TestTrue(TEXT("SetVariableContainerType takes a visible enum as the map's key"), bResult);
	Call([&]() { bResult = Controller->SetVariableDefaultValue(MeshVariable, OtherMesh->GetPathName()); });
	TestTrue(TEXT("SetVariableDefaultValue takes a path to a visible mesh"), bResult);
	Call([&]() { bResult = Controller->SetPropertyOverrideValue(Set, RunIKRigOp, TEXT("IKRigAsset"), OtherIKRig->GetPathName()); });
	TestTrue(TEXT("SetPropertyOverrideValue takes a visible IK Rig"), bResult);

	// op controllers
	Call([&]() { RunIKRig->SetIKRig(Fixture.Target.IKRig.Get()); });
	TestTrue(TEXT("Run IK Rig SetIKRig takes a visible IK Rig"), RunIKRig->GetSettings().IKRigAsset == Fixture.Target.IKRig.Get());
	Call([&]() { StretchChain->SetIKRig(Fixture.Target.IKRig.Get()); });
	TestTrue(TEXT("Stretch Chain SetIKRig takes a visible IK Rig"), StretchChain->GetSettings().IKRigAsset == Fixture.Target.IKRig.Get());
	Call([&]()
	{
		FIKRetargetFKChainsOpSettings Settings = FKChains->GetSettings();
		Settings.IKRigAsset = Fixture.Target.IKRig.Get();
		FKChains->SetSettings(Settings);
	});
	TestTrue(TEXT("FK Chains SetSettings takes a visible IK Rig"), FKChains->GetSettings().IKRigAsset == Fixture.Target.IKRig.Get());

	// IK Rig controller
	Call([&]() { bResult = RigController->IsSkeletalMeshCompatible(OtherMesh); });
	TestTrue(TEXT("IsSkeletalMeshCompatible checks a visible mesh"), bResult);
	FIKRigValidationReport Report;
	Call([&]() { Report = RigController->ValidateIKRig(OtherMesh); });
	TestTrue(TEXT("ValidateIKRig checks a visible mesh"), Report.SkeletalMesh == OtherMesh);
	Call([&]() { bResult = RigController->SetSkeletalMesh(OtherMesh); });
	TestTrue(TEXT("SetSkeletalMesh takes a visible mesh"), bResult);

	// new assets
	const FString IKRigName = FString::Printf(TEXT("IK_New_%s"), *FGuid::NewGuid().ToString());
	Call([&]() { NewIKRig = UIKRigDefinitionFactory::CreateNewIKRigAsset(FString(VisibleFolder) + TEXT("/"), IKRigName); });
	TestNotNull(TEXT("CreateNewIKRigAsset creates an IK Rig in a visible folder"), NewIKRig);

	TestRaisedNothing(*this, TEXT("Calls with visible assets raise nothing"), Raised);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
