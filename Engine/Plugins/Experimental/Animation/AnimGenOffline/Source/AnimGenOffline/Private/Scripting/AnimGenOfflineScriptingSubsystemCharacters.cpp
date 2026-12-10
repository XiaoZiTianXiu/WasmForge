// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineScriptingSubsystem.h"

#include "AnimGenOfflineAnimTrajectoryBatchImporter.h"
#include "AnimGenOfflineCharacterFavoriteAsset.h"
#include "AnimGenOfflineCharacterFavoriteStore.h"
#include "AnimGenOfflineCharacterFavoriteUsageStore.h"
#include "AnimGenOfflineCharacterRigSelection.h"
#include "AnimGenOfflineCharacterSource.h"
#include "AnimGenOfflineComponentLocator.h"
#include "AnimGenOfflineControlRigAuthoring.h"
#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineEditorSettings.h"
#include "AnimGenOfflineGenerationManager.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineGeneratorTrack.h"
#include "AnimGenOfflineImportedTrajectoryGenerator.h"
#include "AnimGenOfflineLog.h"
#include "AnimGenOfflineMenuActions.h"
#include "AnimGenOfflineModule.h"
#include "AnimGenOfflinePoseGenerator.h"
#include "AnimGenOfflineRegistry.h"
#include "AnimGenOfflineSplineActor.h"
#include "Animation/AnimSequence.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "Components/SkeletalMeshComponent.h"
#include "Containers/Set.h"
#include "ControlRig.h"
#include "CoreGlobals.h"
#include "Engine/SkeletalMesh.h"
#include "Factories/Factory.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/Actor.h"
#include "IAssetTools.h"
#include "ISequencer.h"
#include "LevelSequence.h"
#include "LevelSequenceEditorBlueprintLibrary.h"
#include "Logging/StructuredLog.h"
#include "Math/Color.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/FeedbackContext.h"
#include "Misc/FrameRate.h"
#include "Misc/Guid.h"
#include "Misc/NamePermissionList.h"
#include "Misc/Optional.h"
#include "Misc/PackageName.h"
#include "Misc/StringBuilder.h"
#include "Modules/ModuleManager.h"
#include "MovieScene.h"
#include "MovieSceneBinding.h"
#include "MovieSceneFolder.h"
#include "MovieScenePossessable.h"
#include "MovieSceneSpawnable.h"
#include "MovieSceneTimeHelpers.h"
#include "MovieSceneToolsProjectSettings.h"
#include "ObjectTools.h"
#include "Retargeter/IKRetargeter.h"
#include "SAnimGenOfflineAddCharacterDialog.h"
#include "ScopedTransaction.h"
#include "Scripting/AnimGenOfflineScriptingSectionHelpers.h"
#include "Scripting/AnimGenOfflineScriptingUtils.h"
#include "Sections/MovieScene3DAttachSection.h"
#include "Sections/MovieScene3DConstraintSection.h"
#include "Sequencer/MovieSceneControlRigParameterTrack.h"
#include "SkinnedAssetCompiler.h"
#include "Templates/UnrealTemplate.h"
#include "Tracks/MovieScene3DAttachTrack.h"
#include "Tracks/MovieScene3DConstraintTrack.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"

#define LOCTEXT_NAMESPACE "AnimGenOfflineScriptingSubsystem"

namespace UE::AnimGenOffline::Scripting::CharacterHelpers
{
	// The longest name a character favorite may get. The name becomes part of an asset name, which has a hard limit.
	constexpr int32 MaxFavoriteNameLength = 64;

	// How much of a text a caller passed an error quotes.
	constexpr int32 MaxNumQuotedCharacters = 128;

	// The most times a Blueprint character is refreshed while its skeletal meshes finish compiling.
	constexpr int32 MaxNumPreparationPasses = 4;

	// The display rates and the longest duration OpenOrCreateLevelSequence gives a new level sequence.
	constexpr float MinSequenceDisplayRate = 1.0f;
	constexpr float MaxSequenceDisplayRate = 240.0f;
	constexpr float MaxSequenceDurationSeconds = 3600.0f;

	// Whether an optional part of a new character is set up, where the project settings decide when the caller does not.
	// Fails for a value that is none of the three the enum has.
	bool ResolveCharacterFeature(EAnimGenOfflineCharacterFeature Feature, bool bProjectDefault, const TCHAR* ArgumentName, bool& bOutEnabled,
		FString& OutError)
	{
		switch (Feature)
		{
		case EAnimGenOfflineCharacterFeature::ProjectDefault:
			bOutEnabled = bProjectDefault;
			return true;
		case EAnimGenOfflineCharacterFeature::Enabled:
			bOutEnabled = true;
			return true;
		case EAnimGenOfflineCharacterFeature::Disabled:
			bOutEnabled = false;
			return true;
		default:
			OutError = FString::Printf(TEXT("%s holds the value %d, which is none of ProjectDefault, Enabled and Disabled"), ArgumentName,
				static_cast<int32>(Feature));
			return false;
		}
	}

	// The favorites of the Add Character dialog, with what is needed to judge and apply them.
	struct FFavoriteCatalog
	{
		TUniquePtr<FAnimGenOfflineCharacterFavoriteStore> Store;
		TSharedPtr<FAnimGenOfflineCharacterFavoriteEnvironment> Environment;
		TArray<TSharedPtr<FAnimGenOfflineGeneratorPickerItem>> Generators;
		TMap<FSoftClassPath, FString> GeneratorDisplayNames;
		FText LoadWarning;
	};

	bool LoadFavoriteCatalog(FFavoriteCatalog& OutCatalog, FString& OutError)
	{
		FAnimGenOfflineModule* Module = FModuleManager::GetModulePtr<FAnimGenOfflineModule>("AnimGenOffline");
		if (!Module)
		{
			OutError = TEXT("the AnimGenOffline module is not loaded");
			return false;
		}
		GatherPoseGeneratorPickerItems(OutCatalog.Generators);
		OutCatalog.Store = MakeUnique<FAnimGenOfflineCharacterFavoriteStore>(Module->GetRegistry());
		OutCatalog.Store->Load(OutCatalog.LoadWarning, true);

		TMap<FSoftClassPath, FSoftObjectPath> GeneratorMeshes;
		GeneratorMeshes.Reserve(OutCatalog.Generators.Num());
		OutCatalog.GeneratorDisplayNames.Reserve(OutCatalog.Generators.Num());
		for (const TSharedPtr<FAnimGenOfflineGeneratorPickerItem>& Generator : OutCatalog.Generators)
		{
			if (Generator.IsValid())
			{
				const FSoftClassPath GeneratorClassPath(Generator->GeneratorClass.Get());
				GeneratorMeshes.Add(GeneratorClassPath, Generator->SkeletalMeshPath);
				OutCatalog.GeneratorDisplayNames.Add(GeneratorClassPath, Generator->DisplayName);
			}
		}
		OutCatalog.Environment = FAnimGenOfflineCharacterFavoriteEnvironment::MakeFromAssetRegistry(
			MoveTemp(GeneratorMeshes), OutCatalog.Store->GetFavorites().Num());
		return true;
	}

	// Matches a favorite id first and a favorite name second, both without case.
	const FAnimGenOfflineStoredCharacterFavorite* FindFavorite(const FFavoriteCatalog& Catalog, const FString& NameOrId)
	{
		if (!Catalog.Store.IsValid())
		{
			return nullptr;
		}
		const FString Trimmed = NameOrId.TrimStartAndEnd();
		if (Trimmed.IsEmpty())
		{
			return nullptr;
		}
		const TArray<FAnimGenOfflineStoredCharacterFavorite>& Favorites = Catalog.Store->GetFavorites();
		const FName FavoriteId = Trimmed.Len() < NAME_SIZE ? FName(*Trimmed, FNAME_Find) : FName();
		if (!FavoriteId.IsNone())
		{
			for (const FAnimGenOfflineStoredCharacterFavorite& Favorite : Favorites)
			{
				if (Favorite.Favorite.FavoriteId == FavoriteId)
				{
					return &Favorite;
				}
			}
		}
		for (const FAnimGenOfflineStoredCharacterFavorite& Favorite : Favorites)
		{
			if (Favorite.Favorite.Name.Equals(Trimmed, ESearchCase::IgnoreCase))
			{
				return &Favorite;
			}
		}
		return nullptr;
	}

	FString ListFavoriteNames(const FFavoriteCatalog& Catalog)
	{
		TArray<FString> Names;
		if (Catalog.Store.IsValid())
		{
			Names.Reserve(Catalog.Store->GetFavorites().Num());
			for (const FAnimGenOfflineStoredCharacterFavorite& Favorite : Catalog.Store->GetFavorites())
			{
				Names.Add(Favorite.Favorite.Name);
			}
		}
		Names.Sort();
		return FString::Join(Names, TEXT(", "));
	}

	// Loads the favorites and finds one by id or name. Returns null with OutError set when there is no such favorite.
	const FAnimGenOfflineStoredCharacterFavorite* LoadCatalogAndFindFavorite(const FString& NameOrId, FFavoriteCatalog& OutCatalog, FString& OutError)
	{
		if (!LoadFavoriteCatalog(OutCatalog, OutError) || !OutCatalog.Store.IsValid() || !OutCatalog.Environment.IsValid())
		{
			if (OutError.IsEmpty())
			{
				OutError = TEXT("the character favorites could not be loaded");
			}
			return nullptr;
		}
		const FAnimGenOfflineStoredCharacterFavorite* StoredFavorite = FindFavorite(OutCatalog, NameOrId);
		if (!StoredFavorite)
		{
			OutError = FString::Printf(TEXT("there is no character favorite named %s. Available favorites: %s"),
				*NameOrId.Left(MaxNumQuotedCharacters), *ListFavoriteNames(OutCatalog));
		}
		return StoredFavorite;
	}

	// Checks the display name of a favorite and trims it. Control characters are refused, the dialog cannot enter them either.
	bool ValidateFavoriteName(const FString& Name, const TCHAR* ArgumentName, FString& OutTrimmedName, FString& OutError)
	{
		OutTrimmedName = Name.TrimStartAndEnd();
		if (OutTrimmedName.IsEmpty() || OutTrimmedName.Len() > MaxFavoriteNameLength)
		{
			OutError = FString::Printf(TEXT("%s must hold 1 to %d characters. Pass the display name of the favorite"), ArgumentName, MaxFavoriteNameLength);
			return false;
		}
		const int32 NumCharacters = OutTrimmedName.Len();
		for (int32 CharacterIndex = 0; CharacterIndex < NumCharacters; ++CharacterIndex)
		{
			if (FChar::IsControl(OutTrimmedName[CharacterIndex]))
			{
				OutError = FString::Printf(TEXT("%s must not hold control characters such as a line break or a tab. Pass the display name of the favorite"),
					ArgumentName);
				return false;
			}
		}
		return true;
	}

	// Why a name cannot be given to a favorite. A plugin default keeps its own name taken while a project override renames it.
	FString MakeFavoriteNameTakenError(const FString& Name)
	{
		return FString::Printf(
			TEXT("the name %s is taken by a character favorite, or by a plugin default that a project override shows under another name. Pick another name"),
			*Name);
	}

	// The favorite as its asset stores it, which is what an edit starts from. A plugin default without a project override has no asset.
	FAnimGenOfflineCharacterFavorite GetSavedFavorite(const FFavoriteCatalog& Catalog, const FAnimGenOfflineStoredCharacterFavorite& StoredFavorite)
	{
		const UAnimGenOfflineCharacterFavoriteAsset* Asset = Catalog.Store.IsValid() && !StoredFavorite.Asset.IsNull()
			? Catalog.Store->LoadFavoriteAsset(StoredFavorite.Favorite.FavoriteId)
			: nullptr;
		return Asset ? Asset->Favorite : StoredFavorite.Favorite;
	}

	// Saves a favorite without any dialog. Returns false with OutError set when it was not saved. A favorite that was saved but
	// could not be added to source control returns true with OutError set.
	bool SaveFavorite(FFavoriteCatalog& Catalog, const FAnimGenOfflineCharacterFavorite& Favorite, bool bAddToSourceControl, FString& OutError,
		EAnimGenOfflineFavoriteSourceControlAction& OutSourceControlAction)
	{
		OutError.Reset();
		OutSourceControlAction = EAnimGenOfflineFavoriteSourceControlAction::None;
		if (!Catalog.Store.IsValid())
		{
			OutError = TEXT("the character favorites could not be loaded");
			return false;
		}
		const TGuardValue<bool> UnattendedGuard(GIsRunningUnattendedScript, true);
		const FAnimGenOfflineCharacterFavoriteSaveResult SaveResult = Catalog.Store->SaveFavorite(Favorite, bAddToSourceControl);
		OutError = SaveResult.Error.ToString().Replace(TEXT("\n"), TEXT(" "));
		OutSourceControlAction = SaveResult.SourceControlAction;
		return SaveResult.bSaved;
	}

	// The given class when it can be instanced, or the registered generator with the highest priority for None.
	UClass* ResolvePoseGeneratorClass(TSubclassOf<UAnimGenOfflinePoseGenerator> RequestedClass, FString& OutError)
	{
		UClass* GeneratorClass = RequestedClass.Get();
		if (GeneratorClass)
		{
			if (GeneratorClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists))
			{
				OutError = FString::Printf(TEXT("the pose generator class %s cannot be instanced. Pass a concrete class or None for the default pose generator"),
					*GeneratorClass->GetName());
				return nullptr;
			}

			// A class without a registered editor cannot generate, and the other functions refuse it too.
			FAnimGenOfflineModule* Module = FModuleManager::GetModulePtr<FAnimGenOfflineModule>("AnimGenOffline");
			if (!Module || !Module->GetRegistry().HasPoseGeneratorFactory(GeneratorClass))
			{
				OutError = FString::Printf(
					TEXT("the pose generator class %s is not registered. Pass a class from ListPoseGeneratorClasses, or None for the default pose generator"),
					*GeneratorClass->GetName());
				return nullptr;
			}
			return GeneratorClass;
		}

		GeneratorClass = SectionHelpers::FindDefaultPoseGeneratorClass();
		if (!GeneratorClass)
		{
			OutError = TEXT("no pose generator is registered. Enable a pose generator plugin, or pass PoseGeneratorClass");
		}
		return GeneratorClass;
	}

	FSoftObjectPath GetGenerationMeshPath(const UClass* GeneratorClass)
	{
		const UAnimGenOfflinePoseGenerator* Generator = GeneratorClass ? GeneratorClass->GetDefaultObject<UAnimGenOfflinePoseGenerator>() : nullptr;
		return Generator ? Generator->GetGenerationSkeletalMeshPath() : FSoftObjectPath();
	}

	// The mesh the caller passed, or the generation mesh of the pose generator for None.
	bool ResolveSkeletalMeshPath(const USkeletalMesh* SkeletalMesh, const UClass* GeneratorClass, FSoftObjectPath& OutMeshPath, FString& OutError)
	{
		OutMeshPath = SkeletalMesh ? FSoftObjectPath(SkeletalMesh) : GetGenerationMeshPath(GeneratorClass);
		if (OutMeshPath.IsNull())
		{
			OutError = FString::Printf(TEXT("the pose generator %s does not name a generation mesh, so pass SkeletalMesh"), *GetNameSafe(GeneratorClass));
			return false;
		}
		if (!Cast<USkeletalMesh>(OutMeshPath.TryLoad()))
		{
			OutError = FString::Printf(TEXT("the skeletal mesh %s could not be loaded"), *OutMeshPath.ToString());
			return false;
		}
		return true;
	}

	bool ValidateControlRigAsset(const UObject* ControlRigAsset, FString& OutError)
	{
		if (ControlRigAsset && !IsControlRigAsset(FAssetData(ControlRigAsset)))
		{
			OutError = FString::Printf(TEXT("%s is not a Control Rig asset"), *ControlRigAsset->GetPathName());
			return false;
		}
		return true;
	}

	const TCHAR* GetRigSelectionName(EAnimGenOfflineRigSelection RigSelection)
	{
		switch (RigSelection)
		{
		case EAnimGenOfflineRigSelection::Auto:
			return TEXT("auto");
		case EAnimGenOfflineRigSelection::FK:
			return TEXT("fk");
		case EAnimGenOfflineRigSelection::Explicit:
			return TEXT("explicit");
		default:
			return TEXT("legacy");
		}
	}

	const TCHAR* GetSourceName(EAnimGenOfflineCharacterSource Source)
	{
		return Source == EAnimGenOfflineCharacterSource::SkeletalMesh ? TEXT("skeletal_mesh") : TEXT("actor_blueprint");
	}

	TSharedRef<FJsonValue> MakeJsonSoftPath(const FSoftObjectPath& Path)
	{
		if (Path.IsNull())
		{
			return MakeShared<FJsonValueNull>();
		}
		return MakeShared<FJsonValueString>(Path.ToString());
	}

	// The skeletal mesh component a locator names, as the text a script passes for it: the component names from the actor down.
	FString GetMainMeshText(const FAnimGenOfflineComponentLocator& Locator)
	{
		TStringBuilder<256> Builder;
		Locator.ToString(Builder);
		return FString(Builder.ToString());
	}

	// One favorite as ListCharacterFavorites lists it and as the favorite functions return it.
	TSharedRef<FJsonObject> MakeFavoriteJson(const FFavoriteCatalog& Catalog, const FAnimGenOfflineStoredCharacterFavorite& StoredFavorite)
	{
		const FAnimGenOfflineCharacterSettings& Settings = StoredFavorite.Favorite.Settings;
		const FAnimGenOfflineCharacterFavoriteEnvironment* Environment = Catalog.Environment.Get();
		const FText IncompleteReason = Environment ? Environment->GetIncompleteReason(Settings) : FText::GetEmpty();
		const FSoftObjectPath* GeneratorMesh = Environment ? Environment->GeneratorMeshes.Find(Settings.PoseGeneratorClass) : nullptr;
		const bool bSkeletalMeshSource = Settings.Source == EAnimGenOfflineCharacterSource::SkeletalMesh;
		const FString* FoundDisplayName = Catalog.GeneratorDisplayNames.Find(Settings.PoseGeneratorClass);

		const TSharedRef<FJsonObject> FavoriteObject = MakeShared<FJsonObject>();
		FavoriteObject->SetStringField(TEXT("id"), StoredFavorite.Favorite.FavoriteId.ToString());
		FavoriteObject->SetStringField(TEXT("name"), StoredFavorite.Favorite.Name);
		FavoriteObject->SetBoolField(TEXT("is_plugin_default"), StoredFavorite.bIsPluginDefault);
		FavoriteObject->SetBoolField(TEXT("overrides_plugin_default"), StoredFavorite.bIsPluginDefault && !StoredFavorite.Asset.IsNull());
		FavoriteObject->SetBoolField(TEXT("is_complete"), IncompleteReason.IsEmpty());
		FavoriteObject->SetStringField(TEXT("incomplete_reason"), IncompleteReason.ToString());
		FavoriteObject->SetStringField(TEXT("source"), GetSourceName(Settings.Source));
		FavoriteObject->SetField(TEXT("skeletal_mesh"), MakeJsonSoftPath(
			bSkeletalMeshSource && Settings.SkeletalMeshPath.IsNull() && GeneratorMesh ? *GeneratorMesh : Settings.SkeletalMeshPath));
		FavoriteObject->SetField(TEXT("actor_class"), MakeJsonSoftPath(Settings.ActorClassPath));
		FavoriteObject->SetStringField(TEXT("main_mesh"), GetMainMeshText(Settings.MainMesh));
		FavoriteObject->SetField(TEXT("pose_generator_class"), MakeJsonSoftPath(Settings.PoseGeneratorClass));
		FavoriteObject->SetStringField(TEXT("pose_generator_display_name"), FoundDisplayName ? *FoundDisplayName : FString());
		FavoriteObject->SetBoolField(TEXT("create_spline"), Settings.bCreateSpline);
		FavoriteObject->SetBoolField(TEXT("add_transform_track"), Settings.bAddTransformTrack);
		FavoriteObject->SetBoolField(TEXT("setup_control_rig"), Settings.bSetupLayeredControlRig);
		FavoriteObject->SetStringField(TEXT("rig_selection"), GetRigSelectionName(Settings.RigSelection));
		FavoriteObject->SetField(TEXT("control_rig"), MakeJsonSoftPath(Settings.ControlRigAssetPath));
		FavoriteObject->SetField(TEXT("forward_retargeter"), MakeJsonSoftPath(Settings.ForwardRetargeterPath));
		FavoriteObject->SetField(TEXT("reverse_retargeter"), MakeJsonSoftPath(Settings.ReverseRetargeterPath));
		FavoriteObject->SetField(TEXT("asset_path"), MakeJsonSoftPath(StoredFavorite.Asset.ToSoftObjectPath()));
		return FavoriteObject;
	}

	// The favorite with this id as JSON text, read back from the store after a save, with what the save did in source control.
	FString MakeFavoriteJsonText(const FFavoriteCatalog& Catalog, FName FavoriteId, EAnimGenOfflineFavoriteSourceControlAction SourceControlAction)
	{
		if (Catalog.Store.IsValid())
		{
			for (const FAnimGenOfflineStoredCharacterFavorite& StoredFavorite : Catalog.Store->GetFavorites())
			{
				if (StoredFavorite.Favorite.FavoriteId == FavoriteId)
				{
					const TSharedRef<FJsonObject> FavoriteObject = MakeFavoriteJson(Catalog, StoredFavorite);
					FavoriteObject->SetStringField(TEXT("source_control_action"), GetFavoriteSourceControlActionName(SourceControlAction));
					return JsonToString(FavoriteObject);
				}
			}
		}
		return FString();
	}

