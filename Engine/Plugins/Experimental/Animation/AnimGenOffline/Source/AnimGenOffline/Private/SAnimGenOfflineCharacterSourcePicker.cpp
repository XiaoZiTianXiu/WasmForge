// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SAnimGenOfflineAddCharacterDialog.h"
#include "AnimGenOfflineCharacterFavoriteStore.h"

#include "AnimGenOfflineCharacterCandidateFilter.h"
#include "AnimGenOfflineModule.h"
#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineCharacterFavoriteAsset.h"
#include "AnimGenOfflinePoseGenerator.h"
#include "AnimGenOfflineRetargeting.h"
#include "Retargeter/IKRetargeter.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Modules/ModuleManager.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Blueprint.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/Actor.h"
#include "Misc/PackageName.h"
#include "UObject/UObjectGlobals.h"
#include "PropertyCustomizationHelpers.h"
#include "DetailLayoutBuilder.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Layout/SBox.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Framework/Commands/UIAction.h"
#include "Styling/SlateColor.h"
#include "UObject/Class.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "AnimGenOfflineCharacterSourcePicker"

namespace UE::AnimGenOffline
{
	void SAnimGenOfflineAddCharacterDialog::PrepareCharacterSource()
	{
		if (bClosing || bApplyingCharacterSettings)
		{
			return;
		}
		if (bAsyncInitialization)
		{
			QueueCharacterInitialization(EInitializationStage::LoadCharacter);
			return;
		}
		ApplyPreparedCharacterSource();
	}

	void SAnimGenOfflineAddCharacterDialog::ApplyPreparedCharacterSource()
	{
		if (IsGarbageCollecting() || bClosing)
		{
			return;
		}
		const uint64 PreparationRequestRevision = InitializationRevision;
		TSharedPtr<FAnimGenOfflinePreparedCharacter> PreviousCharacter = MoveTemp(Options.PreparedCharacter);
		if (PreviousCharacter)
		{
			PreviousCharacter->Cancel();
		}
		if (bClosing || PreparationRequestRevision != InitializationRevision)
		{
			return;
		}
		if (CharacterPreparationTimer)
		{
			UnRegisterActiveTimer(CharacterPreparationTimer.ToSharedRef());
			CharacterPreparationTimer.Reset();
		}
		CharacterSourceError = FText::GetEmpty();
		bRetargetersValidated = false;
		Options.PreparedCharacter.Reset();
		AutomaticallySelectedMainMesh = FAnimGenOfflineComponentLocator();
		CharacterMeshChoices.Reset();
		if (Options.Source == EAnimGenOfflineCharacterSource::SkeletalMesh)
		{
			if (!bAdvancingInitialization)
			{
				RefreshCharacterRigSelection();
			}
			return;
		}
		if (Options.ActorClassPath.IsNull())
		{
			if (!bAdvancingInitialization)
			{
				RefreshCharacterRigSelection();
			}
			return;
		}
		const TSharedPtr<FAnimGenOfflinePreparedCharacter> PreparedCharacter = MakeShared<FAnimGenOfflinePreparedCharacter>();
		Options.PreparedCharacter = PreparedCharacter;
		PreparedCharacter->Prepare(CaptureCharacterSettings());
		if (bClosing || PreparationRequestRevision != InitializationRevision || PreparedCharacter != Options.PreparedCharacter)
		{
			return;
		}
		RefreshCharacterMeshChoices();
		if (!bInitializing && PreparedCharacter->GetState() == EAnimGenOfflinePreparationState::Pending)
		{
			CharacterPreparationTimer = RegisterActiveTimer(0.1f, FWidgetActiveTimerDelegate::CreateSP(this, &SAnimGenOfflineAddCharacterDialog::PollCharacterPreparation));
		}
	}

	EActiveTimerReturnType SAnimGenOfflineAddCharacterDialog::PollCharacterPreparation(double CurrentTime, float DeltaTime)
	{
		if (IsGarbageCollecting())
		{
			return EActiveTimerReturnType::Continue;
		}
		if (!Options.PreparedCharacter)
		{
			CharacterPreparationTimer.Reset();
			return EActiveTimerReturnType::Stop;
		}
		const uint64 PreparationRequestRevision = InitializationRevision;
		const TSharedPtr<FAnimGenOfflinePreparedCharacter> PreparedCharacter = Options.PreparedCharacter;
		if (!PreparedCharacter)
		{
			return EActiveTimerReturnType::Stop;
		}
		{
			TGuardValue<bool> AdvanceGuard(bAdvancingInitialization, true);
			PreparedCharacter->Refresh();
		}
		if (bClosing)
		{
			CancelInitialization();
			return EActiveTimerReturnType::Stop;
		}
		if (PreparationRequestRevision != InitializationRevision || PreparedCharacter != Options.PreparedCharacter)
		{
			return EActiveTimerReturnType::Continue;
		}
		if (PreparedCharacter->GetState() == EAnimGenOfflinePreparationState::Pending)
		{
			return EActiveTimerReturnType::Continue;
		}
		RefreshCharacterMeshChoices();
		CharacterPreparationTimer.Reset();
		return EActiveTimerReturnType::Stop;
	}

