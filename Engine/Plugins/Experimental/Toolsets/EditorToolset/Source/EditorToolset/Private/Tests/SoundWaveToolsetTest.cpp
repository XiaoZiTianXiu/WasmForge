// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HAL/FileManager.h"
#include "ImportTestHelpers.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"
#include "Sound/SoundWave.h"
#include "Sound/SoundWaveProcedural.h"
#include "SoundWaveToolset.h"
#include "Tests/SoundWaveToolsetTestFixtures.h"
#include "ToolsetRegistry/Tests/TestAssetSandbox.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "ToolsetRegistry/AssetHelpers.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace SoundWaveToolsetTest
{
	// Writes a short 16-bit mono PCM .wav (a plain sine tone) to a temp file and returns its
	// path. Generated rather than checked in, so the test carries no binary fixture.
	FString WriteTestWavFile()
	{
		constexpr int32 SampleRate = 8000;
		constexpr float DurationSeconds = 0.05f;
		constexpr int32 FrameCount = static_cast<int32>(SampleRate * DurationSeconds);

		TArray<uint8> Samples;
		Samples.Reserve(FrameCount * 2);
		for (int32 Index = 0; Index < FrameCount; ++Index)
		{
			const int16 Sample = static_cast<int16>(16000.0 * FMath::Sin(2.0 * PI * 440.0 * Index / SampleRate));
			Samples.Add(static_cast<uint8>(Sample & 0xFF));
			Samples.Add(static_cast<uint8>((Sample >> 8) & 0xFF));
		}

		TArray<uint8> Bytes;
		auto AppendBytes = [&Bytes](const char* Chars, int32 Num) { Bytes.Append(reinterpret_cast<const uint8*>(Chars), Num); };
		auto AppendUInt32 = [&Bytes](uint32 Value)
		{
			Bytes.Add(static_cast<uint8>(Value & 0xFF));
			Bytes.Add(static_cast<uint8>((Value >> 8) & 0xFF));
			Bytes.Add(static_cast<uint8>((Value >> 16) & 0xFF));
			Bytes.Add(static_cast<uint8>((Value >> 24) & 0xFF));
		};
		auto AppendUInt16 = [&Bytes](uint16 Value)
		{
			Bytes.Add(static_cast<uint8>(Value & 0xFF));
			Bytes.Add(static_cast<uint8>((Value >> 8) & 0xFF));
		};

		constexpr int32 NumChannels = 1;
		constexpr int32 BitsPerSample = 16;
		const int32 ByteRate = SampleRate * NumChannels * BitsPerSample / 8;
		const int32 BlockAlign = NumChannels * BitsPerSample / 8;
		const int32 DataSize = Samples.Num();

		AppendBytes("RIFF", 4);
		AppendUInt32(36 + DataSize);
		AppendBytes("WAVE", 4);
		AppendBytes("fmt ", 4);
		AppendUInt32(16);
		AppendUInt16(1);  // PCM
		AppendUInt16(NumChannels);
		AppendUInt32(SampleRate);
		AppendUInt32(ByteRate);
		AppendUInt16(BlockAlign);
		AppendUInt16(BitsPerSample);
		AppendBytes("data", 4);
		AppendUInt32(DataSize);
		Bytes.Append(Samples);

		const FString Path = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("SoundWaveToolsetSpec-"), TEXT(".wav"));
		FFileHelper::SaveArrayToFile(Bytes, *Path);
		return Path;
	}

	class FSoundWaveAssetSandbox : public FTestAssetSandbox
	{
	public:
		FSoundWaveAssetSandbox() : FTestAssetSandbox(TEXT("SoundWaveToolsetSpecTemp")) {}

		/** Starts importing a file from disk under a name unique to this sandbox. */
		UAsyncImportResult* ImportSoundWave(const FString& SourceFile)
		{
			return USoundWaveToolset::ImportFile(Folder(), UniqueName(TEXT("SoundWaveToolsetSpecFixture")), SourceFile);
		}

		/** Resolves a completed import's first produced object as a SoundWave. */
		USoundWave* Resolve(const TArray<TObjectPtr<UObject>>& Imported)
		{
			if (Imported.IsEmpty())
			{
				return nullptr;
			}
			return Cast<USoundWave>(Imported[0]);
		}
	};
}

