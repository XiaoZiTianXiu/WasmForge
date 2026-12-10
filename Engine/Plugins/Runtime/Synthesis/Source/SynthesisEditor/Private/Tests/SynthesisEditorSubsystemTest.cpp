// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetImportTask.h"
#include "AssetToolsModule.h"
#include "Audio.h"
#include "Blueprint/ScriptExceptionCapture.h"
#include "EffectConvolutionReverb.h"
#include "Editor.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/NamePermissionList.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "ObjectTools.h"
#include "Sound/SoundWave.h"
#include "Sound/SoundWaveProcedural.h"
#include "SynthesisEditorSubsystem.h"

BEGIN_DEFINE_SPEC(
	FSynthesisEditorSubsystemSpec,
	TEXT("Audio.Editor.SynthesisEditorSubsystem"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	const TCHAR* TestFolder = TEXT("/Game/SynthesisEditorSubsystemSpec");
	const FName PermissionOwner = TEXT("SynthesisEditorSubsystemSpec");

	static constexpr int32 WaveSampleRate = 48000;
	static constexpr int32 WaveFrames = 4800;

	USynthesisEditorSubsystem* Subsystem = nullptr;
	TArray<TWeakObjectPtr<UObject>> Created;
	FString TempFile;

	static IAssetTools& GetAssetTools()
	{
		return FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
	}

	static FString MakeAssetName(const TCHAR* Prefix)
	{
		return FString::Printf(TEXT("%s_Spec_%s"), Prefix, *FGuid::NewGuid().ToString(EGuidFormats::Short));
	}

	static int16 GetRampSample(int32 Frame)
	{
		return static_cast<int16>(Frame * 4);
	}

	// A mono ramp, so the copy can be checked sample by sample.
	USoundWave* ImportWave()
	{
		TArray<int16> Samples;
		Samples.SetNumUninitialized(WaveFrames);
		for (int32 Frame = 0; Frame < WaveFrames; ++Frame)
		{
			Samples[Frame] = GetRampSample(Frame);
		}
		TArray<uint8> FileData;
		SerializeWaveFile(FileData, reinterpret_cast<const uint8*>(Samples.GetData()), Samples.Num() * Samples.GetTypeSize(), 1, WaveSampleRate);
		TempFile = FPaths::ConvertRelativePathToFull(FPaths::CreateTempFilename(*FPaths::AutomationTransientDir(), TEXT("SynthesisSpec"), TEXT(".wav")));
		TestTrue(TEXT("Write wave file"), FFileHelper::SaveArrayToFile(FileData, *TempFile));

		UAssetImportTask* Task = NewObject<UAssetImportTask>();
		Task->Filename = TempFile;
		Task->DestinationPath = TestFolder;
		Task->DestinationName = MakeAssetName(TEXT("SW"));
		Task->bAutomated = true;
		Task->bSave = false;
		GetAssetTools().ImportAssetTasks({ Task });

		USoundWave* Wave = Task->GetObjects().IsEmpty() ? nullptr : Cast<USoundWave>(Task->GetObjects()[0]);
		TestNotNull(TEXT("Imported wave"), Wave);
		Created.Add(Wave);
		return Wave;
	}

	UAudioImpulseResponse* CreateImpulseResponse(USoundWave* Wave, const FString& AssetName, const FString& PackagePath)
	{
		UAudioImpulseResponse* ImpulseResponse = Subsystem->CreateImpulseResponse(Wave, PackagePath, AssetName);
		Created.Add(ImpulseResponse);
		return ImpulseResponse;
	}

	UAudioImpulseResponse* CreateImpulseResponse(USoundWave* Wave, const FString& AssetName)
	{
		return CreateImpulseResponse(Wave, AssetName, TestFolder);
	}

	// RaiseScriptError only reports from inside a script frame, which a direct C++ call doesn't have.
	void ExpectRaise(USoundWave* Wave, const FString& AssetName, const FString& Expected, const FString& PackagePath)
	{
		AddExpectedMessagePlain(Expected, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		UAudioImpulseResponse* ImpulseResponse = nullptr;
		FScopedScriptExceptionCapture Capture;
		FScopedScriptExceptionCapture::CallWithinScriptContext([this, Wave, &AssetName, &PackagePath, &ImpulseResponse]()
		{
			ImpulseResponse = CreateImpulseResponse(Wave, AssetName, PackagePath);
		});
		const FString Raised = Capture.GetCapturedMessage();
		TestTrue(FString::Printf(TEXT("'%s' contains '%s'"), *Raised, *Expected), Raised.Contains(Expected));
		TestNull(TEXT("Created Impulse Response"), ImpulseResponse);
	}

	void ExpectRaise(USoundWave* Wave, const FString& AssetName, const FString& Expected)
	{
		ExpectRaise(Wave, AssetName, Expected, TestFolder);
	}

END_DEFINE_SPEC(FSynthesisEditorSubsystemSpec)

void FSynthesisEditorSubsystemSpec::Define()
{
	BeforeEach([this]()
	{
		Subsystem = GEditor ? GEditor->GetEditorSubsystem<USynthesisEditorSubsystem>() : nullptr;
		TestNotNull(TEXT("Subsystem"), Subsystem);
	});

	AfterEach([this]()
	{
		GetAssetTools().GetWritableFolderPermissionList()->UnregisterOwner(PermissionOwner);
		GetAssetTools().GetAssetClassPathPermissionList(EAssetClassAction::CreateAsset)->UnregisterOwner(PermissionOwner);
		GetAssetTools().GetAssetClassPathPermissionList(EAssetClassAction::ViewAsset)->UnregisterOwner(PermissionOwner);

		TArray<UObject*> ToDelete;
		for (const TWeakObjectPtr<UObject>& Object : Created)
		{
			if (Object.IsValid())
			{
				ToDelete.Add(Object.Get());
			}
		}
		ObjectTools::ForceDeleteObjects(ToDelete, false /* bShowConfirmation */);
		Created.Reset();

		if (!TempFile.IsEmpty())
		{
			IFileManager::Get().Delete(*TempFile);
			TempFile.Reset();
		}
	});

	Describe(TEXT("CreateImpulseResponse"), [this]()
	{
		It(TEXT("copies the wave's imported audio"), [this]()
		{
			USoundWave* Wave = ImportWave();
			if (!Wave)
			{
				return;
			}

			FScopedScriptExceptionCapture Capture;
			UAudioImpulseResponse* ImpulseResponse = nullptr;
			FScopedScriptExceptionCapture::CallWithinScriptContext([this, Wave, &ImpulseResponse]()
			{
				ImpulseResponse = CreateImpulseResponse(Wave, MakeAssetName(TEXT("IR")));
			});
			TestEqual(TEXT("Raised error"), Capture.GetCapturedMessage(), FString());
			if (!TestNotNull(TEXT("Impulse Response"), ImpulseResponse))
			{
				return;
			}

			TestEqual(TEXT("Package path"), FPackageName::GetLongPackagePath(ImpulseResponse->GetOutermost()->GetName()), FString(TestFolder));
			TestEqual(TEXT("Sample rate"), ImpulseResponse->SampleRate, WaveSampleRate);
			TestEqual(TEXT("Channels"), ImpulseResponse->NumChannels, 1);
			if (TestEqual(TEXT("Samples"), ImpulseResponse->ImpulseResponse.Num(), WaveFrames))
			{
				const int32 Frame = WaveFrames / 2;
				TestEqual(TEXT("Sample value"), ImpulseResponse->ImpulseResponse[Frame], GetRampSample(Frame) / 32768.0f, UE_KINDA_SMALL_NUMBER);
			}
		});

		It(TEXT("rejects a null wave"), [this]()
		{
			ExpectRaise(nullptr, MakeAssetName(TEXT("IR")), TEXT("SoundWave must not be None"));
		});

		It(TEXT("rejects a procedural wave"), [this]()
		{
			ExpectRaise(NewObject<USoundWaveProcedural>(), MakeAssetName(TEXT("IR")), TEXT("is procedural"));
		});

		It(TEXT("rejects a wave with no imported audio"), [this]()
		{
			ExpectRaise(NewObject<USoundWave>(), MakeAssetName(TEXT("IR")), TEXT("has no imported audio"));
		});

		It(TEXT("rejects a wave the user cannot see"), [this]()
		{
			USoundWave* Wave = ImportWave();
			if (!Wave)
			{
				return;
			}
			GetAssetTools().GetAssetClassPathPermissionList(EAssetClassAction::ViewAsset)->AddDenyListItem(PermissionOwner, USoundWave::StaticClass()->GetClassPathName().ToString());
			ExpectRaise(Wave, MakeAssetName(TEXT("IR")), TEXT("is not accessible"));
		});

		It(TEXT("rejects an existing asset"), [this]()
		{
			USoundWave* Wave = ImportWave();
			if (!Wave)
			{
				return;
			}
			const FString AssetName = MakeAssetName(TEXT("IR"));
			CreateImpulseResponse(Wave, AssetName);
			ExpectRaise(Wave, AssetName, TEXT("already exists"));
		});

		It(TEXT("rejects an empty name"), [this]()
		{
			USoundWave* Wave = ImportWave();
			if (!Wave)
			{
				return;
			}
			ExpectRaise(Wave, FString(), TEXT("must not be empty"));
		});

		// Passes the package path check, but AssetTools would refuse it with a modal dialog.
		It(TEXT("rejects a name that is not a valid object name"), [this]()
		{
			USoundWave* Wave = ImportWave();
			if (!Wave)
			{
				return;
			}
			ExpectRaise(Wave, TEXT("IR(1)"), TEXT("is not a valid asset name"));
		});

		It(TEXT("rejects a name too long for an FName"), [this]()
		{
			USoundWave* Wave = ImportWave();
			if (!Wave)
			{
				return;
			}
			ExpectRaise(Wave, FString::ChrN(NAME_SIZE, TEXT('a')), TEXT("the limit is"));
		});

		It(TEXT("rejects an invalid package path"), [this]()
		{
			USoundWave* Wave = ImportWave();
			if (!Wave)
			{
				return;
			}
			ExpectRaise(Wave, MakeAssetName(TEXT("IR")), TEXT("is not a valid asset path"), TEXT("NotAPath"));
		});

		It(TEXT("rejects an asset type the project does not allow"), [this]()
		{
			USoundWave* Wave = ImportWave();
			if (!Wave)
			{
				return;
			}
			GetAssetTools().GetAssetClassPathPermissionList(EAssetClassAction::CreateAsset)->AddDenyListItem(PermissionOwner, UAudioImpulseResponse::StaticClass()->GetClassPathName().ToString());
			ExpectRaise(Wave, MakeAssetName(TEXT("IR")), TEXT("does not allow creating AudioImpulseResponse assets"));
		});

		It(TEXT("rejects a folder that is not writable"), [this]()
		{
			USoundWave* Wave = ImportWave();
			if (!Wave)
			{
				return;
			}
			GetAssetTools().GetWritableFolderPermissionList()->AddDenyListItem(PermissionOwner, TestFolder);
			ExpectRaise(Wave, MakeAssetName(TEXT("IR")), TEXT("cannot create assets in"));
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