#if WITH_DEV_AUTOMATION_TESTS
	// The file a test sends the usage record to, or empty for the file of the project.
	FString FavoriteUsageFilenameForTests;
#endif

	// Notes that a favorite was used, so the Add Character dialog lists it with the recent ones. The record is user state in
	// the Saved folder of the project. A failed write only costs the dialog its order.
	void RecordFavoriteUse(FName FavoriteId)
	{
		FString UsageFilename = FAnimGenOfflineCharacterFavoriteUsageStore::GetDefaultFilename();
#if WITH_DEV_AUTOMATION_TESTS
		if (!FavoriteUsageFilenameForTests.IsEmpty())
		{
			UsageFilename = FavoriteUsageFilenameForTests;
		}
#endif
		FAnimGenOfflineCharacterFavoriteUsageStore UsageStore(UsageFilename);
		if (!UsageStore.RecordUse(FavoriteId))
		{
			UE_LOGFMT(LogAnimGenOffline, Warning, "The use of the character favorite {FavoriteId} could not be recorded in {Filename}.",
				FavoriteId.ToString(), UsageFilename);
		}
	}

#if WITH_DEV_AUTOMATION_TESTS
	// Lets a test send the usage record to a file of its own. An empty name restores the file of the project.
	void SetFavoriteUsageFilenameForTests(const FString& Filename)
	{
		FavoriteUsageFilenameForTests = Filename;
	}
