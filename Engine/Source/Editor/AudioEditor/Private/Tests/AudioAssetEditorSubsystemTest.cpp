// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetImportTask.h"
#include "AssetToolsModule.h"
#include "Audio.h"
#include "AudioAssetEditorSubsystem.h"
#include "AudioEditorScriptingUtils.h"
#include "Blueprint/ScriptExceptionCapture.h"
#include "Containers/Ticker.h"
#include "Editor.h"
#include "EditorFramework/AssetImportData.h"
#include "Framework/Docking/TabManager.h"
#include "Factories/SoundSubmixFactory.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "IAudioEndpoint.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/NamePermissionList.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Misc/SourceLocation.h"
#include "ObjectTools.h"
#include "Sound/AudioSettings.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundSubmix.h"
#include "Sound/SoundWave.h"
#include "SoundSubmixGraph/SoundSubmixGraph.h"
#include "SoundSubmixGraph/SoundSubmixGraphNode.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "UObject/UnrealType.h"

namespace AudioAssetEditorSubsystemSpecPrivate
{
	// Unattended, a message dialog never shows; it only leaves a line in the log.
	class FMessageDialogCounter : public FOutputDevice
	{
	public:
		FMessageDialogCounter()
		{
			GLog->AddOutputDevice(this);
		}

		virtual ~FMessageDialogCounter() override
		{
			GLog->RemoveOutputDevice(this);
		}

		int32 GetCount()
		{
			GLog->Flush();
			return Count;
		}

		virtual void Serialize(const TCHAR* Message, ELogVerbosity::Type Verbosity, const FName& Category) override
		{
			if (FCString::Strstr(Message, TEXT("Message dialog closed")))
			{
				++Count;
			}
		}

	private:
		int32 Count = 0;
	};

	// Gives the editor a non-default endpoint type, which a stock Win64 editor doesn't have.
	class FSpecEndpointFactory : public IAudioEndpointFactory
	{
	public:
		static FName GetTypeName()
		{
			return FName(TEXT("AudioAssetEditorSubsystemSpecEndpoint"));
		}

		virtual FName GetEndpointTypeName() override
		{
			return GetTypeName();
		}
	};
}