	void SAnimGenOfflineAddCharacterDialog::RefreshCharacterMeshChoices()
	{
		if (!bAdvancingInitialization && bAsyncInitialization && bInitializing &&
			((bInitializationRestartQueued && QueuedInitializationStage == EInitializationStage::LoadCharacter) ||
			InitializationStage <= EInitializationStage::ApplyCharacter))
		{
			RefreshCharacterRigSelection();
			return;
		}
		CharacterMeshChoices.Reset();
		if (!Options.PreparedCharacter)
		{
			if (!bAdvancingInitialization)
			{
				RefreshCharacterRigSelection();
			}
			return;
		}
		if (AreInitializationMeshesCompiling())
		{
			return;
		}
		CharacterMeshChoices = Options.PreparedCharacter->GetMeshChoices();
		const bool bMissingAnimationTarget = HasMissingAnimationTarget();
		if (!bMissingAnimationTarget && CharacterMeshChoices.Num() == 1 && CharacterMeshChoices[0])
		{
			Options.MainMesh = CharacterMeshChoices[0]->Locator;
			AutomaticallySelectedMainMesh = Options.MainMesh;
		}
		else if (!bMissingAnimationTarget && CharacterMeshChoices.Num() > 1 &&
			(Options.MainMesh.IsEmpty() || Options.MainMesh == AutomaticallySelectedMainMesh))
		{
			UClass* GeneratorClass = SelectedClass.Get();
			const UAnimGenOfflinePoseGenerator* Generator = GeneratorClass ? GeneratorClass->GetDefaultObject<UAnimGenOfflinePoseGenerator>() : nullptr;
			const FSoftObjectPath GenerationMeshPath = Generator ? Generator->GetGenerationSkeletalMeshPath() : FSoftObjectPath();
			USkeletalMesh* GenerationMesh = Cast<USkeletalMesh>(bAsyncInitialization ? GenerationMeshPath.ResolveObject() : GenerationMeshPath.TryLoad());
			Options.MainMesh = Options.PreparedCharacter->GetRecommendedMainMesh(GenerationMesh && !GenerationMesh->IsCompiling() ? GenerationMesh : nullptr);
			AutomaticallySelectedMainMesh = Options.MainMesh;
		}
		AActor* PreparedActor = Options.PreparedCharacter->GetActor();
		USkeletalMeshComponent* Component = PreparedActor ? Options.MainMesh.ResolveComponent(*PreparedActor) : nullptr;
		Options.SkeletalMeshPath = Component ? FSoftObjectPath(Component->GetSkeletalMeshAsset()) : FSoftObjectPath();
		if (MainMeshCombo)
		{
			MainMeshCombo->RefreshOptions();
		}
		if (!bAdvancingInitialization)
		{
			RefreshCharacterRigSelection();
		}
	}

	bool SAnimGenOfflineAddCharacterDialog::HasMissingAnimationTarget() const
	{
		if (Options.Source == EAnimGenOfflineCharacterSource::SkeletalMesh || Options.MainMesh.IsEmpty() || !Options.PreparedCharacter)
		{
			return false;
		}
		const EAnimGenOfflinePreparationState State = Options.PreparedCharacter->GetState();
		if (State != EAnimGenOfflinePreparationState::Ready && State != EAnimGenOfflinePreparationState::Unsupported)
		{
			return false;
		}
		for (const TSharedPtr<FAnimGenOfflineCharacterMeshChoice>& Choice : Options.PreparedCharacter->GetMeshChoices())
		{
			if (Choice && Choice->Locator == Options.MainMesh)
			{
				return false;
			}
		}
		return true;
	}

	bool SAnimGenOfflineAddCharacterDialog::HasCharacterSourceSelection() const
	{
		return Options.Source == EAnimGenOfflineCharacterSource::SkeletalMesh
			? !Options.SkeletalMeshPath.IsNull()
			: !Options.ActorClassPath.IsNull();
	}

	bool SAnimGenOfflineAddCharacterDialog::IsCharacterSourceReady() const
	{
		if (!CharacterSourceError.IsEmpty())
		{
			return false;
		}
		if (Options.Source == EAnimGenOfflineCharacterSource::SkeletalMesh)
		{
			return FavoriteEnvironment && !Options.SkeletalMeshPath.IsNull() && FavoriteEnvironment->IsAssetAvailable(Options.SkeletalMeshPath, true);
		}
		if (!Options.PreparedCharacter || Options.PreparedCharacter->GetState() != EAnimGenOfflinePreparationState::Ready || Options.MainMesh.IsEmpty())
		{
			return false;
		}
		for (const TSharedPtr<FAnimGenOfflineCharacterMeshChoice>& Choice : CharacterMeshChoices)
		{
			if (Choice && Choice->Locator == Options.MainMesh)
			{
				return Choice->bCanGenerate;
			}
		}
		return false;
	}