#endif

	// The skeletal mesh components of a prepared Blueprint character that can be animated, as the names a script passes.
	FString ListMainMeshCandidates(const FAnimGenOfflinePreparedCharacter& PreparedCharacter)
	{
		TArray<FString> Names;
		Names.Reserve(PreparedCharacter.GetMeshChoices().Num());
		for (const TSharedPtr<FAnimGenOfflineCharacterMeshChoice>& Choice : PreparedCharacter.GetMeshChoices())
		{
			if (Choice.IsValid() && Choice->bCanGenerate)
			{
				Names.Add(GetMainMeshText(Choice->Locator));
			}
		}
		return Names.IsEmpty() ? FString(TEXT("none")) : FString::Join(Names, TEXT(", "));
	}

	// Prepares the Blueprint character of the settings within this call and resolves the skeletal mesh component to animate.
	// MainMeshName is a component path or name, empty takes the stored or the only one. MainMeshHint names the argument.
	bool PrepareBlueprintCharacter(const FAnimGenOfflineCharacterSettings& Settings, const FString& MainMeshName, const TCHAR* MainMeshHint,
		TSharedPtr<FAnimGenOfflinePreparedCharacter>& OutPreparedCharacter, FAnimGenOfflineComponentLocator& OutMainMesh, FString& OutError)
	{
		// The dialog prepares a Blueprint character over several ticks. A script needs it ready within this call.
		const TSharedRef<FAnimGenOfflinePreparedCharacter> PreparedCharacter = MakeShared<FAnimGenOfflinePreparedCharacter>();
		const bool bPrepared = PreparedCharacter->Prepare(Settings);
		for (int32 PassIndex = 0; bPrepared && PassIndex < MaxNumPreparationPasses
			&& PreparedCharacter->GetState() == EAnimGenOfflinePreparationState::Pending; ++PassIndex)
		{
			FSkinnedAssetCompilingManager::Get().FinishAllCompilation();
			PreparedCharacter->Refresh();
		}
		const FString ActorClassText = Settings.ActorClassPath.ToString();
		if (!bPrepared || PreparedCharacter->GetState() != EAnimGenOfflinePreparationState::Ready)
		{
			const FString Reason = PreparedCharacter->GetError().ToString();
			OutError = FString::Printf(TEXT("the actor class %s could not be prepared as a character. %s"), *ActorClassText,
				Reason.IsEmpty() ? TEXT("Its skeletal meshes are still compiling, so try again in a moment") : *Reason);
			return false;
		}

		const FString RequestedName = MainMeshName.TrimStartAndEnd();
		if (!RequestedName.IsEmpty())
		{
			// A full component path wins over the name of the component alone.
			const TArray<TSharedPtr<FAnimGenOfflineCharacterMeshChoice>>& Choices = PreparedCharacter->GetMeshChoices();
			const FAnimGenOfflineCharacterMeshChoice* FoundChoice = nullptr;
			int32 NumMatches = 0;
			TStringBuilder<256> ChoiceText;
			for (const TSharedPtr<FAnimGenOfflineCharacterMeshChoice>& Choice : Choices)
			{
				if (!Choice.IsValid())
				{
					continue;
				}
				ChoiceText.Reset();
				Choice->Locator.ToString(ChoiceText);
				if (ChoiceText.ToView().Equals(FStringView(RequestedName), ESearchCase::IgnoreCase))
				{
					FoundChoice = Choice.Get();
					NumMatches = 1;
					break;
				}
			}
			const FName RequestedComponentName = RequestedName.Len() < NAME_SIZE ? FName(*RequestedName, FNAME_Find) : FName();
			if (!FoundChoice && !RequestedComponentName.IsNone())
			{
				for (const TSharedPtr<FAnimGenOfflineCharacterMeshChoice>& Choice : Choices)
				{
					if (Choice.IsValid() && !Choice->Locator.ComponentPath.IsEmpty() && Choice->Locator.ComponentPath.Last() == RequestedComponentName)
					{
						FoundChoice = Choice.Get();
						++NumMatches;
					}
				}
			}
			if (!FoundChoice || NumMatches != 1)
			{
				OutError = FString::Printf(TEXT("the actor class %s has %s skeletal mesh component named %s. Pass one of these as %s: %s"),
					*ActorClassText, NumMatches > 1 ? TEXT("more than one") : TEXT("no"), *RequestedName.Left(MaxNumQuotedCharacters),
					MainMeshHint, *ListMainMeshCandidates(*PreparedCharacter));
				return false;
			}
			if (!FoundChoice->bCanGenerate)
			{
				OutError = FString::Printf(TEXT("the skeletal mesh component %s of the actor class %s cannot be animated. %s Pass one of these as %s: %s"),
					*RequestedName.Left(MaxNumQuotedCharacters), *ActorClassText, *FoundChoice->Error.ToString(), MainMeshHint,
					*ListMainMeshCandidates(*PreparedCharacter));
				return false;
			}
			OutMainMesh = FoundChoice->Locator;
		}
		else if (!Settings.MainMesh.IsEmpty())
		{
			OutMainMesh = Settings.MainMesh;
		}
		else
		{
			OutMainMesh = PreparedCharacter->GetUnambiguousMainMesh();
			if (OutMainMesh.IsEmpty())
			{
				OutError = FString::Printf(
					TEXT("the actor class %s does not have exactly one skeletal mesh component that can be animated, so name the one to animate. Pass one of these as %s: %s"),
					*ActorClassText, MainMeshHint, *ListMainMeshCandidates(*PreparedCharacter));
				return false;
			}
		}
		OutPreparedCharacter = PreparedCharacter;
		return true;
	}

	// What a script passes to describe the source, the rig and the retargeters of a character.
	struct FCharacterArguments
	{
		USkeletalMesh* SkeletalMesh = nullptr;
		UClass* ActorClass = nullptr;
		UObject* ControlRigAsset = nullptr;
		const UIKRetargeter* ForwardRetargeter = nullptr;
		const UIKRetargeter* ReverseRetargeter = nullptr;
		FName MainMeshComponentName;
		bool bUseFKControls = false;
	};

	// Fills the source, rig and retargeter settings of a character from the arguments of a script function and prepares a Blueprint
	// source. Sequence is the level sequence of the character, or null for a favorite. The option flags stay.
	bool BuildCharacterSettings(const FCharacterArguments& Arguments, const UClass* GeneratorClass, const UMovieSceneSequence* Sequence,
		FAnimGenOfflineCharacterSettings& OutSettings, TSharedPtr<FAnimGenOfflinePreparedCharacter>& OutPreparedCharacter, FString& OutError)
	{
		if (Arguments.ActorClass && Arguments.SkeletalMesh)
		{
			OutError = TEXT("SkeletalMesh and ActorClass were both given. Pass the skeletal mesh of the character, or the actor class to build it from, not both");
			return false;
		}
		if (!Arguments.ActorClass && !Arguments.MainMeshComponentName.IsNone())
		{
			OutError = TEXT("MainMeshComponentName was given without ActorClass. It names a skeletal mesh component of the actor class");
			return false;
		}
		if (Arguments.bUseFKControls && Arguments.ControlRigAsset)
		{
			OutError = TEXT("ControlRigAsset and bUseFKControls were both given. Pass a Control Rig asset, or ask for FK bone controls, not both");
			return false;
		}
		if (!ValidateControlRigAsset(Arguments.ControlRigAsset, OutError))
		{
			return false;
		}

		OutSettings.PoseGeneratorClass = FSoftClassPath(GeneratorClass);
		USkeletalMesh* CharacterMesh = nullptr;
		if (Arguments.ActorClass)
		{
			if (!Arguments.ActorClass->IsChildOf(AActor::StaticClass())
				|| Arguments.ActorClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists))
			{
				OutError = FString::Printf(TEXT("%s is not an actor class that can be spawned. Pass the generated class of an Actor Blueprint"),
					*Arguments.ActorClass->GetPathName());
				return false;
			}
			OutSettings.Source = EAnimGenOfflineCharacterSource::ActorBlueprint;
			OutSettings.ActorClassPath = FSoftClassPath(Arguments.ActorClass);
			const FString MainMeshName = Arguments.MainMeshComponentName.IsNone() ? FString() : Arguments.MainMeshComponentName.ToString();
			if (!PrepareBlueprintCharacter(OutSettings, MainMeshName, TEXT("MainMeshComponentName"), OutPreparedCharacter, OutSettings.MainMesh, OutError))
			{
				return false;
			}
			const AActor* PreparedActor = OutPreparedCharacter.IsValid() ? OutPreparedCharacter->GetActor() : nullptr;
			const USkeletalMeshComponent* MainMeshComponent = PreparedActor ? OutSettings.MainMesh.ResolveComponent(*PreparedActor) : nullptr;
			CharacterMesh = MainMeshComponent ? MainMeshComponent->GetSkeletalMeshAsset() : nullptr;
		}
		else
		{
			OutSettings.Source = EAnimGenOfflineCharacterSource::SkeletalMesh;
			if (!ResolveSkeletalMeshPath(Arguments.SkeletalMesh, GeneratorClass, OutSettings.SkeletalMeshPath, OutError))
			{
				return false;
			}
			CharacterMesh = Cast<USkeletalMesh>(OutSettings.SkeletalMeshPath.ResolveObject());
		}

		OutSettings.RigSelection = Arguments.bUseFKControls ? EAnimGenOfflineRigSelection::FK
			: Arguments.ControlRigAsset ? EAnimGenOfflineRigSelection::Explicit
			: EAnimGenOfflineRigSelection::Auto;
		if (Arguments.ControlRigAsset)
		{
			OutSettings.ControlRigAssetPath = FSoftObjectPath(Arguments.ControlRigAsset);
			FText RigError;
			if (!CharacterMesh || !FAnimGenOfflineControlRigAuthoring::ValidateRigForMesh(OutSettings.ControlRigAssetPath, *CharacterMesh, RigError)
				|| !FAnimGenOfflineControlRigAuthoring::IsRigReferenceAllowed(Sequence, OutSettings.ControlRigAssetPath, RigError))
			{
				OutError = FString::Printf(TEXT("the Control Rig %s cannot be used for the mesh %s. %s"),
					*OutSettings.ControlRigAssetPath.ToString(), *GetPathNameSafe(CharacterMesh), *RigError.ToString());
				return false;
			}
		}
		OutSettings.ForwardRetargeterPath = FSoftObjectPath(Arguments.ForwardRetargeter);
		OutSettings.ReverseRetargeterPath = FSoftObjectPath(Arguments.ReverseRetargeter);
		return true;
	}

	// The options of the Add Character code path for complete character settings.
	FAnimGenOfflineAddCharacterOptions MakeAddCharacterOptions(const FAnimGenOfflineCharacterSettings& Settings, UClass* GeneratorClass,
		const TSharedPtr<FAnimGenOfflinePreparedCharacter>& PreparedCharacter)
	{
		FAnimGenOfflineAddCharacterOptions Options;
		Options.Source = Settings.Source;
		Options.ActorClassPath = Settings.ActorClassPath;
		Options.MainMesh = Settings.MainMesh;
		Options.RigSelection = Settings.RigSelection;
		Options.PreparedCharacter = PreparedCharacter;
		Options.PoseGeneratorClass = GeneratorClass;
		Options.bCreateSpline = Settings.bCreateSpline;
		Options.bAddTransformTrack = Settings.bAddTransformTrack;
		Options.bSetupLayeredControlRig = Settings.bSetupLayeredControlRig;
		Options.ControlRigAssetPath = Settings.ControlRigAssetPath;
		Options.ForwardRetargeterPath = Settings.ForwardRetargeterPath;
		Options.ReverseRetargeterPath = Settings.ReverseRetargeterPath;
		Options.SkeletalMeshPath = Settings.SkeletalMeshPath;
		return Options;
	}

	// Runs the Add Character code path for a sequence and reports its failure reasons as a script error.
	UAnimGenOfflineGeneratorSection* AddCharacterWithOptions(const TCHAR* FunctionName, ULevelSequence* Sequence, const FAnimGenOfflineAddCharacterOptions& Options)
	{
		FString Error;
		const TSharedPtr<ISequencer> Sequencer = OpenSequencer(Sequence, Error);
		if (!Sequencer.IsValid() || !Sequence)
		{
			RaiseScriptError(FunctionName, Error);
			return nullptr;
		}
		const UMovieScene* MovieScene = Sequence->GetMovieScene();
		if (!MovieScene || MovieScene->IsReadOnly() || !Sequencer->IsAllowedToChange())
		{
			RaiseScriptError(FunctionName, FString::Printf(TEXT("the level sequence %s is read only"), *Sequence->GetPathName()));
			return nullptr;
		}

		// Adding a character refreshes the Sequencer tree inside its transaction, which must end with this call.
		RequestSelectionSyncOutsideTransaction(*Sequencer);

		FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput Creation;
		FScopedLogCapture LogCapture;
		bool bAdded = false;
		{
			// Add Character reports its failures in a message box, which a script must never open.
			const TGuardValue<bool> UnattendedGuard(GIsRunningUnattendedScript, true);
			bAdded = FAnimGenOfflineMenuActions::AddCharacter(Options, Creation);
		}
		UAnimGenOfflineGeneratorSection* Section = Creation.GeneratorSection.Get();
		if (!bAdded || !Section)
		{
			const FString Reason = LogCapture.GetSummary();
			RaiseScriptError(FunctionName, FString::Printf(TEXT("the character could not be added. %s%s"),
				Reason.IsEmpty() ? TEXT("See the AnimGenOffline log for the reason") : *Reason,
				Options.bSetupLayeredControlRig ? TEXT(" A Control Rig was to be set up, pass SetupControlRig Disabled to add the character without one") : TEXT("")));
			return nullptr;
		}
		if (Options.bSetupLayeredControlRig && !FAnimGenOfflineControlRigAuthoring::FindTrack(*Sequencer, Creation.MainActorBinding))
		{
			RaiseScriptError(FunctionName, FString::Printf(
				TEXT("the character was added, but its Control Rig could not be set up. %s Its Generated Animation section is %s. Call SetupControlRig on that section with another rig"),
				*LogCapture.GetSummary(), *Section->GetPathName()));
			return nullptr;
		}
		return Section;
	}

	// The spline actor a character binding is attached to, with the binding of that actor.
	AAnimGenOfflineSplineActor* FindSplineActor(ISequencer& Sequencer, const FMovieSceneBinding& CharacterBinding, FGuid& OutSplineBinding)
	{
		OutSplineBinding.Invalidate();
		for (const UMovieSceneTrack* Track : CharacterBinding.GetTracks())
		{
			const UMovieScene3DAttachTrack* AttachTrack = Cast<UMovieScene3DAttachTrack>(Track);
			if (!AttachTrack)
			{
				continue;
			}
			for (const UMovieSceneSection* TrackSection : AttachTrack->GetAllSections())
			{
				const UMovieScene3DAttachSection* AttachSection = Cast<UMovieScene3DAttachSection>(TrackSection);
				if (!AttachSection)
				{
					continue;
				}
				const FGuid ConstraintBinding = AttachSection->GetConstraintBindingID().GetGuid();
				for (const TWeakObjectPtr<UObject>& BoundObject : Sequencer.FindBoundObjects(ConstraintBinding, Sequencer.GetFocusedTemplateID()))
				{
					if (AAnimGenOfflineSplineActor* SplineActor = Cast<AAnimGenOfflineSplineActor>(BoundObject.Get()))
					{
						OutSplineBinding = ConstraintBinding;
						return SplineActor;
					}
				}
			}
		}
		return nullptr;
	}

	// The binding of the actor a binding belongs to: the binding itself, or the top parent of a component binding.
	FGuid FindActorBinding(UMovieScene& MovieScene, const FGuid& BindingGuid)
	{
		FGuid ActorBinding = BindingGuid;
		const int32 MaxParentDepth = MovieScene.GetPossessableCount();
		for (int32 ParentDepth = 0; ParentDepth <= MaxParentDepth && ActorBinding.IsValid(); ++ParentDepth)
		{
			const FMovieScenePossessable* Possessable = MovieScene.FindPossessable(ActorBinding);
			if (!Possessable || !Possessable->GetParent().IsValid())
			{
				return ActorBinding;
			}
			ActorBinding = Possessable->GetParent();
		}
		return FGuid();
	}

	// Whether a binding holds a spline actor of this plugin, bound in the world or as the template of a spawnable.
	bool IsSplineBinding(ISequencer& Sequencer, UMovieScene& MovieScene, const FGuid& BindingGuid)
	{
		for (const TWeakObjectPtr<UObject>& BoundObject : Sequencer.FindBoundObjects(BindingGuid, Sequencer.GetFocusedTemplateID()))
		{
			if (Cast<AAnimGenOfflineSplineActor>(BoundObject.Get()))
			{
				return true;
			}
		}
		const FMovieSceneSpawnable* Spawnable = MovieScene.FindSpawnable(BindingGuid);
		return Spawnable && Cast<AAnimGenOfflineSplineActor>(Spawnable->GetObjectTemplate()) != nullptr;
	}

	// The bindings of the spline actors a character binding is attached to.
	void FindSplineBindings(ISequencer& Sequencer, UMovieScene& MovieScene, const FMovieSceneBinding& CharacterBinding, TArray<FGuid>& OutSplineBindings)
	{
		OutSplineBindings.Reset();
		for (const UMovieSceneTrack* Track : CharacterBinding.GetTracks())
		{
			const UMovieScene3DAttachTrack* AttachTrack = Cast<UMovieScene3DAttachTrack>(Track);
			if (!AttachTrack)
			{
				continue;
			}
			for (const UMovieSceneSection* TrackSection : AttachTrack->GetAllSections())
			{
				const UMovieScene3DAttachSection* AttachSection = Cast<UMovieScene3DAttachSection>(TrackSection);
				if (!AttachSection)
				{
					continue;
				}
				const FGuid ConstraintBinding = AttachSection->GetConstraintBindingID().GetGuid();
				if (ConstraintBinding.IsValid() && !OutSplineBindings.Contains(ConstraintBinding) && IsSplineBinding(Sequencer, MovieScene, ConstraintBinding))
				{
					OutSplineBindings.Add(ConstraintBinding);
				}
			}
		}
	}

	// Whether a binding other than the ignored one is attached to the target binding or follows it as a path.
	bool IsConstraintTargetOfOthers(const UMovieScene& MovieScene, const FGuid& TargetBinding, const FGuid& IgnoredBinding)
	{
		for (const FMovieSceneBinding& Binding : MovieScene.GetBindings())
		{
			if (Binding.GetObjectGuid() == IgnoredBinding)
			{
				continue;
			}
			for (const UMovieSceneTrack* Track : Binding.GetTracks())
			{
				if (!Track || !Track->IsA<UMovieScene3DConstraintTrack>())
				{
					continue;
				}
				for (const UMovieSceneSection* TrackSection : Track->GetAllSections())
				{
					const UMovieScene3DConstraintSection* ConstraintSection = Cast<UMovieScene3DConstraintSection>(TrackSection);
					if (ConstraintSection && ConstraintSection->GetConstraintBindingID().GetGuid() == TargetBinding)
					{
						return true;
					}
				}
			}
		}
		return false;
	}

	// Removes one generated animation section in one undo step and fills the result. The track goes with its last section.
	// The actor, its binding and every track the generated animation does not own stay.
	bool RemoveGeneratedAnimation(const FText& TransactionText, ISequencer& Sequencer, UMovieScene& MovieScene, UAnimGenOfflineGeneratorSection& Section,
		const FGuid& ActorBinding, const AActor* Actor, FJsonObject& OutJson)
	{
		const TSharedRef<FJsonValue> SequencePath = MakeJsonObjectPath(FindLevelSequence(&Section));
		const TSharedRef<FJsonValue> SectionPath = MakeJsonObjectPath(&Section);
		const TSharedRef<FJsonValue> TrackPath = MakeJsonObjectPath(Section.GetTypedOuter<UMovieSceneTrack>());

		// Removing a track refreshes the Sequencer tree inside the transaction, which must end with this call.
		RequestSelectionSyncOutsideTransaction(Sequencer);
		SectionHelpers::FScriptingTransaction Transaction(TransactionText);
		bool bRemovedTrack = false;
		if (!FAnimGenOfflineEditorHelpers::RemoveGeneratedAnimationSection(Sequencer, MovieScene, Section, bRemovedTrack))
		{
			Transaction.CancelUnchanged();
			return false;
		}
		Sequencer.NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemRemoved);

		OutJson.SetField(TEXT("sequence"), SequencePath);
		OutJson.SetStringField(TEXT("removed_scope"), bRemovedTrack ? TEXT("track") : TEXT("section"));
		OutJson.SetField(TEXT("removed_section"), SectionPath);
		if (bRemovedTrack)
		{
			OutJson.SetField(TEXT("removed_track"), TrackPath);
		}
		else
		{
			OutJson.SetField(TEXT("removed_track"), MakeShared<FJsonValueNull>());
		}
		OutJson.SetStringField(TEXT("binding_guid"), ActorBinding.ToString(EGuidFormats::DigitsWithHyphens));
		OutJson.SetStringField(TEXT("binding_name"), MovieScene.GetObjectDisplayName(ActorBinding).ToString());
		OutJson.SetField(TEXT("kept_actor"), MakeJsonObjectPath(Actor));
		OutJson.SetStringField(TEXT("kept_actor_label"), Actor ? GetActorLabelWithoutWriting(*Actor) : FString());
		OutJson.SetNumberField(TEXT("num_removed_sections"), 1);
		return true;
	}

	// Checks an asset or class path a script passed as text and gives it object path form, /Folder/Name.Name.
	bool NormalizeObjectPathText(const TCHAR* Key, const FString& PathText, FString& OutObjectPath, FString& OutError)
	{
		OutObjectPath = PathText.TrimStartAndEnd();
		FText Reason;
		bool bIsValid = OutObjectPath.Len() < NAME_SIZE && OutObjectPath.StartsWith(TEXT("/")) && !OutObjectPath.Contains(TEXT("//"));
		if (bIsValid && !OutObjectPath.Contains(TEXT(".")))
		{
			OutObjectPath = OutObjectPath + TEXT(".") + FPackageName::GetShortName(FStringView(OutObjectPath));
		}
		bIsValid = bIsValid && OutObjectPath.Len() < NAME_SIZE && FPackageName::IsValidObjectPath(OutObjectPath, &Reason);
		if (!bIsValid)
		{
			OutError = FString::Printf(TEXT("%s holds %s, which is not an asset path such as /Game/Folder/Name. %s"), Key,
				*PathText.Left(MaxNumQuotedCharacters), *Reason.ToString());
		}
		return bIsValid;
	}

	// Finds an object by a checked object path, loading its package when that exists. A path that names nothing creates no package.
	UObject* FindOrLoadObject(const FString& ObjectPath)
	{
		UObject* LoadedObject = StaticFindObject(UObject::StaticClass(), nullptr, *ObjectPath);
		if (IsValid(LoadedObject))
		{
			return LoadedObject;
		}
		const FString PackageName = FPackageName::ObjectPathToPackageName(ObjectPath);
		if (FPackageName::IsScriptPackage(PackageName) || FPackageName::IsMemoryPackage(PackageName) || !FPackageName::DoesPackageExist(PackageName))
		{
			return nullptr;
		}
		const TGuardValue<bool> UnattendedGuard(GIsRunningUnattendedScript, true);
		return StaticLoadObject(UObject::StaticClass(), nullptr, *ObjectPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
	}

	// The settings of a favorite an UpdateCharacterFavorite call names. An unset member keeps its value, an empty path clears it.
	struct FFavoriteEdit
	{
		TOptional<FString> Source;
		TOptional<FString> SkeletalMesh;
		TOptional<FString> ActorClass;
		TOptional<FString> MainMesh;
		TOptional<FString> PoseGeneratorClass;
		TOptional<FString> RigSelection;
		TOptional<FString> ControlRig;
		TOptional<FString> ForwardRetargeter;
		TOptional<FString> ReverseRetargeter;
		TOptional<bool> bCreateSpline;
		TOptional<bool> bAddTransformTrack;
		TOptional<bool> bSetupControlRig;
	};

	// Reads the JSON object of an UpdateCharacterFavorite call against the favorite as it is listed. A key that holds the listed
	// value changes nothing, so a listed favorite passes back with only its edits taking effect.
	bool ReadFavoriteEdit(const FJsonObject& Values, const FJsonObject& ListedFavorite, FFavoriteEdit& OutEdit, FString& OutError)
	{
		static const TCHAR* const EditableKeyList = TEXT("skeletal_mesh, actor_class, main_mesh, pose_generator_class, create_spline, add_transform_track, ")
			TEXT("setup_control_rig, rig_selection, control_rig, forward_retargeter, reverse_retargeter");
		struct FFlagKey
		{
			const TCHAR* Key;
			TOptional<bool>* Target;
		};
		struct FTextKey
		{
			const TCHAR* Key;
			TOptional<FString>* Target;
		};
		const FFlagKey FlagKeys[] =
		{
			{TEXT("create_spline"), &OutEdit.bCreateSpline},
			{TEXT("add_transform_track"), &OutEdit.bAddTransformTrack},
			{TEXT("setup_control_rig"), &OutEdit.bSetupControlRig}
		};
		const FTextKey TextKeys[] =
		{
			{TEXT("source"), &OutEdit.Source},
			{TEXT("skeletal_mesh"), &OutEdit.SkeletalMesh},
			{TEXT("actor_class"), &OutEdit.ActorClass},
			{TEXT("main_mesh"), &OutEdit.MainMesh},
			{TEXT("pose_generator_class"), &OutEdit.PoseGeneratorClass},
			{TEXT("rig_selection"), &OutEdit.RigSelection},
			{TEXT("control_rig"), &OutEdit.ControlRig},
			{TEXT("forward_retargeter"), &OutEdit.ForwardRetargeter},
			{TEXT("reverse_retargeter"), &OutEdit.ReverseRetargeter}
		};

		FString Key;
		for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Pair : Values.Values)
		{
			Key.Reset();
			Key.Append(FStringView(*Pair.Key).Left(MaxNumQuotedCharacters));
			Key.ToLowerInline();
			const TSharedPtr<FJsonValue>& Value = Pair.Value;

			// What an earlier call did in source control is part of its result and no setting, so it passes back unread.
			if (Key == TEXT("source_control_action"))
			{
				continue;
			}
			const TSharedPtr<FJsonValue> ListedValue = ListedFavorite.TryGetField(Key);
			if (!ListedValue.IsValid())
			{
				OutError = FString::Printf(TEXT("there is no favorite setting named %s. The settings are %s"), *Key, EditableKeyList);
				return false;
			}

			TOptional<bool>* FlagTarget = nullptr;
			for (const FFlagKey& FlagKey : FlagKeys)
			{
				if (Key == FlagKey.Key)
				{
					FlagTarget = FlagKey.Target;
				}
			}
			if (FlagTarget)
			{
				bool bValue = false;
				if (!Value.IsValid() || Value->Type != EJson::Boolean || !Value->TryGetBool(bValue))
				{
					OutError = FString::Printf(TEXT("%s expects true or false"), *Key);
					return false;
				}
				*FlagTarget = bValue;
				continue;
			}

			const bool bIsNull = !Value.IsValid() || Value->IsNull();
			const bool bHoldsListedValue = Value.IsValid() ? *Value == *ListedValue : ListedValue->IsNull();
			TOptional<FString>* TextTarget = nullptr;
			for (const FTextKey& TextKey : TextKeys)
			{
				if (Key == TextKey.Key)
				{
					TextTarget = TextKey.Target;
				}
			}
			if (!TextTarget)
			{
				// What is left are the listed facts about a favorite, which pass back unchanged and cannot be set.
				if (!bHoldsListedValue)
				{
					OutError = FString::Printf(TEXT("%s cannot be changed by UpdateCharacterFavorite%s. The settings are %s"), *Key,
						Key == TEXT("name") ? TEXT(", use RenameCharacterFavorite") : TEXT(""), EditableKeyList);
					return false;
				}
				continue;
			}
			if (bHoldsListedValue)
			{
				continue;
			}
			FString Text;
			if (!bIsNull && !Value->TryGetString(Text))
			{
				OutError = FString::Printf(TEXT("%s expects text, or null to clear it"), *Key);
				return false;
			}
			Text.TrimStartAndEndInline();
			if (Text.Equals(TEXT("None"), ESearchCase::IgnoreCase))
			{
				Text.Reset();
			}
			*TextTarget = MoveTemp(Text);
		}
		return true;
	}

	// The class a favorite setting names, where a Blueprint asset path stands for its generated class.
	UClass* FindClassByPathText(const FString& ObjectPath)
	{
		UClass* FoundClass = Cast<UClass>(FindOrLoadObject(ObjectPath));
		if (!FoundClass && !ObjectPath.EndsWith(TEXT("_C")) && ObjectPath.Len() + 2 < NAME_SIZE)
		{
			FoundClass = Cast<UClass>(FindOrLoadObject(ObjectPath + TEXT("_C")));
		}
		return FoundClass;
	}

	// Applies the settings an UpdateCharacterFavorite call names to the settings of a favorite, after checking each of them.
	// Fails without a usable result when a value names nothing, has the wrong class or contradicts another one.
	bool ApplyFavoriteEdit(const FFavoriteCatalog& Catalog, const FFavoriteEdit& Edit, FAnimGenOfflineCharacterSettings& InOutSettings, FString& OutError)
	{
		const FAnimGenOfflineCharacterFavoriteEnvironment* Environment = Catalog.Environment.Get();
		OutError.Reset();
		FAnimGenOfflineModule* Module = FModuleManager::GetModulePtr<FAnimGenOfflineModule>("AnimGenOffline");
		if (!Environment || !Module || !Environment->IsAssetAvailable || !Environment->IsRetargeterAvailable)
		{
			OutError = TEXT("the character favorites could not be loaded");
			return false;
		}
		FString ObjectPath;
		bool bGeneratorChanged = false;

		if (Edit.PoseGeneratorClass.IsSet())
		{
			const FString& ClassText = Edit.PoseGeneratorClass.GetValue();
			if (ClassText.IsEmpty() || !NormalizeObjectPathText(TEXT("pose_generator_class"), ClassText, ObjectPath, OutError))
			{
				if (OutError.IsEmpty())
				{
					OutError = TEXT("pose_generator_class cannot be cleared. Name a class_path from ListPoseGeneratorClasses");
				}
				return false;
			}
			const UClass* GeneratorClass = FindClassByPathText(ObjectPath);
			if (!GeneratorClass || !GeneratorClass->IsChildOf(UAnimGenOfflinePoseGenerator::StaticClass())
				|| GeneratorClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists)
				|| !Module->GetRegistry().HasPoseGeneratorFactory(GeneratorClass))
			{
				OutError = FString::Printf(TEXT("pose_generator_class holds %s, which is not a registered pose generator class. Name a class_path from ListPoseGeneratorClasses"),
					*ClassText.Left(MaxNumQuotedCharacters));
				return false;
			}
			const FSoftClassPath GeneratorClassPath(GeneratorClass);
			bGeneratorChanged = InOutSettings.PoseGeneratorClass != GeneratorClassPath;
			InOutSettings.PoseGeneratorClass = GeneratorClassPath;
		}

		// The source follows the mesh or the actor class a call names. Naming one drops the other.
		const bool bNamesMesh = Edit.SkeletalMesh.IsSet() && !Edit.SkeletalMesh.GetValue().IsEmpty();
		const bool bNamesActorClass = Edit.ActorClass.IsSet() && !Edit.ActorClass.GetValue().IsEmpty();
		const bool bAsksForMeshSource = Edit.Source.IsSet() && Edit.Source.GetValue() == TEXT("skeletal_mesh");
		const bool bAsksForActorSource = Edit.Source.IsSet() && Edit.Source.GetValue() == TEXT("actor_blueprint");
		if (Edit.Source.IsSet() && !bAsksForMeshSource && !bAsksForActorSource)
		{
			OutError = TEXT("source expects skeletal_mesh or actor_blueprint");
			return false;
		}
		if ((bNamesMesh && bNamesActorClass) || (bNamesMesh && bAsksForActorSource) || (bNamesActorClass && bAsksForMeshSource))
		{
			OutError = TEXT("skeletal_mesh, actor_class and source contradict each other. Name the skeletal mesh, or the actor class, of the character");
			return false;
		}
		bool bActorClassChanged = false;
		bool bMeshChanged = false;
		if (bNamesMesh)
		{
			if (!NormalizeObjectPathText(TEXT("skeletal_mesh"), Edit.SkeletalMesh.GetValue(), ObjectPath, OutError))
			{
				return false;
			}
			if (!Environment->IsAssetAvailable(FSoftObjectPath(ObjectPath), true))
			{
				OutError = FString::Printf(TEXT("skeletal_mesh holds %s, where no skeletal mesh asset was found"), *ObjectPath);
				return false;
			}
			InOutSettings.Source = EAnimGenOfflineCharacterSource::SkeletalMesh;
			InOutSettings.SkeletalMeshPath = FSoftObjectPath(ObjectPath);
			InOutSettings.ActorClassPath.Reset();
			InOutSettings.MainMesh = FAnimGenOfflineComponentLocator();
			bMeshChanged = true;
		}
		else if (bNamesActorClass)
		{
			if (!NormalizeObjectPathText(TEXT("actor_class"), Edit.ActorClass.GetValue(), ObjectPath, OutError))
			{
				return false;
			}
			const UClass* ActorClass = FindClassByPathText(ObjectPath);
			if (!ActorClass || !ActorClass->IsChildOf(AActor::StaticClass())
				|| ActorClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists))
			{
				OutError = FString::Printf(TEXT("actor_class holds %s, which is not an actor class that can be spawned. Name an Actor Blueprint or its generated class"),
					*Edit.ActorClass.GetValue().Left(MaxNumQuotedCharacters));
				return false;
			}
			InOutSettings.Source = EAnimGenOfflineCharacterSource::ActorBlueprint;
			InOutSettings.ActorClassPath = FSoftClassPath(ActorClass);
			InOutSettings.SkeletalMeshPath.Reset();
			InOutSettings.MainMesh = FAnimGenOfflineComponentLocator();
			bActorClassChanged = true;
		}
		else if (bAsksForActorSource || (Edit.ActorClass.IsSet() && InOutSettings.Source == EAnimGenOfflineCharacterSource::ActorBlueprint && !bAsksForMeshSource))
		{
			OutError = TEXT("a favorite with an actor class as its source needs actor_class. Name an actor class, or name skeletal_mesh to use a skeletal mesh as the source");
			return false;
		}
		else if (bAsksForMeshSource || Edit.SkeletalMesh.IsSet())
		{
			// A cleared mesh stands for the generation mesh of the pose generator.
			bMeshChanged = InOutSettings.Source != EAnimGenOfflineCharacterSource::SkeletalMesh || !InOutSettings.SkeletalMeshPath.IsNull();
			if (bAsksForMeshSource || InOutSettings.Source == EAnimGenOfflineCharacterSource::SkeletalMesh)
			{
				InOutSettings.Source = EAnimGenOfflineCharacterSource::SkeletalMesh;
				InOutSettings.ActorClassPath.Reset();
				InOutSettings.MainMesh = FAnimGenOfflineComponentLocator();
			}
			InOutSettings.SkeletalMeshPath.Reset();
		}

		// Retargeters, the mesh and a named rig were set up for the old generator, so a new one starts without them, as picking
		// a generator in the dialog does. What the same call names is applied below.
		if (bGeneratorChanged)
		{
			InOutSettings.ForwardRetargeterPath.Reset();
			InOutSettings.ReverseRetargeterPath.Reset();
			if (InOutSettings.Source == EAnimGenOfflineCharacterSource::SkeletalMesh)
			{
				if (!bNamesMesh && !InOutSettings.SkeletalMeshPath.IsNull())
				{
					InOutSettings.SkeletalMeshPath.Reset();
					bMeshChanged = true;
				}
				const bool bCallNamesRig = Edit.RigSelection.IsSet() || (Edit.ControlRig.IsSet() && !Edit.ControlRig.GetValue().IsEmpty());
				if (!bCallNamesRig && InOutSettings.RigSelection == EAnimGenOfflineRigSelection::Explicit)
				{
					InOutSettings.ControlRigAssetPath.Reset();
					InOutSettings.RigSelection = EAnimGenOfflineRigSelection::Auto;
				}
			}
		}

		const bool bIsActorSource = InOutSettings.Source == EAnimGenOfflineCharacterSource::ActorBlueprint;
		const bool bNamesMainMesh = Edit.MainMesh.IsSet() && !Edit.MainMesh.GetValue().IsEmpty();
		if (bNamesMainMesh && !bIsActorSource)
		{
			OutError = TEXT("main_mesh names a skeletal mesh component of an actor class, and this favorite has a skeletal mesh as its source");
			return false;
		}
		TSharedPtr<FAnimGenOfflinePreparedCharacter> PreparedCharacter;
		bool bMainMeshChanged = false;
		if (bIsActorSource && (bNamesMainMesh || bActorClassChanged))
		{
			// The actor class is built once to find the component by name, or to check that the choice needs no name.
			InOutSettings.MainMesh = FAnimGenOfflineComponentLocator();
			if (!PrepareBlueprintCharacter(InOutSettings, bNamesMainMesh ? Edit.MainMesh.GetValue() : FString(), TEXT("main_mesh"), PreparedCharacter,
				InOutSettings.MainMesh, OutError))
			{
				return false;
			}
			bMainMeshChanged = true;
		}
		else if (Edit.MainMesh.IsSet())
		{
			InOutSettings.MainMesh = FAnimGenOfflineComponentLocator();
		}

		if (Edit.bCreateSpline.IsSet())
		{
			InOutSettings.bCreateSpline = Edit.bCreateSpline.GetValue();
		}
		if (Edit.bAddTransformTrack.IsSet())
		{
			InOutSettings.bAddTransformTrack = Edit.bAddTransformTrack.GetValue();
		}

		// Naming a rig or FK controls asks for a Control Rig. Only refusing the rig in the same call contradicts that.
		const bool bNamesRig = Edit.ControlRig.IsSet() && !Edit.ControlRig.GetValue().IsEmpty();
		const FString RigSelectionName = Edit.RigSelection.IsSet() ? Edit.RigSelection.GetValue().ToLower() : FString();
		const bool bSelectsExplicit = RigSelectionName == TEXT("explicit");
		const bool bSelectsFK = RigSelectionName == TEXT("fk");
		if (Edit.RigSelection.IsSet() && !bSelectsExplicit && !bSelectsFK && RigSelectionName != TEXT("auto"))
		{
			OutError = TEXT("rig_selection expects auto, fk or explicit");
			return false;
		}
		bool bRigChanged = false;
		if (bNamesRig)
		{
			if (Edit.RigSelection.IsSet() && !bSelectsExplicit)
			{
				OutError = TEXT("control_rig names a Control Rig asset, which goes with rig_selection explicit. Leave rig_selection out, or clear control_rig");
				return false;
			}
			if (!NormalizeObjectPathText(TEXT("control_rig"), Edit.ControlRig.GetValue(), ObjectPath, OutError))
			{
				return false;
			}
			if (!Environment->IsAssetAvailable(FSoftObjectPath(ObjectPath), false))
			{
				OutError = FString::Printf(TEXT("control_rig holds %s, where no Control Rig asset was found"), *ObjectPath);
				return false;
			}
			InOutSettings.ControlRigAssetPath = FSoftObjectPath(ObjectPath);
			InOutSettings.RigSelection = EAnimGenOfflineRigSelection::Explicit;
			bRigChanged = true;
		}
		else if (bSelectsExplicit)
		{
			if (Edit.ControlRig.IsSet() || InOutSettings.ControlRigAssetPath.IsNull())
			{
				OutError = TEXT("rig_selection explicit needs a Control Rig asset, name one as control_rig");
				return false;
			}
			InOutSettings.RigSelection = EAnimGenOfflineRigSelection::Explicit;
		}
		else if (Edit.RigSelection.IsSet())
		{
			InOutSettings.RigSelection = bSelectsFK ? EAnimGenOfflineRigSelection::FK : EAnimGenOfflineRigSelection::Auto;
			InOutSettings.ControlRigAssetPath.Reset();
		}
		else if (Edit.ControlRig.IsSet())
		{
			InOutSettings.ControlRigAssetPath.Reset();
			if (InOutSettings.RigSelection == EAnimGenOfflineRigSelection::Explicit)
			{
				InOutSettings.RigSelection = EAnimGenOfflineRigSelection::Auto;
			}
		}
		if (bNamesRig || bSelectsExplicit || bSelectsFK)
		{
			if (Edit.bSetupControlRig.IsSet() && !Edit.bSetupControlRig.GetValue())
			{
				OutError = TEXT("a Control Rig or FK controls were named but setup_control_rig is false. Leave setup_control_rig out, or do not name a rig");
				return false;
			}
			InOutSettings.bSetupLayeredControlRig = true;
		}
		else if (Edit.bSetupControlRig.IsSet())
		{
			InOutSettings.bSetupLayeredControlRig = Edit.bSetupControlRig.GetValue();
		}

		// A rig that is named must fit the mesh of the character, as the dialog and CreateCharacterFavorite check before they save.
		if (InOutSettings.RigSelection == EAnimGenOfflineRigSelection::Explicit && (bRigChanged || bMeshChanged || bMainMeshChanged))
		{
			USkeletalMesh* CharacterMesh = nullptr;
			if (bIsActorSource)
			{
				// The mesh of a Blueprint source is the one its main mesh component holds, which only the built actor tells.
				if (!PreparedCharacter.IsValid() && !PrepareBlueprintCharacter(InOutSettings, FString(), TEXT("main_mesh"), PreparedCharacter,
					InOutSettings.MainMesh, OutError))
				{
					return false;
				}
				const AActor* PreparedActor = PreparedCharacter.IsValid() ? PreparedCharacter->GetActor() : nullptr;
				const USkeletalMeshComponent* MainMeshComponent = PreparedActor ? InOutSettings.MainMesh.ResolveComponent(*PreparedActor) : nullptr;
				CharacterMesh = MainMeshComponent ? MainMeshComponent->GetSkeletalMeshAsset() : nullptr;
				if (!CharacterMesh)
				{
					OutError = FString::Printf(TEXT("the main mesh of the actor class %s holds no skeletal mesh, so the Control Rig %s cannot be checked against it"),
						*InOutSettings.ActorClassPath.ToString(), *InOutSettings.ControlRigAssetPath.ToString());
					return false;
				}
			}
			else
			{
				const FSoftObjectPath MeshPath = InOutSettings.SkeletalMeshPath.IsNull()
					? GetGenerationMeshPath(InOutSettings.PoseGeneratorClass.ResolveClass())
					: InOutSettings.SkeletalMeshPath;
				CharacterMesh = MeshPath.IsNull() ? nullptr : Cast<USkeletalMesh>(FindOrLoadObject(MeshPath.ToString()));
			}
			FText RigError;
			if (CharacterMesh && !FAnimGenOfflineControlRigAuthoring::ValidateRigForMesh(InOutSettings.ControlRigAssetPath, *CharacterMesh, RigError))
			{
				OutError = FString::Printf(TEXT("the Control Rig %s cannot be used for the mesh %s. %s"),
					*InOutSettings.ControlRigAssetPath.ToString(), *CharacterMesh->GetPathName(), *RigError.ToString());
				return false;
			}
		}

		struct FRetargeterKey
		{
			const TCHAR* Key;
			const TOptional<FString>* Text;
			FSoftObjectPath* Path;
		};
		const FRetargeterKey RetargeterKeys[] =
		{
			{TEXT("forward_retargeter"), &Edit.ForwardRetargeter, &InOutSettings.ForwardRetargeterPath},
			{TEXT("reverse_retargeter"), &Edit.ReverseRetargeter, &InOutSettings.ReverseRetargeterPath}
		};
		for (const FRetargeterKey& RetargeterKey : RetargeterKeys)
		{
			if (!RetargeterKey.Text || !RetargeterKey.Path || !RetargeterKey.Text->IsSet())
			{
				continue;
			}
			if (RetargeterKey.Text->GetValue().IsEmpty())
			{
				RetargeterKey.Path->Reset();
				continue;
			}
			if (!NormalizeObjectPathText(RetargeterKey.Key, RetargeterKey.Text->GetValue(), ObjectPath, OutError))
			{
				return false;
			}
			if (!Environment->IsRetargeterAvailable(FSoftObjectPath(ObjectPath)))
			{
				OutError = FString::Printf(TEXT("%s holds %s, where no IK Retargeter asset was found"), RetargeterKey.Key, *ObjectPath);
				return false;
			}
			*RetargeterKey.Path = FSoftObjectPath(ObjectPath);
		}
		return true;
	}

	// The level sequence the last OpenOrCreateLevelSequence call created, or null when that call opened one that existed.
	TWeakObjectPtr<ULevelSequence> LastCreatedLevelSequence;

	// The exact frame rate a script names with a decimal number. 23.976, 29.97 and 59.94 stand for the NTSC rates, a whole
	// rate times 1000/1001.
	FFrameRate MakeDisplayRate(float DisplayRate)
	{
		const int32 WholeRate = FMath::RoundToInt32(DisplayRate);
		if (FMath::IsNearlyEqual(DisplayRate, static_cast<float>(WholeRate), 1.0e-3f))
		{
			return FFrameRate(WholeRate, 1);
		}
		const int32 NtscBaseRate = FMath::RoundToInt32(DisplayRate * 1.001f);
		const float NtscRate = static_cast<float>(NtscBaseRate) * 1000.0f / 1001.0f;
		if (FMath::IsNearlyEqual(DisplayRate, NtscRate, 1.0e-2f))
		{
			return FFrameRate(NtscBaseRate * 1000, 1001);
		}
		return FFrameRate(FMath::RoundToInt32(DisplayRate * 1000.0f), 1000);
	}

	// Whether a new asset may be made at the package path, by the checks the Create Level Sequence menu makes. /Temp is the one
	// read only root that is allowed, for sequences that are never saved, such as the ones tests make.
	bool CanCreateLevelSequenceAt(const FString& PackageName, const FString& AssetName, FString& OutError)
	{
		if (PackageName.StartsWith(TEXT("/Temp/")))
		{
			return true;
		}
		FText Reason;
		IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
		const bool bIsWritableRoot = FPackageName::IsValidLongPackageName(PackageName, /*bIncludeReadOnlyRoots*/ false, &Reason);
		if (!bIsWritableRoot || !AssetTools.GetWritableFolderPermissionList()->PassesStartsWithFilter(PackageName)
			|| !AssetTools.IsObjectPathAllowed(PackageName, &Reason) || !AssetTools.IsNameAllowed(AssetName, &Reason))
		{
			const FString ReasonText = Reason.ToString();
			OutError = FString::Printf(
				TEXT("no level sequence can be created at %s, the folder is read only or not allowed for new assets. %s%sUse a folder under /Game, or under /Temp for a sequence that is never saved"),
				*PackageName, *ReasonText, ReasonText.IsEmpty() ? TEXT("") : TEXT(" "));
			return false;
		}
		return true;
	}

	// Splits the asset path of a level sequence into its package and asset name and checks both.
	bool SplitLevelSequencePath(const FString& AssetPath, FString& OutPackageName, FString& OutAssetName, FString& OutError)
	{
		OutPackageName = AssetPath.TrimStartAndEnd();
		OutAssetName.Reset();
		int32 DotIndex = INDEX_NONE;
		if (OutPackageName.FindChar(TEXT('.'), DotIndex))
		{
			OutAssetName = OutPackageName.Mid(DotIndex + 1);
			OutPackageName.LeftInline(DotIndex);
		}

		FText Reason;
		const bool bIsTooLong = OutPackageName.Len() >= NAME_SIZE;
		const bool bHasDoubleSlash = OutPackageName.Contains(TEXT("//"));
		if (bIsTooLong || bHasDoubleSlash || !FPackageName::IsValidLongPackageName(OutPackageName, /*bIncludeReadOnlyRoots*/ true, &Reason)
			|| FPackageName::IsScriptPackage(OutPackageName) || FPackageName::IsMemoryPackage(OutPackageName))
		{
			const FString ReasonText = bIsTooLong ? FString(TEXT("It is too long.")) : bHasDoubleSlash ? FString(TEXT("It holds a double slash.")) : Reason.ToString();
			OutError = FString::Printf(TEXT("%s is not a valid asset path. %s%sUse a package path such as /Game/Sequences/LS_Walk"),
				*AssetPath.Left(MaxNumQuotedCharacters), *ReasonText, ReasonText.IsEmpty() ? TEXT("") : TEXT(" "));
			return false;
		}
		const FString ShortName = FPackageName::GetShortName(FStringView(OutPackageName));
		if (!OutAssetName.IsEmpty() && OutAssetName != ShortName)
		{
			OutError = FString::Printf(TEXT("%s names an asset that differs from its package, use %s"), *AssetPath.Left(MaxNumQuotedCharacters), *OutPackageName);
			return false;
		}
		OutAssetName = ShortName;
		if (!FName(*OutAssetName).IsValidObjectName(Reason))
		{
			OutError = FString::Printf(TEXT("%s is not a valid asset name. %s"), *OutAssetName, *Reason.ToString());
			return false;
		}
		return true;
	}
}

