// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LevelSequenceEditorSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetRegistry/AssetRegistryModule.h"
#include "Containers/Ticker.h"
#include "Decorations/MovieSceneLanguagePreviewDecoration.h"
#include "Editor.h"
#include "Editor/Transactor.h"
#include "HAL/FileManager.h"
#include "IAssetTools.h"
#include "LevelSequence.h"
#include "LevelSequenceEditorTestScriptCall.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/NamePermissionList.h"
#include "Misc/Paths.h"
#include "MovieScene.h"
#include "ScopedTransaction.h"
#include "Sections/MovieSceneAudioSection.h"
#include "Sound/SoundWave.h"
#include "Tracks/MovieSceneAudioTrack.h"
#include "UObject/Package.h"
#include "UObject/ObjectSaveContext.h"
#include "UObject/SavePackage.h"
#include "UObject/UObjectGlobals.h"

BEGIN_DEFINE_SPEC(
	FLevelSequencePreviewLanguageSpec,
	TEXT("Audio.Sequencer.PreviewLanguage"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	FString FolderPath;
	TArray<UObject*> CreatedAssets;
	ULevelSequence* Sequence = nullptr;
	UMovieSceneAudioSection* Section = nullptr;
	USoundWave* SourceSound = nullptr;
	USoundWave* FrenchSound = nullptr;

	template<typename AssetClass>
	AssetClass* CreateAsset(const FString& PackageName, FName AssetName)
	{
		UPackage* Package = CreatePackage(*PackageName);
		AssetClass* Asset = NewObject<AssetClass>(Package, AssetName, RF_Public | RF_Standalone | RF_Transactional);
		FAssetRegistryModule::AssetCreated(Asset);
		CreatedAssets.Add(Asset);
		return Asset;
	}

	static ULevelSequenceEditorSubsystem* GetSubsystem()
	{
		return GEditor ? GEditor->GetEditorSubsystem<ULevelSequenceEditorSubsystem>() : nullptr;
	}

	static FString GetNextUndoTitle()
	{
		return GEditor->Trans->GetUndoContext(false).Title.ToString();
	}

	FString SetPreviewLanguage(UMovieSceneSequence* InSequence, const FString& Culture)
	{
		UE::LevelSequenceEditor::Tests::FScriptCall Call(GetSubsystem(), TEXT("SetPreviewLanguage"));
		Call.Param<UMovieSceneSequence*>(TEXT("Sequence")) = InSequence;
		Call.Param<FString>(TEXT("Culture")) = Culture;
		return Call.CallAndCaptureErrors();
	}

	FString GetPreviewLanguage(UMovieSceneSequence* InSequence, FString* OutErrors = nullptr)
	{
		UE::LevelSequenceEditor::Tests::FScriptCall Call(GetSubsystem(), TEXT("GetPreviewLanguage"));
		Call.Param<UMovieSceneSequence*>(TEXT("Sequence")) = InSequence;
		const FString Errors = Call.CallAndCaptureErrors();
		if (OutErrors)
		{
			*OutErrors = Errors;
		}
		return Call.Param<FString>(TEXT("ReturnValue"));
	}

END_DEFINE_SPEC(FLevelSequencePreviewLanguageSpec)

void FLevelSequencePreviewLanguageSpec::Define()
{
	BeforeEach([this]()
	{
		// A unique folder keeps the localization cache from mapping to assets of an earlier run.
		const FString FolderName = TEXT("PreviewLanguageSpec_") + FGuid::NewGuid().ToString();
		FolderPath = TEXT("/Game/") + FolderName;
		SourceSound = CreateAsset<USoundWave>(FolderPath / TEXT("Line"), TEXT("Line"));
		FrenchSound = CreateAsset<USoundWave>(TEXT("/Game/L10N/fr/") + FolderName / TEXT("Line"), TEXT("Line"));

		Sequence = CreateAsset<ULevelSequence>(FolderPath / TEXT("Sequence"), TEXT("Sequence"));
		Sequence->Initialize();
		UMovieSceneAudioTrack* Track = Sequence->GetMovieScene()->AddTrack<UMovieSceneAudioTrack>();
		Section = Cast<UMovieSceneAudioSection>(Track->CreateNewSection());
		Section->SetSound(SourceSound);
		Track->AddSection(*Section);
	});

	AfterEach([this]()
	{
		for (UObject* Asset : CreatedAssets)
		{
			FAssetRegistryModule::AssetDeleted(Asset);
			Asset->ClearFlags(RF_Public | RF_Standalone);
			Asset->MarkAsGarbage();
			Asset->GetPackage()->SetDirtyFlag(false);
		}
		CreatedAssets.Reset();
	});

	It(TEXT("previews a section's sound in the set culture"), [this]()
	{
		Sequence->GetPackage()->SetDirtyFlag(false);
		TestTrue(TEXT("No errors"), SetPreviewLanguage(Sequence, TEXT("fr")).IsEmpty());
		TestEqual(TEXT("Preview language"), GetPreviewLanguage(Sequence), FString(TEXT("fr")));
		TestEqual(TEXT("Playback sound"), Section->GetPlaybackSound(), static_cast<USoundBase*>(FrenchSound));

		const UMovieSceneLanguagePreviewDecoration* Decoration = Sequence->GetMovieScene()->FindDecoration<UMovieSceneLanguagePreviewDecoration>();
		TestTrue(TEXT("The preview is not saved with the sequence"), Decoration && Decoration->HasAnyFlags(RF_Transient));
		TestFalse(TEXT("Package dirty"), Sequence->GetPackage()->IsDirty());
	});

	It(TEXT("previews the unlocalized sound for a culture with no localized asset"), [this]()
	{
		TestTrue(TEXT("No errors"), SetPreviewLanguage(Sequence, TEXT("de")).IsEmpty());
		TestEqual(TEXT("Preview language"), GetPreviewLanguage(Sequence), FString(TEXT("de")));
		TestEqual(TEXT("Playback sound"), Section->GetPlaybackSound(), static_cast<USoundBase*>(SourceSound));
	});

	It(TEXT("clears the preview with an empty culture"), [this]()
	{
		SetPreviewLanguage(Sequence, TEXT("fr"));
		TestTrue(TEXT("No errors"), SetPreviewLanguage(Sequence, FString()).IsEmpty());
		TestTrue(TEXT("Preview language"), GetPreviewLanguage(Sequence).IsEmpty());
		TestEqual(TEXT("Playback sound"), Section->GetPlaybackSound(), static_cast<USoundBase*>(SourceSound));
		TestNull(TEXT("Decoration"), Sequence->GetMovieScene()->FindDecoration<UMovieSceneLanguagePreviewDecoration>());
	});

	It(TEXT("stores the culture's canonical name"), [this]()
	{
		TestTrue(TEXT("No errors"), SetPreviewLanguage(Sequence, TEXT("FR")).IsEmpty());
		TestEqual(TEXT("Preview language"), GetPreviewLanguage(Sequence), FString(TEXT("fr")));
		TestEqual(TEXT("Playback sound"), Section->GetPlaybackSound(), static_cast<USoundBase*>(FrenchSound));
	});

	It(TEXT("accepts culture aliases"), [this]()
	{
		TestTrue(TEXT("zh-CN errors"), SetPreviewLanguage(Sequence, TEXT("zh-CN")).IsEmpty());
		TestTrue(TEXT("zh-CN preview language"), GetPreviewLanguage(Sequence).StartsWith(TEXT("zh")));
		TestTrue(TEXT("fr_FR errors"), SetPreviewLanguage(Sequence, TEXT("fr_FR")).IsEmpty());
		TestEqual(TEXT("fr_FR preview language"), GetPreviewLanguage(Sequence), FString(TEXT("fr-FR")));
		TestEqual(TEXT("fr-FR falls back to the fr asset"), Section->GetPlaybackSound(), static_cast<USoundBase*>(FrenchSound));
	});

	It(TEXT("keeps the preview out of undo"), [this]()
	{
		const FString EarlierTitle = TEXT("Preview language spec earlier edit");
		const FString Title = TEXT("Preview language spec");
		{
			const FScopedTransaction Transaction(FText::FromString(EarlierTitle));
			Sequence->GetMovieScene()->Modify();
		}
		{
			// The editor drops a transaction that changes nothing, and the undo below would then reach an earlier one.
			// The edit is on the section because undoing a change to the sound rebuilds its audio, and this wave has none.
			const FScopedTransaction Transaction(FText::FromString(Title));
			Section->SetIsLocked(!Section->IsLocked());
			SetPreviewLanguage(Sequence, TEXT("fr"));
		}
		if (!TestEqual(TEXT("The transaction is kept"), GetNextUndoTitle(), Title))
		{
			return;
		}
		GEditor->UndoTransaction();
		TestEqual(TEXT("The earlier transaction is next to undo"), GetNextUndoTitle(), EarlierTitle);
		const UMovieSceneLanguagePreviewDecoration* Decoration = Sequence->GetMovieScene()->FindDecoration<UMovieSceneLanguagePreviewDecoration>();
		TestTrue(TEXT("Decoration survives undo"), IsValid(Decoration));
		TestEqual(TEXT("Preview language"), GetPreviewLanguage(Sequence), FString(TEXT("fr")));
	});

	It(TEXT("keeps the preview when undoing an earlier edit to the sequence"), [this]()
	{
		{
			const FScopedTransaction Transaction(FText::FromString(TEXT("Preview language spec edit")));
			Sequence->GetMovieScene()->Modify();
		}
		SetPreviewLanguage(Sequence, TEXT("fr"));
		GEditor->UndoTransaction();
		TestEqual(TEXT("Preview language"), GetPreviewLanguage(Sequence), FString(TEXT("fr")));
		TestEqual(TEXT("Playback sound"), Section->GetPlaybackSound(), static_cast<USoundBase*>(FrenchSound));
	});

	It(TEXT("keeps a language chosen in the menu when undoing an earlier edit"), [this]()
	{
		{
			const FScopedTransaction Transaction(FText::FromString(TEXT("Preview language spec edit")));
			Sequence->GetMovieScene()->Modify();
		}
		SetPreviewLanguage(Sequence, TEXT("fr"));
		// The audio track's language menu writes the decoration directly.
		Sequence->GetMovieScene()->FindDecoration<UMovieSceneLanguagePreviewDecoration>()->PreviewLanguage = TEXT("de");
		GEditor->UndoTransaction();
		TestEqual(TEXT("Preview language"), GetPreviewLanguage(Sequence), FString(TEXT("de")));
	});

	It(TEXT("keeps a cleared preview cleared when undoing an earlier edit"), [this]()
	{
		SetPreviewLanguage(Sequence, TEXT("fr"));
		{
			const FScopedTransaction Transaction(FText::FromString(TEXT("Preview language spec edit")));
			Sequence->GetMovieScene()->Modify();
		}
		SetPreviewLanguage(Sequence, FString());
		GEditor->UndoTransaction();
		TestTrue(TEXT("Preview language"), GetPreviewLanguage(Sequence).IsEmpty());
		TestEqual(TEXT("Playback sound"), Section->GetPlaybackSound(), static_cast<USoundBase*>(SourceSound));
	});

	LatentIt(TEXT("restores the preview when a save doesn't finish"), [this](const FDoneDelegate& Done)
	{
		SetPreviewLanguage(Sequence, TEXT("fr"));
		FObjectSaveContextData SaveData;
		FCoreUObjectDelegates::OnObjectPreSave.Broadcast(Sequence->GetMovieScene(), FObjectPreSaveContext(SaveData));
		TestTrue(TEXT("Taken off for the save"), GetPreviewLanguage(Sequence).IsEmpty());
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([this, Done](float)
		{
			TestEqual(TEXT("Preview language"), GetPreviewLanguage(Sequence), FString(TEXT("fr")));
			Done.Execute();
			return false;
		}));
	});

	LatentIt(TEXT("restores the preview when garbage is collected before an unfinished save is restored"), [this](const FDoneDelegate& Done)
	{
		SetPreviewLanguage(Sequence, TEXT("fr"));
		FObjectSaveContextData SaveData;
		FCoreUObjectDelegates::OnObjectPreSave.Broadcast(Sequence->GetMovieScene(), FObjectPreSaveContext(SaveData));
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([this, Done](float)
		{
			TestEqual(TEXT("Preview language"), GetPreviewLanguage(Sequence), FString(TEXT("fr")));
			Done.Execute();
			return false;
		}));
	});

	It(TEXT("leaves no trace in the saved package and is restored after saving"), [this]()
	{
		UPackage* Package = Sequence->GetPackage();
		const FString BaseFile = FPaths::AutomationTransientDir() / FPaths::GetBaseFilename(FolderPath);
		const auto SaveSize = [Package, this](const FString& File)
		{
			FSavePackageArgs SaveArgs;
			SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
			TestTrue(TEXT("Saved"), UPackage::SavePackage(Package, Sequence, *File, SaveArgs));
			const int64 Size = IFileManager::Get().FileSize(*File);
			IFileManager::Get().Delete(*File, false, true, true);
			return Size;
		};
		const int64 UnpreviewedSize = SaveSize(BaseFile + TEXT("_Unpreviewed.uasset"));
		SetPreviewLanguage(Sequence, TEXT("fr"));
		const FGuid SignatureBeforeSave = Sequence->GetMovieScene()->GetSignature();
		const int64 PreviewedSize = SaveSize(BaseFile + TEXT("_Previewed.uasset"));
		TestEqual(TEXT("Signature"), Sequence->GetMovieScene()->GetSignature(), SignatureBeforeSave);
		TestEqual(TEXT("Saved size"), PreviewedSize, UnpreviewedSize);
		TestEqual(TEXT("Preview language after saving"), GetPreviewLanguage(Sequence), FString(TEXT("fr")));
		TestEqual(TEXT("Playback sound after saving"), Section->GetPlaybackSound(), static_cast<USoundBase*>(FrenchSound));
	});

	It(TEXT("refuses an unknown culture and keeps the previous one"), [this]()
	{
		SetPreviewLanguage(Sequence, TEXT("fr"));
		TestTrue(TEXT("Error"), SetPreviewLanguage(Sequence, TEXT("not a culture")).Contains(TEXT("is not a known culture")));
		TestEqual(TEXT("Preview language"), GetPreviewLanguage(Sequence), FString(TEXT("fr")));
	});

	It(TEXT("refuses a null sequence"), [this]()
	{
		TestTrue(TEXT("Set error"), SetPreviewLanguage(nullptr, TEXT("fr")).Contains(TEXT("A valid level sequence is required")));
		FString GetErrors;
		TestTrue(TEXT("Get result"), GetPreviewLanguage(nullptr, &GetErrors).IsEmpty());
		TestTrue(TEXT("Get error"), GetErrors.Contains(TEXT("A valid level sequence is required")));
	});

	It(TEXT("previews a read-only sequence"), [this]()
	{
		UMovieScene* MovieScene = Sequence->GetMovieScene();
		MovieScene->SetReadOnly(true);
		const FString Errors = SetPreviewLanguage(Sequence, TEXT("fr"));
		MovieScene->SetReadOnly(false);
		TestTrue(TEXT("No errors"), Errors.IsEmpty());
		TestEqual(TEXT("Playback sound"), Section->GetPlaybackSound(), static_cast<USoundBase*>(FrenchSound));
	});

	It(TEXT("refuses a sequence hidden in this editor"), [this]()
	{
		const TSharedRef<FPathPermissionList> Permissions = IAssetTools::Get().GetFolderPermissionList();
		const FName Owner(*FGuid::NewGuid().ToString());
		Permissions->AddDenyListItem(Owner, FolderPath);
		const FString SetErrors = SetPreviewLanguage(Sequence, TEXT("fr"));
		FString GetErrors;
		GetPreviewLanguage(Sequence, &GetErrors);
		Permissions->UnregisterOwner(Owner);

		TestTrue(TEXT("Set error"), SetErrors.Contains(TEXT("hidden or read-only")));
		TestTrue(TEXT("Get error"), GetErrors.Contains(TEXT("hidden or read-only")));
		TestNull(TEXT("Decoration"), Sequence->GetMovieScene()->FindDecoration<UMovieSceneLanguagePreviewDecoration>());
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