	AActor* SAnimGenOfflineAddCharacterDialog::GetPreparedCharacterActor() const
	{
		return Options.PreparedCharacter ? Options.PreparedCharacter->GetActor() : nullptr;
	}

	void SAnimGenOfflineAddCharacterDialog::SynchronizeSavedFavoriteSettings(FName FavoriteId)
	{
		UAnimGenOfflineCharacterFavoriteAsset* Asset = FavoriteStore ? FavoriteStore->LoadFavoriteAsset(FavoriteId) : nullptr;
		if (!Asset)
		{
			return;
		}
		FAnimGenOfflineCharacterSettings Saved = Asset->Favorite.Settings;
		Options.MainMesh = Saved.MainMesh;
		Options.ActorClassPath = Saved.ActorClassPath;
		Options.SkeletalMeshPath = Saved.SkeletalMeshPath;
	}

	void SAnimGenOfflineAddCharacterDialog::SynchronizeCharacterSourceMode()
	{
		CharacterSourceMode = Options.Source == EAnimGenOfflineCharacterSource::SkeletalMesh ? EAnimGenOfflineCharacterSourceMode::SkeletalMesh : EAnimGenOfflineCharacterSourceMode::Blueprint;
		EnsureBlueprintSourcePicker();
		if (UAnimGenOfflineEditorUserState* UserState = bAdvancingInitialization ? nullptr : GetMutableDefault<UAnimGenOfflineEditorUserState>())
		{
			UserState->SetCharacterSourceMode(CharacterSourceMode);
			UserState->SaveConfig();
		}
	}

	void SAnimGenOfflineAddCharacterDialog::SetCharacterSourceMode(EAnimGenOfflineCharacterSourceMode SourceMode)
	{
		if (SourceMode == EAnimGenOfflineCharacterSourceMode::LevelActor)
		{
			SourceMode = EAnimGenOfflineCharacterSourceMode::Blueprint;
		}
		if (CharacterSourceMode == SourceMode)
		{
			return;
		}
		SelectedFavorite.Reset();
		if (FavoriteTileView)
		{
			FavoriteTileView->ClearSelection();
		}
		Options.CharacterFavoriteId = NAME_None;
		Options.ActorClassPath.Reset();
		Options.MainMesh = FAnimGenOfflineComponentLocator();
		Options.SkeletalMeshPath.Reset();
		Options.ControlRigAssetPath.Reset();
		Options.ForwardRetargeterPath.Reset();
		Options.ReverseRetargeterPath.Reset();
		CharacterSourceMode = SourceMode;
		EnsureBlueprintSourcePicker();
		Options.Source = SourceMode == EAnimGenOfflineCharacterSourceMode::SkeletalMesh ?
			EAnimGenOfflineCharacterSource::SkeletalMesh : EAnimGenOfflineCharacterSource::ActorBlueprint;
		Options.RigSelection = SourceMode == EAnimGenOfflineCharacterSourceMode::SkeletalMesh ? EAnimGenOfflineRigSelection::Legacy : EAnimGenOfflineRigSelection::Auto;
		if (SourceMode == EAnimGenOfflineCharacterSourceMode::SkeletalMesh)
		{
			const TSharedPtr<FAnimGenOfflineGeneratorPickerItem> SelectedItem = GetSelectedItem();
			Options.SkeletalMeshPath = SelectedItem ? SelectedItem->SkeletalMeshPath : FSoftObjectPath();
			Options.ControlRigAssetPath = SelectedItem ? SelectedItem->ControlRigAssetPath : FSoftObjectPath();
		}
		if (UAnimGenOfflineEditorUserState* UserState = bAdvancingInitialization ? nullptr : GetMutableDefault<UAnimGenOfflineEditorUserState>())
		{
			UserState->SetCharacterSourceMode(SourceMode);
			UserState->SaveConfig();
		}
		PrepareCharacterSource();
	}

	FText SAnimGenOfflineAddCharacterDialog::GetCharacterSourceModeText() const
	{
		switch (CharacterSourceMode)
		{
		case EAnimGenOfflineCharacterSourceMode::Blueprint:
			return LOCTEXT("BlueprintSource", "Blueprint");
		default:
			return LOCTEXT("MeshSource", "Skeletal Mesh");
		}
	}