FString UAnimGenOfflineScriptingSubsystem::ListCharacterFavorites()
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Scripting;

	CharacterHelpers::FFavoriteCatalog Catalog;
	FString Error;
	if (!CharacterHelpers::LoadFavoriteCatalog(Catalog, Error) || !Catalog.Store.IsValid() || !Catalog.Environment.IsValid())
	{
		RaiseScriptError(TEXT("ListCharacterFavorites"), Error);
		return FString();
	}

	TArray<const FAnimGenOfflineStoredCharacterFavorite*> Favorites;
	Favorites.Reserve(Catalog.Store->GetFavorites().Num());
	for (const FAnimGenOfflineStoredCharacterFavorite& Favorite : Catalog.Store->GetFavorites())
	{
		Favorites.Add(&Favorite);
	}
	Favorites.Sort([](const FAnimGenOfflineStoredCharacterFavorite& First, const FAnimGenOfflineStoredCharacterFavorite& Second)
		{
			return First.Favorite.Name.Compare(Second.Favorite.Name, ESearchCase::IgnoreCase) < 0;
		});

	TArray<TSharedPtr<FJsonValue>> FavoriteValues;
	FavoriteValues.Reserve(Favorites.Num());
	for (const FAnimGenOfflineStoredCharacterFavorite* StoredFavorite : Favorites)
	{
		if (!StoredFavorite)
		{
			continue;
		}
		FavoriteValues.Add(MakeShared<FJsonValueObject>(CharacterHelpers::MakeFavoriteJson(Catalog, *StoredFavorite)));
	}

	const TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetArrayField(TEXT("favorites"), FavoriteValues);
	Result->SetStringField(TEXT("load_warning"), Catalog.LoadWarning.ToString());
	return JsonToString(Result);
}

