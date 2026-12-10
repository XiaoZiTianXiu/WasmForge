// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimGenOfflineCharacterFavorite.h"
#include "AnimGenOfflineControlRigAuthoring.h"
#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineMenuActions.h"
#include "Templates/SharedPointer.h"
#include "Containers/Array.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/Package.h"
#include "ControlRig.h"
#include "ControlRigAssetReference.h"
#include "ControlRigEditorAsset.h"
#include "ControlRigRuntimeAsset.h"
#include "Engine/SkeletalMesh.h"
#include "ISequencer.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Rigs/RigHierarchy.h"
#include "SAnimGenOfflineAddCharacterDialog.h"
#include "Tests/AnimGenOfflineTestFixtures.h"
#include "Units/Execution/RigUnit_BeginExecution.h"
#include "Units/Execution/RigUnit_InverseExecution.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKimodoSomaRigCompatibilityTest,
	"Animation.AnimGenOffline.Kimodo.ControlRig.HierarchyCompatibility.SomaRuntimeRig",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKimodoSomaRigCompatibilityTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	const FSoftObjectPath RigPath(TEXT("/Kimodo/Characters/Soma/soma_neutral_CtrlRig.soma_neutral_CtrlRig"));
	TStrongObjectPtr<USkeletalMesh> MeshGuard(LoadObject<USkeletalMesh>(nullptr, TEXT("/Kimodo/Characters/Soma/soma_neutral.soma_neutral")));
	USkeletalMesh* Mesh = MeshGuard.Get();
	const FControlRigAssetStrongReference Reference(RigPath.TryLoad());
	UControlRigRuntimeAsset* RuntimeAsset = Reference.GetControlRigAsset();
	if (!Mesh || !RuntimeAsset)
	{
		AddError(TEXT("The SOMA regression fixture requires its mesh and runtime rig asset"));
		return false;
	}
	const TArray<FName> OriginalEvents = RuntimeAsset->GetSupportedEventNames();
	ON_SCOPE_EXIT
	{
		RuntimeAsset->GetSupportedEventNames() = OriginalEvents;
	};
	RuntimeAsset->GetSupportedEventNames().Reset();
	TStrongObjectPtr<UControlRig> RigGuard(Reference.CreateInstance(GetTransientPackage(), NAME_None, RF_Transient));
	UControlRig* Rig = RigGuard.Get();
	if (!Rig)
	{
		AddError(TEXT("The SOMA rig must create an instance"));
		return false;
	}
	TestTrue(TEXT("SOMA supports Backwards Solve with empty asset event metadata"), Rig->SupportsEvent(FRigUnit_InverseExecution::EventName));
	FText Error;
	if (!TestTrue(TEXT("SOMA passes explicit rig preflight"), FAnimGenOfflineControlRigAuthoring::ValidateRigForMesh(RigPath, *Mesh, Error)))
	{
		AddError(Error.ToString());
		return false;
	}
	TestTrue(TEXT("Successful preflight clears the error"), Error.IsEmpty());
	TestTrue(TEXT("Preflight leaves the asset event metadata unchanged"), RuntimeAsset->GetSupportedEventNames().IsEmpty());
	RuntimeAsset->GetSupportedEventNames().Add(FRigUnit_BeginExecution::EventName);
	TestTrue(TEXT("Partial event metadata also permits the runtime Backwards Solve"),
		FAnimGenOfflineControlRigAuthoring::ValidateRigForMesh(RigPath, *Mesh, Error));
	TStrongObjectPtr<UControlRigRuntimeAsset> ForwardOnlyGuard(NewObject<UControlRigRuntimeAsset>());
	UControlRigRuntimeAsset* ForwardOnlyAsset = ForwardOnlyGuard.Get();
	if (!ForwardOnlyAsset)
	{
		AddError(TEXT("The negative fixture requires a runtime rig asset"));
		return false;
	}
	ForwardOnlyAsset->Initialize(UControlRigEditorAsset::StaticClass());
	ForwardOnlyAsset->SetHierarchy(NewObject<URigHierarchy>(ForwardOnlyAsset));
	URigHierarchy* ForwardOnlyHierarchy = ForwardOnlyAsset->GetHierarchy();
	const URigHierarchy* SourceHierarchy = Reference.GetDefaultHierarchy();
	if (!ForwardOnlyHierarchy || !SourceHierarchy)
	{
		AddError(TEXT("The negative fixture requires source and target hierarchies"));
		return false;
	}
	ForwardOnlyHierarchy->CopyHierarchy(SourceHierarchy);
	UControlRigEditorAsset* ForwardOnlyEditorAsset = Cast<UControlRigEditorAsset>(ForwardOnlyAsset->GetEditorAsset());
	if (!ForwardOnlyEditorAsset)
	{
		AddError(TEXT("The negative fixture requires an editor rig asset"));
		return false;
	}
	ForwardOnlyEditorAsset->RecompileVM();
	TestFalse(TEXT("A runtime rig that truly lacks Backwards Solve is rejected"),
		FAnimGenOfflineControlRigAuthoring::ValidateRigForMesh(FSoftObjectPath(ForwardOnlyAsset), *Mesh, Error));
	TestFalse(TEXT("Missing Backwards Solve retains a diagnostic"), Error.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKimodoSomaAddCharacterTest,
	"Animation.AnimGenOffline.Kimodo.ControlRig.HierarchyCompatibility.SomaAddCharacter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKimodoSomaAddCharacterTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace Tests;
	const FSoftObjectPath RigPath(TEXT("/Kimodo/Characters/Soma/soma_neutral_CtrlRig.soma_neutral_CtrlRig"));
	const FControlRigAssetStrongReference Reference(RigPath.TryLoad());
	UControlRigRuntimeAsset* RuntimeAsset = Reference.GetControlRigAsset();
	if (!RuntimeAsset)
	{
		AddError(TEXT("The SOMA integration fixture requires its runtime rig asset"));
		return false;
	}
	const TArray<FName> OriginalEvents = RuntimeAsset->GetSupportedEventNames();
	ON_SCOPE_EXIT
	{
		RuntimeAsset->GetSupportedEventNames() = OriginalEvents;
	};
	RuntimeAsset->GetSupportedEventNames().Reset();
	FAnimGenOfflineTestLevelSequence Sequence(TEXT("LS_SomaRigCharacter"));
	if (!Sequence.IsOpen())
	{
		AddError(TEXT("Add Character requires a live sequence"));
		return false;
	}
	FAnimGenOfflineAddCharacterOptions Options;
	Options.SkeletalMeshPath = FSoftObjectPath(TEXT("/Kimodo/Characters/Soma/soma_neutral.soma_neutral"));
	Options.RigSelection = EAnimGenOfflineRigSelection::Explicit;
	Options.ControlRigAssetPath = RigPath;
	Options.bCreateSpline = false;
	Options.bAddTransformTrack = false;
	Options.bSetupLayeredControlRig = true;
	FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput Creation;
	if (!TestTrue(TEXT("Add Character accepts SOMA with empty event metadata"), FAnimGenOfflineMenuActions::AddCharacter(Options, Creation)))
	{
		return false;
	}
	const TSharedPtr<ISequencer> Sequencer = Sequence.GetSequencer();
	if (!Sequencer)
	{
		AddError(TEXT("The SOMA character requires a live Sequencer"));
		return false;
	}
	FString Error;
	TestTrue(TEXT("The requested SOMA rig is bound to the character"),
		FAnimGenOfflineCharacterChecks::CheckControlRig(*Sequencer, Creation.MainActorBinding, true, RigPath, Error));
	if (!Error.IsEmpty())
	{
		AddError(Error);
	}
	return true;
}

#endif
