// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ControlRigSequencerEditorLibrary.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/AnimData/IAnimationDataModel.h"
#include "Animation/AnimSequence.h"
#include "Animation/PoseAsset.h"
#include "Animation/Skeleton.h"
#include "AnimSequenceLevelSequenceLink.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Baker/SequencerBaker.h"
#include "Baker/SequencerBakerSubsystem.h"
#include "ClassViewerFilter.h"
#include "ClassViewerModule.h"
#include "Components/SkeletalMeshComponent.h"
#include "ControlRigOverride.h"
#include "Editor/Transactor.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Exporters/AnimSeqExportOption.h"
#include "HAL/IConsoleManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Rigs/RigHierarchy.h"
#include "ScopedTransaction.h"
#include "Rigs/FKControlRig.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/UObjectHash.h"
#include "Tests/ControlRigEditorSequencerTestUtilities.h"
#include "Tests/ScopedTestTransactionBuffer.h"
#include "ISequencer.h"
#include "LevelSequenceEditorBlueprintLibrary.h"

namespace UE::ControlRigEditor::Tests::OverridesAndLinks
{
	const FControlRigOverrideInfo* FindOverride(const TArray<FControlRigOverrideInfo>& InOverrides, FName InControl, const TCHAR* InPath)
	{
		return InOverrides.FindByPredicate([InControl, InPath](const FControlRigOverrideInfo& Info) { return Info.ControlName == InControl && Info.PropertyPath == InPath; });
	}

	/** Every bone track's transform at every key of an anim sequence, to tell whether a re-export changed it. */
	TArray<FTransform> SampleBoneTracks(const UAnimSequence* InAnimation)
	{
		TArray<FTransform> Samples;
		const IAnimationDataModel* Model = InAnimation ? InAnimation->GetDataModel() : nullptr;
		if (!Model)
		{
			return Samples;
		}
		TArray<FName> TrackNames;
		Model->GetBoneTrackNames(TrackNames);
		for (const FName& TrackName : TrackNames)
		{
			for (int32 Frame = 0; Frame < Model->GetNumberOfKeys(); ++Frame)
			{
				Samples.Add(Model->EvaluateBoneTrackTransform(TrackName, FFrameTime(Frame), EAnimInterpolationType::Linear));
			}
		}
		return Samples;
	}

	/** True when the samples differ in count or in any transform. */
	bool AreSamplesDifferent(const TArray<FTransform>& InA, const TArray<FTransform>& InB)
	{
		if (InA.Num() != InB.Num())
		{
			return true;
		}
		for (int32 Index = 0; Index < InA.Num(); ++Index)
		{
			if (!InA[Index].Equals(InB[Index], 1.e-3))
			{
				return true;
			}
		}
		return false;
	}

	UAnimSequence* NewAnimSequence(const FString& InFolder, const TCHAR* InName)
	{
		UPackage* Package = CreatePackage(*(InFolder / InName));
		return NewObject<UAnimSequence>(Package, InName, RF_Public | RF_Standalone | RF_Transactional);
	}

	void ReleaseAnimSequence(UAnimSequence* InAnimation)
	{
		if (InAnimation)
		{
			InAnimation->ClearFlags(RF_Public | RF_Standalone);
			InAnimation->GetPackage()->SetDirtyFlag(false);
		}
	}

	/** Global class viewer filter that denies Pose Assets with bDenyPoseAssets and defers every other class to the filter it replaced. */
	class FPoseAssetClassFilter : public IClassViewerFilter
	{
	public:
		FPoseAssetClassFilter(const TSharedPtr<IClassViewerFilter>& InPrevious, bool bInDenyPoseAssets)
			: Previous(InPrevious)
			, bDenyPoseAssets(bInDenyPoseAssets)
		{
		}

		virtual bool IsClassAllowed(const FClassViewerInitializationOptions& InInitOptions, const UClass* InClass, TSharedRef<FClassViewerFilterFuncs> InFilterFuncs) override
		{
			if (bDenyPoseAssets && InClass == UPoseAsset::StaticClass())
			{
				return false;
			}
			return !Previous.IsValid() || Previous->IsClassAllowed(InInitOptions, InClass, InFilterFuncs);
		}

		virtual bool IsUnloadedClassAllowed(const FClassViewerInitializationOptions& InInitOptions, const TSharedRef<const IUnloadedBlueprintData> InUnloadedClassData,
			TSharedRef<FClassViewerFilterFuncs> InFilterFuncs) override
		{
			return !Previous.IsValid() || Previous->IsUnloadedClassAllowed(InInitOptions, InUnloadedClassData, InFilterFuncs);
		}

	private:
		TSharedPtr<IClassViewerFilter> Previous;
		bool bDenyPoseAssets = false;
	};

	/** A level sequence that is not open in Sequencer. */
	ULevelSequence* NewLevelSequence(const FString& InFolder, const TCHAR* InName)
	{
		UPackage* Package = CreatePackage(*(InFolder / InName));
		ULevelSequence* Sequence = NewObject<ULevelSequence>(Package, InName, RF_Public | RF_Standalone | RF_Transactional);
		Sequence->Initialize();
		return Sequence;
	}

	void ReleaseObject(UObject* InObject)
	{
		if (InObject)
		{
			InObject->ClearFlags(RF_Public | RF_Standalone);
			InObject->GetPackage()->SetDirtyFlag(false);
		}
	}

	/**
	 * A copy of the SkeletalCube in a package under InFolder, released with ReleaseObject. The calls that take no path create their anim
	 * sequence next to the binding's skeletal mesh, so binding this copy puts that anim sequence under /Game/Automation, where it may
	 * reference the fixture's level sequence in projects that restrict asset references. Null when the SkeletalCube is missing.
	 */
	USkeletalMesh* NewAutomationSkeletalCube(const FString& InFolder)
	{
		const USkeletalMesh* Source = LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube"));
		return Source ? DuplicateObject<USkeletalMesh>(Source, CreatePackage(*(InFolder / TEXT("SkeletalCube"))), TEXT("SkeletalCube")) : nullptr;
	}

	/**
	 * False when the anim sequence has no data model, or when its data model is the AnimationData plugin's sequencer model and the FK Control
	 * Rig that model evaluates its bone tracks with has an empty hierarchy, which evaluating the model indexes out of bounds. Other data models
	 * have no such rig.
	 */
	bool HasEvaluableDataModelRig(const UAnimSequence* InAnimation)
	{
		const UObject* ModelObject = InAnimation ? InAnimation->GetDataModelInterface().GetObject() : nullptr;
		if (!ModelObject)
		{
			return false;
		}
		if (ModelObject->GetClass()->GetFName() != FName("AnimationSequencerDataModel"))
		{
			return true;
		}
		const UFKControlRig* ModelRig = nullptr;
		ForEachObjectWithOuter(ModelObject, [&ModelRig](UObject* InObject)
		{
			if (const UFKControlRig* Rig = Cast<UFKControlRig>(InObject))
			{
				ModelRig = Rig;
			}
		});
		const URigHierarchy* ModelHierarchy = ModelRig ? ModelRig->GetHierarchy() : nullptr;
		return ModelHierarchy && ModelHierarchy->Num() > 0;
	}