BEGIN_DEFINE_SPEC(FSoundWaveToolsetSpec, "AIAssistant.Toolsets.EditorToolset.SoundWaveToolset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
	| EAutomationTestFlags::CriticalPriority)

	// Captures the error raised by a tool call, or empty if none was raised.
	FString CaptureError(TFunction<void()> Body)
	{
		UE::ToolsetRegistry::FToolCallExceptionHandler ExceptionHandler;
		ExceptionHandler.CaptureErrorsIn(MoveTemp(Body));
		return ExceptionHandler.GetException();
	}

	// Imports SourceFile via Sandbox, waits for the import to complete (ImportFile is async), then
	// runs Body with the resulting SoundWave (null on failure) and the completed result.
	void ImportSoundWaveThen(
		const FString& SourceFile, TFunction<void(USoundWave* SoundWave, UAsyncImportResult* Result)> Body)
	{
		TStrongObjectPtr<UAsyncImportResult> StrongResult(Sandbox->ImportSoundWave(SourceFile));
		AddCommand(new FFunctionLatentCommand(
			[this, StrongResult, Body]() mutable -> bool
			{
				if (!StrongResult->bIsComplete)
				{
					return false;
				}
				USoundWave* SoundWave = Sandbox->Resolve(StrongResult->Value);
				Body(SoundWave, StrongResult.Get());
				return true;
			}));
	}

	// One sandbox for the whole run, so sound wave deletion batches at AfterAll instead of costing
	// a UTransBuffer::Reset per test.
	TUniquePtr<SoundWaveToolsetTest::FSoundWaveAssetSandbox> Sandbox;

END_DEFINE_SPEC(FSoundWaveToolsetSpec)