	TSharedRef<SWidget> SAnimGenOfflineAddCharacterDialog::MakeCharacterSourceMenu()
	{
		FMenuBuilder MenuBuilder(true, nullptr);
		const EAnimGenOfflineCharacterSourceMode SourceModes[] = {
			EAnimGenOfflineCharacterSourceMode::SkeletalMesh, EAnimGenOfflineCharacterSourceMode::Blueprint};
		const FText Labels[] = {LOCTEXT("MeshSource", "Skeletal Mesh"), LOCTEXT("BlueprintSource", "Blueprint")};
		const FText Hints[] = {LOCTEXT("MeshSourceHint", "Create a new character from a skeletal mesh."),
			LOCTEXT("BlueprintSourceHint", "Create a new character using Blueprint defaults.")};
		for (int32 SourceIndex = 0; SourceIndex < UE_ARRAY_COUNT(SourceModes); ++SourceIndex)
		{
			const EAnimGenOfflineCharacterSourceMode SourceMode = SourceModes[SourceIndex];
			MenuBuilder.AddMenuEntry(Labels[SourceIndex], Hints[SourceIndex], FSlateIcon(),
				FUIAction(FExecuteAction::CreateSP(this, &SAnimGenOfflineAddCharacterDialog::SetCharacterSourceMode, SourceMode),
					FCanExecuteAction(), FIsActionChecked::CreateLambda([this, SourceMode]()
					{
						return CharacterSourceMode == SourceMode;
					})), NAME_None, EUserInterfaceActionType::RadioButton);
		}
		return MenuBuilder.MakeWidget();
	}

	void SAnimGenOfflineAddCharacterDialog::SelectCharacterAsset(const FAssetData& Asset)
	{
		SelectedFavorite.Reset();
		if (FavoriteTileView)
		{
			FavoriteTileView->ClearSelection();
		}
		Options.CharacterFavoriteId = NAME_None;
		Options.ForwardRetargeterPath.Reset();
		Options.ReverseRetargeterPath.Reset();
		Options.MainMesh = FAnimGenOfflineComponentLocator();
		Options.ActorClassPath.Reset();
		Options.SkeletalMeshPath.Reset();
		if (CharacterSourceMode == EAnimGenOfflineCharacterSourceMode::Blueprint)
		{
			Options.Source = EAnimGenOfflineCharacterSource::ActorBlueprint;
			Options.RigSelection = EAnimGenOfflineRigSelection::Auto;
			Options.ControlRigAssetPath.Reset();
			if (Asset.IsValid() && bAsyncInitialization)
			{
				const FString GeneratedClassPath = FPackageName::ExportTextPathToObjectPath(Asset.GetTagValueRef<FString>("GeneratedClass"));
				Options.ActorClassPath = FSoftClassPath(GeneratedClassPath.IsEmpty() ? Asset.GetSoftObjectPath().ToString() + TEXT("_C") : GeneratedClassPath);
			}
			else
			{
				UBlueprint* Blueprint = Asset.IsValid() ? Cast<UBlueprint>(Asset.GetAsset()) : nullptr;
				if (Blueprint && Blueprint->GeneratedClass && Blueprint->GeneratedClass->IsChildOf(AActor::StaticClass()))
				{
					Options.ActorClassPath = FSoftClassPath(Blueprint->GeneratedClass);
				}
			}
		}
		else
		{
			Options.Source = EAnimGenOfflineCharacterSource::SkeletalMesh;
			Options.SkeletalMeshPath = Asset.GetSoftObjectPath();
		}
		if (bAsyncInitialization && Asset.IsValid())
		{
			RestartCharacterInitialization(CaptureCharacterSettings(), NAME_None);
			return;
		}
		PrepareCharacterSource();
		if (CharacterSourceMode == EAnimGenOfflineCharacterSourceMode::Blueprint && Asset.IsValid() && Options.ActorClassPath.IsNull())
		{
			CharacterSourceError = LOCTEXT("InvalidCharacterBlueprint", "Choose a Blueprint with an Actor parent class.");
		}
	}

	FText SAnimGenOfflineAddCharacterDialog::GetAnimationTargetText() const
	{
		for (const TSharedPtr<FAnimGenOfflineCharacterMeshChoice>& Choice : CharacterMeshChoices)
		{
			if (Choice && Choice->Locator == Options.MainMesh)
			{
				return Choice->Label;
			}
		}
		return LOCTEXT("ChooseAnimationTarget", "Select a skeletal mesh component");
	}