FName UAnimGenOfflineScriptingSubsystem::CreateCharacterFavorite(
	const FString& Name,
	USkeletalMesh* SkeletalMesh,
	TSubclassOf<UAnimGenOfflinePoseGenerator> PoseGeneratorClass,
	bool bCreateSpline,
	bool bAddTransformTrack,
	bool bSetupControlRig,
	UObject* ControlRigAsset,
	TSubclassOf<AActor> ActorClass,
	FName MainMeshComponentName,
	bool bUseFKControls,
	UIKRetargeter* ForwardRetargeter,
	UIKRetargeter* ReverseRetargeter,
	bool bAddToSourceControl)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("CreateCharacterFavorite");

	FString Error;
	FString TrimmedName;
	if (!CharacterHelpers::ValidateFavoriteName(Name, TEXT("Name"), TrimmedName, Error))
	{
		RaiseScriptError(FunctionName, Error);
		return NAME_None;
	}
	CharacterHelpers::FFavoriteCatalog Catalog;
	if (!CharacterHelpers::LoadFavoriteCatalog(Catalog, Error) || !Catalog.Store.IsValid())
	{
		RaiseScriptError(FunctionName, Error);
		return NAME_None;
	}
	if (!Catalog.Store->IsFavoriteNameAvailable(TrimmedName))
	{
		RaiseScriptError(FunctionName, CharacterHelpers::MakeFavoriteNameTakenError(TrimmedName));
		return NAME_None;
	}

	CharacterHelpers::FCharacterArguments Arguments;
	Arguments.SkeletalMesh = SkeletalMesh;
	Arguments.ActorClass = ActorClass.Get();
	Arguments.ControlRigAsset = ControlRigAsset;
	Arguments.ForwardRetargeter = ForwardRetargeter;
	Arguments.ReverseRetargeter = ReverseRetargeter;
	Arguments.MainMeshComponentName = MainMeshComponentName;
	Arguments.bUseFKControls = bUseFKControls;

	FAnimGenOfflineCharacterFavorite Favorite;
	TSharedPtr<FAnimGenOfflinePreparedCharacter> PreparedCharacter;
	const UClass* GeneratorClass = CharacterHelpers::ResolvePoseGeneratorClass(PoseGeneratorClass, Error);
	if (!GeneratorClass || !CharacterHelpers::BuildCharacterSettings(Arguments, GeneratorClass, nullptr, Favorite.Settings, PreparedCharacter, Error))
	{
		RaiseScriptError(FunctionName, Error);
		return NAME_None;
	}
	Favorite.FavoriteId = FName(*FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphens));
	Favorite.Name = TrimmedName;
	Favorite.Settings.bCreateSpline = bCreateSpline;
	Favorite.Settings.bAddTransformTrack = bAddTransformTrack;

	// Naming a rig or FK controls asks for a Control Rig, whatever the flag says.
	Favorite.Settings.bSetupLayeredControlRig = bSetupControlRig || ControlRigAsset != nullptr || bUseFKControls;

	EAnimGenOfflineFavoriteSourceControlAction SourceControlAction = EAnimGenOfflineFavoriteSourceControlAction::None;
	const bool bSaved = CharacterHelpers::SaveFavorite(Catalog, Favorite, bAddToSourceControl, Error, SourceControlAction);
	if (!bSaved)
	{
		RaiseScriptError(FunctionName, FString::Printf(TEXT("the favorite could not be saved. %s"), *Error));
		return NAME_None;
	}
	if (!Error.IsEmpty())
	{
		// The favorite is saved, so its id goes back to the caller. An error here would lose the id and a retry would find the name taken.
		UE_LOGFMT(LogAnimGenOffline, Warning,
			"CreateCharacterFavorite: the favorite {Name} was saved with the id {FavoriteId}, but it could not be added to source control. {Reason} Call AddCharacterFavoriteToSourceControl to try again.",
			TrimmedName, Favorite.FavoriteId.ToString(), Error);
	}
	return Favorite.FavoriteId;
}

FString UAnimGenOfflineScriptingSubsystem::UpdateCharacterFavorite(const FString& NameOrId, const FString& SettingsJson)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("UpdateCharacterFavorite");

	CharacterHelpers::FFavoriteCatalog Catalog;
	FString Error;
	const FAnimGenOfflineStoredCharacterFavorite* StoredFavorite = CharacterHelpers::LoadCatalogAndFindFavorite(NameOrId, Catalog, Error);
	if (!StoredFavorite)
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}
	const TSharedPtr<FJsonObject> Values = ParseJsonObject(SettingsJson, Error);
	if (!Values.IsValid())
	{
		RaiseScriptError(FunctionName, FString::Printf(
			TEXT("SettingsJson is not a JSON object of the favorite settings to change, such as {\"create_spline\": false}. %s"), *Error));
		return FString();
	}

	const FName FavoriteId = StoredFavorite->Favorite.FavoriteId;
	const TSharedRef<FJsonObject> ListedFavorite = CharacterHelpers::MakeFavoriteJson(Catalog, *StoredFavorite);
	FAnimGenOfflineCharacterFavorite Favorite = CharacterHelpers::GetSavedFavorite(Catalog, *StoredFavorite);
	FAnimGenOfflineCharacterSettings NewSettings = Favorite.Settings;
	CharacterHelpers::FFavoriteEdit Edit;
	if (!CharacterHelpers::ReadFavoriteEdit(*Values, *ListedFavorite, Edit, Error)
		|| !CharacterHelpers::ApplyFavoriteEdit(Catalog, Edit, NewSettings, Error))
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}
	if (NewSettings == Favorite.Settings)
	{
		ListedFavorite->SetStringField(TEXT("source_control_action"),
			GetFavoriteSourceControlActionName(EAnimGenOfflineFavoriteSourceControlAction::None));
		return JsonToString(ListedFavorite);
	}

	Favorite.Settings = NewSettings;
	EAnimGenOfflineFavoriteSourceControlAction SourceControlAction = EAnimGenOfflineFavoriteSourceControlAction::None;
	if (!CharacterHelpers::SaveFavorite(Catalog, Favorite, false, Error, SourceControlAction))
	{
		RaiseScriptError(FunctionName, FString::Printf(TEXT("the favorite %s could not be saved. %s"), *Favorite.Name, *Error));
		return FString();
	}
	return CharacterHelpers::MakeFavoriteJsonText(Catalog, FavoriteId, SourceControlAction);
}

FString UAnimGenOfflineScriptingSubsystem::RenameCharacterFavorite(const FString& NameOrId, const FString& NewName)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("RenameCharacterFavorite");

	CharacterHelpers::FFavoriteCatalog Catalog;
	FString Error;
	FString TrimmedName;
	const FAnimGenOfflineStoredCharacterFavorite* StoredFavorite = CharacterHelpers::LoadCatalogAndFindFavorite(NameOrId, Catalog, Error);
	if (!StoredFavorite || !Catalog.Store.IsValid() || !CharacterHelpers::ValidateFavoriteName(NewName, TEXT("NewName"), TrimmedName, Error))
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}
	const FName FavoriteId = StoredFavorite->Favorite.FavoriteId;
	if (!Catalog.Store->IsFavoriteNameAvailable(TrimmedName, FavoriteId))
	{
		RaiseScriptError(FunctionName, CharacterHelpers::MakeFavoriteNameTakenError(TrimmedName));
		return FString();
	}
	FAnimGenOfflineCharacterFavorite Favorite = CharacterHelpers::GetSavedFavorite(Catalog, *StoredFavorite);

	// Compared with case, so a rename that only changes the case of a name is saved.
	if (Favorite.Name.Equals(TrimmedName, ESearchCase::CaseSensitive))
	{
		const TSharedRef<FJsonObject> ListedFavorite = CharacterHelpers::MakeFavoriteJson(Catalog, *StoredFavorite);
		ListedFavorite->SetStringField(TEXT("source_control_action"),
			GetFavoriteSourceControlActionName(EAnimGenOfflineFavoriteSourceControlAction::None));
		return JsonToString(ListedFavorite);
	}

	const FString PreviousName = Favorite.Name;
	Favorite.Name = TrimmedName;
	EAnimGenOfflineFavoriteSourceControlAction SourceControlAction = EAnimGenOfflineFavoriteSourceControlAction::None;
	if (!CharacterHelpers::SaveFavorite(Catalog, Favorite, false, Error, SourceControlAction))
	{
		RaiseScriptError(FunctionName, FString::Printf(TEXT("the favorite %s could not be renamed. %s"), *PreviousName, *Error));
		return FString();
	}
	return CharacterHelpers::MakeFavoriteJsonText(Catalog, FavoriteId, SourceControlAction);
}

FName UAnimGenOfflineScriptingSubsystem::DuplicateCharacterFavorite(const FString& NameOrId, const FString& NewName, bool bAddToSourceControl)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("DuplicateCharacterFavorite");

	CharacterHelpers::FFavoriteCatalog Catalog;
	FString Error;
	const FAnimGenOfflineStoredCharacterFavorite* StoredFavorite = CharacterHelpers::LoadCatalogAndFindFavorite(NameOrId, Catalog, Error);
	if (!StoredFavorite || !Catalog.Store.IsValid())
	{
		RaiseScriptError(FunctionName, Error);
		return NAME_None;
	}

	FString CopyName;
	if (NewName.TrimStartAndEnd().IsEmpty())
	{
		// The name the Duplicate entry of the dialog proposes: the first of Copy, Copy 2, Copy 3 that is free.
		const FString SourceName = StoredFavorite->Favorite.Name.Left(CharacterHelpers::MaxFavoriteNameLength - 12);
		CopyName = SourceName + TEXT(" Copy");
		constexpr int32 MaxCopyNumber = 1000;
		for (int32 CopyNumber = 2; CopyNumber <= MaxCopyNumber && !Catalog.Store->IsFavoriteNameAvailable(CopyName); ++CopyNumber)
		{
			CopyName = FString::Printf(TEXT("%s Copy %d"), *SourceName, CopyNumber);
		}
	}
	else if (!CharacterHelpers::ValidateFavoriteName(NewName, TEXT("NewName"), CopyName, Error))
	{
		RaiseScriptError(FunctionName, Error);
		return NAME_None;
	}
	if (!Catalog.Store->IsFavoriteNameAvailable(CopyName))
	{
		RaiseScriptError(FunctionName, CharacterHelpers::MakeFavoriteNameTakenError(CopyName));
		return NAME_None;
	}

	FAnimGenOfflineCharacterFavorite Duplicate;
	Duplicate.FavoriteId = FName(*FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphens));
	Duplicate.Name = CopyName;
	Duplicate.Settings = StoredFavorite->Favorite.Settings;
	const FName SourceFavoriteId = StoredFavorite->Favorite.FavoriteId;

	FAnimGenOfflineCharacterFavoriteSaveResult SaveResult;
	{
		// Saving the favorite asset can report a problem in a message box, which a script must never open.
		const TGuardValue<bool> UnattendedGuard(GIsRunningUnattendedScript, true);
		SaveResult = Catalog.Store->DuplicateFavorite(SourceFavoriteId, Duplicate, bAddToSourceControl);
	}
	const FString SaveError = SaveResult.Error.ToString().Replace(TEXT("\n"), TEXT(" "));
	if (!SaveResult.bSaved)
	{
		RaiseScriptError(FunctionName, FString::Printf(TEXT("the favorite could not be duplicated. %s"), *SaveError));
		return NAME_None;
	}
	if (!SaveError.IsEmpty())
	{
		// The copy is saved, so its id goes back to the caller. An error here would lose the id and a retry would find the name taken.
		UE_LOGFMT(LogAnimGenOffline, Warning,
			"DuplicateCharacterFavorite: the favorite {Name} was saved with the id {FavoriteId}, but it could not be added to source control. {Reason} Call AddCharacterFavoriteToSourceControl to try again.",
			CopyName, Duplicate.FavoriteId.ToString(), SaveError);
	}
	return Duplicate.FavoriteId;
}

FString UAnimGenOfflineScriptingSubsystem::CaptureCharacterFavoriteThumbnail(const FString& NameOrId)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("CaptureCharacterFavoriteThumbnail");

	CharacterHelpers::FFavoriteCatalog Catalog;
	FString Error;
	const FAnimGenOfflineStoredCharacterFavorite* StoredFavorite = CharacterHelpers::LoadCatalogAndFindFavorite(NameOrId, Catalog, Error);
	if (!StoredFavorite || !Catalog.Store.IsValid())
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}

	// As in the dialog, a plugin default keeps its thumbnail, also while a project override changes its settings or name.
	if (StoredFavorite->bIsPluginDefault || StoredFavorite->Asset.IsNull())
	{
		RaiseScriptError(FunctionName, FString::Printf(
			TEXT("%s is a plugin default favorite, whose thumbnail is fixed. Copy it with DuplicateCharacterFavorite and capture a thumbnail for the copy"),
			*StoredFavorite->Favorite.Name));
		return FString();
	}

	// Capturing and saving can report a problem in a message box, which a script must never open.
	const TGuardValue<bool> UnattendedGuard(GIsRunningUnattendedScript, true);
	TArray<FColor> Bitmap;
	FText CaptureError;
	if (!FAnimGenOfflineMenuActions::CaptureCharacterThumbnail(Bitmap, CaptureError))
	{
		RaiseScriptError(FunctionName, FString::Printf(TEXT("the level viewport could not be captured. %s"), *CaptureError.ToString()));
		return FString();
	}
	const FString FavoriteName = StoredFavorite->Favorite.Name;
	const FName FavoriteId = StoredFavorite->Favorite.FavoriteId;
	const FAnimGenOfflineCharacterFavoriteSaveResult SaveResult = Catalog.Store->SaveThumbnail(FavoriteId, Bitmap);
	if (!SaveResult.bSaved)
	{
		RaiseScriptError(FunctionName, FString::Printf(TEXT("the thumbnail of the favorite %s could not be saved. %s"), *FavoriteName,
			*SaveResult.Error.ToString().Replace(TEXT("\n"), TEXT(" "))));
		return FString();
	}
	return CharacterHelpers::MakeFavoriteJsonText(Catalog, FavoriteId, SaveResult.SourceControlAction);
}

FString UAnimGenOfflineScriptingSubsystem::AddCharacterFavoriteToSourceControl(const FString& NameOrId)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("AddCharacterFavoriteToSourceControl");

	CharacterHelpers::FFavoriteCatalog Catalog;
	FString Error;
	const FAnimGenOfflineStoredCharacterFavorite* StoredFavorite = CharacterHelpers::LoadCatalogAndFindFavorite(NameOrId, Catalog, Error);
	if (!StoredFavorite || !Catalog.Store.IsValid())
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}
	if (StoredFavorite->Asset.IsNull())
	{
		RaiseScriptError(FunctionName, FString::Printf(
			TEXT("%s is a plugin default favorite without an asset in the project, so there is no file to add. Change it with UpdateCharacterFavorite first, which saves a project favorite"),
			*StoredFavorite->Favorite.Name));
		return FString();
	}

	// The store only marks the file for add, after it checked that source control is on and the file is saved and untracked.
	// Nothing is ever submitted.
	const FName FavoriteId = StoredFavorite->Favorite.FavoriteId;
	const FString FavoriteName = StoredFavorite->Favorite.Name;
	const FString Filename = Catalog.Store->GetFavoriteFilename(FavoriteId);
	FAnimGenOfflineCharacterFavoriteSaveResult AddResult;
	{
		const TGuardValue<bool> UnattendedGuard(GIsRunningUnattendedScript, true);
		AddResult = Catalog.Store->MarkFavoriteForAdd(FavoriteId);
	}
	if (!AddResult.bSaved)
	{
		RaiseScriptError(FunctionName, FString::Printf(TEXT("the favorite %s could not be marked for add. %s"), *FavoriteName,
			*AddResult.Error.ToString().Replace(TEXT("\n"), TEXT(" "))));
		return FString();
	}

	const TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetStringField(TEXT("id"), FavoriteId.ToString());
	Result->SetStringField(TEXT("name"), FavoriteName);
	Result->SetStringField(TEXT("file"), Filename);
	Result->SetStringField(TEXT("source_control_action"), GetFavoriteSourceControlActionName(AddResult.SourceControlAction));
	return JsonToString(Result);
}