BEGIN_DEFINE_SPEC(
	FAudioAssetEditorSubsystemSpec,
	TEXT("Audio.Editor.AudioAssetEditorSubsystem"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	UAudioAssetEditorSubsystem* Subsystem = nullptr;
	TArray<TWeakObjectPtr<USoundSubmixBase>> Created;

	template<typename TSubmix, typename TFactory>
	TSubmix* NewSubmix()
	{
		const FString Name = FString::Printf(TEXT("SM_Spec_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Short));
		IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
		TSubmix* Submix = Cast<TSubmix>(AssetTools.CreateAsset(Name, TEXT("/Game/AudioAssetEditorSubsystemSpec"), TSubmix::StaticClass(), NewObject<TFactory>()));
		Created.Add(Submix);
		return Submix;
	}

	USoundSubmix* NewSoundSubmix()
	{
		return NewSubmix<USoundSubmix, USoundSubmixFactory>();
	}

	FString ConfigFile;
	int32 OriginalMaximumConcurrentStreams = 0;

	// RaiseScriptError only reports from inside a script frame, which a direct C++ call doesn't have.
	FString CaptureErrors(TFunction<void()>&& Call)
	{
		FScopedScriptExceptionCapture Capture;
		FScopedScriptExceptionCapture::CallWithinScriptContext(MoveTemp(Call));
		return Capture.GetCapturedMessage();
	}

	FString CallAndCaptureErrors(USoundSubmixBase* Submix, USoundSubmixBase* NewParent)
	{
		return CaptureErrors([this, Submix, NewParent]()
		{
			Subsystem->SetSubmixParent(Submix, NewParent);
		});
	}

	void SaveAudioSettingsTo(const FString& File)
	{
		const FString Raised = CaptureErrors([&File]()
		{
			UE::Audio::EditorScripting::SaveDefaultConfig(TEXT("SaveAudioSettings"), *GetMutableDefault<UAudioSettings>(), File);
		});
		TestEqual(TEXT("Raised error"), Raised, FString());
	}

	void ExpectSavedStreams(int32 Expected)
	{
		FString Text;
		TestTrue(TEXT("Config file loads"), FFileHelper::LoadFileToString(Text, *ConfigFile));
		TestTrue(TEXT("Has the AudioSettings section"), Text.Contains(TEXT("[/Script/Engine.AudioSettings]")));
		const FString Line = FString::Printf(TEXT("MaximumConcurrentStreams=%d"), Expected);
		TestTrue(FString::Printf(TEXT("Has '%s'"), *Line), Text.Contains(Line));
	}

	static constexpr int32 WaveSampleRate = 48000;
	static constexpr int32 OriginalFrames = 4800;
	static constexpr int32 ReplacementFrames = 9600;
	static constexpr float EditedVolume = 0.37f;

	TArray<TWeakObjectPtr<USoundWave>> CreatedWaves;
	TArray<FString> TempFiles;

	void WriteWaveFileTo(const FString& File, int32 NumFrames)
	{
		TArray<int16> Samples;
		Samples.SetNumZeroed(NumFrames);
		TArray<uint8> FileData;
		SerializeWaveFile(FileData, reinterpret_cast<const uint8*>(Samples.GetData()), Samples.Num() * Samples.GetTypeSize(), 1, WaveSampleRate);
		TestTrue(TEXT("Write wave file"), FFileHelper::SaveArrayToFile(FileData, *File));
	}

	FString WriteWaveFile(int32 NumFrames, const TCHAR* Extension = TEXT(".wav"))
	{
		const FString File = FPaths::ConvertRelativePathToFull(FPaths::CreateTempFilename(*FPaths::AutomationTransientDir(), TEXT("ReimportSpec"), Extension));
		WriteWaveFileTo(File, NumFrames);
		TempFiles.Add(File);
		return File;
	}

	void ExpectReplacementKeepingVolume(const USoundWave& Wave)
	{
		TestEqual(TEXT("Volume"), Wave.Volume, EditedVolume);
		TestEqual(TEXT("Duration"), Wave.Duration, static_cast<float>(ReplacementFrames) / WaveSampleRate, UE_KINDA_SMALL_NUMBER);
	}

	USoundWave* ImportWave(const FString& File)
	{
		UAssetImportTask* Task = NewObject<UAssetImportTask>();
		Task->Filename = File;
		Task->DestinationPath = TEXT("/Game/AudioAssetEditorSubsystemSpec");
		Task->DestinationName = FString::Printf(TEXT("SW_Spec_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Short));
		Task->bAutomated = true;
		Task->bSave = false;
		FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get().ImportAssetTasks({ Task });

		USoundWave* Wave = Task->GetObjects().IsEmpty() ? nullptr : Cast<USoundWave>(Task->GetObjects()[0]);
		TestNotNull(TEXT("Imported wave"), Wave);
		CreatedWaves.Add(Wave);
		return Wave;
	}

	// The sound reimport handler prompts when the new file's extension differs, so every call also checks for that.
	FString CallReimport(USoundWave* Wave, const FString& SourceFile)
	{
		AudioAssetEditorSubsystemSpecPrivate::FMessageDialogCounter Dialogs;
		const FString Raised = CaptureErrors([this, Wave, &SourceFile]()
		{
			Subsystem->ReimportSoundWave(Wave, SourceFile);
		});
		TestEqual(TEXT("Message dialogs"), Dialogs.GetCount(), 0);
		return Raised;
	}

	void ExpectReimportRaise(USoundWave* Wave, const FString& SourceFile, const FString& Expected)
	{
		AddExpectedMessagePlain(Expected, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		const FString Raised = CallReimport(Wave, SourceFile);
		TestTrue(FString::Printf(TEXT("Raised the expected script error (got '%s')"), *Raised), Raised.Contains(Expected));
	}

	void DeleteCreatedWavesAndFiles()
	{
		TArray<UObject*> ToDelete;
		for (const TWeakObjectPtr<USoundWave>& Wave : CreatedWaves)
		{
			if (Wave.IsValid())
			{
				ToDelete.Add(Wave.Get());
			}
		}
		ObjectTools::ForceDeleteObjects(ToDelete, false /* bShowConfirmation */);
		CreatedWaves.Reset();

		for (const FString& File : TempFiles)
		{
			IFileManager::Get().Delete(*File);
		}
		TempFiles.Reset();
	}

	static FString NewWaveName()
	{
		return FString::Printf(TEXT("SW_Spec_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Short));
	}

	USoundWave* CallImport(const FString& File, const FString& AssetName, USoundWave* Template, FString& OutRaised)
	{
		USoundWave* Wave = nullptr;
		OutRaised = CaptureErrors([this, &File, &AssetName, Template, &Wave]()
		{
			Wave = Subsystem->ImportSoundWave(File, TEXT("/Game/AudioAssetEditorSubsystemSpec"), AssetName, Template);
		});
		CreatedWaves.Add(Wave);
		return Wave;
	}

	void ExpectImportRaise(const FString& File, const FString& AssetName, USoundWave* Template, const FString& Expected)
	{
		AddExpectedMessagePlain(Expected, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		FString Raised;
		TestNull(TEXT("Imported wave"), CallImport(File, AssetName, Template, Raised));
		TestTrue(FString::Printf(TEXT("Raised the expected script error (got '%s')"), *Raised), Raised.Contains(Expected));
	}

	void SetParent(USoundSubmixBase* Submix, USoundSubmixBase* NewParent)
	{
		TestEqual(TEXT("Raised error"), CallAndCaptureErrors(Submix, NewParent), FString());
	}

	void ExpectRaise(USoundSubmixBase* Submix, USoundSubmixBase* NewParent, const FString& Expected)
	{
		AddExpectedMessagePlain(Expected, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		const FString Raised = CallAndCaptureErrors(Submix, NewParent);
		TestTrue(FString::Printf(TEXT("Raised the expected script error (got '%s')"), *Raised), Raised.Contains(Expected));
	}

	AudioAssetEditorSubsystemSpecPrivate::FSpecEndpointFactory SpecEndpointFactory;

	FString CallSetEndpointType(UEndpointSubmix* Submix, FName EndpointType)
	{
		return CaptureErrors([this, Submix, EndpointType]()
		{
			Subsystem->SetSubmixEndpointType(Submix, EndpointType);
		});
	}

	void SetEndpointType(UEndpointSubmix* Submix, FName EndpointType)
	{
		TestEqual(TEXT("Raised error"), CallSetEndpointType(Submix, EndpointType), FString());
	}

	FString ExpectEndpointTypeRaise(UEndpointSubmix* Submix, FName EndpointType, const FString& Expected)
	{
		AddExpectedMessagePlain(Expected, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		const FString Raised = CallSetEndpointType(Submix, EndpointType);
		TestTrue(FString::Printf(TEXT("Raised the expected script error (got '%s')"), *Raised), Raised.Contains(Expected));
		return Raised;
	}

END_DEFINE_SPEC(FAudioAssetEditorSubsystemSpec)

void FAudioAssetEditorSubsystemSpec::Define()
{
	BeforeEach([this]()
	{
		Subsystem = GEditor ? GEditor->GetEditorSubsystem<UAudioAssetEditorSubsystem>() : nullptr;
		TestNotNull(TEXT("Subsystem"), Subsystem);
	});

	AfterEach([this]()
	{
		// Disconnect first so no delete has a reference to fix up.
		TArray<UObject*> ToDelete;
		for (const TWeakObjectPtr<USoundSubmixBase>& Submix : Created)
		{
			if (USoundSubmixWithParentBase* WithParent = Cast<USoundSubmixWithParentBase>(Submix.Get()))
			{
				WithParent->SetParentSubmix(nullptr, false /* bModifyAssets */);
			}
			if (Submix.IsValid())
			{
				ToDelete.Add(Submix.Get());
			}
		}
		ObjectTools::ForceDeleteObjects(ToDelete, false /* bShowConfirmation */);
		Created.Reset();
	});

	Describe(TEXT("SetSubmixParent"), [this]()
	{
		It(TEXT("moves a child between parents"), [this]()
		{
			USoundSubmix* First = NewSoundSubmix();
			USoundSubmix* Second = NewSoundSubmix();
			USoundSubmix* Child = NewSoundSubmix();

			SetParent(Child, First);
			TestEqual(TEXT("Parent"), Child->ParentSubmix.Get(), static_cast<USoundSubmixBase*>(First));
			TestTrue(TEXT("First lists the child"), First->ChildSubmixes.Contains(Child));

			SetParent(Child, Second);
			TestEqual(TEXT("Parent"), Child->ParentSubmix.Get(), static_cast<USoundSubmixBase*>(Second));
			TestTrue(TEXT("Second lists the child"), Second->ChildSubmixes.Contains(Child));
			TestFalse(TEXT("First no longer lists the child"), First->ChildSubmixes.Contains(Child));
		});

		It(TEXT("disconnects when the new parent is null"), [this]()
		{
			USoundSubmix* Root = NewSoundSubmix();
			USoundSubmix* Child = NewSoundSubmix();
			SetParent(Child, Root);
			SetParent(Child, nullptr);
			TestNull(TEXT("Parent"), Child->ParentSubmix.Get());
			TestFalse(TEXT("Root no longer lists the child"), Root->ChildSubmixes.Contains(Child));
		});

		It(TEXT("is a no-op for the current parent"), [this]()
		{
			USoundSubmix* Root = NewSoundSubmix();
			USoundSubmix* Child = NewSoundSubmix();
			SetParent(Child, Root);
			SetParent(Child, Root);
			TestEqual(TEXT("Child count"), Root->ChildSubmixes.Num(), 1);
		});

		It(TEXT("accepts an endpoint submix as the parent"), [this]()
		{
			UEndpointSubmix* Endpoint = NewSubmix<UEndpointSubmix, UEndpointSubmixFactory>();
			USoundSubmix* Child = NewSoundSubmix();
			SetParent(Child, Endpoint);
			TestEqual(TEXT("Parent"), Child->ParentSubmix.Get(), static_cast<USoundSubmixBase*>(Endpoint));
		});

		It(TEXT("can be undone"), [this]()
		{
			USoundSubmix* Root = NewSoundSubmix();
			USoundSubmix* Child = NewSoundSubmix();
			SetParent(Child, Root);
			TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
			TestNull(TEXT("Parent after undo"), Child->ParentSubmix.Get());
			TestFalse(TEXT("Root lists the child after undo"), Root->ChildSubmixes.Contains(Child));
		});

		It(TEXT("rejects a null submix"), [this]()
		{
			ExpectRaise(nullptr, NewSoundSubmix(), TEXT("Submix must not be None"));
		});

		It(TEXT("rejects a submix as its own parent"), [this]()
		{
			USoundSubmix* Submix = NewSoundSubmix();
			ExpectRaise(Submix, Submix, TEXT("cannot be its own parent"));
		});

		It(TEXT("rejects a loop"), [this]()
		{
			USoundSubmix* Root = NewSoundSubmix();
			USoundSubmix* Middle = NewSoundSubmix();
			USoundSubmix* Leaf = NewSoundSubmix();
			SetParent(Middle, Root);
			SetParent(Leaf, Middle);
			ExpectRaise(Root, Leaf, TEXT("would create a loop"));
			TestNull(TEXT("Root parent"), Root->ParentSubmix.Get());
		});

		It(TEXT("rejects an endpoint submix as the child"), [this]()
		{
			ExpectRaise(NewSubmix<UEndpointSubmix, UEndpointSubmixFactory>(), NewSoundSubmix(), TEXT("is an endpoint submix"));
		});

		It(TEXT("rejects a dynamic submix as the child"), [this]()
		{
			USoundSubmix* Dynamic = NewSoundSubmix();
			FBoolProperty* IsDynamic = FindFProperty<FBoolProperty>(USoundSubmixWithParentBase::StaticClass(), TEXT("bIsDynamic"));
			IsDynamic->SetPropertyValue_InContainer(Dynamic, true);
			ExpectRaise(Dynamic, NewSoundSubmix(), TEXT("is dynamic"));
			TestNull(TEXT("Parent"), Dynamic->ParentSubmix.Get());
		});
	});

	Describe(TEXT("Endpoint types"), [this]()
	{
		BeforeEach([this]()
		{
			IAudioEndpointFactory::RegisterEndpointType(&SpecEndpointFactory);
		});

		AfterEach([this]()
		{
			IAudioEndpointFactory::UnregisterEndpointType(&SpecEndpointFactory);
		});

		It(TEXT("lists the default and registered endpoint types"), [this]()
		{
			const TArray<FName> Types = Subsystem->GetAvailableEndpointTypes();
			TestTrue(TEXT("Lists the default endpoint"), Types.Contains(IAudioEndpointFactory::GetTypeNameForDefaultEndpoint()));
			TestTrue(TEXT("Lists the registered endpoint"), Types.Contains(SpecEndpointFactory.GetTypeName()));
		});

		It(TEXT("sets an available endpoint type"), [this]()
		{
			UEndpointSubmix* Endpoint = NewSubmix<UEndpointSubmix, UEndpointSubmixFactory>();
			SetEndpointType(Endpoint, SpecEndpointFactory.GetTypeName());
			TestEqual(TEXT("Endpoint type"), Endpoint->EndpointType, SpecEndpointFactory.GetTypeName());
		});

		It(TEXT("stores the registered spelling of the endpoint type"), [this]()
		{
			UEndpointSubmix* Endpoint = NewSubmix<UEndpointSubmix, UEndpointSubmixFactory>();
			SetEndpointType(Endpoint, FName(*SpecEndpointFactory.GetTypeName().ToString().ToLower()));
			TestEqual(TEXT("Endpoint type spelling"), Endpoint->EndpointType.ToString(), SpecEndpointFactory.GetTypeName().ToString());
		});

		It(TEXT("can be undone"), [this]()
		{
			UEndpointSubmix* Endpoint = NewSubmix<UEndpointSubmix, UEndpointSubmixFactory>();
			const FName OriginalType = Endpoint->EndpointType;
			SetEndpointType(Endpoint, SpecEndpointFactory.GetTypeName());
			TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
			TestEqual(TEXT("Endpoint type after undo"), Endpoint->EndpointType, OriginalType);
		});

		It(TEXT("rejects an unknown endpoint type and lists the available ones"), [this]()
		{
			UEndpointSubmix* Endpoint = NewSubmix<UEndpointSubmix, UEndpointSubmixFactory>();
			const FName OriginalType = Endpoint->EndpointType;
			const FString Raised = ExpectEndpointTypeRaise(Endpoint, FName(TEXT("NotAnEndpoint")), TEXT("'NotAnEndpoint' is not an available endpoint type"));
			TestTrue(TEXT("Lists the registered endpoint"), Raised.Contains(SpecEndpointFactory.GetTypeName().ToString()));
			TestEqual(TEXT("Endpoint type"), Endpoint->EndpointType, OriginalType);
		});

		It(TEXT("rejects a null submix"), [this]()
		{
			ExpectEndpointTypeRaise(nullptr, SpecEndpointFactory.GetTypeName(), TEXT("Submix must not be None"));
		});

		It(TEXT("rejects a read-only submix"), [this]()
		{
			UEndpointSubmix* Endpoint = NewSubmix<UEndpointSubmix, UEndpointSubmixFactory>();
			const FName OriginalType = Endpoint->EndpointType;

			const FName Owner(TEXT("AudioAssetEditorSubsystemSpec"));
			TSharedRef<FPathPermissionList>& WritableFolders = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get().GetWritableFolderPermissionList();
			WritableFolders->AddDenyListItem(Owner, TEXT("/Game/AudioAssetEditorSubsystemSpec"));
			ON_SCOPE_EXIT
			{
				WritableFolders->UnregisterOwner(Owner);
			};

			ExpectEndpointTypeRaise(Endpoint, SpecEndpointFactory.GetTypeName(), TEXT("is read-only"));
			TestEqual(TEXT("Endpoint type"), Endpoint->EndpointType, OriginalType);
		});
	});

	// Exercises the save path SaveAudioSettings uses, pointed at a temp file so the project's DefaultEngine.ini is untouched.
	Describe(TEXT("SaveAudioSettings"), [this]()
	{
		BeforeEach([this]()
		{
			ConfigFile = FPaths::CreateTempFilename(*FPaths::AutomationTransientDir(), TEXT("AudioSettingsSpec"), TEXT(".ini"));
			OriginalMaximumConcurrentStreams = GetDefault<UAudioSettings>()->MaximumConcurrentStreams;
		});

		AfterEach([this]()
		{
			GetMutableDefault<UAudioSettings>()->MaximumConcurrentStreams = OriginalMaximumConcurrentStreams;
			FPlatformFileManager::Get().GetPlatformFile().SetReadOnly(*ConfigFile, false);
			IFileManager::Get().Delete(*ConfigFile);
		});

		It(TEXT("writes edited settings to a new config file"), [this]()
		{
			GetMutableDefault<UAudioSettings>()->MaximumConcurrentStreams = OriginalMaximumConcurrentStreams + 7;
			SaveAudioSettingsTo(ConfigFile);
			ExpectSavedStreams(OriginalMaximumConcurrentStreams + 7);
		});

		// When the file can't be checked out, it's made writable, as Project Settings does.
		It(TEXT("overwrites a read-only config file"), [this]()
		{
			// The temp file is outside any workspace, so an editor with source control enabled logs a failed checkout first.
			AddExpectedMessagePlain(TEXT("Command: CheckOut"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, -1);
			TestTrue(TEXT("Seed file"), FFileHelper::SaveStringToFile(TEXT("[/Script/Engine.AudioSettings]\nMaximumConcurrentStreams=1\n"), *ConfigFile));
			TestTrue(TEXT("Set read-only"), FPlatformFileManager::Get().GetPlatformFile().SetReadOnly(*ConfigFile, true));

			GetMutableDefault<UAudioSettings>()->MaximumConcurrentStreams = OriginalMaximumConcurrentStreams + 3;
			SaveAudioSettingsTo(ConfigFile);
			ExpectSavedStreams(OriginalMaximumConcurrentStreams + 3);
		});

		It(TEXT("refuses where the editor hides Project Settings"), [this]()
		{
			const FName Owner(TEXT("AudioAssetEditorSubsystemSpec"));
			TSharedRef<FNamePermissionList>& TabPermissions = FGlobalTabmanager::Get()->GetTabPermissionList();
			TabPermissions->AddDenyListItem(Owner, FName(TEXT("ProjectSettings")));
			ON_SCOPE_EXIT
			{
				TabPermissions->UnregisterOwner(Owner);
			};

			const FString Expected = TEXT("Project Settings aren't available");
			AddExpectedMessagePlain(Expected, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
			const FString Raised = CaptureErrors([this]()
			{
				UE::Audio::EditorScripting::SaveDefaultConfig(TEXT("SaveAudioSettings"), *GetMutableDefault<UAudioSettings>(), ConfigFile);
			});
			TestTrue(FString::Printf(TEXT("Raised the expected script error (got '%s')"), *Raised), Raised.Contains(Expected));
			TestFalse(TEXT("Config file written"), FPaths::FileExists(ConfigFile));
		});
	});

	Describe(TEXT("ReimportSoundWave"), [this]()
	{
		AfterEach([this]()
		{
			DeleteCreatedWavesAndFiles();
		});

		// A reimport asks every reimport handler, and Datasmith's loads TechSoft with RTLD_DEEPBIND, which ASan aborts on.
		const auto ItReimports = [this](const FString& InDescription, TFunction<void()>&& DoWork, UE::FSourceLocation Location = UE::FSourceLocation::Current())
		{
#if USING_ADDRESS_SANITISER
			xIt(InDescription, MoveTemp(DoWork));
#else
			It(InDescription, MoveTemp(DoWork), Location);
#endif
		};

		ItReimports(TEXT("keeps settings when reimporting the changed source file"), [this]()
		{
			const FString File = WriteWaveFile(OriginalFrames);
			USoundWave* Wave = ImportWave(File);
			if (!Wave)
			{
				return;
			}
			Wave->Volume = EditedVolume;

			WriteWaveFileTo(File, ReplacementFrames);
			TestEqual(TEXT("Raised error"), CallReimport(Wave, FString()), FString());
			ExpectReplacementKeepingVolume(*Wave);
		});

		ItReimports(TEXT("switches to a new source file"), [this]()
		{
			USoundWave* Wave = ImportWave(WriteWaveFile(OriginalFrames));
			if (!Wave)
			{
				return;
			}
			Wave->Volume = EditedVolume;

			const FString NewFile = WriteWaveFile(ReplacementFrames);
			TestEqual(TEXT("Raised error"), CallReimport(Wave, NewFile), FString());
			ExpectReplacementKeepingVolume(*Wave);
			TestEqual(TEXT("Source file"), Wave->AssetImportData->GetFirstFilename(), NewFile);
		});

		It(TEXT("rejects a null wave"), [this]()
		{
			ExpectReimportRaise(nullptr, FString(), TEXT("SoundWave must not be None"));
		});

		It(TEXT("rejects a wave with no source file"), [this]()
		{
			ExpectReimportRaise(NewObject<USoundWave>(), FString(), TEXT("has no source file"));
		});

		It(TEXT("rejects a missing file and keeps the old source"), [this]()
		{
			const FString File = WriteWaveFile(OriginalFrames);
			USoundWave* Wave = ImportWave(File);
			if (!Wave)
			{
				return;
			}
			ExpectReimportRaise(Wave, FPaths::AutomationTransientDir() / TEXT("DoesNotExist.wav"), TEXT("does not exist"));
			TestEqual(TEXT("Source file"), Wave->AssetImportData->GetFirstFilename(), File);
		});

		ItReimports(TEXT("restores the old source when a file with another extension fails to import"), [this]()
		{
			const FString File = WriteWaveFile(OriginalFrames);
			USoundWave* Wave = ImportWave(File);
			if (!Wave)
			{
				return;
			}
			ExpectReimportRaise(Wave, WriteWaveFile(OriginalFrames, TEXT(".txt")), TEXT("failed to reimport"));
			TestEqual(TEXT("Source file"), Wave->AssetImportData->GetFirstFilename(), File);
		});
	});

	Describe(TEXT("ImportSoundWave"), [this]()
	{
		AfterEach([this]()
		{
			DeleteCreatedWavesAndFiles();
		});

		It(TEXT("imports a new wave"), [this]()
		{
			const FString File = WriteWaveFile(OriginalFrames);
			const FString AssetName = NewWaveName();
			FString Raised;
			USoundWave* Wave = CallImport(File, AssetName, nullptr, Raised);
			TestEqual(TEXT("Raised error"), Raised, FString());
			if (!TestNotNull(TEXT("Imported wave"), Wave))
			{
				return;
			}
			TestEqual(TEXT("Path"), Wave->GetPathName(), FString::Printf(TEXT("/Game/AudioAssetEditorSubsystemSpec/%s.%s"), *AssetName, *AssetName));
			TestEqual(TEXT("Duration"), Wave->Duration, static_cast<float>(OriginalFrames) / WaveSampleRate, UE_KINDA_SMALL_NUMBER);
			TestEqual(TEXT("Source file"), Wave->AssetImportData->GetFirstFilename(), File);
		});

		It(TEXT("copies the template's settings"), [this]()
		{
			USoundWave* Template = ImportWave(WriteWaveFile(OriginalFrames));
			if (!Template)
			{
				return;
			}
			Template->Volume = EditedVolume;
			Template->bLooping = true;
			Template->SoundClassObject = NewObject<USoundClass>();

			const FString File = WriteWaveFile(ReplacementFrames);
			FString Raised;
			USoundWave* Wave = CallImport(File, NewWaveName(), Template, Raised);
			TestEqual(TEXT("Raised error"), Raised, FString());
			if (!TestNotNull(TEXT("Imported wave"), Wave))
			{
				return;
			}
			ExpectReplacementKeepingVolume(*Wave);
			TestTrue(TEXT("Looping"), Wave->bLooping);
			TestEqual(TEXT("Sound class"), Wave->SoundClassObject.Get(), Template->SoundClassObject.Get());
			TestEqual(TEXT("Source file"), Wave->AssetImportData->GetFirstFilename(), File);
		});

		It(TEXT("rejects an existing asset"), [this]()
		{
			USoundWave* Existing = ImportWave(WriteWaveFile(OriginalFrames));
			if (!Existing)
			{
				return;
			}
			ExpectImportRaise(WriteWaveFile(ReplacementFrames), Existing->GetName(), nullptr, TEXT("an asset already exists"));
			TestEqual(TEXT("Existing duration"), Existing->Duration, static_cast<float>(OriginalFrames) / WaveSampleRate, UE_KINDA_SMALL_NUMBER);
		});

		It(TEXT("rejects an empty or missing source file"), [this]()
		{
			ExpectImportRaise(FString(), NewWaveName(), nullptr, TEXT("SourceFile must not be empty"));
			ExpectImportRaise(FPaths::AutomationTransientDir() / TEXT("DoesNotExist.wav"), NewWaveName(), nullptr, TEXT("does not exist"));
		});

		It(TEXT("can retry a name after a failed import"), [this]()
		{
			const FString BadFile = WriteWaveFile(OriginalFrames);
			TestTrue(TEXT("Corrupt the wave file"), FFileHelper::SaveStringToFile(TEXT("not a wave file"), *BadFile));
			const FString AssetName = NewWaveName();
			AddExpectedError(TEXT("Invalid WAVE file"), EAutomationExpectedErrorFlags::Contains, 1);
			AddExpectedError(TEXT("Failed to import sound wave"), EAutomationExpectedErrorFlags::Contains, 1);
			ExpectImportRaise(BadFile, AssetName, nullptr, TEXT("; the output log has details"));

			FString Raised;
			TestNotNull(TEXT("Imported wave"), CallImport(WriteWaveFile(OriginalFrames), AssetName, nullptr, Raised));
			TestEqual(TEXT("Raised error"), Raised, FString());
		});

		It(TEXT("rejects a file it can't import"), [this]()
		{
			AddExpectedMessagePlain(TEXT("Unknown extension"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
			ExpectImportRaise(WriteWaveFile(OriginalFrames, TEXT(".txt")), NewWaveName(), nullptr, TEXT("; the output log has details"));
		});

		It(TEXT("rejects a folder it can't write to"), [this]()
		{
			const FName Owner(*FGuid::NewGuid().ToString());
			IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
			TSharedRef<FPathPermissionList>& WritableFolders = AssetTools.GetWritableFolderPermissionList();
			WritableFolders->AddDenyListItem(Owner, TEXT("/Game/AudioAssetEditorSubsystemSpec"));
			ON_SCOPE_EXIT
			{
				WritableFolders->UnregisterOwner(Owner);
			};
			ExpectImportRaise(WriteWaveFile(OriginalFrames), NewWaveName(), nullptr, TEXT("cannot create assets in"));
		});

		It(TEXT("rejects a template the user can't see"), [this]()
		{
			USoundWave* Template = ImportWave(WriteWaveFile(OriginalFrames));
			if (!Template)
			{
				return;
			}
			const FName Owner(*FGuid::NewGuid().ToString());
			IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
			const TSharedRef<FPathPermissionList> Folders = AssetTools.GetFolderPermissionList();
			Folders->AddDenyListItem(Owner, TEXT("/Game/AudioAssetEditorSubsystemSpec"));
			ON_SCOPE_EXIT
			{
				Folders->UnregisterOwner(Owner);
			};
			ExpectImportRaise(WriteWaveFile(ReplacementFrames), NewWaveName(), Template, TEXT("is not accessible"));
		});
	});

	Describe(TEXT("Submix comments"), [this]()
	{
		auto SetComment = [this](USoundSubmixBase* Submix, const FString& Text, bool bVisible)
		{
			const FString Raised = CaptureErrors([this, Submix, &Text, bVisible]() { Subsystem->SetSubmixComment(Submix, Text, bVisible); });
			TestEqual(TEXT("Raised error"), Raised, FString());
		};

		auto GetComment = [this](USoundSubmixBase* Submix)
		{
			FAudioSubmixComment Comment;
			const FString Raised = CaptureErrors([this, Submix, &Comment]() { Comment = Subsystem->GetSubmixComment(Submix); });
			TestEqual(TEXT("Raised error"), Raised, FString());
			return Comment;
		};

		It(TEXT("sets and reads back a comment"), [this, SetComment, GetComment]()
		{
			USoundSubmix* Submix = NewSoundSubmix();
			SetComment(Submix, TEXT("Music bus"), true);

			const FAudioSubmixComment Comment = GetComment(Submix);
			TestEqual(TEXT("Text"), Comment.Text, FString(TEXT("Music bus")));
			TestTrue(TEXT("Visible"), Comment.bVisible);
		});

		It(TEXT("hides the bubble but keeps the text"), [this, SetComment, GetComment]()
		{
			USoundSubmix* Submix = NewSoundSubmix();
			SetComment(Submix, TEXT("Music bus"), false);

			const FAudioSubmixComment Comment = GetComment(Submix);
			TestEqual(TEXT("Text"), Comment.Text, FString(TEXT("Music bus")));
			TestFalse(TEXT("Visible"), Comment.bVisible);
		});

		It(TEXT("removes the comment for empty text"), [this, SetComment, GetComment]()
		{
			USoundSubmix* Submix = NewSoundSubmix();
			SetComment(Submix, TEXT("Music bus"), true);
			SetComment(Submix, FString(), true);

			const FAudioSubmixComment Comment = GetComment(Submix);
			TestEqual(TEXT("Text"), Comment.Text, FString());
			TestFalse(TEXT("Visible"), Comment.bVisible);
		});

		It(TEXT("can be undone in one step"), [this, SetComment]()
		{
			USoundSubmix* Submix = NewSoundSubmix();
			SetComment(Submix, TEXT("Music bus"), true);
			TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
			TestEqual(TEXT("Text after undo"), Submix->Comment, FString());
			TestFalse(TEXT("Visible after undo"), Submix->bCommentBubbleVisible);
		});

		// Waits a tick after closing so the toolkit is gone before AfterEach deletes the submixes, as the Submix editor spec does.
		LatentIt(TEXT("updates the node in an open Submix editor"), [this, SetComment](const FDoneDelegate& Done)
		{
			USoundSubmix* Root = NewSoundSubmix();
			USoundSubmix* Child = NewSoundSubmix();
			SetParent(Child, Root);
			UAssetEditorSubsystem* AssetEditors = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
			if (!TestTrue(TEXT("Submix editor opened"), AssetEditors->OpenEditorForAsset(Root)))
			{
				Done.Execute();
				return;
			}

			// Each spec submix has its own package, so commenting the child shouldn't dirty the root.
			Root->GetPackage()->SetDirtyFlag(false);
			SetComment(Child, TEXT("Music bus"), true);
			TestFalse(TEXT("Root package dirty"), Root->GetPackage()->IsDirty());
			TestTrue(TEXT("Child package dirty"), Child->GetPackage()->IsDirty());

			const USoundSubmixGraph* Graph = Cast<USoundSubmixGraph>(Root->SoundSubmixGraph);
			const USoundSubmixGraphNode* Node = Graph ? Graph->FindExistingNode(Child) : nullptr;
			TestNotNull(TEXT("Child's node"), Node);
			if (Node)
			{
				TestEqual(TEXT("Node comment"), Node->NodeComment, FString(TEXT("Music bus")));
				TestTrue(TEXT("Node bubble visible"), Node->bCommentBubbleVisible);
			}

			AssetEditors->CloseAllEditorsForAsset(Root);
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Root, Done](float)
			{
				// The closed editor's graph still holds a node for every submix it showed.
				Root->SoundSubmixGraph = nullptr;
				Done.Execute();
				return false;
			}));
		});

		// A graph can show a submix from another tree, as when a root is dropped into it.
		LatentIt(TEXT("updates a node shown in another tree's open Submix editor"), [this, SetComment](const FDoneDelegate& Done)
		{
			USoundSubmix* Root = NewSoundSubmix();
			USoundSubmix* Other = NewSoundSubmix();
			UAssetEditorSubsystem* AssetEditors = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
			if (!TestTrue(TEXT("Submix editor opened"), AssetEditors->OpenEditorForAsset(Root)))
			{
				Done.Execute();
				return;
			}

			USoundSubmixGraph* Graph = Cast<USoundSubmixGraph>(Root->SoundSubmixGraph);
			if (TestNotNull(TEXT("Open graph"), Graph))
			{
				Graph->AddNewSoundSubmix(nullptr, Other, 0, 0, false /* bSelectNewNode */);
				SetComment(Other, TEXT("Music bus"), true);

				const USoundSubmixGraphNode* Node = Graph->FindExistingNode(Other);
				TestNotNull(TEXT("Other's node"), Node);
				if (Node)
				{
					TestEqual(TEXT("Node comment"), Node->NodeComment, FString(TEXT("Music bus")));
				}
			}

			AssetEditors->CloseAllEditorsForAsset(Root);
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Root, Done](float)
			{
				Root->SoundSubmixGraph = nullptr;
				Done.Execute();
				return false;
			}));
		});

		// Opening the new parent's editor repoints the old root's SoundSubmixGraph, but the first editor still shows its own graph.
		LatentIt(TEXT("updates the node in an open Submix editor whose root was since reparented and opened in another editor"), [this, SetComment](const FDoneDelegate& Done)
		{
			USoundSubmix* Root = NewSoundSubmix();
			USoundSubmix* Child = NewSoundSubmix();
			USoundSubmix* NewParent = NewSoundSubmix();
			SetParent(Child, Root);
			UAssetEditorSubsystem* AssetEditors = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
			if (!TestTrue(TEXT("Submix editor opened"), AssetEditors->OpenEditorForAsset(Root)))
			{
				Done.Execute();
				return;
			}

			const USoundSubmixGraph* Graph = Cast<USoundSubmixGraph>(Root->SoundSubmixGraph);
			SetParent(Root, NewParent);
			const bool bOpenedNewParent = AssetEditors->OpenEditorForAsset(NewParent);
			TestTrue(TEXT("New parent's Submix editor opened"), bOpenedNewParent);
			TestTrue(TEXT("Root's graph replaced"), bOpenedNewParent && Root->SoundSubmixGraph != Graph);
			SetComment(Child, TEXT("Music bus"), true);

			const USoundSubmixGraphNode* Node = Graph ? Graph->FindExistingNode(Child) : nullptr;
			TestNotNull(TEXT("Child's node in the first editor's graph"), Node);
			if (Node)
			{
				TestEqual(TEXT("Node comment"), Node->NodeComment, FString(TEXT("Music bus")));
				TestTrue(TEXT("Node bubble visible"), Node->bCommentBubbleVisible);
			}

			AssetEditors->CloseAllEditorsForAsset(Root);
			AssetEditors->CloseAllEditorsForAsset(NewParent);
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Root, NewParent, Done](float)
			{
				Root->SoundSubmixGraph = nullptr;
				NewParent->SoundSubmixGraph = nullptr;
				Done.Execute();
				return false;
			}));
		});

		It(TEXT("rejects a null submix"), [this]()
		{
			const FString Raised = CaptureErrors([this]() { Subsystem->SetSubmixComment(nullptr, TEXT("Music bus"), true); });
			TestTrue(FString::Printf(TEXT("'%s' says why"), *Raised), Raised.Contains(TEXT("SetSubmixComment: Submix must not be None")));
		});

		It(TEXT("rejects a read-only submix"), [this]()
		{
			USoundSubmix* Submix = NewSoundSubmix();
			const FName Owner(TEXT("AudioAssetEditorSubsystemSpec"));
			TSharedRef<FPathPermissionList>& WritableFolders = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get().GetWritableFolderPermissionList();
			WritableFolders->AddDenyListItem(Owner, TEXT("/Game/AudioAssetEditorSubsystemSpec"));
			ON_SCOPE_EXIT
			{
				WritableFolders->UnregisterOwner(Owner);
			};

			const FString Raised = CaptureErrors([this, Submix]() { Subsystem->SetSubmixComment(Submix, TEXT("Music bus"), true); });
			TestTrue(FString::Printf(TEXT("'%s' says why"), *Raised), Raised.Contains(TEXT("is read-only")));
			TestEqual(TEXT("Comment"), Submix->Comment, FString());
		});

		It(TEXT("rejects reading a submix the user cannot see"), [this]()
		{
			USoundSubmix* Submix = NewSoundSubmix();
			const FName Owner(TEXT("AudioAssetEditorSubsystemSpec"));
			TSharedRef<FPathPermissionList>& Folders = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get().GetFolderPermissionList();
			Folders->AddDenyListItem(Owner, TEXT("/Game/AudioAssetEditorSubsystemSpec"));
			ON_SCOPE_EXIT
			{
				Folders->UnregisterOwner(Owner);
			};

			const FString Raised = CaptureErrors([this, Submix]() { Subsystem->GetSubmixComment(Submix); });
			TestTrue(FString::Printf(TEXT("'%s' says why"), *Raised), Raised.Contains(TEXT("is not accessible")));
		});
	});

	Describe(TEXT("Force-deleting a child submix"), [this]()
	{
		It(TEXT("keeps its siblings under the parent"), [this]()
		{
			USoundSubmix* Root = NewSoundSubmix();
			USoundSubmix* Doomed = NewSoundSubmix();
			USoundSubmix* Sibling = NewSoundSubmix();
			SetParent(Doomed, Root);
			SetParent(Sibling, Root);

			TestEqual(TEXT("Deleted"), ObjectTools::ForceDeleteObjects({ Doomed }, false /* bShowConfirmation */), 1);
			TestEqual(TEXT("Sibling parent"), Sibling->ParentSubmix.Get(), static_cast<USoundSubmixBase*>(Root));
			TestTrue(TEXT("Root lists the sibling"), Root->ChildSubmixes.Contains(Sibling));
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