	FText SAnimGenOfflineAddCharacterDialog::GetCharacterSourceStatusText() const
	{
		if (bInitializing)
		{
			return FText::GetEmpty();
		}
		if (!CharacterSourceError.IsEmpty())
		{
			return CharacterSourceError;
		}
		if (HasMissingAnimationTarget())
		{
			return LOCTEXT("SavedAnimationTargetMissing", "Saved animation target no longer exists. Select a replacement Animation Target.");
		}
		if (Options.PreparedCharacter)
		{
			if (Options.PreparedCharacter->GetState() == EAnimGenOfflinePreparationState::Pending)
			{
				return LOCTEXT("PreparingCharacter", "Preparing character...");
			}
			if (!Options.PreparedCharacter->GetError().IsEmpty())
			{
				return Options.PreparedCharacter->GetError();
			}
		}
		bool bHasSupportedTarget = false;
		for (const TSharedPtr<FAnimGenOfflineCharacterMeshChoice>& Choice : CharacterMeshChoices)
		{
			if (!Choice)
			{
				continue;
			}
			if (Choice->Locator == Options.MainMesh)
			{
				if (!Choice->Error.IsEmpty())
				{
					return Choice->Error;
				}
				return FText::GetEmpty();
			}
			bHasSupportedTarget |= Choice->bCanGenerate;
		}
		if (Options.PreparedCharacter && Options.PreparedCharacter->GetState() == EAnimGenOfflinePreparationState::Ready && !CharacterMeshChoices.IsEmpty())
		{
			return bHasSupportedTarget
				? LOCTEXT("AnimationTargetRequired", "This actor has multiple skeletal meshes. Choose which Animation Target should receive generated animation.")
				: LOCTEXT("NoSupportedAnimationTarget", "This actor has no supported Animation Target. Select a component above to see why it cannot receive generated animation.");
		}
		return FText::GetEmpty();
	}

	EVisibility SAnimGenOfflineAddCharacterDialog::GetAnimationTargetPickerVisibility() const
	{
		return Options.Source != EAnimGenOfflineCharacterSource::SkeletalMesh && !CharacterMeshChoices.IsEmpty() &&
			(CharacterMeshChoices.Num() > 1 || HasMissingAnimationTarget()) ? EVisibility::Visible : EVisibility::Collapsed;
	}

	void SAnimGenOfflineAddCharacterDialog::RefreshRetargeterValidation()
	{
		bRetargetersValidated = false;
		RetargeterValidationError = FText::GetEmpty();
		if (bAsyncInitialization)
		{
			if (!bApplyingCharacterSettings && !bClosing)
			{
				QueueCharacterInitialization(EInitializationStage::LoadRigs);
			}
			return;
		}
		ValidateSelectedRetargeters();
	}