	/** Discards an anim sequence the library created as an asset, already unlinked, as the library's own discard does. */
	void DiscardCreatedAnimSequence(UAnimSequence* InAnimation)
	{
		FAssetRegistryModule::AssetDeleted(InAnimation);
		ReleaseAnimSequence(InAnimation);
		InAnimation->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional | REN_DoNotDirty);
	}

	/** True when the open Sequencer's baker has an auto-bake recorder for the binding and Anim Sequence. */
	bool HasAutoBakeRecorder(const FMovieSceneBindingProxy& InBinding, UAnimSequence* InAnimation)
	{
		USequencerBakeSubsystem* BakeSubsystem = GEditor ? GEditor->GetEditorSubsystem<USequencerBakeSubsystem>() : nullptr;
		const TSharedPtr<UE::Sequencer::FSequencerBaker> Baker = BakeSubsystem ? BakeSubsystem->GetSequencerBaker(ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer()) : nullptr;
		return Baker && Baker->FindRecorder(InBinding.BindingID, TWeakObjectPtr<UAnimSequence>(InAnimation)) != nullptr;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerAnimOverridesTest,
	"AI.ControlRigEditorSequencer.AnimOverrides",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerAnimOverridesTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	using namespace UE::ControlRigEditor::Tests::OverridesAndLinks;
	// The Mannequin rig's construction rebuilds its control settings, so removing an override restores them.
	const TPair<USkeletalMesh*, UObject*> MeshAndRig = LoadMannequinMeshAndRig();
	if (!MeshAndRig.Key)
	{
		AddWarning(TEXT("No Mannequin mesh and Control Rig pair loads; skipping"));
		return true;
	}
	FControlRigSequenceFixture Fixture(MeshAndRig.Key, FControlRigAssetStrongReference(MeshAndRig.Value));
	if (!TestTrue(TEXT("Fixture is open with the Mannequin Control Rig track"), Fixture.IsValid()))
	{
		return false;
	}
	UControlRig* ControlRig = Fixture.ControlRig;
	const FName Control = Fixture.ControlName;
	const FRigElementKey ControlKey(Control, ERigElementType::Control);
	const auto GetDisplayName = [ControlRig, &ControlKey]()
	{
		const URigHierarchy* Hierarchy = ControlRig->GetHierarchy();
		const FRigControlElement* Element = Hierarchy->Find<FRigControlElement>(ControlKey);
		return Element ? Hierarchy->MakeControlSettings(Element).DisplayName : FName();
	};

	{
		const FScopedOverridesEnabled OverridesEnabled(true);
		ON_SCOPE_EXIT
		{
			ControlRig->UnlinkAllOverrideAssets();
			ControlRig->ExecuteConstructionEvents();
		};
		const FName OriginalName = GetDisplayName();
		TArray<FString> Errors = CaptureScriptErrors([this, ControlRig, Control, &GetDisplayName, OriginalName]()
		{
			// Editing a value overrides the setting.
			UControlRigSequencerEditorLibrary::SetControlRigOverride(ControlRig, Control, TEXT("DisplayName"), TEXT("OverrideName"));
			TestEqual(TEXT("The display name override applies"), GetDisplayName(), FName(TEXT("OverrideName")));
			UControlRigSequencerEditorLibrary::SetControlRigOverride(ControlRig, Control, TEXT("DisplayName"), TEXT("EditedName"));
			TestEqual(TEXT("Setting the override again edits it"), GetDisplayName(), FName(TEXT("EditedName")));
			TestEqual(TEXT("Editing keeps one display name override"), UControlRigSequencerEditorLibrary::GetControlRigOverrides(ControlRig).FilterByPredicate([Control](const FControlRigOverrideInfo& Info) { return Info.ControlName == Control; }).Num(), 1);
			TArray<FControlRigOverrideInfo> Overrides = UControlRigSequencerEditorLibrary::GetControlRigOverrides(ControlRig);
			const FControlRigOverrideInfo* NameOverride = FindOverride(Overrides, Control, TEXT("TopologyControlSettings->DisplayName"));
			TestTrue(TEXT("The display name override is listed under its control path"), NameOverride && NameOverride->Value == TEXT("EditedName"));

			// Removing restores the rig's value.
			TestTrue(TEXT("Removing the display name override succeeds"), UControlRigSequencerEditorLibrary::RemoveControlRigOverride(ControlRig, Control, TEXT("DisplayName")));
			TestEqual(TEXT("Removing the override restores the display name"), GetDisplayName(), OriginalName);
			TestFalse(TEXT("Removing it again removes nothing"), UControlRigSequencerEditorLibrary::RemoveControlRigOverride(ControlRig, Control, TEXT("DisplayName")));
			TestEqual(TEXT("No overrides are left"), UControlRigSequencerEditorLibrary::GetControlRigOverrides(ControlRig).Num(), 0);
		});
		if (!TestEqual(TEXT("Override operations raise nothing"), Errors.Num(), 0))
		{
			AddInfo(FString::Join(Errors, TEXT(" | ")));
		}

		Errors = CaptureScriptErrors([ControlRig, Control]() { UControlRigSequencerEditorLibrary::SetControlRigOverride(ControlRig, Control, TEXT("NotASetting"), TEXT("1")); });
		TestTrue(TEXT("A path that is not a setting raises"), IsSingleError(Errors, TEXT("is not a setting of control")));

		Errors = CaptureScriptErrors([this, ControlRig, Control, &ControlKey]()
		{
			// Shape settings override through their Anim Details names.
			UControlRigSequencerEditorLibrary::SetControlRigOverride(ControlRig, Control, TEXT("Shape->Color"), TEXT("(R=1.0,G=0.0,B=0.0,A=1.0)"));
			const URigHierarchy* Hierarchy = ControlRig->GetHierarchy();
			const FRigControlElement* Element = Hierarchy->Find<FRigControlElement>(ControlKey);
			TestTrue(TEXT("The shape color override applies"), Element && Hierarchy->GetControlSettingsShapeData(Element).ShapeColor.Equals(FLinearColor::Red));
			const TArray<FControlRigOverrideInfo> ColorOverrides = UControlRigSequencerEditorLibrary::GetControlRigOverrides(ControlRig);
			TestNotNull(TEXT("The shape color override is listed under its shape path"), FindOverride(ColorOverrides, Control, TEXT("ShapeColor")));
			TestTrue(TEXT("Removing the shape color override succeeds"), UControlRigSequencerEditorLibrary::RemoveControlRigOverride(ControlRig, Control, TEXT("Shape->Color")));

			// An empty value overrides with the current value.
			UControlRigSequencerEditorLibrary::SetControlRigOverride(ControlRig, Control, TEXT("Shape->Transform"), FString());
			const TArray<FControlRigOverrideInfo> TransformOverrides = UControlRigSequencerEditorLibrary::GetControlRigOverrides(ControlRig);
			TestNotNull(TEXT("An empty value adds the override"), FindOverride(TransformOverrides, Control, TEXT("ShapeTransform")));
		});
		if (!TestEqual(TEXT("Shape overrides raise nothing"), Errors.Num(), 0))
		{
			AddInfo(FString::Join(Errors, TEXT(" | ")));
		}

		Errors = CaptureScriptErrors([ControlRig, Control]() { UControlRigSequencerEditorLibrary::SetControlRigOverride(ControlRig, Control, TEXT("Shape->Transform->Translation"), TEXT("(X=1.0,Y=2.0,Z=3.0)")); });
		TestTrue(TEXT("Overriding below an overridden parent raises"), IsSingleError(Errors, TEXT("A parent of 'Shape->Transform->Translation' is already overridden on control")));

		AddExpectedMessagePlain(TEXT("Unable to import default value"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
		Errors = CaptureScriptErrors([ControlRig, Control]() { UControlRigSequencerEditorLibrary::SetControlRigOverride(ControlRig, Control, TEXT("Shape->Color"), TEXT("NotAColor")); });
		TestTrue(TEXT("A value that does not import raises"), IsSingleError(Errors, TEXT("'NotAColor' cannot be read as the value of 'Shape->Color'")));
	}
	{
		const FScopedOverridesEnabled OverridesDisabled(false);
		const TArray<FString> Errors = CaptureScriptErrors([ControlRig, Control]() { UControlRigSequencerEditorLibrary::SetControlRigOverride(ControlRig, Control, TEXT("DisplayName"), TEXT("X")); });
		TestTrue(TEXT("Overriding while overrides are disabled raises"), IsSingleError(Errors, TEXT("Anim overrides are disabled")));
	}

	TArray<FString> Errors = CaptureScriptErrors([]() { UControlRigSequencerEditorLibrary::GetControlRigOverrides(nullptr); });
	TestTrue(TEXT("Listing the overrides of a null Control Rig raises"), IsSingleError(Errors, TEXT("GetControlRigOverrides: The Control Rig is null")));
	Errors = CaptureScriptErrors([Control]() { UControlRigSequencerEditorLibrary::RemoveControlRigOverride(nullptr, Control, TEXT("DisplayName")); });
	TestTrue(TEXT("Removing an override from a null Control Rig raises"), IsSingleError(Errors, TEXT("RemoveControlRigOverride: The Control Rig is null")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerLinkedAnimSequencesTest,
	"AI.ControlRigEditorSequencer.LinkedAnimSequences",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerLinkedAnimSequencesTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	using namespace UE::ControlRigEditor::Tests::OverridesAndLinks;
	FControlRigSequenceFixture Fixture;
	if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()))
	{
		return false;
	}
	const FString Folder = FString::Printf(TEXT("/Game/Automation/ControlRigEditorSequencer/%s"), *FGuid::NewGuid().ToString());
	UAnimSequence* First = NewAnimSequence(Folder, TEXT("LinkedFirst"));
	UAnimSequence* Second = NewAnimSequence(Folder, TEXT("LinkedSecond"));
	ON_SCOPE_EXIT
	{
		ReleaseAnimSequence(First);
		ReleaseAnimSequence(Second);
	};
	const FMovieSceneBindingProxy& Binding = Fixture.Binding;

	TArray<FString> Errors = CaptureScriptErrors([this, &Fixture, First, Second, &Binding]()
	{
		// Exporting with a link creates it on both assets.
		TestTrue(TEXT("Exporting with a link succeeds"), UControlRigSequencerEditorLibrary::ExportAnimSequenceFromSequencer(First, nullptr, Binding, true));
		TArray<FLevelSequenceAnimSequenceLinkItem> Links = UControlRigSequencerEditorLibrary::GetLinkedAnimSequences(Binding);
		TestTrue(TEXT("The level sequence lists the link"), Links.Num() == 1 && Links[0].PathToAnimSequence == FSoftObjectPath(First) && Links[0].SkelTrackGuid == Binding.BindingID);
		const UAnimSequenceLevelSequenceLink* BackLink = First->GetAssetUserData<UAnimSequenceLevelSequenceLink>();
		TestTrue(TEXT("The Anim Sequence links back to the binding"), BackLink && BackLink->SkelTrackGuid == Binding.BindingID);

		// Link settings round trip; the binding and path are kept.
		FLevelSequenceAnimSequenceLinkItem Settings = Links.IsEmpty() ? FLevelSequenceAnimSequenceLinkItem() : Links[0];
		Settings.bExportMorphTargets = !Settings.bExportMorphTargets;
		Settings.WarmUpFrames = FFrameNumber(5);
		Settings.bRecordInWorldSpace = !Settings.bRecordInWorldSpace;
		Settings.SkelTrackGuid = FGuid::NewGuid();
		UControlRigSequencerEditorLibrary::SetLinkedAnimSequenceSettings(Binding, First, Settings);
		Links = UControlRigSequencerEditorLibrary::GetLinkedAnimSequences(Binding);
		TestTrue(TEXT("The link settings read back"), Links.Num() == 1 && Links[0].bExportMorphTargets == Settings.bExportMorphTargets
			&& Links[0].WarmUpFrames == FFrameNumber(5) && Links[0].bRecordInWorldSpace == Settings.bRecordInWorldSpace);
		TestTrue(TEXT("The link keeps its binding"), Links.Num() == 1 && Links[0].SkelTrackGuid == Binding.BindingID);
		Settings = Links.IsEmpty() ? Settings : Links[0];
		Settings.bAutoBake = true;
		UControlRigSequencerEditorLibrary::SetLinkedAnimSequenceSettings(Binding, First, Settings);
		const TArray<FLevelSequenceAnimSequenceLinkItem> AutoBakeOn = UControlRigSequencerEditorLibrary::GetLinkedAnimSequences(Binding);
		TestTrue(TEXT("Turning auto bake on reads back"), AutoBakeOn.Num() == 1 && AutoBakeOn[0].bAutoBake);
		TestNotNull(TEXT("Turning auto bake on adds the linked track"), UControlRigSequencerEditorLibrary::GetLinkedAnimTrack(Binding));
		TestTrue(TEXT("Turning auto bake on adds the auto-bake recorder"), HasAutoBakeRecorder(Binding, First));
		Settings.bAutoBake = false;
		UControlRigSequencerEditorLibrary::SetLinkedAnimSequenceSettings(Binding, First, Settings);
		const TArray<FLevelSequenceAnimSequenceLinkItem> AutoBakeOff = UControlRigSequencerEditorLibrary::GetLinkedAnimSequences(Binding);
		TestTrue(TEXT("Turning auto bake off reads back and keeps the link"), AutoBakeOff.Num() == 1 && !AutoBakeOff[0].bAutoBake);
		TestNull(TEXT("Turning auto bake off removes the linked track"), UControlRigSequencerEditorLibrary::GetLinkedAnimTrack(Binding));
		TestFalse(TEXT("Turning auto bake off removes the auto-bake recorder"), HasAutoBakeRecorder(Binding, First));
		TestNotNull(TEXT("Turning auto bake off keeps the back link"), First->GetAssetUserData<UAnimSequenceLevelSequenceLink>());

		// Re-baking exports the changed animation into the linked sequence.
		const TArray<FTransform> Before = SampleBoneTracks(First);
		UControlRigSequencerEditorLibrary::SetLocalControlRigEulerTransform(Fixture.Sequence.Get(), Fixture.ControlRig, Fixture.ControlName, FFrameNumber(0),
			FEulerTransform(FVector(10.0, 0.0, 0.0), FRotator(0.0, 30.0, 0.0), FVector::OneVector));
		UControlRigSequencerEditorLibrary::SetLocalControlRigEulerTransform(Fixture.Sequence.Get(), Fixture.ControlRig, Fixture.ControlName, FFrameNumber(20),
			FEulerTransform(FVector(50.0, 20.0, 0.0), FRotator(0.0, -40.0, 15.0), FVector::OneVector));
		TestEqual(TEXT("Re-baking exports the linked sequence"), UControlRigSequencerEditorLibrary::RebakeLinkedAnimSequences(Binding), 1);
		TestTrue(TEXT("Re-baking changes the linked sequence's animation"), AreSamplesDifferent(SampleBoneTracks(First), Before));

		// A link is per binding and time range, so linking a second sequence over the same range replaces the first.
		TestTrue(TEXT("Exporting a second link succeeds"), UControlRigSequencerEditorLibrary::ExportAnimSequenceFromSequencer(Second, nullptr, Binding, true));
		Links = UControlRigSequencerEditorLibrary::GetLinkedAnimSequences(Binding);
		TestTrue(TEXT("The second sequence replaces the link"), Links.Num() == 1 && Links[0].PathToAnimSequence == FSoftObjectPath(Second));
		TestNull(TEXT("The replaced sequence no longer links back"), First->GetAssetUserData<UAnimSequenceLevelSequenceLink>());
		TestNotNull(TEXT("The new sequence links back"), Second->GetAssetUserData<UAnimSequenceLevelSequenceLink>());
		TestFalse(TEXT("Unlinking the replaced sequence unlinks nothing"), UControlRigSequencerEditorLibrary::UnlinkAnimSequence(Binding, First));

		// Unlinking removes the link from both assets.
		TestTrue(TEXT("Unlinking the second sequence succeeds"), UControlRigSequencerEditorLibrary::UnlinkAnimSequence(Binding, Second));
		TestEqual(TEXT("No links are left after unlinking"), UControlRigSequencerEditorLibrary::GetLinkedAnimSequences(Binding).Num(), 0);
		TestNull(TEXT("The unlinked sequence no longer links back"), Second->GetAssetUserData<UAnimSequenceLevelSequenceLink>());
		TestFalse(TEXT("Unlinking it again unlinks nothing"), UControlRigSequencerEditorLibrary::UnlinkAnimSequence(Binding, Second));

		// Deleting the binding's links removes them from both assets.
		TestTrue(TEXT("Exporting the first link again succeeds"), UControlRigSequencerEditorLibrary::ExportAnimSequenceFromSequencer(First, nullptr, Binding, true));
		TestTrue(TEXT("Deleting the binding's links succeeds"), UControlRigSequencerEditorLibrary::DeleteLinkedAnimSequence(Binding));
		TestEqual(TEXT("No links are left"), UControlRigSequencerEditorLibrary::GetLinkedAnimSequences(Binding).Num(), 0);
		TestNull(TEXT("The deleted sequence no longer links back"), First->GetAssetUserData<UAnimSequenceLevelSequenceLink>());
	});
	if (!TestEqual(TEXT("Link operations raise nothing"), Errors.Num(), 0))
	{
		AddInfo(FString::Join(Errors, TEXT(" | ")));
	}

	Errors = CaptureScriptErrors([First, &Binding]() { UControlRigSequencerEditorLibrary::SetLinkedAnimSequenceSettings(Binding, First, FLevelSequenceAnimSequenceLinkItem()); });
	TestTrue(TEXT("Setting the settings of an unlinked sequence raises"), IsSingleError(Errors, TEXT("is not linked to the binding")));
	Errors = CaptureScriptErrors([&Binding]() { UControlRigSequencerEditorLibrary::DeleteLinkedAnimSequence(Binding); });
	TestTrue(TEXT("Deleting links when there are none raises"), IsSingleError(Errors, TEXT("has no linked animation sequence")));

	// A binding without a level sequence raises in every link function.
	const FMovieSceneBindingProxy NoSequence;
	struct FNoSequenceCall
	{
		const TCHAR* FunctionName;
		TFunction<void()> Call;
	};
	const FNoSequenceCall NoSequenceCalls[] = {
		{ TEXT("GetLinkedAnimSequences"), [&NoSequence]() { UControlRigSequencerEditorLibrary::GetLinkedAnimSequences(NoSequence); } },
		{ TEXT("SetLinkedAnimSequenceSettings"), [&NoSequence, First]() { UControlRigSequencerEditorLibrary::SetLinkedAnimSequenceSettings(NoSequence, First, FLevelSequenceAnimSequenceLinkItem()); } },
		{ TEXT("UnlinkAnimSequence"), [&NoSequence, First]() { UControlRigSequencerEditorLibrary::UnlinkAnimSequence(NoSequence, First); } },
		{ TEXT("RebakeLinkedAnimSequences"), [&NoSequence]() { UControlRigSequencerEditorLibrary::RebakeLinkedAnimSequences(NoSequence); } },
		{ TEXT("DeleteLinkedAnimSequence"), [&NoSequence]() { UControlRigSequencerEditorLibrary::DeleteLinkedAnimSequence(NoSequence); } },
	};
	for (const FNoSequenceCall& Call : NoSequenceCalls)
	{
		Errors = CaptureScriptErrors(Call.Call);
		TestTrue(FString::Printf(TEXT("%s with a binding that has no level sequence raises"), Call.FunctionName),
			IsSingleError(Errors, *FString::Printf(TEXT("%s: The binding has no level sequence"), Call.FunctionName)));
	}

	Errors = CaptureScriptErrors([&Binding]() { UControlRigSequencerEditorLibrary::SetLinkedAnimSequenceSettings(Binding, nullptr, FLevelSequenceAnimSequenceLinkItem()); });
	TestTrue(TEXT("Setting the settings of a null Anim Sequence raises"), IsSingleError(Errors, TEXT("SetLinkedAnimSequenceSettings: The Anim Sequence is null")));
	Errors = CaptureScriptErrors([&Binding]() { UControlRigSequencerEditorLibrary::UnlinkAnimSequence(Binding, nullptr); });
	TestTrue(TEXT("Unlinking a null Anim Sequence raises"), IsSingleError(Errors, TEXT("UnlinkAnimSequence: The Anim Sequence is null")));

	ULevelSequence* OtherSequence = NewLevelSequence(Folder, TEXT("OtherSequence"));
	ON_SCOPE_EXIT
	{
		ReleaseObject(OtherSequence);
	};
	Errors = CaptureScriptErrors([&Binding, OtherSequence]() { UControlRigSequencerEditorLibrary::RebakeLinkedAnimSequences(FMovieSceneBindingProxy(Binding.BindingID, OtherSequence)); });
	TestTrue(TEXT("Re-baking a sequence that is not focused raises"), IsSingleError(Errors, TEXT("is not the sequence focused in Sequencer")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerAutoBakeWithAnimSequencesTest,
	"AI.ControlRigEditorSequencer.AutoBakeWithAnimSequences",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerAutoBakeWithAnimSequencesTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	using namespace UE::ControlRigEditor::Tests::OverridesAndLinks;
	FControlRigSequenceFixture Fixture;
	if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()))
	{
		return false;
	}
	FBoundSkeletalCube Second(Fixture, FTransform(FVector(100.0, 0.0, 0.0)));
	FBoundSkeletalCube Third(Fixture, FTransform(FVector(-100.0, 0.0, 0.0)));
	if (!TestTrue(TEXT("Two more skeletal mesh actors are bound"), Second.IsValid() && Third.IsValid()))
	{
		return false;
	}
	USkeleton* Skeleton = Fixture.Actor->GetSkeletalMeshComponent()->GetSkeletalMeshAsset()->GetSkeleton();
	const FString Folder = FString::Printf(TEXT("/Game/Automation/ControlRigEditorSequencer/%s"), *FGuid::NewGuid().ToString());
	UAnimSequence* FirstAnim = NewAnimSequence(Folder, TEXT("AutoBakeFirst"));
	UAnimSequence* SecondAnim = NewAnimSequence(Folder, TEXT("AutoBakeSecond"));
	UAnimSequence* NoSkeletonAnim = NewAnimSequence(Folder, TEXT("AutoBakeNoSkeleton"));
	UAnimSequence* ThirdAnim = NewAnimSequence(Folder, TEXT("AutoBakeThird"));
	UAnimSequence* OtherSkeletonAnim = NewAnimSequence(Folder, TEXT("AutoBakeOtherSkeleton"));
	USkeleton* OtherSkeleton = NewObject<USkeleton>(CreatePackage(*(Folder / TEXT("OtherSkeleton"))), TEXT("OtherSkeleton"), RF_Public | RF_Standalone | RF_Transactional);
	ULevelSequence* OtherSequence = NewLevelSequence(Folder, TEXT("OtherSequence"));
	AStaticMeshActor* StaticActor = Fixture.World->SpawnActor<AStaticMeshActor>();
	ON_SCOPE_EXIT
	{
		ReleaseAnimSequence(FirstAnim);
		ReleaseAnimSequence(SecondAnim);
		ReleaseAnimSequence(NoSkeletonAnim);
		ReleaseAnimSequence(ThirdAnim);
		ReleaseAnimSequence(OtherSkeletonAnim);
		ReleaseObject(OtherSkeleton);
		ReleaseObject(OtherSequence);
		if (StaticActor)
		{
			Fixture.World->DestroyActor(StaticActor);
		}
	};
	FirstAnim->SetSkeleton(Skeleton);
	SecondAnim->SetSkeleton(Skeleton);
	ThirdAnim->SetSkeleton(Skeleton);
	OtherSkeletonAnim->SetSkeleton(OtherSkeleton);
	// Turns off the Persona "Allow Incompatible Skeleton Selection" preference for this test.
	TGuardValue<FAreAllSkeletonsCompatible> AllSkeletonsCompatibleGuard(USkeleton::AreAllSkeletonsCompatibleDelegate, FAreAllSkeletonsCompatible());
	const FMovieSceneBindingProxy& FirstBinding = Fixture.Binding;
	const FMovieSceneBindingProxy& SecondBinding = Second.Binding;
	const auto HasNoLinks = [&FirstBinding, &SecondBinding]()
	{
		return UControlRigSequencerEditorLibrary::GetLinkedAnimSequences(FirstBinding).IsEmpty() && UControlRigSequencerEditorLibrary::GetLinkedAnimSequences(SecondBinding).IsEmpty();
	};

	// Invalid input raises and links nothing.
	TArray<FString> Errors = CaptureScriptErrors([&FirstBinding]() { UControlRigSequencerEditorLibrary::AddAutoBakeWithAnimSequences({ FirstBinding }, {}); });
	TestTrue(TEXT("Mismatched counts raise"), IsSingleError(Errors, TEXT("which must match")));
	Errors = CaptureScriptErrors([&FirstBinding]() { UControlRigSequencerEditorLibrary::AddAutoBakeWithAnimSequences({ FirstBinding }, { nullptr }); });
	TestTrue(TEXT("A null anim sequence raises"), IsSingleError(Errors, TEXT("The anim sequence at index 0 is null")));
	Errors = CaptureScriptErrors([&FirstBinding, NoSkeletonAnim]() { UControlRigSequencerEditorLibrary::AddAutoBakeWithAnimSequences({ FirstBinding }, { NoSkeletonAnim }); });
	TestTrue(TEXT("An anim sequence without a skeleton raises"), IsSingleError(Errors, TEXT("has no skeleton")));
	Errors = CaptureScriptErrors([&FirstBinding, FirstAnim, SecondAnim]() { UControlRigSequencerEditorLibrary::AddAutoBakeWithAnimSequences({ FirstBinding, FirstBinding }, { FirstAnim, SecondAnim }); });
	TestTrue(TEXT("A repeated binding raises"), IsSingleError(Errors, TEXT("The binding at index 1 is repeated")));
	Errors = CaptureScriptErrors([&FirstBinding, &SecondBinding, FirstAnim]() { UControlRigSequencerEditorLibrary::AddAutoBakeWithAnimSequences({ FirstBinding, SecondBinding }, { FirstAnim, FirstAnim }); });
	TestTrue(TEXT("An anim sequence used twice raises"), IsSingleError(Errors, TEXT("is also used by an earlier binding")));
	Errors = CaptureScriptErrors([&FirstBinding, OtherSequence, FirstAnim]() { UControlRigSequencerEditorLibrary::AddAutoBakeWithAnimSequences({ FMovieSceneBindingProxy(FirstBinding.BindingID, OtherSequence) }, { FirstAnim }); });
	TestTrue(TEXT("A binding of another sequence raises"), IsSingleError(Errors, TEXT("The binding at index 0 does not belong to the sequence focused in Sequencer")));
	Errors = CaptureScriptErrors([&FirstBinding, OtherSkeletonAnim]() { UControlRigSequencerEditorLibrary::AddAutoBakeWithAnimSequences({ FirstBinding }, { OtherSkeletonAnim }); });
	TestTrue(TEXT("An anim sequence of another skeleton raises"), IsSingleError(Errors, TEXT("at index 0 is not compatible with the skeleton of its binding")));
	if (StaticActor)
	{
		StaticActor->GetRootComponent()->SetMobility(EComponentMobility::Movable);
		TArray<TWeakObjectPtr<AActor>> StaticActors;
		StaticActors.Add(StaticActor);
		const TArray<FGuid> StaticGuids = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer()->AddActors(StaticActors, false);
		if (TestEqual(TEXT("A static mesh actor is bound"), StaticGuids.Num(), 1))
		{
			const FMovieSceneBindingProxy StaticBinding(StaticGuids[0], Fixture.Sequence.Get());
			Errors = CaptureScriptErrors([&StaticBinding, FirstAnim]() { UControlRigSequencerEditorLibrary::AddAutoBakeWithAnimSequences({ StaticBinding }, { FirstAnim }); });
			TestTrue(TEXT("A binding without a skeletal mesh component raises"), IsSingleError(Errors, TEXT("The binding at index 0 has no skeletal mesh component to auto bake")));
		}
	}
	TestTrue(TEXT("Invalid calls link nothing"), HasNoLinks());

	// Valid input links each anim sequence to its binding for auto baking.
	Errors = CaptureScriptErrors([&FirstBinding, &SecondBinding, FirstAnim, SecondAnim]() { UControlRigSequencerEditorLibrary::AddAutoBakeWithAnimSequences({ FirstBinding, SecondBinding }, { FirstAnim, SecondAnim }); });
	if (!TestEqual(TEXT("Linking two bindings raises nothing"), Errors.Num(), 0))
	{
		AddInfo(FString::Join(Errors, TEXT(" | ")));
	}
	for (const TPair<const FMovieSceneBindingProxy*, UAnimSequence*>& Expected : { TPair<const FMovieSceneBindingProxy*, UAnimSequence*>(&FirstBinding, FirstAnim), TPair<const FMovieSceneBindingProxy*, UAnimSequence*>(&SecondBinding, SecondAnim) })
	{
		TArray<FLevelSequenceAnimSequenceLinkItem> Links = UControlRigSequencerEditorLibrary::GetLinkedAnimSequences(*Expected.Key);
		TestTrue(FString::Printf(TEXT("%s is linked to its binding for auto baking"), *Expected.Value->GetName()),
			Links.Num() == 1 && Links[0].ResolveAnimSequence() == Expected.Value && Links[0].bAutoBake);
		TestNotNull(FString::Printf(TEXT("%s links back to the level sequence"), *Expected.Value->GetName()), Expected.Value->GetAssetUserData<UAnimSequenceLevelSequenceLink>());
	}

	// A linked binding or an anim sequence linked elsewhere raises.
	Errors = CaptureScriptErrors([&FirstBinding, ThirdAnim]() { UControlRigSequencerEditorLibrary::AddAutoBakeWithAnimSequences({ FirstBinding }, { ThirdAnim }); });
	TestTrue(TEXT("A binding that is already linked raises"),
		IsSingleError(Errors, TEXT("The binding at index 0 already has a linked anim sequence, remove it first with DeleteLinkedAnimTrack")));
	Errors = CaptureScriptErrors([&Third, FirstAnim]() { UControlRigSequencerEditorLibrary::AddAutoBakeWithAnimSequences({ Third.Binding }, { FirstAnim }); });
	TestTrue(TEXT("An anim sequence linked to another binding raises"), IsSingleError(Errors, TEXT("is already linked to another binding or level sequence")));
	TestTrue(TEXT("The third binding stays unlinked"), UControlRigSequencerEditorLibrary::GetLinkedAnimSequences(Third.Binding).IsEmpty());

	// Deleting the linked tracks removes the links.
	Errors = CaptureScriptErrors([this, &FirstBinding, &SecondBinding, &HasNoLinks]()
	{
		TestTrue(TEXT("Deleting the first linked track succeeds"), UControlRigSequencerEditorLibrary::DeleteLinkedAnimTrack(FirstBinding));
		TestTrue(TEXT("Deleting the second linked track succeeds"), UControlRigSequencerEditorLibrary::DeleteLinkedAnimTrack(SecondBinding));
		TestTrue(TEXT("No links are left"), HasNoLinks());
	});
	if (!TestEqual(TEXT("Deleting the linked tracks raises nothing"), Errors.Num(), 0))
	{
		AddInfo(FString::Join(Errors, TEXT(" | ")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerLinkedAnimTracksTest,
	"AI.ControlRigEditorSequencer.LinkedAnimTracks",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerLinkedAnimTracksTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	using namespace UE::ControlRigEditor::Tests::OverridesAndLinks;
	FControlRigSequenceFixture Fixture;
	if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()))
	{
		return false;
	}
	const FString Folder = FString::Printf(TEXT("/Game/Automation/ControlRigEditorSequencer/%s"), *FGuid::NewGuid().ToString());
	const FMovieSceneBindingProxy& Binding = Fixture.Binding;
	UAnimSequence* Created = nullptr;
	UAnimSequence* Existing = NewAnimSequence(Folder, TEXT("Existing"));
	ULevelSequence* OtherSequence = NewLevelSequence(Folder, TEXT("OtherSequence"));
	ON_SCOPE_EXIT
	{
		if (Created)
		{
			UControlRigSequencerEditorLibrary::UnlinkAnimSequence(Binding, Created);
			ReleaseAnimSequence(Created);
		}
		ReleaseAnimSequence(Existing);
		ReleaseObject(OtherSequence);
	};

	// A repeated binding raises before anything is created.
	const int32 NumTracksBefore = Fixture.Sequence->GetMovieScene()->FindBinding(Binding.BindingID)->GetTracks().Num();
	TArray<FString> Errors = CaptureScriptErrors([&Binding]()
	{
		UControlRigSequencerEditorLibrary::AddAutoBake({ Binding, Binding });
	});
	TestTrue(TEXT("Adding auto bake for a repeated binding raises"), IsSingleError(Errors, TEXT("The binding at index 1 is repeated")));
	TestTrue(TEXT("The repeated binding gets no link"), UControlRigSequencerEditorLibrary::GetLinkedAnimSequences(Binding).IsEmpty());
	TestEqual(TEXT("The repeated binding gets no track"), Fixture.Sequence->GetMovieScene()->FindBinding(Binding.BindingID)->GetTracks().Num(), NumTracksBefore);

	// An existing asset, an invalid path or an invalid asset name raises before anything is created.
	UAnimSequence* Refused = nullptr;
	Errors = CaptureScriptErrors([&Refused, &Binding, &Folder]()
	{
		Refused = UControlRigSequencerEditorLibrary::CreateLinkedAnimSequence(Binding, Folder, TEXT("Existing"));
	});
	TestTrue(TEXT("Creating over an existing asset raises"), !Refused && IsSingleError(Errors, TEXT("An asset already exists")));
	Errors = CaptureScriptErrors([&Binding]()
	{
		UControlRigSequencerEditorLibrary::CreateLinkedAnimSequence(Binding, TEXT("NotAPath"), TEXT("Invalid"));
	});
	TestTrue(TEXT("An invalid package path raises"), IsSingleError(Errors, TEXT("is not a valid package path")));
	Errors = CaptureScriptErrors([&Binding, &Folder]()
	{
		UControlRigSequencerEditorLibrary::CreateLinkedAnimSequence(Binding, Folder, TEXT("Walk(1)"));
	});
	TestTrue(TEXT("An invalid asset name raises"), IsSingleError(Errors, TEXT("is not a valid asset name")));
	TestNull(TEXT("No package is created for an invalid asset name"), FindPackage(nullptr, *(Folder / TEXT("Walk(1)"))));
	TestTrue(TEXT("The refused creates add no link"), UControlRigSequencerEditorLibrary::GetLinkedAnimSequences(Binding).IsEmpty());

	// CreateLinkedAnimSequence creates the anim sequence at the path, bakes the binding into it and links it.
	Errors = CaptureScriptErrors([&Created, &Binding, &Folder]()
	{
		Created = UControlRigSequencerEditorLibrary::CreateLinkedAnimSequence(Binding, Folder, TEXT("CreatedLinked"));
	});
	TestTrue(TEXT("Creating a linked anim sequence raises nothing"), Errors.IsEmpty());
	TestNotNull(TEXT("Creating a linked anim sequence returns it"), Created);
	if (!Created)
	{
		AddInfo(FString::Join(Errors, TEXT(" | ")));
		return false;
	}
	TestEqual(TEXT("The anim sequence is created at the path"), Created->GetPathName(), Folder / TEXT("CreatedLinked.CreatedLinked"));
	TestTrue(TEXT("The anim sequence uses the binding's skeleton"),
		Created->GetSkeleton() && Created->GetSkeleton() == Fixture.Actor->GetSkeletalMeshComponent()->GetSkeletalMeshAsset()->GetSkeleton());
	const TArray<FLevelSequenceAnimSequenceLinkItem> Links = UControlRigSequencerEditorLibrary::GetLinkedAnimSequences(Binding);
	TestTrue(TEXT("The binding links the anim sequence"), Links.Num() == 1 && Links[0].PathToAnimSequence == FSoftObjectPath(Created));

	// A binding that already has a link refuses a second one instead of replacing it.
	UAnimSequence* Second = nullptr;
	Errors = CaptureScriptErrors([&Second, &Binding, &Folder]()
	{
		Second = UControlRigSequencerEditorLibrary::CreateLinkedAnimSequence(Binding, Folder, TEXT("SecondLinked"));
	});
	TestTrue(TEXT("Creating a second linked anim sequence raises"), !Second && IsSingleError(Errors, TEXT("already has a linked anim sequence")));
	TestNull(TEXT("No second anim sequence is created"), FindPackage(nullptr, *(Folder / TEXT("SecondLinked"))));
	const TArray<FLevelSequenceAnimSequenceLinkItem> LinksAfter = UControlRigSequencerEditorLibrary::GetLinkedAnimSequences(Binding);
	TestTrue(TEXT("The first link is kept"), LinksAfter.Num() == 1 && LinksAfter[0].PathToAnimSequence == FSoftObjectPath(Created));

	// GetOrCreateLinkedAnimTrack makes the linked track for the existing link once.
	UMovieSceneTrack* Track = nullptr;
	UMovieSceneTrack* SameTrack = nullptr;
	Errors = CaptureScriptErrors([&Track, &SameTrack, &Binding]()
	{
		Track = UControlRigSequencerEditorLibrary::GetOrCreateLinkedAnimTrack(Binding);
		SameTrack = UControlRigSequencerEditorLibrary::GetOrCreateLinkedAnimTrack(Binding);
	});
	TestTrue(TEXT("Getting or creating the linked track raises nothing"), Errors.IsEmpty());
	TestTrue(TEXT("The linked track is created once"), Track && Track == SameTrack && UControlRigSequencerEditorLibrary::GetLinkedAnimTrack(Binding) == Track);

	// The same binding id in a sequence that is not focused raises instead of returning the focused sequence's track.
	UMovieSceneTrack* ForeignTrack = nullptr;
	Errors = CaptureScriptErrors([&ForeignTrack, &Binding, OtherSequence]()
	{
		ForeignTrack = UControlRigSequencerEditorLibrary::GetOrCreateLinkedAnimTrack(FMovieSceneBindingProxy(Binding.BindingID, OtherSequence));
	});
	TestTrue(TEXT("Getting the linked track of a binding in another sequence raises"),
		!ForeignTrack && IsSingleError(Errors, TEXT("does not belong to the sequence focused in Sequencer")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerGetOrCreateLinkedAnimTrackUndoTest,
	"AI.ControlRigEditorSequencer.GetOrCreateLinkedAnimTrackUndo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerGetOrCreateLinkedAnimTrackUndoTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	using namespace UE::ControlRigEditor::Tests::OverridesAndLinks;
	USkeletalMesh* Mesh = NewAutomationSkeletalCube(FString::Printf(TEXT("/Game/Automation/ControlRigEditorSequencer/%s"), *FGuid::NewGuid().ToString()));
	ON_SCOPE_EXIT
	{
		ReleaseObject(Mesh);
	};
	FControlRigSequenceFixture Fixture(Mesh, FControlRigAssetStrongReference(TSubclassOf<UControlRig>(UFKControlRig::StaticClass())));
	if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()))
	{
		return false;
	}
	FBoundSkeletalCube Second(Fixture, FTransform(FVector(100.0, 0.0, 0.0)));
	if (!TestTrue(TEXT("A second skeletal mesh actor is bound"), Second.IsValid()))
	{
		return false;
	}
	Second.Actor->GetSkeletalMeshComponent()->SetSkeletalMeshAsset(Mesh);
	// A private undo history, so the undo entry counts and Undo see only this test's transactions, not redo entries or a full buffer left by earlier ones.
	FScopedTestTransactionBuffer TransactionBuffer;
	if (!TestTrue(TEXT("No transaction is open"), TransactionBuffer.IsActive()))
	{
		return false;
	}
	const FMovieSceneBindingProxy& FirstBinding = Fixture.Binding;
	const FMovieSceneBindingProxy& SecondBinding = Second.Binding;
	UAnimSequence* FirstAnim = nullptr;
	UAnimSequence* SecondAnim = nullptr;
	ON_SCOPE_EXIT
	{
		for (UAnimSequence* Created : { FirstAnim, SecondAnim })
		{
			if (Created)
			{
				UControlRigSequencerEditorLibrary::UnlinkAnimSequence(FirstBinding, Created);
				UControlRigSequencerEditorLibrary::UnlinkAnimSequence(SecondBinding, Created);
				DiscardCreatedAnimSequence(Created);
			}
		}
	};
	const auto FindLinkedAnim = [](const FMovieSceneBindingProxy& InBinding) -> UAnimSequence*
	{
		TArray<FLevelSequenceAnimSequenceLinkItem> Links = UControlRigSequencerEditorLibrary::GetLinkedAnimSequences(InBinding);
		return Links.Num() == 1 ? Links[0].ResolveAnimSequence() : nullptr;
	};

	UMovieSceneTrack* FirstTrack = nullptr;
	UMovieSceneTrack* SecondTrack = nullptr;
	int32 QueueLengthBeforeSecond = 0;
	const TArray<FString> Errors = CaptureScriptErrors([&FirstTrack, &SecondTrack, &QueueLengthBeforeSecond, &FirstBinding, &SecondBinding]()
	{
		FirstTrack = UControlRigSequencerEditorLibrary::GetOrCreateLinkedAnimTrack(FirstBinding);
		QueueLengthBeforeSecond = GEditor->Trans->GetQueueLength();
		SecondTrack = UControlRigSequencerEditorLibrary::GetOrCreateLinkedAnimTrack(SecondBinding);
	});
	TestEqual(TEXT("Creating the first linked track adds one undo entry"), QueueLengthBeforeSecond, 1);
	TestEqual(TEXT("Creating the second linked track adds one undo entry"), GEditor->Trans->GetQueueLength(), QueueLengthBeforeSecond + 1);
	FirstAnim = FindLinkedAnim(FirstBinding);
	SecondAnim = FindLinkedAnim(SecondBinding);
	TestTrue(TEXT("Creating the linked tracks raises nothing"), Errors.IsEmpty());
	TestTrue(TEXT("Both bindings get a linked track and a linked anim sequence"), FirstTrack && SecondTrack && FirstAnim && SecondAnim);
	if (!FirstTrack || !SecondTrack || !FirstAnim || !SecondAnim)
	{
		AddInfo(FString::Join(Errors, TEXT(" | ")));
		return false;
	}
	const TArray<FTransform> BakedSamples = SampleBoneTracks(SecondAnim);
	const int32 BakedNumFrames = SecondAnim->GetDataModel()->GetNumberOfFrames();
	TestTrue(TEXT("The second anim sequence is baked"), BakedNumFrames > 0 && !BakedSamples.IsEmpty());

	// Undoes the second Create Linked Anim Track only.
	GEditor->UndoTransaction();
	TestNull(TEXT("Undo removes the second linked track"), UControlRigSequencerEditorLibrary::GetLinkedAnimTrack(SecondBinding));
	TestEqual(TEXT("Undo keeps the first linked track"), UControlRigSequencerEditorLibrary::GetLinkedAnimTrack(FirstBinding), FirstTrack);

	// The anim sequence the undone call created must stay a valid baked asset, as async compression still evaluates it.
	const IAnimationDataModel* Model = SecondAnim->GetDataModel();
	TestEqual(TEXT("Undo keeps the second anim sequence's frames"), Model ? Model->GetNumberOfFrames() : 0, BakedNumFrames);
	TestTrue(TEXT("Undo keeps the second anim sequence's bone tracks"), Model && Model->GetNumBoneTracks() > 0);
	if (!TestTrue(TEXT("Undo keeps the second anim sequence's FK Control Rig hierarchy"), HasEvaluableDataModelRig(SecondAnim)))
	{
		return false;
	}
	TestFalse(TEXT("Undo keeps the second anim sequence's baked keys"), AreSamplesDifferent(SampleBoneTracks(SecondAnim), BakedSamples));

	// Redo links the kept anim sequence again.
	GEditor->RedoTransaction();
	TestEqual(TEXT("Redo keeps the second link"), FindLinkedAnim(SecondBinding), SecondAnim);
	TestNotNull(TEXT("Redo restores the second linked track"), UControlRigSequencerEditorLibrary::GetLinkedAnimTrack(SecondBinding));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerAddAutoBakeUndoTest,
	"AI.ControlRigEditorSequencer.AddAutoBakeUndo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerAddAutoBakeUndoTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	using namespace UE::ControlRigEditor::Tests::OverridesAndLinks;
	USkeletalMesh* Mesh = NewAutomationSkeletalCube(FString::Printf(TEXT("/Game/Automation/ControlRigEditorSequencer/%s"), *FGuid::NewGuid().ToString()));
	ON_SCOPE_EXIT
	{
		ReleaseObject(Mesh);
	};
	FControlRigSequenceFixture Fixture(Mesh, FControlRigAssetStrongReference(TSubclassOf<UControlRig>(UFKControlRig::StaticClass())));
	if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()))
	{
		return false;
	}
	const FMovieSceneBindingProxy& Binding = Fixture.Binding;
	// A private undo history, so the undo entry counts and Undo see only this test's transactions, not redo entries or a full buffer left by earlier ones.
	FScopedTestTransactionBuffer TransactionBuffer;
	if (!TestTrue(TEXT("No transaction is open"), TransactionBuffer.IsActive()))
	{
		return false;
	}
	UAnimSequence* Created = nullptr;
	ON_SCOPE_EXIT
	{
		if (Created)
		{
			UControlRigSequencerEditorLibrary::UnlinkAnimSequence(Binding, Created);
			DiscardCreatedAnimSequence(Created);
		}
	};

	int32 QueueLengthBefore = 0;
	const TArray<FString> Errors = CaptureScriptErrors([&QueueLengthBefore, &Binding]()
	{
		QueueLengthBefore = GEditor->Trans->GetQueueLength();
		UControlRigSequencerEditorLibrary::AddAutoBake({ Binding });
	});
	TArray<FLevelSequenceAnimSequenceLinkItem> Links = UControlRigSequencerEditorLibrary::GetLinkedAnimSequences(Binding);
	Created = Links.Num() == 1 ? Links[0].ResolveAnimSequence() : nullptr;
	TestTrue(TEXT("Adding auto bake raises nothing"), Errors.IsEmpty());
	TestEqual(TEXT("Adding auto bake adds one undo entry"), GEditor->Trans->GetQueueLength(), QueueLengthBefore + 1);
	const UMovieSceneTrack* LinkedTrack = UControlRigSequencerEditorLibrary::GetLinkedAnimTrack(Binding);
	TestTrue(TEXT("Adding auto bake creates a linked track and a linked anim sequence"), Created && LinkedTrack);
	if (!Created || !LinkedTrack)
	{
		AddInfo(FString::Join(Errors, TEXT(" | ")));
		return false;
	}
	const TArray<FTransform> BakedSamples = SampleBoneTracks(Created);
	const int32 BakedNumFrames = Created->GetDataModel()->GetNumberOfFrames();
	TestTrue(TEXT("The anim sequence is baked"), BakedNumFrames > 0 && !BakedSamples.IsEmpty());

	GEditor->UndoTransaction();
	TestNull(TEXT("Undo removes the linked track"), UControlRigSequencerEditorLibrary::GetLinkedAnimTrack(Binding));
	const IAnimationDataModel* Model = Created->GetDataModel();
	TestEqual(TEXT("Undo keeps the anim sequence's frames"), Model ? Model->GetNumberOfFrames() : 0, BakedNumFrames);
	TestTrue(TEXT("Undo keeps the anim sequence's bone tracks"), Model && Model->GetNumBoneTracks() > 0);
	if (!TestTrue(TEXT("Undo keeps the anim sequence's FK Control Rig hierarchy"), HasEvaluableDataModelRig(Created)))
	{
		return false;
	}
	TestFalse(TEXT("Undo keeps the anim sequence's baked keys"), AreSamplesDifferent(SampleBoneTracks(Created), BakedSamples));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerLinkedAnimTrackOuterTransactionUndoTest,
	"AI.ControlRigEditorSequencer.GetOrCreateLinkedAnimTrackOuterTransactionUndo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerLinkedAnimTrackOuterTransactionUndoTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	using namespace UE::ControlRigEditor::Tests::OverridesAndLinks;
	USkeletalMesh* Mesh = NewAutomationSkeletalCube(FString::Printf(TEXT("/Game/Automation/ControlRigEditorSequencer/%s"), *FGuid::NewGuid().ToString()));
	ON_SCOPE_EXIT
	{
		ReleaseObject(Mesh);
	};
	FControlRigSequenceFixture Fixture(Mesh, FControlRigAssetStrongReference(TSubclassOf<UControlRig>(UFKControlRig::StaticClass())));
	if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()))
	{
		return false;
	}
	const FMovieSceneBindingProxy& Binding = Fixture.Binding;
	// A private undo history, so the undo entry counts and Undo see only this test's transactions, not redo entries or a full buffer left by earlier ones.
	FScopedTestTransactionBuffer TransactionBuffer;
	if (!TestTrue(TEXT("No transaction is open"), TransactionBuffer.IsActive()))
	{
		return false;
	}
	UAnimSequence* Created = nullptr;
	ON_SCOPE_EXIT
	{
		if (Created)
		{
			UControlRigSequencerEditorLibrary::UnlinkAnimSequence(Binding, Created);
			DiscardCreatedAnimSequence(Created);
		}
	};

	// A script that wraps the call in its own transaction, as Python's ScopedEditorTransaction does.
	UMovieSceneTrack* Track = nullptr;
	const TArray<FString> Errors = CaptureScriptErrors([&Track, &Binding]()
	{
		const FScopedTransaction OuterTransaction(INVTEXT("Outer Script Transaction"));
		Track = UControlRigSequencerEditorLibrary::GetOrCreateLinkedAnimTrack(Binding);
	});
	TArray<FLevelSequenceAnimSequenceLinkItem> Links = UControlRigSequencerEditorLibrary::GetLinkedAnimSequences(Binding);
	Created = Links.Num() == 1 ? Links[0].ResolveAnimSequence() : nullptr;
	TestTrue(TEXT("Creating the linked track raises nothing"), Errors.IsEmpty());
	TestTrue(TEXT("The binding gets a linked track and a linked anim sequence"), Track && Created);
	if (!Track || !Created)
	{
		AddInfo(FString::Join(Errors, TEXT(" | ")));
		return false;
	}
	const TArray<FTransform> BakedSamples = SampleBoneTracks(Created);
	const int32 BakedNumFrames = Created->GetDataModel()->GetNumberOfFrames();
	TestTrue(TEXT("The anim sequence is baked"), BakedNumFrames > 0 && !BakedSamples.IsEmpty());

	GEditor->UndoTransaction();
	TestNull(TEXT("Undo of the outer transaction removes the linked track"), UControlRigSequencerEditorLibrary::GetLinkedAnimTrack(Binding));
	const IAnimationDataModel* Model = Created->GetDataModel();
	TestEqual(TEXT("Undo of the outer transaction keeps the anim sequence's frames"), Model ? Model->GetNumberOfFrames() : 0, BakedNumFrames);
	TestTrue(TEXT("Undo of the outer transaction keeps the anim sequence's bone tracks"), Model && Model->GetNumBoneTracks() > 0);
	if (!TestTrue(TEXT("Undo of the outer transaction keeps the anim sequence's FK Control Rig hierarchy"), HasEvaluableDataModelRig(Created)))
	{
		return false;
	}
	TestFalse(TEXT("Undo of the outer transaction keeps the anim sequence's baked keys"), AreSamplesDifferent(SampleBoneTracks(Created), BakedSamples));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerLinkedAnimTrackExportSettingsTest,
	"AI.ControlRigEditorSequencer.GetOrCreateLinkedAnimTrackExportSettings",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerLinkedAnimTrackExportSettingsTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	using namespace UE::ControlRigEditor::Tests::OverridesAndLinks;
	// The class default export options read this CVar once, so a changed value tells their settings from the bake's.
	IConsoleVariable* SetRetargetSourceVariable = IConsoleManager::Get().FindConsoleVariable(TEXT("AnimationExport.SetRetargetSourceAsset"));
	if (!TestNotNull(TEXT("The AnimationExport.SetRetargetSourceAsset CVar exists"), SetRetargetSourceVariable))
	{
		return false;
	}
	const bool bPreviousSetRetargetSource = SetRetargetSourceVariable->GetBool();
	const EConsoleVariableFlags PreviousSetBy = static_cast<EConsoleVariableFlags>(SetRetargetSourceVariable->GetFlags() & ECVF_SetByMask);
	const bool bBakeSetRetargetSource = !GetDefault<UAnimSeqExportOption>()->bSetRetargetSourceAsset;
	// Console priority, the highest, so a value already set in the console cannot reject the test's.
	SetRetargetSourceVariable->Set(bBakeSetRetargetSource, ECVF_SetByConsole);
	ON_SCOPE_EXIT
	{
		if (PreviousSetBy == ECVF_SetByConsole)
		{
			SetRetargetSourceVariable->Set(bPreviousSetRetargetSource, ECVF_SetByConsole);
		}
		else
		{
			// Restores the previous value and priority from the CVar's history, so lower-priority settings apply again.
			SetRetargetSourceVariable->Unset(ECVF_SetByConsole);
		}
	};
	if (!TestEqual(TEXT("The test sets AnimationExport.SetRetargetSourceAsset"), SetRetargetSourceVariable->GetBool(), bBakeSetRetargetSource))
	{
		return false;
	}
	USkeletalMesh* Mesh = NewAutomationSkeletalCube(FString::Printf(TEXT("/Game/Automation/ControlRigEditorSequencer/%s"), *FGuid::NewGuid().ToString()));
	ON_SCOPE_EXIT
	{
		ReleaseObject(Mesh);
	};
	FControlRigSequenceFixture Fixture(Mesh, FControlRigAssetStrongReference(TSubclassOf<UControlRig>(UFKControlRig::StaticClass())));
	if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()))
	{
		return false;
	}
	const FMovieSceneBindingProxy& Binding = Fixture.Binding;
	UAnimSequence* Created = nullptr;
	ON_SCOPE_EXIT
	{
		if (Created)
		{
			UControlRigSequencerEditorLibrary::UnlinkAnimSequence(Binding, Created);
			DiscardCreatedAnimSequence(Created);
		}
	};

	UMovieSceneTrack* Track = nullptr;
	const TArray<FString> Errors = CaptureScriptErrors([&Track, &Binding]()
	{
		Track = UControlRigSequencerEditorLibrary::GetOrCreateLinkedAnimTrack(Binding);
	});
	TArray<FLevelSequenceAnimSequenceLinkItem> Links = UControlRigSequencerEditorLibrary::GetLinkedAnimSequences(Binding);
	Created = Links.Num() == 1 ? Links[0].ResolveAnimSequence() : nullptr;
	TestTrue(TEXT("Creating the linked track raises nothing"), Errors.IsEmpty());
	TestTrue(TEXT("The binding gets a linked track and a linked anim sequence"), Track && Created);
	if (!Track || !Created)
	{
		AddInfo(FString::Join(Errors, TEXT(" | ")));
		return false;
	}
	// Later auto bakes re-bake with the link's settings, so they must be the ones the created anim sequence was baked with.
	TestEqual(TEXT("The link records the bake's Set Retarget Source Asset"), Links[0].bSetRetargetSourceAsset, bBakeSetRetargetSource);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerBakePoseAssetTest,
	"AI.ControlRigEditorSequencer.BakePoseAsset.Create",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerBakePoseAssetTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	using namespace UE::ControlRigEditor::Tests::OverridesAndLinks;
	FControlRigSequenceFixture Fixture;
	if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()))
	{
		return false;
	}
	const FString Folder = FString::Printf(TEXT("/Game/Automation/ControlRigEditorSequencer/%s"), *FGuid::NewGuid().ToString());
	const FMovieSceneBindingProxy& Binding = Fixture.Binding;
	UPoseAsset* PoseAsset = nullptr;
	ON_SCOPE_EXIT
	{
		ReleaseObject(PoseAsset);
	};

	TArray<FString> Errors = CaptureScriptErrors([&PoseAsset, &Binding, &Folder]()
	{
		PoseAsset = UControlRigSequencerEditorLibrary::BakePoseAsset(Binding, FFrameNumber(0), Folder, TEXT("BakedPose"));
	});
	TestTrue(TEXT("Baking a pose asset raises nothing"), Errors.IsEmpty());
	if (!TestNotNull(TEXT("Baking a pose asset returns it"), PoseAsset))
	{
		AddInfo(FString::Join(Errors, TEXT(" | ")));
		return false;
	}
	TestEqual(TEXT("The pose asset is created at the path"), PoseAsset->GetPathName(), Folder / TEXT("BakedPose.BakedPose"));
	TestEqual(TEXT("The pose asset has the one baked pose"), PoseAsset->GetNumPoses(), 1);
	TestTrue(TEXT("The pose asset uses the binding's skeleton"),
		PoseAsset->GetSkeleton() && PoseAsset->GetSkeleton() == Fixture.Actor->GetSkeletalMeshComponent()->GetSkeletalMeshAsset()->GetSkeleton());

	UPoseAsset* Duplicate = nullptr;
	Errors = CaptureScriptErrors([&Duplicate, &Binding, &Folder]()
	{
		Duplicate = UControlRigSequencerEditorLibrary::BakePoseAsset(Binding, FFrameNumber(0), Folder, TEXT("BakedPose"));
	});
	TestTrue(TEXT("Baking over an existing asset raises"), !Duplicate && IsSingleError(Errors, TEXT("An asset already exists")));
	Errors = CaptureScriptErrors([&Binding, &Folder]()
	{
		UControlRigSequencerEditorLibrary::BakePoseAsset(Binding, FFrameNumber(0), Folder, TEXT("Pose(1)"));
	});
	TestTrue(TEXT("An invalid asset name raises"), IsSingleError(Errors, TEXT("is not a valid asset name")));
	Errors = CaptureScriptErrors([&Folder]()
	{
		UControlRigSequencerEditorLibrary::BakePoseAsset(FMovieSceneBindingProxy(), FFrameNumber(0), Folder, TEXT("NoBinding"));
	});
	TestEqual(TEXT("A binding with no sequence raises"), Errors.Num(), 1);
	TestNull(TEXT("The refused bakes create no asset"), FindPackage(nullptr, *(Folder / TEXT("NoBinding"))));
	Errors = CaptureScriptErrors([&Binding]()
	{
		UControlRigSequencerEditorLibrary::BakePoseAsset(Binding, FFrameNumber(0), TEXT("NotAPath"), TEXT("Invalid"));
	});
	TestTrue(TEXT("An invalid package path raises"), IsSingleError(Errors, TEXT("is not a valid package path")));

	ULevelSequence* OtherSequence = NewLevelSequence(Folder, TEXT("OtherSequence"));
	ON_SCOPE_EXIT
	{
		ReleaseObject(OtherSequence);
	};
	Errors = CaptureScriptErrors([&Binding, OtherSequence, &Folder]()
	{
		UControlRigSequencerEditorLibrary::BakePoseAsset(FMovieSceneBindingProxy(Binding.BindingID, OtherSequence), FFrameNumber(0), Folder, TEXT("Unfocused"));
	});
	TestTrue(TEXT("A binding in a sequence that is not focused raises"), IsSingleError(Errors, TEXT("is not the sequence focused in Sequencer")));

	AStaticMeshActor* StaticMeshActor = Fixture.World->SpawnActor<AStaticMeshActor>();
	ON_SCOPE_EXIT
	{
		if (StaticMeshActor)
		{
			StaticMeshActor->Destroy();
		}
	};
	const TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer();
	TArray<TWeakObjectPtr<AActor>> StaticMeshActors;
	StaticMeshActors.Add(StaticMeshActor);
	const TArray<FGuid> StaticMeshGuids = Sequencer ? Sequencer->AddActors(StaticMeshActors, false) : TArray<FGuid>();
	if (TestEqual(TEXT("The static mesh actor is bound in the sequence"), StaticMeshGuids.Num(), 1))
	{
		const FMovieSceneBindingProxy StaticMeshBinding(StaticMeshGuids[0], Fixture.Sequence.Get());
		Errors = CaptureScriptErrors([&StaticMeshBinding, &Folder]()
		{
			UControlRigSequencerEditorLibrary::BakePoseAsset(StaticMeshBinding, FFrameNumber(0), Folder, TEXT("NoMesh"));
		});
		TestTrue(TEXT("A binding with no skeletal mesh component raises"), IsSingleError(Errors, TEXT("has no skeletal mesh component to bake a pose from")));
	}

	FClassViewerModule& ClassViewerModule = FModuleManager::LoadModuleChecked<FClassViewerModule>("ClassViewer");
	const TSharedPtr<IClassViewerFilter> PreviousFilter = ClassViewerModule.GetGlobalClassViewerFilter();
	ClassViewerModule.RegisterGlobalClassViewerFilter(MakeShared<FPoseAssetClassFilter>(PreviousFilter, true));
	ON_SCOPE_EXIT
	{
		ClassViewerModule.RegisterGlobalClassViewerFilter(PreviousFilter.IsValid()
			? PreviousFilter.ToSharedRef() : StaticCastSharedRef<IClassViewerFilter>(MakeShared<FPoseAssetClassFilter>(nullptr, false)));
	};
	Errors = CaptureScriptErrors([&Binding, &Folder]()
	{
		UControlRigSequencerEditorLibrary::BakePoseAsset(Binding, FFrameNumber(0), Folder, TEXT("Filtered"));
	});
	TestTrue(TEXT("A class filter that refuses Pose Assets raises"), IsSingleError(Errors, TEXT("Pose Assets can't be created in this editor")));
	TestNull(TEXT("The filtered bake creates no asset"), FindPackage(nullptr, *(Folder / TEXT("Filtered"))));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerBakePoseAssetFrameTest,
	"AI.ControlRigEditorSequencer.BakePoseAsset.Frame",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerBakePoseAssetFrameTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	using namespace UE::ControlRigEditor::Tests::OverridesAndLinks;
	FControlRigSequenceFixture Fixture;
	if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()))
	{
		return false;
	}
	const FString Folder = FString::Printf(TEXT("/Game/Automation/ControlRigEditorSequencer/%s"), *FGuid::NewGuid().ToString());
	const FMovieSceneBindingProxy& Binding = Fixture.Binding;
	UPoseAsset* AtCurrent = nullptr;
	UPoseAsset* AtThirty = nullptr;
	ON_SCOPE_EXIT
	{
		ReleaseObject(AtCurrent);
		ReleaseObject(AtThirty);
	};
	TArray<FString> Errors = CaptureScriptErrors([&Fixture]()
	{
		UControlRigSequencerEditorLibrary::SetLocalControlRigEulerTransform(Fixture.Sequence.Get(), Fixture.ControlRig, Fixture.ControlName, FFrameNumber(0),
			FEulerTransform(FVector::ZeroVector, FRotator::ZeroRotator, FVector::OneVector));
		UControlRigSequencerEditorLibrary::SetLocalControlRigEulerTransform(Fixture.Sequence.Get(), Fixture.ControlRig, Fixture.ControlName, FFrameNumber(30),
			FEulerTransform(FVector(0.0, 0.0, 25.0), FRotator::ZeroRotator, FVector::OneVector));
	});
	if (!TestTrue(TEXT("Keying the control at frames 0 and 30 raises nothing"), Errors.IsEmpty()))
	{
		AddInfo(FString::Join(Errors, TEXT(" | ")));
		return false;
	}
	if (const TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer())
	{
		Sequencer->SetGlobalTime(FFrameTime(0));
	}
	ULevelSequenceEditorBlueprintLibrary::ForceUpdate();

	Errors = CaptureScriptErrors([&AtCurrent, &AtThirty, &Binding, &Folder]()
	{
		AtThirty = UControlRigSequencerEditorLibrary::BakePoseAsset(Binding, FFrameNumber(30), Folder, TEXT("AtThirty"));
		AtCurrent = UControlRigSequencerEditorLibrary::BakePoseAsset(Binding, FFrameNumber(0), Folder, TEXT("AtCurrent"));
	});
	TestNotNull(TEXT("Baking at frame 30 returns a Pose Asset"), AtThirty);
	TestNotNull(TEXT("Baking at frame 0 returns a Pose Asset"), AtCurrent);
	if (!AtThirty || !AtCurrent || !TestTrue(TEXT("Baking at frames 30 and 0 raises nothing"), Errors.IsEmpty()))
	{
		AddInfo(FString::Join(Errors, TEXT(" | ")));
		return false;
	}
	const FName BoneName = UFKControlRig::GetControlTargetName(Fixture.ControlName, ERigElementType::Bone);
	const int32 TrackIndex = AtThirty->GetTrackIndexByName(BoneName);
	TArray<FTransform> ThirtyPose;
	TArray<FTransform> CurrentPose;
	if (TestTrue(FString::Printf(TEXT("Both pose assets have bone '%s'"), *BoneName.ToString()), TrackIndex != INDEX_NONE && AtThirty->GetFullPose(0, ThirtyPose)
		&& AtCurrent->GetFullPose(0, CurrentPose) && ThirtyPose.IsValidIndex(TrackIndex) && CurrentPose.IsValidIndex(TrackIndex)))
	{
		// Distance the bone moved between the two poses; the control's Z is in its rotated offset frame.
		TestEqual(TEXT("The pose baked at frame 30 has the frame-30 key, not the current frame's"),
			FVector::Dist(ThirtyPose[TrackIndex].GetLocation(), CurrentPose[TrackIndex].GetLocation()), 25.0, 0.1);
	}
	return true;
}


#endif // WITH_DEV_AUTOMATION_TESTS