FString UAnimGenOfflineScriptingSubsystem::RemoveCharacterFavorite(const FString& NameOrId)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("RemoveCharacterFavorite");

	CharacterHelpers::FFavoriteCatalog Catalog;
	FString Error;
	if (!CharacterHelpers::LoadFavoriteCatalog(Catalog, Error) || !Catalog.Store.IsValid())
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}
	const FAnimGenOfflineStoredCharacterFavorite* StoredFavorite = CharacterHelpers::FindFavorite(Catalog, NameOrId);
	if (!StoredFavorite)
	{
		return FString();
	}
	if (StoredFavorite->Asset.IsNull())
	{
		RaiseScriptError(FunctionName, FString::Printf(
			TEXT("%s is a plugin default favorite without a project override, so there is nothing to delete. Plugin defaults cannot be deleted"),
			*StoredFavorite->Favorite.Name));
		return FString();
	}

	// Deleting the asset can ask about remaining references, which a script must never show.
	const TGuardValue<bool> UnattendedGuard(GIsRunningUnattendedScript, true);
	const FString FavoriteName = StoredFavorite->Favorite.Name;
	const FName FavoriteId = StoredFavorite->Favorite.FavoriteId;
	const FString Filename = Catalog.Store->GetFavoriteFilename(FavoriteId);
	const FAnimGenOfflineCharacterFavoriteSaveResult RemoveResult = Catalog.Store->RemoveFavorite(FavoriteId);
	if (!RemoveResult.bSaved)
	{
		RaiseScriptError(FunctionName, FString::Printf(TEXT("the favorite %s could not be deleted. %s"), *FavoriteName, *RemoveResult.Error.ToString()));
		return FString();
	}

	const TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetStringField(TEXT("id"), FavoriteId.ToString());
	Result->SetStringField(TEXT("name"), FavoriteName);
	Result->SetStringField(TEXT("file"), Filename);
	Result->SetBoolField(TEXT("restored_plugin_default"), RemoveResult.bRestoredPluginDefault);
	Result->SetStringField(TEXT("source_control_action"), GetFavoriteSourceControlActionName(RemoveResult.SourceControlAction));
	return JsonToString(Result);
}

ULevelSequence* UAnimGenOfflineScriptingSubsystem::OpenOrCreateLevelSequence(const FString& AssetPath, float DisplayRate, float DurationSeconds)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("OpenOrCreateLevelSequence");

	// Zero stands for what the project gives a new level sequence.
	const bool bUsesProjectRate = DisplayRate == 0.0f;
	const bool bUsesProjectDuration = DurationSeconds == 0.0f;
	if (!bUsesProjectRate
		&& (!FMath::IsFinite(DisplayRate) || DisplayRate < CharacterHelpers::MinSequenceDisplayRate || DisplayRate > CharacterHelpers::MaxSequenceDisplayRate))
	{
		RaiseScriptError(FunctionName, FString::Printf(TEXT("DisplayRate must be 0 for the project default, or a number of frames per second from %.0f to %.0f"),
			CharacterHelpers::MinSequenceDisplayRate, CharacterHelpers::MaxSequenceDisplayRate));
		return nullptr;
	}
	if (!bUsesProjectDuration
		&& (!FMath::IsFinite(DurationSeconds) || !(DurationSeconds > 0.0f) || DurationSeconds > CharacterHelpers::MaxSequenceDurationSeconds))
	{
		RaiseScriptError(FunctionName, FString::Printf(TEXT("DurationSeconds must be 0 for the project default, or a number above zero and at most %.0f seconds"),
			CharacterHelpers::MaxSequenceDurationSeconds));
		return nullptr;
	}
	FString PackageName;
	FString AssetName;
	FString Error;
	if (!CharacterHelpers::SplitLevelSequencePath(AssetPath, PackageName, AssetName, Error))
	{
		RaiseScriptError(FunctionName, Error);
		return nullptr;
	}
	const FString ObjectPath = PackageName + TEXT(".") + AssetName;

	// What is at the path is asked of the objects in memory and of the asset registry, so nothing is loaded only to look at its
	// class. An asset that exists is opened as it is. Its display rate and duration are not touched.
	UObject* ExistingObject = FindObject<UObject>(nullptr, *ObjectPath);
	ULevelSequence* Sequence = Cast<ULevelSequence>(ExistingObject);
	FString ExistingClassName = ExistingObject && !Sequence ? ExistingObject->GetClass()->GetName() : FString();
	if (!ExistingObject)
	{
		const IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
		const FAssetData AssetData = AssetRegistry.GetAssetByObjectPath(FSoftObjectPath(ObjectPath));
		if (AssetData.IsValid() && AssetData.IsInstanceOf(ULevelSequence::StaticClass()))
		{
			Sequence = Cast<ULevelSequence>(AssetData.GetAsset());
			if (!Sequence)
			{
				RaiseScriptError(FunctionName, FString::Printf(TEXT("the level sequence %s could not be loaded"), *ObjectPath));
				return nullptr;
			}
		}
		else if (AssetData.IsValid())
		{
			ExistingClassName = AssetData.AssetClassPath.GetAssetName().ToString();
		}
	}
	if (!ExistingClassName.IsEmpty())
	{
		RaiseScriptError(FunctionName, FString::Printf(TEXT("%s already holds a %s, which is not a level sequence. Choose another path"),
			*ObjectPath, *ExistingClassName));
		return nullptr;
	}

	bool bCreated = false;
	if (!Sequence)
	{
		if (FPackageName::DoesPackageExist(PackageName))
		{
			RaiseScriptError(FunctionName, FString::Printf(TEXT("the package %s exists but holds no level sequence named %s. Choose another path"),
				*PackageName, *AssetName));
			return nullptr;
		}
		if (!CharacterHelpers::CanCreateLevelSequenceAt(PackageName, AssetName, Error))
		{
			RaiseScriptError(FunctionName, Error);
			return nullptr;
		}

		// Everything that can refuse the new sequence is checked before it is created, so a refusal leaves no asset behind.
		UFactory* LevelSequenceFactory = FAnimGenOfflineMenuActions::FindLevelSequenceFactory();
		if (!LevelSequenceFactory)
		{
			RaiseScriptError(FunctionName, TEXT("no Level Sequence factory was found. Make sure the Level Sequence editor plugin is enabled"));
			return nullptr;
		}
		if (!GEditor || !FSlateApplication::IsInitialized())
		{
			RaiseScriptError(FunctionName,
				TEXT("the level editor Sequencer is only available in an editor with a user interface, so no level sequence was created"));
			return nullptr;
		}
		const FAnimGenOfflineGenerationManager* GenerationManager = FAnimGenOfflineModule::GetGenerationManager();
		if (ULevelSequenceEditorBlueprintLibrary::GetCurrentLevelSequence() && GenerationManager && GenerationManager->IsBusy())
		{
			RaiseScriptError(FunctionName, FString::Printf(
				TEXT("animations are generating, and opening %s in Sequencer would end them without a result, so no level sequence was created. Wait until GetGenerationStatus reports idle, or call CancelGeneration first"),
				*ObjectPath));
			return nullptr;
		}

		// A rate that does not divide the tick resolution of a new level sequence gets the first one Sequencer offers that it
		// divides. The check is the one Sequencer makes for its display rate menu.
		const FFrameRate NewDisplayRate = bUsesProjectRate ? FFrameRate() : CharacterHelpers::MakeDisplayRate(DisplayRate);
		FFrameRate NewTickResolution;
		if (!bUsesProjectRate)
		{
			ULevelSequence* ProbeSequence = NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transient);
			ProbeSequence->Initialize();
			const UMovieScene* ProbeMovieScene = ProbeSequence->GetMovieScene();
			const FFrameRate ProbeTickResolution = ProbeMovieScene ? ProbeMovieScene->GetTickResolution() : FFrameRate(24000, 1);
			ProbeSequence->MarkAsGarbage();
			const FFrameRate TickResolutionChoices[] = {ProbeTickResolution, FFrameRate(60000, 1), FFrameRate(120000, 1)};
			bool bFoundTickResolution = false;
			for (const FFrameRate& TickResolutionChoice : TickResolutionChoices)
			{
				if (NewDisplayRate.IsMultipleOf(TickResolutionChoice))
				{
					NewTickResolution = TickResolutionChoice;
					bFoundTickResolution = true;
					break;
				}
			}
			if (!bFoundTickResolution)
			{
				RaiseScriptError(FunctionName, FString::Printf(
					TEXT("a DisplayRate of %g fits no tick resolution of a level sequence. Use a rate such as 23.976, 24, 25, 29.97, 30, 48, 50, 59.94, 60 or 120, or 0 for the project default"),
					DisplayRate));
				return nullptr;
			}
		}

		// The same factory as Create Level Sequence in the menu, without its dialog. It gives the sequence the display rate and
		// the playback range of the project. The asset is announced and left unsaved.
		UPackage* Package = CreatePackage(*PackageName);
		Sequence = Package ? Cast<ULevelSequence>(LevelSequenceFactory->FactoryCreateNew(ULevelSequence::StaticClass(), Package, FName(*AssetName),
			RF_Public | RF_Standalone | RF_Transactional, nullptr, GWarn)) : nullptr;
		UMovieScene* MovieScene = Sequence ? Sequence->GetMovieScene() : nullptr;
		if (!Package || !Sequence || !MovieScene)
		{
			RaiseScriptError(FunctionName, FString::Printf(TEXT("the level sequence %s could not be created"), *ObjectPath));
			return nullptr;
		}
		if (!bUsesProjectRate)
		{
			if (NewTickResolution != MovieScene->GetTickResolution())
			{
				// The sequence is empty, so the resolution is set without moving any time. The factory laid the project range out
				// in the old ticks, so it is laid out again.
				MovieScene->SetTickResolutionDirectly(NewTickResolution);
				if (const UMovieSceneToolsProjectSettings* ProjectSettings = GetDefault<UMovieSceneToolsProjectSettings>())
				{
					MovieScene->SetPlaybackRange((ProjectSettings->DefaultStartTime * NewTickResolution).FloorToFrame(),
						(ProjectSettings->DefaultDuration * NewTickResolution).FloorToFrame().Value);
				}
			}
			MovieScene->SetDisplayRate(NewDisplayRate);
		}
		if (!bUsesProjectDuration)
		{
			const FFrameRate TickResolution = MovieScene->GetTickResolution();
			const FFrameRate SequenceDisplayRate = MovieScene->GetDisplayRate();
			const int32 NumDisplayFrames = FMath::Max(FMath::RoundToInt32(DurationSeconds * SequenceDisplayRate.AsDecimal()), 1);
			const FFrameNumber EndTick = FFrameRate::TransformTime(FFrameTime(FFrameNumber(NumDisplayFrames)), SequenceDisplayRate, TickResolution).RoundToFrame();
			const double EndSeconds = TickResolution.AsSeconds(FFrameTime(EndTick));
			MovieScene->SetPlaybackRange(TRange<FFrameNumber>(FFrameNumber(0), EndTick));
			MovieScene->SetWorkingRange(-0.1 * EndSeconds, 1.1 * EndSeconds);
			MovieScene->SetViewRange(-0.1 * EndSeconds, 1.1 * EndSeconds);
		}
		FAssetRegistryModule::AssetCreated(Sequence);
		Package->MarkPackageDirty();
		bCreated = true;
	}

	if (!OpenSequencer(Sequence, Error).IsValid())
	{
		if (bCreated)
		{
			// A sequence this call made and could not show is taken away again, so the call leaves nothing behind.
			TArray<UObject*> ObjectsToDelete;
			ObjectsToDelete.Add(Sequence);
			ObjectTools::DeleteObjectsUnchecked(ObjectsToDelete);
			CharacterHelpers::LastCreatedLevelSequence.Reset();
			RaiseScriptError(FunctionName, FString::Printf(TEXT("the level sequence %s was not created, because %s"), *ObjectPath, *Error));
			return nullptr;
		}
		RaiseScriptError(FunctionName, FString::Printf(TEXT("the level sequence %s is loaded, but %s"), *ObjectPath, *Error));
	}

	// DescribeLevelSequence tells from this whether the last call made the sequence or opened one that was there.
	CharacterHelpers::LastCreatedLevelSequence = bCreated ? Sequence : nullptr;
	return Sequence;
}

FString UAnimGenOfflineScriptingSubsystem::DescribeLevelSequence(ULevelSequence* Sequence)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("DescribeLevelSequence");

	const UMovieScene* MovieScene = IsValid(Sequence) ? Sequence->GetMovieScene() : nullptr;
	if (!MovieScene)
	{
		RaiseScriptError(FunctionName, TEXT("the level sequence is null or has no movie scene. Pass a level sequence asset, for example from OpenOrCreateLevelSequence"));
		return FString();
	}

	const UPackage* Package = Sequence->GetPackage();
	const FFrameRate DisplayRate = MovieScene->GetDisplayRate();
	const FFrameRate TickResolution = MovieScene->GetTickResolution();
	const TRange<FFrameNumber> PlaybackRange = MovieScene->GetPlaybackRange();
	const bool bHasBounds = PlaybackRange.HasLowerBound() && PlaybackRange.HasUpperBound();
	const FFrameNumber StartTick = bHasBounds ? UE::MovieScene::DiscreteInclusiveLower(PlaybackRange) : FFrameNumber(0);
	const FFrameNumber EndTick = bHasBounds ? UE::MovieScene::DiscreteExclusiveUpper(PlaybackRange) : FFrameNumber(0);
	const TSharedPtr<ISequencer> OpenedSequencer = FAnimGenOfflineEditorHelpers::GetLevelEditorSequencer();

	const TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetField(TEXT("sequence"), MakeJsonObjectPath(Sequence));
	Result->SetBoolField(TEXT("created_by_last_open_or_create"), CharacterHelpers::LastCreatedLevelSequence.Get() == Sequence);
	Result->SetBoolField(TEXT("exists_on_disk"), Package && FPackageName::DoesPackageExist(Package->GetName()));
	Result->SetBoolField(TEXT("is_dirty"), Package && Package->IsDirty());
	Result->SetBoolField(TEXT("is_open_in_sequencer"), OpenedSequencer.IsValid() && OpenedSequencer->GetFocusedMovieSceneSequence() == Sequence);
	Result->SetNumberField(TEXT("display_rate"), DisplayRate.AsDecimal());
	Result->SetStringField(TEXT("display_rate_fraction"), FString::Printf(TEXT("%d/%d"), DisplayRate.Numerator, DisplayRate.Denominator));
	Result->SetNumberField(TEXT("tick_resolution"), TickResolution.AsDecimal());
	Result->SetNumberField(TEXT("start_frame"), FFrameRate::TransformTime(FFrameTime(StartTick), TickResolution, DisplayRate).AsDecimal());
	Result->SetNumberField(TEXT("end_frame"), FFrameRate::TransformTime(FFrameTime(EndTick), TickResolution, DisplayRate).AsDecimal());
	Result->SetNumberField(TEXT("duration_seconds"), TickResolution.AsSeconds(FFrameTime(EndTick - StartTick)));
	return JsonToString(Result);
}

UAnimGenOfflineGeneratorSection* UAnimGenOfflineScriptingSubsystem::AddCharacter(
	ULevelSequence* Sequence,
	USkeletalMesh* SkeletalMesh,
	TSubclassOf<UAnimGenOfflinePoseGenerator> PoseGeneratorClass,
	EAnimGenOfflineCharacterFeature CreateSpline,
	EAnimGenOfflineCharacterFeature AddTransformTrack,
	EAnimGenOfflineCharacterFeature SetupControlRig,
	UObject* ControlRigAsset,
	TSubclassOf<AActor> ActorClass,
	FName MainMeshComponentName,
	bool bUseFKControls,
	UIKRetargeter* ForwardRetargeter,
	UIKRetargeter* ReverseRetargeter)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("AddCharacter");

	FString Error;
	if (!OpenSequencer(Sequence, Error).IsValid())
	{
		RaiseScriptError(FunctionName, Error);
		return nullptr;
	}

	// What the caller leaves open follows the Add Character Defaults of the project settings, as the dialog does.
	// Naming a rig or FK controls asks for a rig, so only an explicit Disabled together with one is a contradiction.
	const UAnimGenOfflineEditorSettings* Settings = GetDefault<UAnimGenOfflineEditorSettings>();
	bool bCreateSpline = false;
	bool bAddTransformTrack = false;
	bool bSetupControlRig = false;
	if (!CharacterHelpers::ResolveCharacterFeature(CreateSpline,
			Settings ? Settings->GetCreateSplineForNewCharacter() : AnimGenOffline::bDefaultCreateSplineForNewCharacter,
			TEXT("CreateSpline"), bCreateSpline, Error)
		|| !CharacterHelpers::ResolveCharacterFeature(AddTransformTrack,
			Settings ? Settings->GetAddTransformTrackForNewCharacter() : AnimGenOffline::bDefaultAddTransformTrackForNewCharacter,
			TEXT("AddTransformTrack"), bAddTransformTrack, Error)
		|| !CharacterHelpers::ResolveCharacterFeature(SetupControlRig,
			Settings ? Settings->GetSetupLayeredControlRigForNewCharacter() : AnimGenOffline::bDefaultSetupLayeredControlRigForNewCharacter,
			TEXT("SetupControlRig"), bSetupControlRig, Error))
	{
		RaiseScriptError(FunctionName, Error);
		return nullptr;
	}
	if (ControlRigAsset || bUseFKControls)
	{
		if (SetupControlRig == EAnimGenOfflineCharacterFeature::Disabled)
		{
			RaiseScriptError(FunctionName,
				TEXT("ControlRigAsset or bUseFKControls was given but no Control Rig is to be set up. Do not disable the Control Rig, or leave both unset"));
			return nullptr;
		}
		bSetupControlRig = true;
	}

	CharacterHelpers::FCharacterArguments Arguments;
	Arguments.SkeletalMesh = SkeletalMesh;
	Arguments.ActorClass = ActorClass.Get();
	Arguments.ControlRigAsset = ControlRigAsset;
	Arguments.ForwardRetargeter = ForwardRetargeter;
	Arguments.ReverseRetargeter = ReverseRetargeter;
	Arguments.MainMeshComponentName = MainMeshComponentName;
	Arguments.bUseFKControls = bUseFKControls;

	FAnimGenOfflineCharacterSettings CharacterSettings;
	TSharedPtr<FAnimGenOfflinePreparedCharacter> PreparedCharacter;
	UClass* GeneratorClass = CharacterHelpers::ResolvePoseGeneratorClass(PoseGeneratorClass, Error);
	if (!GeneratorClass || !CharacterHelpers::BuildCharacterSettings(Arguments, GeneratorClass, Sequence, CharacterSettings, PreparedCharacter, Error))
	{
		RaiseScriptError(FunctionName, Error);
		return nullptr;
	}
	CharacterSettings.bCreateSpline = bCreateSpline;
	CharacterSettings.bAddTransformTrack = bAddTransformTrack;
	CharacterSettings.bSetupLayeredControlRig = bSetupControlRig;
	return CharacterHelpers::AddCharacterWithOptions(FunctionName, Sequence,
		CharacterHelpers::MakeAddCharacterOptions(CharacterSettings, GeneratorClass, PreparedCharacter));
}