	void SAnimGenOfflineAddCharacterDialog::ValidateSelectedRetargeters()
	{
		RetargeterValidationError = FText::GetEmpty();
		RetargeterValidationDetail = FText::GetEmpty();
		bRetargetersValidated = true;
		RetargeterValidationState = ECharacterValidationState::Unverified;
		if (!HasCharacterSourceSelection())
		{
			RetargeterValidationState = ECharacterValidationState::NotApplicable;
			RetargeterValidationDetail = LOCTEXT("RetargetWaitingForCharacter", "Select a character source to validate retargeting.");
			return;
		}
		UClass* GeneratorClass = SelectedClass.Get();
		const UAnimGenOfflinePoseGenerator* Generator = GeneratorClass ? GeneratorClass->GetDefaultObject<UAnimGenOfflinePoseGenerator>() : nullptr;
		const FSoftObjectPath GenerationMeshPath = Generator ? Generator->GetGenerationSkeletalMeshPath() : FSoftObjectPath();
		const FSoftObjectPath OverridePaths[] = {Options.ForwardRetargeterPath, Options.ReverseRetargeterPath};
		const bool bHasOverrides = !OverridePaths[0].IsNull() || !OverridePaths[1].IsNull();
		if (!Generator || GenerationMeshPath.IsNull())
		{
			RetargeterValidationState = bHasOverrides ? ECharacterValidationState::Unverified : ECharacterValidationState::NotApplicable;
			RetargeterValidationDetail = bHasOverrides
				? LOCTEXT("RetargetGeneratorMeshUnknown", "Retargeter overrides cannot be verified because the pose generator has no fixed generation mesh.")
				: LOCTEXT("RetargetGeneratorMeshNotRequired", "The selected pose generator does not require retargeting from a fixed generation mesh.");
			return;
		}
		USkeletalMesh* GenerationMesh = Cast<USkeletalMesh>(GenerationMeshPath.TryLoad());
		USkeletalMesh* CharacterMesh = GetCharacterValidationMesh();
		if (!CharacterMesh)
		{
			CharacterMesh = Cast<USkeletalMesh>(Options.SkeletalMeshPath.TryLoad());
		}
		if (!GenerationMesh || !CharacterMesh || !GenerationMesh->GetSkeleton() || !CharacterMesh->GetSkeleton())
		{
			RetargeterValidationError = LOCTEXT("RetargetMeshUnavailable", "The generation or character skeletal mesh could not be loaded to validate retargeting.");
			return;
		}
		for (int32 DirectionIndex = 0; DirectionIndex < UE_ARRAY_COUNT(OverridePaths); ++DirectionIndex)
		{
			const FSoftObjectPath& OverridePath = OverridePaths[DirectionIndex];
			if (OverridePath.IsNull())
			{
				continue;
			}
			const UIKRetargeter* Retargeter = Cast<UIKRetargeter>(OverridePath.TryLoad());
			if (!Retargeter)
			{
				RetargeterValidationError = FText::Format(LOCTEXT("RetargeterUnavailable", "Retargeter '{0}' could not be loaded. Select another asset or clear the override."), FText::FromString(OverridePath.GetAssetName()));
				return;
			}
			if (!ValidateRetargetMeshes(*Retargeter, DirectionIndex == 0 ? *GenerationMesh : *CharacterMesh,
				DirectionIndex == 0 ? *CharacterMesh : *GenerationMesh, RetargeterValidationError) ||
				!ValidateRetargetProcessor(*Retargeter, DirectionIndex == 0 ? *GenerationMesh : *CharacterMesh,
					DirectionIndex == 0 ? *CharacterMesh : *GenerationMesh, RetargeterValidationError))
			{
				return;
			}
		}
		const bool bNeedsAutomatic = OverridePaths[0].IsNull() || OverridePaths[1].IsNull();
		if (!bNeedsAutomatic || (FAnimGenOfflineEditorHelpers::AreSkeletonsCompatible(CharacterMesh->GetSkeleton(), GenerationMesh->GetSkeleton()) &&
			CanUseReferencePoseDirectly(GenerationMesh->GetRefSkeleton(), CharacterMesh->GetRefSkeleton())))
		{
			RetargeterValidationState = ECharacterValidationState::Passed;
			RetargeterValidationDetail = bHasOverrides
				? LOCTEXT("SelectedRetargetersValid", "The selected retargeters passed hierarchy, processor, and reference pose checks.")
				: LOCTEXT("RetargetNotNeeded", "The generation and character skeletons and reference poses are compatible, so retargeting is not required.");
			return;
		}
		FAnimGenOfflineRetargetCache* Cache = FAnimGenOfflineModule::GetRetargetCache();
		if (!Cache)
		{
			RetargeterValidationDetail = LOCTEXT("RetargetCacheUnavailable", "Automatic retargeting cannot be verified because the retargeting service is unavailable.");
			return;
		}
		const FAnimGenOfflineRetargetPair* Pair = Cache->GetOrBuild(GenerationMesh, CharacterMesh, Generator->GetRetargetChainPatches());
		if (!Pair || !Pair->bIsValid)
		{
			RetargeterValidationError = Pair ? Pair->FailureReason : LOCTEXT("AutomaticRetargetMeshesUnavailable", "Automatic retargeters could not be built for the selected meshes.");
			return;
		}
		const UIKRetargeter* AutomaticRetargeters[] = {Pair->ForwardRetargeter.Get(), Pair->ReverseRetargeter.Get()};
		for (int32 DirectionIndex = 0; DirectionIndex < UE_ARRAY_COUNT(AutomaticRetargeters); ++DirectionIndex)
		{
			if (!OverridePaths[DirectionIndex].IsNull())
			{
				continue;
			}
			const UIKRetargeter* Retargeter = AutomaticRetargeters[DirectionIndex];
			if (!Retargeter)
			{
				RetargeterValidationError = LOCTEXT("AutomaticRetargeterMissing", "A required automatic retargeter could not be created.");
				return;
			}
			const USkeletalMesh& SourceMesh = DirectionIndex == 0 ? *GenerationMesh : *CharacterMesh;
			const USkeletalMesh& TargetMesh = DirectionIndex == 0 ? *CharacterMesh : *GenerationMesh;
			if (!ValidateRetargetMeshes(*Retargeter, SourceMesh, TargetMesh, RetargeterValidationError) ||
				!ValidateRetargetProcessor(*Retargeter, SourceMesh, TargetMesh, RetargeterValidationError))
			{
				return;
			}
		}
		RetargeterValidationState = ECharacterValidationState::Passed;
		RetargeterValidationDetail = LOCTEXT("AutomaticRetargetersValidated", "Automatic retargeters were generated and their required directions passed hierarchy, processor, and reference pose checks.");
	}

	SAnimGenOfflineAddCharacterDialog::ECharacterRigStatusSeverity SAnimGenOfflineAddCharacterDialog::GetCharacterRigStatusSeverity() const
	{
		if (bCharacterRigResolved || !IsCharacterSourceReady())
		{
			return ECharacterRigStatusSeverity::Information;
		}
		if (Options.RigSelection == EAnimGenOfflineRigSelection::Auto && CompatibleControlRigAssets.Num() > 1)
		{
			return ECharacterRigStatusSeverity::Warning;
		}
		if (Options.RigSelection == EAnimGenOfflineRigSelection::Explicit && Options.ControlRigAssetPath.IsNull())
		{
			return ECharacterRigStatusSeverity::Information;
		}
		return ECharacterRigStatusSeverity::Error;
	}

