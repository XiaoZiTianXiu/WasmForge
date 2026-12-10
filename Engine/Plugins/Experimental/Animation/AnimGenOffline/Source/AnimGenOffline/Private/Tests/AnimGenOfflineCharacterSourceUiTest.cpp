// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineCharacterCandidateFilter.h"
#include "SAnimGenOfflineAddCharacterDialog.h"

#include "AnimGenOfflineCharacterSource.h"
#include "AnimGenOfflineControlRigAuthoring.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "Editor.h"
#include "Editor/AssetReferenceFilter.h"
#include "Editor/EditorEngine.h"
#include "LevelSequence.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "ReferenceSkeleton.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "Engine/SkeletalMesh.h"
#include "PreviewScene.h"
#include "Tests/AnimGenOfflineCharacterPlaybackFixtures.h"
#include "AnimGenOfflineEditorSettings.h"
#include "AssetRegistry/AssetData.h"
#include "Containers/Map.h"
#include "Engine/Blueprint.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Character.h"
#include "HAL/PlatformTime.h"
#include "ISinglePropertyView.h"
#include "PropertyHandle.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/ScopeExit.h"
#include "Serialization/ObjectReader.h"
#include "Serialization/ObjectWriter.h"
#include "UObject/Class.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::AnimGenOffline
{
	// 1. Traverse seeded Blueprint referencers with inheritance, cycles, native ancestry, and unrelated material dependencies.
	// 2. Verify the expected candidates and that each reachable package is queried once while unrelated packages are skipped.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineCharacterCandidateFilterTest,
		"Animation.AnimGenOffline.Core.Character.Source.CandidateDependencies",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineCharacterCandidateFilterTest::RunTest(const FString& Parameters)
	{
		const FName MeshPackage("/AnimGenOffline/Tests/SourceFilter/Mesh");
		const FName DirectPackage("/AnimGenOffline/Tests/SourceFilter/Direct");
		const FName ChildPackage("/AnimGenOffline/Tests/SourceFilter/Child");
		const FName CyclePackage("/AnimGenOffline/Tests/SourceFilter/Cycle");
		const FName EmptyPackage("/AnimGenOffline/Tests/SourceFilter/Empty");
		const FName CharacterPackage("/AnimGenOffline/Tests/SourceFilter/NativeCharacter");
		const FName IndirectMaterialPackage("/AnimGenOffline/Tests/SourceFilter/IndirectMaterial");
		const FName MaterialPackage("/AnimGenOffline/Tests/SourceFilter/Material");
		const TSet<FName> BlueprintPackages = {DirectPackage, ChildPackage, CyclePackage, EmptyPackage, CharacterPackage, IndirectMaterialPackage};
		const TSet<FName> SeedPackages = {MeshPackage, CharacterPackage};
		TMap<FName, TArray<FName>> Referencers;
		Referencers.Add(MeshPackage, {DirectPackage, MaterialPackage});
		Referencers.Add(DirectPackage, {ChildPackage});
		Referencers.Add(ChildPackage, {CyclePackage});
		Referencers.Add(CyclePackage, {ChildPackage});
		Referencers.Add(MaterialPackage, {IndirectMaterialPackage});
		TMap<FName, int32> QueryCounts;
		const TSet<FName> Candidates = FAnimGenOfflineCharacterCandidateFilter::FindLikelyPackages(BlueprintPackages, SeedPackages,
			[&Referencers, &QueryCounts](FName Package, TArray<FName>& OutReferencers)
			{
				++QueryCounts.FindOrAdd(Package);
				const TArray<FName>* PackageReferencers = Referencers.Find(Package);
				if (PackageReferencers)
				{
					OutReferencers.Append(*PackageReferencers);
				}
			});
		TestTrue(TEXT("Direct skeletal mesh references are candidates"), Candidates.Contains(DirectPackage));
		TestTrue(TEXT("Blueprint references propagate inherited mesh candidates"), Candidates.Contains(ChildPackage));
		TestTrue(TEXT("Blueprint dependency cycles terminate and propagate candidates"), Candidates.Contains(CyclePackage));
		TestTrue(TEXT("Native Character ancestry is a candidate without a mesh reference"), Candidates.Contains(CharacterPackage));
		TestFalse(TEXT("Meshless Blueprints are excluded"), Candidates.Contains(EmptyPackage));
		TestFalse(TEXT("Arbitrary material dependency chains are excluded"), Candidates.Contains(IndirectMaterialPackage));
		TestEqual(TEXT("Exactly the four expected packages are candidates"), Candidates.Num(), 4);
		TestEqual(TEXT("Only seeds and reachable Blueprints are queried"), QueryCounts.Num(), 5);
		TestFalse(TEXT("Unrelated Blueprints never require a registry query"), QueryCounts.Contains(EmptyPackage));
		TestFalse(TEXT("Non-Blueprint referencers never propagate mesh candidates"), QueryCounts.Contains(MaterialPackage));
		for (const TPair<FName, int32>& Query : QueryCounts)
		{
			TestEqual(TEXT("Dependency traversal does not revisit packages"), Query.Value, 1);
		}
		return true;
	}

	// 1. Find mesh referencers among 50000 unrelated Blueprint packages.
	// 2. Verify only the reachable character is returned with two dependency queries and traversal finishes within one second.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineCharacterCandidatePerformanceTest,
		"Animation.AnimGenOffline.Core.Character.Source.CandidatePerformance",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::PerfFilter)

	bool FAnimGenOfflineCharacterCandidatePerformanceTest::RunTest(const FString& Parameters)
	{
		const FName MeshPackage("/AnimGenOffline/Tests/SourceFilter/Mesh");
		const FName CharacterPackage("/AnimGenOffline/Tests/SourceFilter/Character");
		TSet<FName> BlueprintPackages;
		BlueprintPackages.Reserve(50001);
		BlueprintPackages.Add(CharacterPackage);
		for (int32 BlueprintIndex = 0; BlueprintIndex < 50000; ++BlueprintIndex)
		{
			BlueprintPackages.Add(FName(*FString::Printf(TEXT("/AnimGenOffline/Tests/SourceFilter/Unrelated%d"), BlueprintIndex)));
		}
		const TSet<FName> Seeds = {MeshPackage};
		int32 NumQueries = 0;
		const double StartTime = FPlatformTime::Seconds();
		const TSet<FName> Candidates = FAnimGenOfflineCharacterCandidateFilter::FindLikelyPackages(BlueprintPackages, Seeds,
			[MeshPackage, CharacterPackage, &NumQueries](FName Package, TArray<FName>& OutReferencers)
			{
				++NumQueries;
				if (Package == MeshPackage)
				{
					OutReferencers.Add(CharacterPackage);
				}
			});
		const double ElapsedSeconds = FPlatformTime::Seconds() - StartTime;
		TestEqual(TEXT("Large unrelated projects require only reachable package queries"), NumQueries, 2);
		TestEqual(TEXT("Only the mesh-referencing character is included"), Candidates.Num(), 1);
		TestTrue(TEXT("Candidate traversal avoids multi-second project scanning"), ElapsedSeconds < 1.0);
		AddInfo(FString::Printf(TEXT("Candidate traversal with 50000 unrelated Blueprints: %.3f ms, %d queries"), ElapsedSeconds * 1000.0, NumQueries));
		return true;
	}

	// Refuses every reference, so the rig reference checks do not depend on any project's reference rules.
	class FAnimGenOfflineRefuseAllReferenceFilter final : public IAssetReferenceFilter
	{
	public:
		virtual bool PassesFilter(const FAssetData& AssetData, FText* OutOptionalFailureReason = nullptr) const override
		{
			if (OutOptionalFailureReason != nullptr)
			{
				*OutOptionalFailureReason = FText::FromString(TEXT("Refused by the test filter"));
			}
			return false;
		}
	};

	// 1. Load the plugin Control Rig, build an unsaved Level Sequence, and make the editor refuse every asset reference.
	// 2. Verify the shared check reports the reason, Auto falls back to FK with a warning, and a manual rig stays unresolved.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineControlRigReferenceRulesTest,
		"Animation.AnimGenOffline.Core.Character.Source.ControlRigReferenceRules",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineControlRigReferenceRulesTest::RunTest(const FString& Parameters)
	{
		UEditorEngine* Editor = GEditor;
		if (Editor == nullptr)
		{
			AddError(TEXT("Control Rig reference rules require the editor engine."));
			return false;
		}
		const FSoftObjectPath RigPath(TEXT("/AnimGenOffline/Characters/UE5_Mannequins/Rigs/CR_Mannequin_Body.CR_Mannequin_Body"));
		const TStrongObjectPtr<UObject> RigGuard(RigPath.TryLoad());
		const FString FixturePackageName = TEXT("/AnimGenOffline/Tests/RigReference_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		const TStrongObjectPtr<UPackage> FixturePackageGuard(CreatePackage(*FixturePackageName));
		UPackage* FixturePackage = FixturePackageGuard.Get();
		if (RigGuard.Get() == nullptr || FixturePackage == nullptr)
		{
			AddError(TEXT("Control Rig reference rules require the plugin Control Rig and an unsaved package fixture."));
			return false;
		}
		const TStrongObjectPtr<ULevelSequence> SequenceGuard(NewObject<ULevelSequence>(FixturePackage, "Sequence", RF_Public));
		ULevelSequence* Sequence = SequenceGuard.Get();
		if (Sequence == nullptr)
		{
			AddError(TEXT("Control Rig reference rules require a Level Sequence fixture."));
			return false;
		}
		Sequence->Initialize();
		const TSharedRef<SAnimGenOfflineAddCharacterDialog> Dialog = SNew(SAnimGenOfflineAddCharacterDialog);

		// The filter of the running editor is set aside first, so a filter an extension installed cannot refuse the rig.
		const UEditorEngine::FOnMakeAssetReferenceFilter PreviousFilter = Editor->OnMakeAssetReferenceFilter();
		ON_SCOPE_EXIT
		{
			Editor->OnMakeAssetReferenceFilter() = PreviousFilter;
		};
		Editor->OnMakeAssetReferenceFilter().Unbind();

		FText ReferenceError;
		TestTrue(TEXT("A sequence may use the plugin Control Rig without a reference filter"),
			FAnimGenOfflineControlRigAuthoring::IsRigReferenceAllowed(Sequence, RigPath, ReferenceError));

		Editor->OnMakeAssetReferenceFilter().BindLambda([](const FAssetReferenceFilterContext& Context) -> TSharedPtr<IAssetReferenceFilter>
		{
			return MakeShared<FAnimGenOfflineRefuseAllReferenceFilter>();
		});

		TestTrue(TEXT("FK bone controls need no rig asset and always pass"),
			FAnimGenOfflineControlRigAuthoring::IsRigReferenceAllowed(Sequence, FSoftObjectPath(), ReferenceError));
		TestFalse(TEXT("A refused Control Rig is reported"),
			FAnimGenOfflineControlRigAuthoring::IsRigReferenceAllowed(Sequence, RigPath, ReferenceError));
		TestTrue(TEXT("The report carries the editor's reason"), ReferenceError.ToString().Contains(TEXT("Refused by the test filter")));
		TestTrue(TEXT("The report names the Control Rig"), ReferenceError.ToString().Contains(TEXT("CR_Mannequin_Body")));

		Dialog->Options.RigSelection = EAnimGenOfflineRigSelection::Auto;
		Dialog->ResolvedControlRigAssetPath = RigPath;
		Dialog->bCharacterRigResolved = true;
		Dialog->ApplyControlRigReferenceRules(Sequence);
		TestTrue(TEXT("Auto stays resolved when its rig is refused"), Dialog->bCharacterRigResolved);
		TestTrue(TEXT("Auto falls back to FK bone controls"), Dialog->ResolvedControlRigAssetPath.IsNull());
		TestTrue(TEXT("The FK fallback warning carries the reason"), Dialog->RefusedControlRigWarning.ToString().Contains(TEXT("Refused by the test filter")));

		Dialog->Options.RigSelection = EAnimGenOfflineRigSelection::Explicit;
		Dialog->Options.ControlRigAssetPath = RigPath;
		Dialog->ResolvedControlRigAssetPath = RigPath;
		Dialog->bCharacterRigResolved = true;
		Dialog->ApplyControlRigReferenceRules(Sequence);
		TestFalse(TEXT("A refused manual rig is left unresolved"), Dialog->bCharacterRigResolved);
		TestTrue(TEXT("The manual rig status carries the reason"), Dialog->CharacterRigStatus.ToString().Contains(TEXT("Refused by the test filter")));
		TestTrue(TEXT("A manual rig shows an error instead of the FK fallback warning"), Dialog->RefusedControlRigWarning.IsEmpty());

		Dialog->ResolvedControlRigAssetPath = RigPath;
		Dialog->bCharacterRigResolved = true;
		Dialog->ApplyControlRigReferenceRules(nullptr);
		TestTrue(TEXT("Without an open sequence the rig is left alone"), Dialog->bCharacterRigResolved && Dialog->ResolvedControlRigAssetPath == RigPath);
		return true;
	}

	// 1. Open the Add Character dialog and read the property handle behind its Control Rig asset picker.
	// 2. Verify the handle is editable and carries the metadata that shows engine and plugin content in the picker.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineControlRigPickerContentTest,
		"Animation.AnimGenOffline.Core.Character.Source.ControlRigPickerShowsEngineAndPluginContent",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineControlRigPickerContentTest::RunTest(const FString& Parameters)
	{
		const TSharedRef<SAnimGenOfflineAddCharacterDialog> Dialog = SNew(SAnimGenOfflineAddCharacterDialog);
		const TSharedPtr<ISinglePropertyView> PropertyView = Dialog->ControlRigPickerPropertyView;
		if (!PropertyView.IsValid())
		{
			AddError(TEXT("The Control Rig picker has no property view."));
			return false;
		}
		const TSharedPtr<IPropertyHandle> PropertyHandle = PropertyView->GetPropertyHandle();
		if (!PropertyHandle.IsValid() || !PropertyHandle->IsValidHandle())
		{
			AddError(TEXT("The Control Rig picker has no valid property handle."));
			return false;
		}
		TestTrue(TEXT("The Control Rig picker shows engine content"), PropertyHandle->HasMetaData(TEXT("ForceShowEngineContent")));
		TestTrue(TEXT("The Control Rig picker shows plugin content"), PropertyHandle->HasMetaData(TEXT("ForceShowPluginContent")));
		TestTrue(TEXT("The Control Rig picker property stays editable"), PropertyHandle->IsEditable());
		return true;
	}

	// 1. Switch and reopen source modes, select component targets, and vary prepared source, rig, and retargeter diagnostics.
	// 2. Verify remembered settings, picker reuse, target identity, advisory validation, and confirmation gates.
	// 3. Restore serialized editor user state and configuration when the scoped fixtures leave scope.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineCharacterSourceUiTest,
		"Animation.AnimGenOffline.Core.Character.Source.UiModes",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineCharacterSourceUiTest::RunTest(const FString& Parameters)
	{
		AddExpectedMessagePlain(TEXT("Skeletal Mesh asset 'Mesh' has no render data"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 11);
		AddExpectedMessagePlain(TEXT("Failed to find object 'Object /AnimGenOffline/Tests/SourceFilter/MissingRig.MissingRig'"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

		UAnimGenOfflineEditorUserState* UserState = GetMutableDefault<UAnimGenOfflineEditorUserState>();
		if (!UserState)
		{
			AddError(TEXT("Character source UI requires editor user state."));
			return false;
		}
		const FString FixturePackageName = TEXT("/AnimGenOffline/Tests/SourceUi_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		const TStrongObjectPtr<UPackage> FixturePackageGuard(CreatePackage(*FixturePackageName));
		UPackage* FixturePackage = FixturePackageGuard.Get();
		if (!FixturePackage)
		{
			AddError(TEXT("Character source UI requires an unsaved asset package fixture."));
			return false;
		}
		const TStrongObjectPtr<USkeletalMesh> MeshGuard(NewObject<USkeletalMesh>(FixturePackage, "Mesh", RF_Public));
		const TStrongObjectPtr<USkeleton> SkeletonGuard(NewObject<USkeleton>(FixturePackage, "Skeleton", RF_Public));
		USkeletalMesh* SourceMesh = MeshGuard.Get();
		USkeleton* Skeleton = SkeletonGuard.Get();
		if (!SourceMesh || !Skeleton)
		{
			AddError(TEXT("Character source UI requires skeletal fixtures."));
			return false;
		}
		SourceMesh->SetSkeleton(Skeleton);
		{
			FReferenceSkeletonModifier Modifier(SourceMesh->GetRefSkeleton(), Skeleton);
			Modifier.Add(FMeshBoneInfo("RootJoint", TEXT("RootJoint"), INDEX_NONE), FTransform::Identity);
		}
		const FSoftObjectPath SourceMeshPath(SourceMesh);
		TArray<uint8> SavedState;
		FObjectWriter Snapshot(UserState, SavedState, false, false, false);
		ON_SCOPE_EXIT
		{
			FObjectReader Restore(UserState, SavedState);
			UserState->SaveConfig();
		};
		UserState->SetLastCharacterSettings(FAnimGenOfflineCharacterSettings());
		UserState->SetCharacterSourceMode(EAnimGenOfflineCharacterSourceMode::LevelActor);
		const TSharedRef<SAnimGenOfflineAddCharacterDialog> Dialog = SNew(SAnimGenOfflineAddCharacterDialog);
		if (!Dialog->ListView)
		{
			AddError(TEXT("Character source UI requires a generator list."));
			return false;
		}
		// Installed generator plugins must not drive retargeter validation for the procedural fixtures.
		Dialog->Items.Reset();
		{
			TGuardValue<bool> ApplyingGuard(Dialog->bApplyingCharacterSettings, true);
			Dialog->ListView->ClearSelection();
		}
		Dialog->SelectedClass.Reset();
		Dialog->ConfiguredGeneratorClass.Reset();
		// Synchronous checks never pump the core ticker, so drain validation queued during construction.
		Dialog->TickCharacterValidation(0.0f);
		TestTrue(TEXT("Remembered Level Actor mode opens Blueprint controls"), Dialog->CharacterSourceMode == EAnimGenOfflineCharacterSourceMode::Blueprint);
		TestTrue(TEXT("An empty actor selection has no configured favorite error"), Dialog->CharacterSourceError.IsEmpty());
		TestFalse(TEXT("An empty actor selection cannot be confirmed"), Dialog->IsCharacterSourceReady());
		Dialog->SetCharacterSourceMode(EAnimGenOfflineCharacterSourceMode::SkeletalMesh);
		Dialog->Options.CharacterFavoriteId = "PreviousFavorite";
		Dialog->SetCharacterSourceMode(EAnimGenOfflineCharacterSourceMode::Blueprint);
		TestTrue(TEXT("Source changes clear favorite provenance"), Dialog->Options.CharacterFavoriteId.IsNone());
		TestTrue(TEXT("Blueprint mode preserves explicit creation intent"), Dialog->Options.Source == EAnimGenOfflineCharacterSource::ActorBlueprint);
		TestTrue(TEXT("An empty Blueprint selection remains neutral"), Dialog->CharacterSourceError.IsEmpty());
		Dialog->SelectCharacterAsset(FAssetData());
		TestFalse(TEXT("Clearing a Blueprint cannot retain a prepared character"), Dialog->Options.PreparedCharacter.IsValid());
		const TSharedRef<FAnimGenOfflineCharacterMeshChoice> MainChoice = MakeShared<FAnimGenOfflineCharacterMeshChoice>();
		MainChoice->Locator.ComponentPath.Add("Body");
		MainChoice->Label = FText::FromString(TEXT("Body"));
		Dialog->CharacterMeshChoices.Add(MainChoice);
		Dialog->Options.MainMesh = MainChoice->Locator;
		TestTrue(TEXT("A single target displays its identity"), Dialog->GetAnimationTargetText().EqualTo(MainChoice->Label));
		TestTrue(TEXT("A single target needs no dropdown"), Dialog->GetAnimationTargetPickerVisibility() == EVisibility::Collapsed);
		Dialog->CharacterMeshChoices.Add(MakeShared<FAnimGenOfflineCharacterMeshChoice>());
		TestTrue(TEXT("Multiple targets expose a dropdown"), Dialog->GetAnimationTargetPickerVisibility() == EVisibility::Visible);
		Dialog->SetCharacterSourceMode(EAnimGenOfflineCharacterSourceMode::SkeletalMesh);
		TestTrue(TEXT("Switching to a mesh clears component targets"), Dialog->CharacterMeshChoices.IsEmpty());
		Dialog->Options.SkeletalMeshPath = SourceMeshPath;
		Dialog->Options.RigSelection = EAnimGenOfflineRigSelection::Explicit;
		Dialog->Options.ControlRigAssetPath = FSoftObjectPath(TEXT("/AnimGenOffline/Tests/SourceFilter/MissingRig.MissingRig"));
		Dialog->Options.bSetupLayeredControlRig = false;
		Dialog->RefreshCharacterRigSelection();
		TestTrue(TEXT("Disabled Control Rig setup performs no asset resolution"), Dialog->CharacterRigStatus.IsEmpty());
		TestTrue(TEXT("Disabled Control Rig setup has no candidate assets"), Dialog->CompatibleControlRigAssets.IsEmpty());
		TestTrue(TEXT("Disabled Control Rig setup has no resolved asset"), Dialog->ResolvedControlRigAssetPath.IsNull());
		TestFalse(TEXT("Disabled Control Rig setup does not resolve the missing asset"), Dialog->bCharacterRigResolved);
		Dialog->Options.bSetupLayeredControlRig = true;
		Dialog->RefreshCharacterRigSelection();
		TestFalse(TEXT("Enabling Control Rig setup validates the explicit rig"), Dialog->CharacterRigStatus.IsEmpty());
		Dialog->Options.bSetupLayeredControlRig = false;
		Dialog->Options.ControlRigAssetPath.Reset();
		FAnimGenOfflineCharacterSettings ConfiguredSettings;
		ConfiguredSettings.Source = EAnimGenOfflineCharacterSource::ActorBlueprint;
		ConfiguredSettings.ActorClassPath = FSoftClassPath(AActor::StaticClass());
		Dialog->ApplyCharacterSettings(ConfiguredSettings);
		TestTrue(TEXT("Configured favorites display Blueprint source controls"), Dialog->CharacterSourceMode == EAnimGenOfflineCharacterSourceMode::Blueprint);
		TestTrue(TEXT("Configured favorites use Blueprint defaults"), Dialog->Options.Source == EAnimGenOfflineCharacterSource::ActorBlueprint);
		FAnimGenOfflineCharacterSettings LastConfirmedSettings = Dialog->CaptureCharacterSettings();
		LastConfirmedSettings.SkeletalMeshPath = SourceMeshPath;
		UserState->SetLastCharacterSettings(LastConfirmedSettings);
		UserState->SetCharacterSourceMode(EAnimGenOfflineCharacterSourceMode::LevelActor);
		const TSharedRef<SAnimGenOfflineAddCharacterDialog> ReopenedDialog = SNew(SAnimGenOfflineAddCharacterDialog);
		TestTrue(TEXT("Remembered Level Actor mode becomes Blueprint mode"), ReopenedDialog->CharacterSourceMode == EAnimGenOfflineCharacterSourceMode::Blueprint);
		TestTrue(TEXT("Removed Level Actor mode exposes Blueprint controls"), ReopenedDialog->BlueprintSourcePicker.IsValid());
		ReopenedDialog->SetCharacterSourceMode(EAnimGenOfflineCharacterSourceMode::Blueprint);
		TestTrue(TEXT("Separate Blueprint windows share the saved candidate cache"), Dialog->CharacterCandidateFilter == ReopenedDialog->CharacterCandidateFilter);
		UserState->SetLastCharacterSettings(LastConfirmedSettings, "PreviousBlueprintFavorite");
		UserState->SetCharacterSourceMode(EAnimGenOfflineCharacterSourceMode::SkeletalMesh);
		const TSharedRef<SAnimGenOfflineAddCharacterDialog> MeshDialog = SNew(SAnimGenOfflineAddCharacterDialog);
		TestFalse(TEXT("Mesh mode does not create the Blueprint candidate filter"), MeshDialog->CharacterCandidateFilter.IsValid());
		TestFalse(TEXT("Mesh mode does not create Blueprint picker controls"), MeshDialog->BlueprintSourcePicker.IsValid());
		TestTrue(TEXT("Reopening in mesh mode clears Blueprint favorite provenance"), MeshDialog->Options.CharacterFavoriteId.IsNone());
		TestFalse(TEXT("Reopening in another mode does not prepare the obsolete Blueprint"), MeshDialog->Options.PreparedCharacter.IsValid());
		TestTrue(TEXT("An obsolete configured actor cannot introduce a preparation error"), MeshDialog->CharacterSourceError.IsEmpty());
		MeshDialog->SetCharacterSourceMode(EAnimGenOfflineCharacterSourceMode::Blueprint);
		const TSharedPtr<SWidget> FirstBlueprintPicker = MeshDialog->BlueprintSourcePicker;
		TestTrue(TEXT("First Blueprint activation creates its picker"), FirstBlueprintPicker.IsValid());
		MeshDialog->SetCharacterSourceMode(EAnimGenOfflineCharacterSourceMode::SkeletalMesh);
		MeshDialog->SetCharacterSourceMode(EAnimGenOfflineCharacterSourceMode::Blueprint);
		TestTrue(TEXT("Returning to Blueprint mode reuses the picker"), MeshDialog->BlueprintSourcePicker == FirstBlueprintPicker);
		FPreviewScene PreviewScene{FPreviewScene::ConstructionValues().SetEditor(true).ShouldSimulatePhysics(false)};
		UWorld* World = PreviewScene.GetWorld();
		if (!World)
		{
			AddError(TEXT("UI preflight requires a preview world."));
			return false;
		}
		const TStrongObjectPtr<UBlueprint> BlueprintGuard(FKismetEditorUtilities::CreateBlueprint(
			AAnimGenOfflineCharacterTestActor::StaticClass(), GetTransientPackage(),
			MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), "UiModesBlueprint"), BPTYPE_Normal));
		UBlueprint* Blueprint = BlueprintGuard.Get();
		if (!Blueprint)
		{
			return false;
		}
		FKismetEditorUtilities::CompileBlueprint(Blueprint, EBlueprintCompileOptions::SkipGarbageCollection);
		UClass* ActorClass = Blueprint->GeneratedClass.Get();
		AAnimGenOfflineCharacterTestActor* DefaultActor = ActorClass ? Cast<AAnimGenOfflineCharacterTestActor>(ActorClass->GetDefaultObject()) : nullptr;
		USkeletalMeshComponent* DefaultBody = DefaultActor ? DefaultActor->MainBody.Get() : nullptr;
		if (!ActorClass || !DefaultBody)
		{
			AddError(TEXT("Blueprint UI checks require a compiled class-default mesh component."));
			return false;
		}
		DefaultBody->SetSkeletalMeshAsset(SourceMesh);
		AAnimGenOfflineCharacterTestActor* SourceActor = World->SpawnActor<AAnimGenOfflineCharacterTestActor>(ActorClass);
		if (!SourceActor)
		{
			return false;
		}
		USkeletalMeshComponent* SourceBody = SourceActor->MainBody.Get();
		if (!SourceBody || !SourceMesh)
		{
			AddError(TEXT("UI preflight requires a mesh fixture."));
			return false;
		}
		SourceBody->SetSkeletalMeshAsset(SourceMesh);
		SourceActor->InstancePayload = FInstancedStruct::Make<FAnimGenOfflineGeneratorComponentData>();
		SourceActor->InstancePayload.GetMutable<FAnimGenOfflineGeneratorComponentData>().AnimSequence =
			NewObject<UAnimSequence>(GetTransientPackage(), NAME_None, RF_Transient);
		Dialog->Options.Source = EAnimGenOfflineCharacterSource::ActorBlueprint;
		Dialog->Options.ActorClassPath = FSoftClassPath(SourceActor->GetClass());
		Dialog->Options.bSetupLayeredControlRig = false;
		Dialog->Options.ControlRigAssetPath.Reset();
		Dialog->Options.ForwardRetargeterPath.Reset();
		Dialog->Options.ReverseRetargeterPath.Reset();
		Dialog->PrepareCharacterSource();
		TestTrue(TEXT("Blueprint defaults ignore transient instance reconstruction diagnostics"), Dialog->GetCharacterValidationError().IsEmpty());
		TestTrue(TEXT("Default Blueprint settings have no reconstruction warning"), Dialog->GetCharacterWarningText().IsEmpty());
		TestTrue(TEXT("Usable Blueprint defaults allow Add Character"), Dialog->IsOkEnabled());
		TestTrue(TEXT("Usable Blueprint defaults display validation success"), Dialog->GetValidationSuccessVisibility() == EVisibility::Visible);
		Dialog->bInitializing = true;
		TestTrue(TEXT("Pending validation allows Add Character"), Dialog->IsOkEnabled());
		Dialog->bInitializing = false;
		Dialog->bAsyncInitialization = true;
		Dialog->Options.bSetupLayeredControlRig = true;
		Dialog->Options.RigSelection = EAnimGenOfflineRigSelection::FK;
		Dialog->InitializationStage = SAnimGenOfflineAddCharacterDialog::EInitializationStage::LoadRigs;
		Dialog->QueueCharacterInitialization(SAnimGenOfflineAddCharacterDialog::EInitializationStage::LoadRigs);
		for (int32 TickIndex = 0; TickIndex < 32 && Dialog->bInitializing; ++TickIndex)
		{
			Dialog->TickInitialization(0.0f);
		}
		TestFalse(TEXT("Async Blueprint defaults complete rig initialization"), Dialog->bInitializing);
		TestTrue(TEXT("Async Blueprint defaults resolve their requested FK rig"), Dialog->bCharacterRigResolved);
		TestTrue(TEXT("Async default preparation has no reconstruction diagnostics"), Dialog->GetCharacterValidationError().IsEmpty());
		TestTrue(TEXT("Async Blueprint defaults can be added after rig resolution"), Dialog->IsOkEnabled());
		Dialog->bAsyncInitialization = false;
		Dialog->Options.bSetupLayeredControlRig = false;
		int32 NumCreationCalls = 0;
		Dialog->OnAddCharacter.BindLambda([&NumCreationCalls](const FAnimGenOfflineAddCharacterOptions& Options)
		{
			++NumCreationCalls;
			return false;
		});
		Dialog->OnOkClicked();
		TestEqual(TEXT("Confirmation with Blueprint defaults invokes creation"), NumCreationCalls, 1);
		SourceActor->InstancePayload.Reset();
		Dialog->PrepareCharacterSource();
		TestTrue(TEXT("Repreparing Blueprint defaults retains clear diagnostics"), Dialog->GetCharacterValidationError().IsEmpty());
		TestTrue(TEXT("Reprepared Blueprint defaults can be added"), Dialog->IsOkEnabled());
		TestTrue(TEXT("Reprepared Blueprint defaults display validation success"), Dialog->GetValidationSuccessVisibility() == EVisibility::Visible);
		Dialog->Options.bSetupLayeredControlRig = true;
		Dialog->Options.RigSelection = EAnimGenOfflineRigSelection::Auto;
		Dialog->bCharacterRigResolved = true;
		Dialog->ResolvedControlRigAssetPath.Reset();
		TestTrue(TEXT("FK fallback is classified as a warning"), Dialog->GetCharacterWarningText().ToString().StartsWith(TEXT("Warning:")));
		TestTrue(TEXT("FK fallback does not block Add Character"), Dialog->IsOkEnabled());
		Dialog->bCharacterRigResolved = false;
		Dialog->Options.RigSelection = EAnimGenOfflineRigSelection::Explicit;
		Dialog->Options.ControlRigAssetPath = FSoftObjectPath(TEXT("/AnimGenOffline/Tests/SourceFilter/MissingRig.MissingRig"));
		Dialog->CharacterRigStatus = FText::FromString(TEXT("The selected Control Rig could not be loaded."));
		TestTrue(TEXT("An enabled rig validation error allows Add with a usable mesh"), Dialog->IsOkEnabled());
		TestTrue(TEXT("Rig errors hide validation success"), Dialog->GetValidationSuccessVisibility() == EVisibility::Collapsed);
		Dialog->bCharacterRigResolved = false;
		Dialog->Options.RigSelection = EAnimGenOfflineRigSelection::Explicit;
		Dialog->Options.ControlRigAssetPath.Reset();
		TestTrue(TEXT("An unselected rig allows Add with a usable mesh"), Dialog->IsOkEnabled());
		TestTrue(TEXT("An unresolved rig hides validation success"), Dialog->GetValidationSuccessVisibility() == EVisibility::Collapsed);
		Dialog->OnOkClicked();
		TestEqual(TEXT("Confirmation with rig issues invokes creation"), NumCreationCalls, 2);
		Dialog->Options.bSetupLayeredControlRig = false;
		TestTrue(TEXT("Disabled rig setup hides its stale validation error"), Dialog->GetCharacterValidationError().IsEmpty());
		Dialog->Options.ForwardRetargeterPath = FSoftObjectPath(TEXT("/AnimGenOffline/Tests/SourceFilter/MissingRetargeter.MissingRetargeter"));
		Dialog->RefreshRetargeterValidation();
		TestFalse(TEXT("Unverified override is explained before Add"), Dialog->RetargeterValidationDetail.IsEmpty());
		TestTrue(TEXT("Missing override allows confirmation with a usable mesh"), Dialog->IsOkEnabled());
		TestTrue(TEXT("Retargeter errors hide validation success"), Dialog->GetValidationSuccessVisibility() == EVisibility::Collapsed);
		Dialog->OnOkClicked();
		TestEqual(TEXT("Confirmation with retargeter issues invokes creation"), NumCreationCalls, 3);
		Dialog->Options.ForwardRetargeterPath.Reset();
		Dialog->RefreshRetargeterValidation();
		TestTrue(TEXT("Clearing an override restores valid confirmation"), Dialog->IsOkEnabled());
		DefaultBody->SetRelativeScale3D(FVector(2.0f, 1.0f, 1.0f));
		Dialog->PrepareCharacterSource();
		TestFalse(TEXT("Unsupported mesh transforms retain component validation errors"), Dialog->IsCharacterSourceReady());
		TestFalse(TEXT("Component diagnostics remain visible"), Dialog->GetCharacterValidationError().IsEmpty());
		TestTrue(TEXT("Component diagnostics allow Add with a usable mesh"), Dialog->IsOkEnabled());
		TestTrue(TEXT("Component errors hide validation success"), Dialog->GetValidationSuccessVisibility() == EVisibility::Collapsed);
		const TSharedPtr<FAnimGenOfflinePreparedCharacter> PreparedCharacter = Dialog->Options.PreparedCharacter;
		AActor* PreparedActor = PreparedCharacter ? PreparedCharacter->GetActor() : nullptr;
		USkeletalMeshComponent* PreparedBody = PreparedActor ? Dialog->Options.MainMesh.ResolveComponent(*PreparedActor) : nullptr;
		if (!PreparedBody)
		{
			AddError(TEXT("Confirmation checks require a live prepared component."));
			return false;
		}
		PreparedBody->SetSkeletalMeshAsset(nullptr);
		TestTrue(TEXT("A removed live mesh does not gate the Add request"), Dialog->IsOkEnabled());
		PreparedBody->SetSkeletalMeshAsset(SourceMesh);
		SourceMesh->SetSkeleton(nullptr);
		TestTrue(TEXT("Missing skeleton diagnostics do not gate the Add request"), Dialog->IsOkEnabled());
		SourceMesh->SetSkeleton(Skeleton);
		Dialog->Options.MainMesh = FAnimGenOfflineComponentLocator();
		TestTrue(TEXT("An unselected animation target does not gate the Add request"), Dialog->IsOkEnabled());
		DefaultBody->SetRelativeScale3D(FVector::OneVector);
		Dialog->PrepareCharacterSource();
		Dialog->bClosing = true;
		TestFalse(TEXT("Closing blocks confirmation even with a usable mesh"), Dialog->IsOkEnabled());
		Dialog->bClosing = false;
		Dialog->bAddingCharacter = true;
		TestFalse(TEXT("Reentrant creation blocks confirmation"), Dialog->IsOkEnabled());
		Dialog->bAddingCharacter = false;
		Dialog->SelectCharacterAsset(FAssetData());
		TestTrue(TEXT("Clearing the source removes stale validation errors"), Dialog->GetCharacterValidationError().IsEmpty());
		TestFalse(TEXT("Clearing the source blocks confirmation"), Dialog->IsOkEnabled());
		TestTrue(TEXT("Clearing the source removes stale warning text"), Dialog->GetCharacterWarningText().IsEmpty());
		return true;
	}
}

#endif