UAnimGenOfflineGeneratorSection* UAnimGenOfflineScriptingSubsystem::AddCharacterFromFavorite(ULevelSequence* Sequence, const FString& FavoriteNameOrId)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("AddCharacterFromFavorite");

	CharacterHelpers::FFavoriteCatalog Catalog;
	FString Error;
	const FAnimGenOfflineStoredCharacterFavorite* StoredFavorite = CharacterHelpers::LoadCatalogAndFindFavorite(FavoriteNameOrId, Catalog, Error);
	if (!StoredFavorite || !Catalog.Environment.IsValid())
	{
		RaiseScriptError(FunctionName, Error);
		return nullptr;
	}
	FAnimGenOfflineCharacterSettings Settings = StoredFavorite->Favorite.Settings;
	const FText IncompleteReason = Catalog.Environment->GetIncompleteReason(Settings);
	if (!IncompleteReason.IsEmpty())
	{
		RaiseScriptError(FunctionName, FString::Printf(TEXT("the favorite %s is incomplete and cannot be added. %s"),
			*StoredFavorite->Favorite.Name, *IncompleteReason.ToString()));
		return nullptr;
	}
	UClass* GeneratorClass = CharacterHelpers::ResolvePoseGeneratorClass(Settings.PoseGeneratorClass.TryLoadClass<UAnimGenOfflinePoseGenerator>(), Error);
	if (!GeneratorClass)
	{
		RaiseScriptError(FunctionName, Error);
		return nullptr;
	}

	TSharedPtr<FAnimGenOfflinePreparedCharacter> PreparedCharacter;
	if (Settings.Source == EAnimGenOfflineCharacterSource::SkeletalMesh)
	{
		// Only a favorite without a mesh takes the generation mesh, a mesh that is named and gone must not be replaced silently.
		const USkeletalMesh* FavoriteMesh = Cast<USkeletalMesh>(Settings.SkeletalMeshPath.TryLoad());
		if (!FavoriteMesh && !Settings.SkeletalMeshPath.IsNull())
		{
			RaiseScriptError(FunctionName, FString::Printf(TEXT("the skeletal mesh %s of the favorite %s could not be loaded"),
				*Settings.SkeletalMeshPath.ToString(), *StoredFavorite->Favorite.Name));
			return nullptr;
		}
		if (!CharacterHelpers::ResolveSkeletalMeshPath(FavoriteMesh, GeneratorClass, Settings.SkeletalMeshPath, Error))
		{
			RaiseScriptError(FunctionName, Error);
			return nullptr;
		}
	}
	else if (!CharacterHelpers::PrepareBlueprintCharacter(Settings, FString(), TEXT("the key main_mesh of UpdateCharacterFavorite"), PreparedCharacter,
		Settings.MainMesh, Error))
	{
		RaiseScriptError(FunctionName, FString::Printf(TEXT("the favorite %s cannot be added, %s"), *StoredFavorite->Favorite.Name, *Error));
		return nullptr;
	}

	FAnimGenOfflineAddCharacterOptions Options = CharacterHelpers::MakeAddCharacterOptions(Settings, GeneratorClass, PreparedCharacter);
	Options.CharacterFavoriteId = StoredFavorite->Favorite.FavoriteId;
	UAnimGenOfflineGeneratorSection* Section = CharacterHelpers::AddCharacterWithOptions(FunctionName, Sequence, Options);
	if (Section)
	{
		CharacterHelpers::RecordFavoriteUse(Options.CharacterFavoriteId);
	}
	return Section;
}

FString UAnimGenOfflineScriptingSubsystem::RemoveCharacter(UAnimGenOfflineGeneratorSection* Section, bool bRemoveSpline)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("RemoveCharacter");

	FString Error;
	const TSharedPtr<ISequencer> Sequencer = OpenSequencerForSection(Section, Error);
	UMovieScene* MovieScene = FindMovieScene(Section);
	if (!Sequencer.IsValid() || !Section || !MovieScene)
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}
	if (MovieScene->IsReadOnly() || !Sequencer->IsAllowedToChange())
	{
		RaiseScriptError(FunctionName, TEXT("the level sequence of the section is read only"));
		return FString();
	}
	const FGuid CharacterBinding = CharacterHelpers::FindActorBinding(*MovieScene, Section->GetBindingGuid());
	const FMovieSceneBinding* Binding = CharacterBinding.IsValid() ? MovieScene->FindBinding(CharacterBinding) : nullptr;
	if (!Binding)
	{
		RaiseScriptError(FunctionName, TEXT("the section is not on a track of an object binding, so it has no character to remove"));
		return FString();
	}
	const AActor* Actor = FAnimGenOfflineEditorHelpers::FindActorForSection(*Section, *Sequencer);

	// An actor that was there before the generated animation is not this character's to destroy. Only the track goes then.
	if (!Section->OwnsCharacterActor() || !FAnimGenOfflineEditorHelpers::OwnsBoundActor(*Sequencer, *MovieScene, CharacterBinding))
	{
		const TSharedRef<FJsonObject> TrackJson = MakeShared<FJsonObject>();
		if (!CharacterHelpers::RemoveGeneratedAnimation(LOCTEXT("RemoveCharacterTrack", "Remove Generated Animation Track"), *Sequencer, *MovieScene,
			*Section, CharacterBinding, Actor, *TrackJson))
		{
			RaiseScriptError(FunctionName, TEXT("nothing could be removed, the section is not on a track of the sequence that is open in Sequencer"));
			return FString();
		}
		TrackJson->SetArrayField(TEXT("removed_bindings"), TArray<TSharedPtr<FJsonValue>>());
		TrackJson->SetField(TEXT("removed_actor"), MakeShared<FJsonValueNull>());
		TrackJson->SetStringField(TEXT("removed_actor_label"), FString());
		TrackJson->SetField(TEXT("removed_spline"), MakeShared<FJsonValueNull>());
		TrackJson->SetBoolField(TEXT("spline_kept_for_other_characters"), false);
		TrackJson->SetField(TEXT("removed_folder"), MakeShared<FJsonValueNull>());
		return JsonToString(TrackJson);
	}

	// What is about to go is gathered before anything changes: the sections, the actor, the splines and the folder.
	TArray<UAnimGenOfflineGeneratorSection*> CharacterSections;
	FAnimGenOfflineEditorHelpers::CollectAllGeneratorSectionsForBinding(*Sequencer, CharacterBinding, CharacterSections);
	CharacterSections.AddUnique(Section);
	const FString ActorPath = GetObjectPathString(Actor);
	const FString ActorLabel = Actor ? GetActorLabelWithoutWriting(*Actor) : FString();

	TSet<FGuid> BindingsToRemove;
	BindingsToRemove.Add(CharacterBinding);
	TArray<FGuid> SplineBindings;
	CharacterHelpers::FindSplineBindings(*Sequencer, *MovieScene, *Binding, SplineBindings);
	FString RemovedSplineName;
	bool bSplineIsShared = false;
	for (const FGuid& SplineBinding : SplineBindings)
	{
		if (!bRemoveSpline)
		{
			continue;
		}
		if (CharacterHelpers::IsConstraintTargetOfOthers(*MovieScene, SplineBinding, CharacterBinding))
		{
			bSplineIsShared = true;
			continue;
		}
		BindingsToRemove.Add(SplineBinding);
		if (RemovedSplineName.IsEmpty())
		{
			RemovedSplineName = MovieScene->GetObjectDisplayName(SplineBinding).ToString();
		}
	}
	UMovieSceneFolder* Folder = FAnimGenOfflineEditorHelpers::FindFolderForGuid(MovieScene, CharacterBinding);
	const FString FolderName = Folder ? Folder->GetFolderName().ToString() : FString();

	// Removing bindings refreshes the Sequencer tree inside the transaction, which must end with this call.
	RequestSelectionSyncOutsideTransaction(*Sequencer);
	SectionHelpers::FScriptingTransaction Transaction(LOCTEXT("RemoveCharacter", "Remove Character"));
	bool bRemoved = false;
	bool bRemovedFolder = false;
	{
		// The delete action can report a problem in a message box, which a script must never open.
		const TGuardValue<bool> UnattendedGuard(GIsRunningUnattendedScript, true);
		bRemoved = FAnimGenOfflineMenuActions::DeleteBindingsTracksAndFolders(*Sequencer, *MovieScene, BindingsToRemove,
			TSet<UMovieSceneTrack*>(), TSet<UMovieSceneFolder*>());

		// The folder Add Character made for the character goes with it once nothing else is left inside.
		const bool bFolderIsEmpty = Folder && Folder->GetChildObjectBindings().Num() == 0 && Folder->GetChildTracks().Num() == 0
			&& Folder->GetChildFolders().Num() == 0;
		if (bRemoved && bFolderIsEmpty)
		{
			TSet<UMovieSceneFolder*> EmptyFolders;
			EmptyFolders.Add(Folder);
			bRemovedFolder = FAnimGenOfflineMenuActions::DeleteBindingsTracksAndFolders(*Sequencer, *MovieScene, TSet<FGuid>(),
				TSet<UMovieSceneTrack*>(), EmptyFolders);
		}
	}
	if (!bRemoved)
	{
		Transaction.CancelUnchanged();
		RaiseScriptError(FunctionName, TEXT("nothing could be removed, the binding of the character is not part of the sequence that is open in Sequencer"));
		return FString();
	}

	// A generation of a removed section would finish into nothing.
	if (FAnimGenOfflineGenerationManager* Manager = FAnimGenOfflineModule::GetGenerationManager())
	{
		for (const UAnimGenOfflineGeneratorSection* CharacterSection : CharacterSections)
		{
			if (CharacterSection)
			{
				Manager->CancelRequestsFor(CharacterSection);
			}
		}
	}

	TArray<FString> RemovedBindingTexts;
	RemovedBindingTexts.Reserve(BindingsToRemove.Num());
	bool bRemovedSpline = false;
	for (const FGuid& BindingGuid : BindingsToRemove)
	{
		if (!MovieScene->FindBinding(BindingGuid))
		{
			RemovedBindingTexts.Add(BindingGuid.ToString(EGuidFormats::DigitsWithHyphens));
			bRemovedSpline |= BindingGuid != CharacterBinding;
		}
	}
	const bool bRemovedCharacterBinding = MovieScene->FindBinding(CharacterBinding) == nullptr;
	int32 NumRemovedSections = 0;
	for (const UAnimGenOfflineGeneratorSection* CharacterSection : CharacterSections)
	{
		if (!CharacterSection)
		{
			continue;
		}
		const UMovieSceneTrack* SectionTrack = CharacterSection->GetTypedOuter<UMovieSceneTrack>();
		const bool bIsOnTrack = SectionTrack && SectionTrack->HasSection(*CharacterSection);
		NumRemovedSections += !bIsOnTrack || !CharacterSection->GetBindingGuid().IsValid() ? 1 : 0;
	}

	const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
	Json->SetField(TEXT("sequence"), MakeJsonObjectPath(FindLevelSequence(Section)));
	Json->SetStringField(TEXT("removed_scope"), TEXT("character"));
	Json->SetArrayField(TEXT("removed_bindings"), MakeJsonStringArray(RemovedBindingTexts));
	if (bRemovedCharacterBinding && !ActorPath.IsEmpty())
	{
		Json->SetStringField(TEXT("removed_actor"), ActorPath);
	}
	else
	{
		Json->SetField(TEXT("removed_actor"), MakeShared<FJsonValueNull>());
	}
	Json->SetStringField(TEXT("removed_actor_label"), bRemovedCharacterBinding ? ActorLabel : FString());
	if (bRemovedSpline)
	{
		Json->SetStringField(TEXT("removed_spline"), RemovedSplineName);
	}
	else
	{
		Json->SetField(TEXT("removed_spline"), MakeShared<FJsonValueNull>());
	}
	Json->SetBoolField(TEXT("spline_kept_for_other_characters"), bSplineIsShared);
	if (bRemovedFolder)
	{
		Json->SetStringField(TEXT("removed_folder"), FolderName);
	}
	else
	{
		Json->SetField(TEXT("removed_folder"), MakeShared<FJsonValueNull>());
	}
	Json->SetNumberField(TEXT("num_removed_sections"), NumRemovedSections);
	return JsonToString(Json);
}

FString UAnimGenOfflineScriptingSubsystem::RemoveGeneratedAnimationTrack(UAnimGenOfflineGeneratorSection* Section)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("RemoveGeneratedAnimationTrack");

	FString Error;
	const TSharedPtr<ISequencer> Sequencer = OpenSequencerForSection(Section, Error);
	UMovieScene* MovieScene = FindMovieScene(Section);
	if (!Sequencer.IsValid() || !Section || !MovieScene)
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}
	if (MovieScene->IsReadOnly() || !Sequencer->IsAllowedToChange())
	{
		RaiseScriptError(FunctionName, TEXT("the level sequence of the section is read only"));
		return FString();
	}
	const FGuid ActorBinding = CharacterHelpers::FindActorBinding(*MovieScene, Section->GetBindingGuid());
	if (!ActorBinding.IsValid() || !MovieScene->FindBinding(ActorBinding))
	{
		RaiseScriptError(FunctionName, TEXT("the section is not on a track of an object binding, so there is no track to remove"));
		return FString();
	}

	const AActor* Actor = FAnimGenOfflineEditorHelpers::FindActorForSection(*Section, *Sequencer);
	const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
	if (!CharacterHelpers::RemoveGeneratedAnimation(LOCTEXT("RemoveGeneratedAnimationTrack", "Remove Generated Animation Track"), *Sequencer, *MovieScene,
		*Section, ActorBinding, Actor, *Json))
	{
		RaiseScriptError(FunctionName, TEXT("nothing could be removed, the section is not on a track of the sequence that is open in Sequencer"));
		return FString();
	}
	return JsonToString(Json);
}

