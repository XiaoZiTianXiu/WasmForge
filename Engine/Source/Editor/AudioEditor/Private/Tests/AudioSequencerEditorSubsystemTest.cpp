// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetToolsModule.h"
#include "AudioSequencerEditorSubsystem.h"
#include "Blueprint/ScriptExceptionCapture.h"
#include "Editor.h"
#include "GameFramework/Actor.h"
#include "Misc/Guid.h"
#include "Misc/NamePermissionList.h"
#include "Misc/Paths.h"
#include "MovieScene.h"
#include "ObjectTools.h"
#include "Sections/MovieSceneAudioSection.h"
#include "Tracks/MovieSceneAudioTrack.h"
#include "UObject/Package.h"

BEGIN_DEFINE_SPEC(
	FAudioSequencerEditorSubsystemSpec,
	TEXT("Audio.Editor.AudioSequencerEditorSubsystem"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	UAudioSequencerEditorSubsystem* Subsystem = nullptr;
	UMovieScene* MovieScene = nullptr;
	UMovieSceneAudioSection* Section = nullptr;
	FMovieSceneObjectBindingID Binding;

	static constexpr const TCHAR* Folder = TEXT("/Game/AudioSequencerEditorSubsystemSpec");
	static const FName PermissionOwner;

	// Builds a movie scene with one audio section and one possessable to attach it to. A null Package keeps it transient.
	void MakeSection(UPackage* Package = nullptr)
	{
		MovieScene = Package
			? NewObject<UMovieScene>(Package, FName(*FPaths::GetBaseFilename(Package->GetName())), RF_Public | RF_Standalone | RF_Transactional)
			: NewObject<UMovieScene>(GetTransientPackage(), NAME_None, RF_Transactional);
		UMovieSceneAudioTrack* Track = MovieScene->AddTrack<UMovieSceneAudioTrack>();
		Section = Cast<UMovieSceneAudioSection>(Track->CreateNewSection());
		Track->AddSection(*Section);
		Binding = UE::MovieScene::FRelativeObjectBindingID(MovieScene->AddPossessable(TEXT("Speaker"), AActor::StaticClass()));
	}

	// An asset in Folder, which the permission tests deny.
	void MakeSectionInFolder()
	{
		MakeSection(CreatePackage(*FString::Printf(TEXT("%s/MS_Spec_%s"), Folder, *FGuid::NewGuid().ToString(EGuidFormats::Short))));
	}

	// RaiseScriptError only reports from inside a script frame, which a direct C++ call doesn't have.
	FString CaptureErrors(TFunction<void()>&& Call)
	{
		FScopedScriptExceptionCapture Capture;
		FScopedScriptExceptionCapture::CallWithinScriptContext(MoveTemp(Call));
		return Capture.GetCapturedMessage();
	}

	void Set(UMovieSceneAudioSection* InSection, const FMovieSceneObjectBindingID& InBinding, FName Component, FName Socket)
	{
		TestEqual(TEXT("Raised error"), CaptureErrors([this, InSection, InBinding, Component, Socket]()
		{
			Subsystem->SetAudioSectionAttach(InSection, InBinding, Component, Socket);
		}), FString());
	}

	void ExpectSetRaises(UMovieSceneAudioSection* InSection, const FMovieSceneObjectBindingID& InBinding, FName Component, FName Socket, const FString& Expected)
	{
		AddExpectedMessagePlain(Expected, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		const FString Raised = CaptureErrors([this, InSection, InBinding, Component, Socket]()
		{
			Subsystem->SetAudioSectionAttach(InSection, InBinding, Component, Socket);
		});
		TestTrue(FString::Printf(TEXT("Raised the expected script error (got '%s')"), *Raised), Raised.Contains(Expected));
	}

	// Reads the attach back and checks it, along with that the read raised nothing.
	void ExpectAttach(const FMovieSceneObjectBindingID& ExpectedBinding, FName ExpectedComponent, FName ExpectedSocket)
	{
		FMovieSceneObjectBindingID ReadBinding;
		FName ReadComponent;
		FName ReadSocket;
		TestEqual(TEXT("Raised error"), CaptureErrors([this, &ReadBinding, &ReadComponent, &ReadSocket]()
		{
			Subsystem->GetAudioSectionAttach(Section, ReadBinding, ReadComponent, ReadSocket);
		}), FString());
		TestTrue(TEXT("Binding"), ReadBinding == ExpectedBinding);
		TestEqual(TEXT("Component"), ReadComponent, ExpectedComponent);
		TestEqual(TEXT("Socket"), ReadSocket, ExpectedSocket);
	}

	TSharedRef<FPathPermissionList>& ReadableFolders()
	{
		return FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get().GetFolderPermissionList();
	}

	TSharedRef<FPathPermissionList>& WritableFolders()
	{
		return FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get().GetWritableFolderPermissionList();
	}

END_DEFINE_SPEC(FAudioSequencerEditorSubsystemSpec)

const FName FAudioSequencerEditorSubsystemSpec::PermissionOwner(TEXT("AudioSequencerEditorSubsystemSpec"));

void FAudioSequencerEditorSubsystemSpec::Define()
{
	BeforeEach([this]()
	{
		Subsystem = GEditor ? GEditor->GetEditorSubsystem<UAudioSequencerEditorSubsystem>() : nullptr;
		TestNotNull(TEXT("Subsystem"), Subsystem);
	});

	AfterEach([this]()
	{
		ReadableFolders()->UnregisterOwner(PermissionOwner);
		WritableFolders()->UnregisterOwner(PermissionOwner);
		if (MovieScene && MovieScene->GetOutermost() != GetTransientPackage())
		{
			ObjectTools::ForceDeleteObjects({ MovieScene }, false /* bShowConfirmation */);
		}
		MovieScene = nullptr;
		Section = nullptr;
	});

	Describe(TEXT("SetAudioSectionAttach"), [this]()
	{
		It(TEXT("sets the binding, component and socket"), [this]()
		{
			MakeSection();
			Set(Section, Binding, TEXT("Mesh"), TEXT("head"));
			ExpectAttach(Binding, TEXT("Mesh"), TEXT("head"));
		});

		It(TEXT("sets a binding on its own"), [this]()
		{
			MakeSection();
			Set(Section, Binding, NAME_None, NAME_None);
			ExpectAttach(Binding, NAME_None, NAME_None);
		});

		It(TEXT("sets a socket without a component"), [this]()
		{
			MakeSection();
			Set(Section, Binding, NAME_None, TEXT("head"));
			ExpectAttach(Binding, NAME_None, TEXT("head"));
		});

		It(TEXT("detaches with an empty binding"), [this]()
		{
			MakeSection();
			Set(Section, Binding, TEXT("Mesh"), TEXT("head"));
			Set(Section, FMovieSceneObjectBindingID(), NAME_None, NAME_None);
			ExpectAttach(FMovieSceneObjectBindingID(), NAME_None, NAME_None);
		});

		It(TEXT("raises for a None section"), [this]()
		{
			MakeSection();
			ExpectSetRaises(nullptr, Binding, NAME_None, NAME_None, TEXT("SetAudioSectionAttach: Section must not be None"));
		});

		It(TEXT("raises for a component or socket without a binding"), [this]()
		{
			MakeSection();
			ExpectSetRaises(Section, FMovieSceneObjectBindingID(), TEXT("Mesh"), NAME_None, TEXT("SetAudioSectionAttach: component 'Mesh' and socket 'None' need a Binding to attach to"));
			ExpectSetRaises(Section, FMovieSceneObjectBindingID(), NAME_None, TEXT("head"), TEXT("SetAudioSectionAttach: component 'None' and socket 'head' need a Binding to attach to"));
			ExpectAttach(FMovieSceneObjectBindingID(), NAME_None, NAME_None);
		});

		It(TEXT("raises for a locked section and leaves it unchanged"), [this]()
		{
			MakeSection();
			Section->SetIsLocked(true);
			ExpectSetRaises(Section, Binding, TEXT("Mesh"), NAME_None, TEXT("' is locked"));
			ExpectAttach(FMovieSceneObjectBindingID(), NAME_None, NAME_None);
		});

		It(TEXT("raises for a read-only movie scene and leaves it unchanged"), [this]()
		{
			MakeSection();
			MovieScene->SetReadOnly(true);
			ExpectSetRaises(Section, Binding, TEXT("Mesh"), NAME_None, TEXT("' is in a read-only movie scene"));
			ExpectAttach(FMovieSceneObjectBindingID(), NAME_None, NAME_None);
		});

		It(TEXT("raises where the folder is read-only"), [this]()
		{
			MakeSectionInFolder();
			WritableFolders()->AddDenyListItem(PermissionOwner, Folder);
			ExpectSetRaises(Section, Binding, NAME_None, NAME_None, TEXT("' is read-only"));
			ExpectAttach(FMovieSceneObjectBindingID(), NAME_None, NAME_None);
		});

		It(TEXT("raises where the folder can't be seen"), [this]()
		{
			MakeSectionInFolder();
			ReadableFolders()->AddDenyListItem(PermissionOwner, Folder);
			ExpectSetRaises(Section, Binding, NAME_None, NAME_None, TEXT("' is not accessible"));
			ReadableFolders()->UnregisterOwner(PermissionOwner);
			ExpectAttach(FMovieSceneObjectBindingID(), NAME_None, NAME_None);
		});
	});

	Describe(TEXT("GetAudioSectionAttach"), [this]()
	{
		It(TEXT("reads an unset attach as empty"), [this]()
		{
			MakeSection();
			ExpectAttach(FMovieSceneObjectBindingID(), NAME_None, NAME_None);
		});

		It(TEXT("raises for a None section"), [this]()
		{
			const FString Expected = TEXT("GetAudioSectionAttach: Section must not be None");
			AddExpectedMessagePlain(Expected, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
			FMovieSceneObjectBindingID ReadBinding;
			FName ReadComponent;
			FName ReadSocket;
			const FString Raised = CaptureErrors([this, &ReadBinding, &ReadComponent, &ReadSocket]()
			{
				Subsystem->GetAudioSectionAttach(nullptr, ReadBinding, ReadComponent, ReadSocket);
			});
			TestTrue(FString::Printf(TEXT("Raised the expected script error (got '%s')"), *Raised), Raised.Contains(Expected));
		});

		It(TEXT("raises where the folder can't be seen"), [this]()
		{
			MakeSectionInFolder();
			Set(Section, Binding, TEXT("Mesh"), TEXT("head"));
			ReadableFolders()->AddDenyListItem(PermissionOwner, Folder);

			const FString Expected = TEXT("' is not accessible");
			AddExpectedMessagePlain(Expected, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
			FMovieSceneObjectBindingID ReadBinding;
			FName ReadComponent;
			FName ReadSocket;
			const FString Raised = CaptureErrors([this, &ReadBinding, &ReadComponent, &ReadSocket]()
			{
				Subsystem->GetAudioSectionAttach(Section, ReadBinding, ReadComponent, ReadSocket);
			});
			TestTrue(FString::Printf(TEXT("Raised the expected script error (got '%s')"), *Raised), Raised.Contains(Expected));
			TestEqual(TEXT("Socket not returned"), ReadSocket, FName(NAME_None));
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