void FSoundWaveToolsetSpec::Define()
{
	using namespace SoundWaveToolsetTest;
	using namespace UE::EditorToolset::Testing;

	BeforeAll([this]()
	{
		Sandbox = MakeUnique<FSoundWaveAssetSandbox>();
	});

	AfterAll([this]()
	{
		Sandbox.Reset();
	});

	Describe(TEXT("ImportFile"), [this]()
	{
		It(TEXT("produces a SoundWave from a valid .wav file"), [this]()
		{
			const FString WavPath = WriteTestWavFile();
			ImportSoundWaveThen(WavPath, [this](USoundWave* SoundWave, UAsyncImportResult*)
			{
				TestNotNull(TEXT("Is a SoundWave"), SoundWave);
			});
		});

		It(TEXT("rejects file extensions SoundFactory does not declare"), [this]()
		{
			const FString Path = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("SoundWaveToolsetSpecBad-"), TEXT(".txt"));
			FFileHelper::SaveStringToFile(TEXT("not audio"), *Path);
			ImportSoundWaveThen(Path, [this](USoundWave* SoundWave, UAsyncImportResult* Result)
			{
				TestNull(TEXT("No SoundWave produced"), SoundWave);
				TestTrue(TEXT("Unsupported extension raises"), Result->Error.Contains(TEXT("does not support")));
			});
		});

		It(TEXT("raises for a source file that does not exist"), [this]()
		{
			const FString MissingPath = FPaths::ProjectIntermediateDir() / TEXT("SoundWaveToolsetSpecDoesNotExist.wav");
			ImportSoundWaveThen(MissingPath, [this](USoundWave* SoundWave, UAsyncImportResult* Result)
			{
				TestNull(TEXT("No SoundWave produced"), SoundWave);
				TestTrue(TEXT("Missing source raises"), Result->Error.Contains(TEXT("not found")));
			});
		});

		It(TEXT("raises for a .wav whose contents the factory cannot read"), [this]()
		{
			AddExpectedErrorPlain(TEXT("Unable to read wave file"), EAutomationExpectedErrorFlags::Contains);
			AddExpectedErrorPlain(TEXT("Failed to import sound wave"), EAutomationExpectedErrorFlags::Contains);

			const FString CorruptPath = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("SoundWaveToolsetSpecCorrupt-"), TEXT(".wav"));
			TArray<uint8> Garbage;
			for (int32 Index = 0; Index < 8; ++Index)
			{
				Garbage.Append(reinterpret_cast<const uint8*>("NOTAWAVEFILE"), 12);
			}
			FFileHelper::SaveArrayToFile(Garbage, *CorruptPath);

			ImportSoundWaveThen(CorruptPath, [this](USoundWave* SoundWave, UAsyncImportResult* Result)
			{
				TestNull(TEXT("No SoundWave produced"), SoundWave);
				TestFalse(TEXT("Corrupt audio raises"), Result->Error.IsEmpty());
			});
		});

		// SoundWave imports go through the synchronous factory path, so each result below is
		// already complete when ImportFile returns.
		It(TEXT("fails on an existing name unless bReplaceExisting is set, and replaces in place"), [this]()
		{
			const FString WavPath = WriteTestWavFile();
			const FString AssetName = FTestAssetSandbox::UniqueName(TEXT("SoundWaveToolsetSpecReplace"));

			UAsyncImportResult* First = USoundWaveToolset::ImportFile(Sandbox->Folder(), AssetName, WavPath);
			USoundWave* Original = Sandbox->Resolve(First->Value);
			if (!TestNotNull(TEXT("First import succeeds"), Original))
			{
				return;
			}

			UAsyncImportResult* Blocked = USoundWaveToolset::ImportFile(Sandbox->Folder(), AssetName, WavPath);
			TestTrue(TEXT("Second import without the flag fails"), Blocked->Error.Contains(TEXT("already exists")));
			TestTrue(TEXT("Error names the flag"), Blocked->Error.Contains(TEXT("bReplaceExisting")));

			UAsyncImportResult* Replaced = USoundWaveToolset::ImportFile(
				Sandbox->Folder(), AssetName, WavPath, /*bReplaceExisting=*/true);
			TestTrue(TEXT("Import with the flag succeeds"), Replaced->Error.IsEmpty());
			TestTrue(TEXT("Same object, so references stay valid"), Sandbox->Resolve(Replaced->Value) == Original);
		});

		It(TEXT("refuses to replace an existing asset of another class"), [this]()
		{
			const FString AssetName = FTestAssetSandbox::UniqueName(TEXT("SoundWaveToolsetSpecClash"));
			UObject* Blocker = CreateBlockingBlueprint(Sandbox->Folder(), AssetName);
			if (!TestNotNull(TEXT("Blocking Blueprint created"), Blocker))
			{
				return;
			}

			UAsyncImportResult* Result = USoundWaveToolset::ImportFile(
				Sandbox->Folder(), AssetName, WriteTestWavFile(), /*bReplaceExisting=*/true);
			TestTrue(TEXT("Class clash raises"), Result->Error.Contains(TEXT("cannot replace")));
			TestTrue(TEXT("Blueprint is untouched"), IsValid(Blocker));
		});

		It(TEXT("refuses to import over a folder of the same name"), [this]()
		{
			const FString AssetName = FTestAssetSandbox::UniqueName(TEXT("SoundWaveToolsetSpecFolder"));
			if (!TestTrue(TEXT("Blocking folder created"), CreateBlockingFolder(Sandbox->Folder(), AssetName)))
			{
				return;
			}

			UAsyncImportResult* Result = USoundWaveToolset::ImportFile(
				Sandbox->Folder(), AssetName, WriteTestWavFile(), /*bReplaceExisting=*/true);
			TestTrue(TEXT("Folder clash raises"), Result->Error.Contains(TEXT("already exists as a folder")));
		});

		It(TEXT("reports a failed save and leaves the import in memory"), [this]()
		{
			AddExpectedSaveFailureErrors(*this);
			const FString WavPath = WriteTestWavFile();
			const FString AssetName = FTestAssetSandbox::UniqueName(TEXT("SoundWaveToolsetSpecSaveFails"));
			UAsyncImportResult* First = USoundWaveToolset::ImportFile(
				Sandbox->Folder(), AssetName, WavPath, /*bReplaceExisting=*/false, /*bSave=*/true);
			USoundWave* Wave = Sandbox->Resolve(First->Value);
			if (!TestNotNull(TEXT("First import succeeds"), Wave) || !TestTrue(TEXT("Package file made read-only"), SetPackageFileReadOnly(Wave, true)))
			{
				return;
			}

			UAsyncImportResult* Second = USoundWaveToolset::ImportFile(
				Sandbox->Folder(), AssetName, WavPath, /*bReplaceExisting=*/true, /*bSave=*/true);
			SetPackageFileReadOnly(Wave, false);
			TestTrue(TEXT("Save failure raises"), Second->Error.Contains(TEXT("failed to save")));
			TestTrue(TEXT("Import is left unsaved in memory"), Wave->GetPackage()->IsDirty());
		});

		It(TEXT("leaves the asset unsaved by default and saves it when bSave is set"), [this]()
		{
			const FString WavPath = WriteTestWavFile();

			UAsyncImportResult* Unsaved = USoundWaveToolset::ImportFile(
				Sandbox->Folder(), FTestAssetSandbox::UniqueName(TEXT("SoundWaveToolsetSpecUnsaved")), WavPath);
			USoundWave* UnsavedWave = Sandbox->Resolve(Unsaved->Value);
			if (TestNotNull(TEXT("Unsaved import succeeds"), UnsavedWave))
			{
				TestTrue(TEXT("Left dirty"), UnsavedWave->GetPackage()->IsDirty());
			}

			UAsyncImportResult* Saved = USoundWaveToolset::ImportFile(
				Sandbox->Folder(), FTestAssetSandbox::UniqueName(TEXT("SoundWaveToolsetSpecSaved")), WavPath,
				/*bReplaceExisting=*/false, /*bSave=*/true);
			USoundWave* SavedWave = Sandbox->Resolve(Saved->Value);
			if (TestNotNull(TEXT("Saved import succeeds"), SavedWave))
			{
				TestFalse(TEXT("Not dirty"), SavedWave->GetPackage()->IsDirty());
				TestTrue(TEXT("On disk"), FPackageName::DoesPackageExist(SavedWave->GetPackage()->GetName()));
			}
		});
	});

	Describe(TEXT("ExportWav"), [this]()
	{
		It(TEXT("round-trips an imported SoundWave back to a .wav on disk"), [this]()
		{
			const FString WavPath = WriteTestWavFile();
			ImportSoundWaveThen(WavPath, [this](USoundWave* SoundWave, UAsyncImportResult*)
			{
				if (!TestNotNull(TEXT("SoundWave imported"), SoundWave))
				{
					return;
				}
				const FString OutPath = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("SoundWaveToolsetSpecOut-"), TEXT(".wav"));
				USoundWaveToolset::ExportWav(SoundWave, OutPath);
				if (TestTrue(TEXT("File exists"), IFileManager::Get().FileExists(*OutPath)))
				{
					TArray<uint8> Written;
					if (TestTrue(TEXT("Reads back"), FFileHelper::LoadFileToArray(Written, *OutPath)) && TestTrue(TEXT("Long enough"), Written.Num() >= 12))
					{
						const uint8 Riff[4] = {'R', 'I', 'F', 'F'};
						const uint8 Wave[4] = {'W', 'A', 'V', 'E'};
						TestTrue(TEXT("RIFF header"), FMemory::Memcmp(Written.GetData(), Riff, 4) == 0);
						TestTrue(TEXT("WAVE header"), FMemory::Memcmp(Written.GetData() + 8, Wave, 4) == 0);
					}
				}
				IFileManager::Get().Delete(*OutPath);
			});
		});

		It(TEXT("creates missing output directories"), [this]()
		{
			const FString WavPath = WriteTestWavFile();
			ImportSoundWaveThen(WavPath, [this](USoundWave* SoundWave, UAsyncImportResult*)
			{
				if (!TestNotNull(TEXT("SoundWave imported"), SoundWave))
				{
					return;
				}
				const FString OutDir = FPaths::ProjectIntermediateDir() / TEXT("SoundWaveToolsetSpecMakeDir") / TEXT("a") / TEXT("b") / TEXT("c");
				const FString OutPath = OutDir / TEXT("exported.wav");
				USoundWaveToolset::ExportWav(SoundWave, OutPath);
				TestTrue(TEXT("Directory created"), IFileManager::Get().DirectoryExists(*OutDir));
				IFileManager::Get().DeleteDirectory(*(FPaths::ProjectIntermediateDir() / TEXT("SoundWaveToolsetSpecMakeDir")), false, true);
			});
		});

		It(TEXT("raises for an unsupported output extension"), [this]()
		{
			const FString WavPath = WriteTestWavFile();
			ImportSoundWaveThen(WavPath, [this](USoundWave* SoundWave, UAsyncImportResult*)
			{
				if (!TestNotNull(TEXT("SoundWave imported"), SoundWave))
				{
					return;
				}
				const FString OutPath = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("SoundWaveToolsetSpecOut-"), TEXT(".xyz"));
				const FString Error = CaptureError([&]()
				{
					USoundWaveToolset::ExportWav(SoundWave, OutPath);
				});
				TestTrue(TEXT("Extension raises"), Error.Contains(TEXT("\".wav\"")));
			});
		});

		It(TEXT("raises when SoundWave is null"), [this]()
		{
			const FString Error = CaptureError([&]()
			{
				USoundWaveToolset::ExportWav(nullptr, TEXT("Unused.wav"));
			});
			TestTrue(TEXT("Null raises"), Error.Contains(TEXT("must not be null")));
		});

		It(TEXT("raises for a SoundWave with no exportable audio data"), [this]()
		{
			// SoundWaveProcedural generates its audio at runtime, so no .wav exporter matches it -
			// a bare NewObject (not a registered asset) is enough to exercise this, since
			// ExportWav's failure comes from UExporter::FindExporter's SupportsObject check, not
			// anything asset-registry-related.
			TStrongObjectPtr<USoundWaveProcedural> Procedural(NewObject<USoundWaveProcedural>());
			const FString OutPath = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("SoundWaveToolsetSpecProcedural-"), TEXT(".wav"));
			const FString Error = CaptureError([&]()
			{
				USoundWaveToolset::ExportWav(Procedural.Get(), OutPath);
			});
			TestFalse(TEXT("Unexportable SoundWave raises"), Error.IsEmpty());
		});
	});

	Describe(TEXT("GetToolsToHide"), [this]()
	{
		It(TEXT("hides ExportWav from a restricted provider, but leaves ImportFile visible"), [this]()
		{
			const USoundWaveToolset* Definition = GetDefault<USoundWaveToolset>();
			const TStrongObjectPtr<USoundWaveToolsetTestPermissionProvider> Provider(
				NewObject<USoundWaveToolsetTestPermissionProvider>());

			TestFalse(TEXT("Unrestricted provider keeps ExportWav"),
				IToolsetProvider::Execute_GetToolsToHide(Definition, Provider.Get())
					.Contains(GET_FUNCTION_NAME_CHECKED(USoundWaveToolset, ExportWav)));

			Provider->bRestricted = true;
			const TArray<FName> Hidden = IToolsetProvider::Execute_GetToolsToHide(Definition, Provider.Get());
			TestTrue(TEXT("Restricted provider hides ExportWav"),
				Hidden.Contains(GET_FUNCTION_NAME_CHECKED(USoundWaveToolset, ExportWav)));
			TestFalse(TEXT("Restricted provider still allows ImportFile"),
				Hidden.Contains(GET_FUNCTION_NAME_CHECKED(USoundWaveToolset, ImportFile)));
		});
	});
}

#endif  // WITH_DEV_AUTOMATION_TESTS