	FText SAnimGenOfflineAddCharacterDialog::GetCharacterValidationError() const
	{
		FText SourceError = GetCharacterSourceStatusText();
		if (Options.PreparedCharacter && Options.PreparedCharacter->GetState() == EAnimGenOfflinePreparationState::Pending)
		{
			SourceError = FText::GetEmpty();
		}
		FText RigError;
		if (Options.bSetupLayeredControlRig)
		{
			if (!bCharacterRigResolved && GetCharacterRigStatusSeverity() == ECharacterRigStatusSeverity::Error)
			{
				RigError = CharacterRigStatus;
			}
		}
		const FText Errors[] = {SourceError, RigError, RetargeterValidationError};
		FText CombinedErrors;
		for (const FText& Error : Errors)
		{
			if (Error.IsEmpty() || (Error.EqualTo(SourceError) && !CombinedErrors.IsEmpty()))
			{
				continue;
			}
			CombinedErrors = CombinedErrors.IsEmpty() ? Error : FText::Format(LOCTEXT("CombineCharacterErrors", "{0}\n\n{1}"), CombinedErrors, Error);
		}
		return CombinedErrors.IsEmpty() ? CombinedErrors : FText::Format(LOCTEXT("CharacterErrorPrefix", "Error: {0}"), CombinedErrors);
	}

	FText SAnimGenOfflineAddCharacterDialog::GetCharacterWarningText() const
	{
		FText RigWarning;
		if (Options.bSetupLayeredControlRig && GetCharacterRigStatusSeverity() == ECharacterRigStatusSeverity::Warning)
		{
			RigWarning = FText::Format(LOCTEXT("CharacterRigWarning", "Warning: {0}"), CharacterRigStatus);
		}
		else if (IsCharacterSourceReady() && Options.bSetupLayeredControlRig && bCharacterRigResolved &&
			Options.RigSelection == EAnimGenOfflineRigSelection::Auto && ResolvedControlRigAssetPath.IsNull())
		{
			RigWarning = !RefusedControlRigWarning.IsEmpty() ? RefusedControlRigWarning :
				LOCTEXT("FKFallbackWarning", "Warning: Auto will use FK bone controls because no compatible character Control Rig was found. Select Manual Asset for a rig with IK controls.");
		}
		if (SelectedClass.IsValid() && bRetargetersValidated && RetargeterValidationState == ECharacterValidationState::Unverified && !RetargeterValidationDetail.IsEmpty())
		{
			RigWarning = RigWarning.IsEmpty() ? RetargeterValidationDetail :
				FText::Format(LOCTEXT("CombineCharacterWarnings", "{0}\n\n{1}"), RigWarning, RetargeterValidationDetail);
		}
		return RigWarning;
	}