FString UAnimGenOfflineScriptingSubsystem::DescribeCharacter(UAnimGenOfflineGeneratorSection* Section)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("DescribeCharacter");

	FString Error;
	const TSharedPtr<ISequencer> Sequencer = OpenSequencerForSection(Section, Error);
	const UMovieScene* MovieScene = FindMovieScene(Section);
	if (!Sequencer.IsValid() || !Section || !MovieScene)
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}
	const FGuid BindingGuid = Section->GetBindingGuid();
	const FMovieSceneBinding* Binding = MovieScene->FindBinding(BindingGuid);
	if (!Binding)
	{
		RaiseScriptError(FunctionName, TEXT("the section is not on a track of an object binding, so it has no character"));
		return FString();
	}

	const AActor* Actor = FAnimGenOfflineEditorHelpers::FindActorForSection(*Section, *Sequencer);
	const USkeletalMeshComponent* MeshComponent = FAnimGenOfflineEditorHelpers::FindSkeletalMeshComponent(Section, *Sequencer);
	FGuid SplineBinding;
	const AAnimGenOfflineSplineActor* SplineActor = CharacterHelpers::FindSplineActor(*Sequencer, *Binding, SplineBinding);
	const UMovieSceneControlRigParameterTrack* RigTrack = FAnimGenOfflineControlRigAuthoring::FindAvailableTrack(*Sequencer, BindingGuid);
	const UControlRig* ControlRig = RigTrack ? RigTrack->GetControlRig() : nullptr;

	bool bHasTransformTrack = false;
	TArray<FString> TrackClassNames;
	TrackClassNames.Reserve(Binding->GetTracks().Num());
	const UAnimGenOfflineGeneratorTrack* TransformSources = nullptr;
	for (const UMovieSceneTrack* Track : Binding->GetTracks())
	{
		if (!Track)
		{
			continue;
		}
		bHasTransformTrack |= Track->IsA<UMovieScene3DTransformTrack>();
		TrackClassNames.Add(Track->GetClass()->GetName());
		const UAnimGenOfflineGeneratorTrack* GeneratorTrack = Cast<UAnimGenOfflineGeneratorTrack>(Track);
		if (!TransformSources && GeneratorTrack && (GeneratorTrack->AuthoringTransformTrack || GeneratorTrack->GeneratedTransformTrack))
		{
			TransformSources = GeneratorTrack;
		}
	}

	// GeneratedAnimation movement keys the generated root motion on a second transform track and mutes the authored one while it plays.
	TArray<TSharedPtr<FJsonValue>> TransformTrackValues;
	TransformTrackValues.Reserve(Binding->GetTracks().Num());
	for (const UMovieSceneTrack* Track : Binding->GetTracks())
	{
		if (!Track || !Track->IsA<UMovieScene3DTransformTrack>())
		{
			continue;
		}
		const TCHAR* Role = TEXT("transform");
		if (TransformSources && TransformSources->GeneratedTransformTrack.Get() == Track)
		{
			Role = TEXT("generated");
		}
		else if (TransformSources && TransformSources->AuthoringTransformTrack.Get() == Track)
		{
			Role = TEXT("authored");
		}
		const TSharedRef<FJsonObject> TransformTrackJson = MakeShared<FJsonObject>();
		TransformTrackJson->SetStringField(TEXT("path"), Track->GetPathName());
		TransformTrackJson->SetStringField(TEXT("role"), Role);
		TransformTrackJson->SetBoolField(TEXT("is_muted"), Track->IsEvalDisabled());
		TransformTrackValues.Add(MakeShared<FJsonValueObject>(TransformTrackJson));
	}

	const TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetField(TEXT("sequence"), MakeJsonObjectPath(FindLevelSequence(Section)));
	Result->SetField(TEXT("section"), MakeJsonObjectPath(Section));
	Result->SetStringField(TEXT("binding_guid"), BindingGuid.ToString(EGuidFormats::DigitsWithHyphens));
	Result->SetStringField(TEXT("binding_name"), MovieScene->GetObjectDisplayName(BindingGuid).ToString());
	Result->SetField(TEXT("actor"), MakeJsonObjectPath(Actor));
	Result->SetStringField(TEXT("actor_label"), Actor ? GetActorLabelWithoutWriting(*Actor) : FString());

	// The fields that change with no edit. Sequencer replaces the actor objects of a spawned character and spline whenever it spawns them again.
	static const TArray<FString> VolatileFields = {TEXT("actor"), TEXT("spline_actor")};
	Result->SetArrayField(TEXT("volatile_fields"), MakeJsonStringArray(VolatileFields));

	// Whether RemoveCharacter destroys the actor. False for an actor that was there before the generated animation.
	Result->SetBoolField(TEXT("owns_actor"), Section->OwnsCharacterActor()
		&& FAnimGenOfflineEditorHelpers::OwnsBoundActor(*Sequencer, *MovieScene, BindingGuid));
	Result->SetField(TEXT("actor_class"), MakeJsonObjectPath(Actor ? Actor->GetClass() : nullptr));
	Result->SetField(TEXT("skeletal_mesh"), MakeJsonObjectPath(MeshComponent ? MeshComponent->GetSkeletalMeshAsset() : nullptr));
	Result->SetStringField(TEXT("main_mesh"), Section->HasExplicitMainMesh() ? CharacterHelpers::GetMainMeshText(Section->GetMainMeshLocator()) : FString());
	Result->SetField(TEXT("spline_actor"), MakeJsonObjectPath(SplineActor));
	if (SplineBinding.IsValid())
	{
		Result->SetStringField(TEXT("spline_binding_guid"), SplineBinding.ToString(EGuidFormats::DigitsWithHyphens));
	}
	else
	{
		Result->SetField(TEXT("spline_binding_guid"), MakeShared<FJsonValueNull>());
	}
	Result->SetBoolField(TEXT("has_transform_track"), bHasTransformTrack);
	Result->SetArrayField(TEXT("transform_tracks"), TransformTrackValues);
	Result->SetField(TEXT("control_rig_track"), MakeJsonObjectPath(RigTrack));
	Result->SetField(TEXT("control_rig_class"), MakeJsonObjectPath(ControlRig ? ControlRig->GetClass() : nullptr));
	Result->SetBoolField(TEXT("is_managed_rig"), RigTrack && FAnimGenOfflineControlRigAuthoring::IsManagedTrack(RigTrack));
	Result->SetBoolField(TEXT("is_editing"), FAnimGenOfflineControlRigAuthoring::IsEditing(*Sequencer, BindingGuid));
	Result->SetField(TEXT("forward_retargeter"), CharacterHelpers::MakeJsonSoftPath(Section->GetRetargeter().ToSoftObjectPath()));
	Result->SetField(TEXT("reverse_retargeter"), CharacterHelpers::MakeJsonSoftPath(Section->GetReverseRetargeter().ToSoftObjectPath()));
	const FName FavoriteId = Section->GetSourceCharacterFavoriteId();
	if (FavoriteId.IsNone())
	{
		Result->SetField(TEXT("source_favorite_id"), MakeShared<FJsonValueNull>());
	}
	else
	{
		Result->SetStringField(TEXT("source_favorite_id"), FavoriteId.ToString());
	}
	Result->SetArrayField(TEXT("track_classes"), MakeJsonStringArray(TrackClassNames));
	return JsonToString(Result);
}

void UAnimGenOfflineScriptingSubsystem::SetupControlRig(UAnimGenOfflineGeneratorSection* Section, UObject* ControlRigAsset, bool bUseFKControls)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("SetupControlRig");

	FString Error;
	if (ControlRigAsset && bUseFKControls)
	{
		RaiseScriptError(FunctionName, TEXT("ControlRigAsset and bUseFKControls were both given. Pass a Control Rig asset, or ask for FK bone controls, not both"));
		return;
	}
	const TSharedPtr<ISequencer> Sequencer = OpenSequencerForSection(Section, Error);
	if (!Sequencer.IsValid() || !Section || !CharacterHelpers::ValidateControlRigAsset(ControlRigAsset, Error))
	{
		RaiseScriptError(FunctionName, Error);
		return;
	}
	const FGuid BindingGuid = Section->GetBindingGuid();
	if (FAnimGenOfflineControlRigAuthoring::FindTrack(*Sequencer, BindingGuid))
	{
		return;
	}
	const USkeletalMeshComponent* MeshComponent = FAnimGenOfflineEditorHelpers::FindSkeletalMeshComponent(Section, *Sequencer);
	USkeletalMesh* Mesh = MeshComponent ? MeshComponent->GetSkeletalMeshAsset() : nullptr;
	if (!Mesh)
	{
		RaiseScriptError(FunctionName, TEXT("the character of the section has no skeletal mesh bound in the editor world, so no Control Rig can be set up"));
		return;
	}

	// An empty rig path stands for FK bone controls, which is what the rig setup falls back to.
	FSoftObjectPath RigPath(ControlRigAsset);
	FText RigError;
	if (ControlRigAsset)
	{
		if (!FAnimGenOfflineControlRigAuthoring::ValidateRigForMesh(RigPath, *Mesh, RigError))
		{
			RaiseScriptError(FunctionName, FString::Printf(TEXT("the Control Rig %s cannot be used for the mesh %s. %s"),
				*RigPath.ToString(), *Mesh->GetPathName(), *RigError.ToString()));
			return;
		}
	}
	else if (!bUseFKControls)
	{
		const UAnimGenOfflinePoseGenerator* PoseGenerator = Section->GetPoseGenerator();
		FAnimGenOfflineCharacterSettings Settings;
		Settings.RigSelection = EAnimGenOfflineRigSelection::Auto;
		Settings.bSetupLayeredControlRig = true;
		Settings.SkeletalMeshPath = FSoftObjectPath(Mesh);
		Settings.PoseGeneratorClass = FSoftClassPath(PoseGenerator ? PoseGenerator->GetClass() : nullptr);
		if (Section->HasExplicitMainMesh())
		{
			Settings.MainMesh = Section->GetMainMeshLocator();
		}
		AActor* Actor = FAnimGenOfflineEditorHelpers::FindActorForSection(*Section, *Sequencer);
		if (!ResolveCharacterControlRig(Settings, Actor, RigPath, RigError))
		{
			RaiseScriptError(FunctionName, FString::Printf(
				TEXT("no Control Rig could be chosen automatically. %s Pass ControlRigAsset to choose one, or bUseFKControls for FK bone controls"), *RigError.ToString()));
			return;
		}
	}

	// Setting up the rig adds a track to the Sequencer tree inside its transaction, which must end with this call.
	RequestSelectionSyncOutsideTransaction(*Sequencer);

	// Setting up a rig can report a problem in a message box, which a script must never open.
	const TGuardValue<bool> UnattendedGuard(GIsRunningUnattendedScript, true);
	FScopedLogCapture LogCapture;
	if (!FAnimGenOfflineControlRigAuthoring::Setup(*Sequencer, BindingGuid, RigPath, RigError, true))
	{
		RaiseScriptError(FunctionName, FString::Printf(TEXT("the Control Rig could not be set up. %s %s"), *RigError.ToString(), *LogCapture.GetSummary()));
	}
}

void UAnimGenOfflineScriptingSubsystem::SetCharacterEditing(UAnimGenOfflineGeneratorSection* Section, bool bEditing)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("SetCharacterEditing");

	FString Error;
	const TSharedPtr<ISequencer> Sequencer = OpenSequencerForSection(Section, Error);
	if (!Sequencer.IsValid() || !Section)
	{
		RaiseScriptError(FunctionName, Error);
		return;
	}
	const FGuid BindingGuid = Section->GetBindingGuid();
	const UMovieSceneControlRigParameterTrack* RigTrack = FAnimGenOfflineControlRigAuthoring::FindAvailableTrack(*Sequencer, BindingGuid);
	if (!RigTrack)
	{
		RaiseScriptError(FunctionName, TEXT("the character has no Control Rig, so there is no edit mode to switch. Call SetupControlRig on the section first"));
		return;
	}
	if (!Sequencer->IsAllowedToChange())
	{
		RaiseScriptError(FunctionName, TEXT("the level sequence is read only"));
		return;
	}
	if (bEditing && RigTrack->IsLocalEvalDisabled())
	{
		RaiseScriptError(FunctionName, TEXT("the Control Rig track of the character is muted. Unmute it in Sequencer before switching to edit mode"));
		return;
	}

	// Switching the mode can refresh the Sequencer tree inside its transaction, which must end with this call.
	RequestSelectionSyncOutsideTransaction(*Sequencer);

	// Switching the mode can report a problem in a message box, which a script must never open.
	const TGuardValue<bool> UnattendedGuard(GIsRunningUnattendedScript, true);
	FScopedLogCapture LogCapture;
	if (!FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, BindingGuid, bEditing))
	{
		const FString Reason = LogCapture.GetSummary();
		RaiseScriptError(FunctionName, FString::Printf(TEXT("the character could not be switched to %s mode. %s"),
			bEditing ? TEXT("edit") : TEXT("view"),
			Reason.IsEmpty() ? TEXT("Another track is driving the character, see the AnimGenOffline log") : *Reason));
	}
}

bool UAnimGenOfflineScriptingSubsystem::IsCharacterEditing(UAnimGenOfflineGeneratorSection* Section)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Scripting;

	FString Error;
	const TSharedPtr<ISequencer> Sequencer = OpenSequencerForSection(Section, Error);
	if (!Sequencer.IsValid() || !Section)
	{
		RaiseScriptError(TEXT("IsCharacterEditing"), Error);
		return false;
	}
	return FAnimGenOfflineControlRigAuthoring::IsEditing(*Sequencer, Section->GetBindingGuid());
}

TArray<UAnimGenOfflineGeneratorSection*> UAnimGenOfflineScriptingSubsystem::BatchImportAnimTrajectories(
	ULevelSequence* Sequence,
	const TArray<UAnimSequence*>& AnimSequences,
	USkeletalMesh* SkeletalMesh,
	TSubclassOf<UAnimGenOfflinePoseGenerator> PoseGeneratorClass,
	bool bAutoArrange,
	double Padding,
	const FString& ExportFolder,
	bool bStartAtOrigin,
	bool bIncludeInBatchExport)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("BatchImportAnimTrajectories");
	TArray<UAnimGenOfflineGeneratorSection*> ImportedSections;

	FString Error;
	if (AnimSequences.IsEmpty() || AnimSequences.Contains(nullptr))
	{
		RaiseScriptError(FunctionName, TEXT("AnimSequences must hold at least one animation sequence and no None entries"));
		return ImportedSections;
	}
	if (!FMath::IsFinite(Padding) || Padding < 0.0)
	{
		RaiseScriptError(FunctionName, TEXT("Padding must be a number of zero or more Unreal units"));
		return ImportedSections;
	}
	FString ExportFolderPath = ExportFolder.TrimStartAndEnd();
	while (ExportFolderPath.EndsWith(TEXT("/")))
	{
		ExportFolderPath.LeftChopInline(1);
	}
	if (!ExportFolderPath.IsEmpty() && (ExportFolderPath.Len() >= NAME_SIZE || ExportFolderPath.Contains(TEXT("//"))
		|| !FPackageName::IsValidLongPackageName(ExportFolderPath / TEXT("Asset"))))
	{
		RaiseScriptError(FunctionName, FString::Printf(TEXT("ExportFolder %s is not a content folder path such as /Game/Animations"),
			*ExportFolder.Left(CharacterHelpers::MaxNumQuotedCharacters)));
		return ImportedSections;
	}

	// Each character gets the output asset <ExportFolder>/<animation name>_Exported, which must be a usable path as a whole.
	const FString ExportRoot = ExportFolderPath.IsEmpty() ? FString(TEXT("/Game")) : ExportFolderPath;
	FString ExportAssetPath;
	FString ExportObjectPath;
	for (const UAnimSequence* AnimSequence : AnimSequences)
	{
		if (!AnimSequence)
		{
			continue;
		}
		ExportAssetPath.Reset();
		ExportAssetPath += ExportRoot;
		ExportAssetPath += TEXT("/");
		AnimSequence->GetFName().AppendString(ExportAssetPath);
		ExportAssetPath += TEXT("_Exported");
		if (!ResolveAnimSequenceExportPath(ExportAssetPath, false, ExportObjectPath, Error))
		{
			RaiseScriptError(FunctionName, FString::Printf(TEXT("the output asset of the animation sequence %s cannot be used. %s"),
				*AnimSequence->GetName().Left(CharacterHelpers::MaxNumQuotedCharacters), *Error));
			return ImportedSections;
		}
	}

	const UClass* GeneratorClass = CharacterHelpers::ResolvePoseGeneratorClass(PoseGeneratorClass, Error);
	FSoftObjectPath MeshPath;
	if (!GeneratorClass || !CharacterHelpers::ResolveSkeletalMeshPath(SkeletalMesh, GeneratorClass, MeshPath, Error))
	{
		RaiseScriptError(FunctionName, Error);
		return ImportedSections;
	}
	const TSharedPtr<ISequencer> Sequencer = OpenSequencer(Sequence, Error);
	if (!Sequencer.IsValid() || !Sequence)
	{
		RaiseScriptError(FunctionName, Error);
		return ImportedSections;
	}
	const UMovieScene* MovieScene = Sequence->GetMovieScene();
	if (!MovieScene || MovieScene->IsReadOnly() || !Sequencer->IsAllowedToChange())
	{
		RaiseScriptError(FunctionName, FString::Printf(TEXT("the level sequence %s is read only"), *Sequence->GetPathName()));
		return ImportedSections;
	}

	UAnimGenOfflineAnimTrajectoryBatchImporter* Importer = NewObject<UAnimGenOfflineAnimTrajectoryBatchImporter>(GetTransientPackage());
	const TStrongObjectPtr<UAnimGenOfflineAnimTrajectoryBatchImporter> ImporterGuard(Importer);
	Importer->SetPoseGenerator(NewObject<UAnimGenOfflinePoseGenerator>(Importer, GeneratorClass));
	Importer->SetSkeletalMesh(Cast<USkeletalMesh>(MeshPath.ResolveObject()));
	Importer->SetAutoArrange(bAutoArrange);
	Importer->SetPadding(Padding);
	Importer->SetExportFolderPath(ExportFolderPath);
	Importer->SetExportStartAtOrigin(bStartAtOrigin);
	Importer->SetIncludeInBatchExport(bIncludeInBatchExport);
	TArray<TSoftObjectPtr<UAnimSequence>> SoftAnimSequences;
	SoftAnimSequences.Reserve(AnimSequences.Num());
	for (UAnimSequence* AnimSequence : AnimSequences)
	{
		SoftAnimSequences.Add(AnimSequence);
	}
	Importer->SetAnimSequences(SoftAnimSequences);
	if (!Importer->IsReadyToImport())
	{
		RaiseScriptError(FunctionName, TEXT("the importer is not ready, it needs a skeletal mesh, a pose generator and animation sequences"));
		return ImportedSections;
	}

	// The import refreshes the Sequencer tree inside its transaction, which must end with this call.
	RequestSelectionSyncOutsideTransaction(*Sequencer);

	TArray<UAnimGenOfflineGeneratorSection*> SectionsBefore;
	FindGeneratorSections(Sequence, SectionsBefore);
	const TSet<UAnimGenOfflineGeneratorSection*> KnownSections(SectionsBefore);
	TArray<UAnimGenOfflineGeneratorSection*> NewSections;
	FScopedLogCapture LogCapture;
	{
		// One transaction for the whole batch, as the Batch Import window uses. The progress window stays closed.
		const TGuardValue<bool> SilentGuard(GIsSilent, true);
		const TGuardValue<bool> UnattendedGuard(GIsRunningUnattendedScript, true);
		const FScopedTransaction Transaction(LOCTEXT("BatchImportCharacters", "Batch Import AnimGenOffline Characters"));
		Importer->Import(*Sequencer);

		TArray<UAnimGenOfflineGeneratorSection*> SectionsAfter;
		FindGeneratorSections(Sequence, SectionsAfter);
		NewSections.Reserve(AnimSequences.Num());
		for (UAnimGenOfflineGeneratorSection* Section : SectionsAfter)
		{
			if (!Section || KnownSections.Contains(Section))
			{
				continue;
			}
			if (Section->GetIncludeInBatchExport() != bIncludeInBatchExport)
			{
				Section->Modify();
				Section->SetIncludeInBatchExport(bIncludeInBatchExport);
			}
			NewSections.Add(Section);
		}
	}

	// Return the sections in the order of AnimSequences, whatever order the bindings ended up in.
	ImportedSections.Reserve(NewSections.Num());
	for (const UAnimSequence* AnimSequence : AnimSequences)
	{
		for (int32 SectionIndex = 0; SectionIndex < NewSections.Num(); ++SectionIndex)
		{
			UAnimGenOfflineGeneratorSection* Section = NewSections[SectionIndex];
			UAnimGenOfflineImportedTrajectoryGenerator* TrajectoryGenerator =
				Section ? Cast<UAnimGenOfflineImportedTrajectoryGenerator>(Section->GetTrajectoryGenerator()) : nullptr;
			if (TrajectoryGenerator && TrajectoryGenerator->GetAnimSequence().Get() == AnimSequence)
			{
				ImportedSections.Add(Section);
				NewSections.RemoveAt(SectionIndex);
				break;
			}
		}
	}
	ImportedSections.Append(NewSections);

	if (ImportedSections.Num() != AnimSequences.Num())
	{
		RaiseScriptError(FunctionName, FString::Printf(
			TEXT("%d of %d animation sequences were imported, and the characters that were imported stay in the sequence. %s"),
			ImportedSections.Num(), AnimSequences.Num(), *LogCapture.GetSummary()));
	}
	return ImportedSections;
}

#undef LOCTEXT_NAMESPACE