	TSharedRef<SWidget> SAnimGenOfflineAddCharacterDialog::MakeCharacterSourcePicker()
	{
		const TSharedRef<SWidget> SourcePicker = MakeDetailsCategory(LOCTEXT("CharacterSource", "Character Source"),
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				MakeDetailsRow(LOCTEXT("SourceMode", "Source"), SNew(SComboButton)
					.OnGetMenuContent(this, &SAnimGenOfflineAddCharacterDialog::MakeCharacterSourceMenu)
					.ButtonContent()
					[
						SNew(STextBlock).Font(IDetailLayoutBuilder::GetDetailFont())
						.Text(this, &SAnimGenOfflineAddCharacterDialog::GetCharacterSourceModeText)
					])
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SBox).Visibility_Lambda([this]()
				{
					return CharacterSourceMode == EAnimGenOfflineCharacterSourceMode::SkeletalMesh ? EVisibility::Visible : EVisibility::Collapsed;
				})
				[
					MakeSkeletalMeshPicker()
				]
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SAssignNew(BlueprintSourceContainer, SBox)
				.Visibility_Lambda([this]()
				{
					return CharacterSourceMode == EAnimGenOfflineCharacterSourceMode::Blueprint ? EVisibility::Visible : EVisibility::Collapsed;
				})
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SBox).Visibility_Lambda([this]()
				{
					return Options.Source != EAnimGenOfflineCharacterSource::SkeletalMesh && !CharacterMeshChoices.IsEmpty() ? EVisibility::Visible : EVisibility::Collapsed;
				})
				[
					MakeDetailsRow(LOCTEXT("AnimationTarget", "Animation Target"), SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight()
						[
							SNew(STextBlock).Font(IDetailLayoutBuilder::GetDetailFont())
							.Text(this, &SAnimGenOfflineAddCharacterDialog::GetAnimationTargetText)
							.Visibility_Lambda([this]()
							{
								return CharacterMeshChoices.Num() == 1 && !HasMissingAnimationTarget() ? EVisibility::Visible : EVisibility::Collapsed;
							})
						]
						+ SVerticalBox::Slot().AutoHeight()
						[
							SAssignNew(MainMeshCombo, SComboBox<TSharedPtr<FAnimGenOfflineCharacterMeshChoice>>)
							.OptionsSource(&CharacterMeshChoices)
							.Visibility(this, &SAnimGenOfflineAddCharacterDialog::GetAnimationTargetPickerVisibility)
							.OnGenerateWidget_Lambda([](TSharedPtr<FAnimGenOfflineCharacterMeshChoice> Choice)
							{
								return SNew(STextBlock).Font(IDetailLayoutBuilder::GetDetailFont())
									.Text(Choice ? Choice->Label : FText::GetEmpty()).ToolTipText(Choice ? Choice->Error : FText::GetEmpty());
							})
							.OnSelectionChanged_Lambda([this](TSharedPtr<FAnimGenOfflineCharacterMeshChoice> Choice, ESelectInfo::Type SelectInfo)
							{
								if (Choice && (!HasMissingAnimationTarget() || !Choice->Locator.IsEmpty()))
								{
									Options.MainMesh = Choice->Locator;
									AutomaticallySelectedMainMesh = FAnimGenOfflineComponentLocator();
									RefreshCharacterMeshChoices();
								}
							})
							[
								SNew(STextBlock).Font(IDetailLayoutBuilder::GetDetailFont())
								.Text(this, &SAnimGenOfflineAddCharacterDialog::GetAnimationTargetText)
							]
						])
				]
			]);
		EnsureBlueprintSourcePicker();
		return SourcePicker;
	}

	void SAnimGenOfflineAddCharacterDialog::EnsureBlueprintSourcePicker()
	{
		if (bClosing || CharacterSourceMode != EAnimGenOfflineCharacterSourceMode::Blueprint || !BlueprintSourceContainer)
		{
			return;
		}
		if (!BlueprintSourcePicker)
		{
			CharacterCandidateFilter = FModuleManager::GetModuleChecked<FAnimGenOfflineModule>("AnimGenOffline").GetCharacterCandidateFilter();
			BlueprintSourcePicker = MakeBlueprintSourcePicker();
		}
		BlueprintSourceContainer->SetContent(BlueprintSourcePicker.ToSharedRef());
	}

	TSharedRef<SWidget> SAnimGenOfflineAddCharacterDialog::MakeBlueprintSourcePicker()
	{
		return SNew(SVerticalBox).Visibility_Lambda([this]()
		{
			return CharacterSourceMode == EAnimGenOfflineCharacterSourceMode::Blueprint ? EVisibility::Visible : EVisibility::Collapsed;
		})
		+ SVerticalBox::Slot().AutoHeight()
		[
			MakeDetailsRow(LOCTEXT("ShowAllBlueprints", "Show All"), SNew(SCheckBox)
				.IsChecked_Lambda([this]()
				{
					return bShowAllCharacterBlueprints ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
				})
				.OnCheckStateChanged_Lambda([this](ECheckBoxState State)
				{
					bShowAllCharacterBlueprints = State == ECheckBoxState::Checked;
				})
				.ToolTipText(LOCTEXT("ShowAllBlueprintsHint", "Show all Actor Blueprints, including characters with dynamically assigned meshes.")))
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			MakeDetailsRow(LOCTEXT("BlueprintAsset", "Blueprint"), SNew(SObjectPropertyEntryBox)
				.AllowedClass(UBlueprint::StaticClass()).DisplayThumbnail(false)
				.AllowCreate(false)
				.OnShouldFilterAsset_Lambda([this](const FAssetData& Asset)
				{
					if (bClosing || CharacterSourceMode != EAnimGenOfflineCharacterSourceMode::Blueprint || !CharacterCandidateFilter)
					{
						return true;
					}
					if (bShowAllCharacterBlueprints)
					{
						return !CharacterCandidateFilter->IsActorBlueprint(Asset);
					}
					CharacterCandidateFilter->RebuildIfNeeded(FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get());
					return !CharacterCandidateFilter->IsLikelyCharacter(Asset);
				})
				.ObjectPath_Lambda([this]()
				{
					FString Path = Options.ActorClassPath.ToString();
					Path.RemoveFromEnd(TEXT("_C"));
					return Path;
				})
				.OnObjectChanged_Lambda([this](const FAssetData& Asset)
				{
					if (!bClosing && CharacterSourceMode == EAnimGenOfflineCharacterSourceMode::Blueprint)
					{
						SelectCharacterAsset(Asset);
					}
				}))
		];
	}
}

#undef LOCTEXT_NAMESPACE
