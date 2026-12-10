// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Algo/Count.h"
#include "AudioEditorScriptingUtils.h"
#include "Blueprint/ScriptExceptionCapture.h"
#include "Editor.h"
#include "Framework/Docking/TabManager.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/NamePermissionList.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Sound/SoundNodeWavePlayer.h"
#include "Sound/SoundWave.h"
#include "SoundCueContainer.h"
#include "SoundCueTemplateEditorSubsystem.h"
#include "SoundCueTemplateSettings.h"
#include "UObject/Package.h"

BEGIN_DEFINE_SPEC(
	FSoundCueTemplateQualitySettingsSpec,
	TEXT("Audio.Editor.SoundCueTemplateEditorSubsystem.TemplateQualitySettings"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	USoundCueTemplateEditorSubsystem* Subsystem = nullptr;
	TArray<FSoundCueTemplateQualitySettings> OriginalLevels;

	static TArray<FSoundCueTemplateQualitySettings>& Levels()
	{
		return GetMutableDefault<USoundCueTemplateSettings>()->QualityLevels;
	}

	// RaiseScriptError only reports from inside a script frame, which a direct C++ call doesn't have.
	void ExpectRaise(const FString& Expected, TFunction<void()>&& Call)
	{
		AddExpectedMessagePlain(Expected, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		FScopedScriptExceptionCapture Capture;
		FScopedScriptExceptionCapture::CallWithinScriptContext(MoveTemp(Call));
		const FString Raised = Capture.GetCapturedMessage();
		TestTrue(FString::Printf(TEXT("'%s' contains '%s'"), *Raised, *Expected), Raised.Contains(Expected));
	}

END_DEFINE_SPEC(FSoundCueTemplateQualitySettingsSpec)

void FSoundCueTemplateQualitySettingsSpec::Define()
{
	BeforeEach([this]()
	{
		Subsystem = GEditor ? GEditor->GetEditorSubsystem<USoundCueTemplateEditorSubsystem>() : nullptr;
		TestNotNull(TEXT("Subsystem"), Subsystem);
		OriginalLevels = Levels();
		TestTrue(TEXT("Has a quality level"), OriginalLevels.Num() > 0);
	});

	// Restores through Set so loaded Containers are rebuilt with the original limits too.
	AfterEach([this]()
	{
		for (int32 Level = 0; Level < OriginalLevels.Num(); ++Level)
		{
			const FSoundCueTemplateQualitySettings& Original = OriginalLevels[Level];
			Subsystem->SetTemplateQualitySettings(Level, Original.MaxConcatenatedVariations, Original.MaxRandomizedVariations, Original.MaxMixVariations);
		}
	});

	It(TEXT("returns the limits for each quality level"), [this]()
	{
		const TArray<FSoundCueTemplateQualitySettings> Returned = Subsystem->GetTemplateQualitySettings();
		if (TestEqual(TEXT("Quality levels"), Returned.Num(), Levels().Num()))
		{
			TestEqual(TEXT("Randomized limit"), Returned[0].MaxRandomizedVariations, Levels()[0].MaxRandomizedVariations);
		}
	});

	It(TEXT("sets a quality level's limits and rebuilds loaded Containers"), [this]()
	{
		USoundCueContainer* Container = NewObject<USoundCueContainer>(GetTransientPackage());
		Container->ContainerType = ESoundContainerType::Randomize;
		for (int32 Index = 0; Index < 3; ++Index)
		{
			Container->Variations.Add(NewObject<USoundWave>(GetTransientPackage()));
		}

		for (int32 Level = 0; Level < Levels().Num(); ++Level)
		{
			Subsystem->SetTemplateQualitySettings(Level, 4, 2, 5);
		}

		TestEqual(TEXT("Concatenated limit"), Levels()[0].MaxConcatenatedVariations, 4);
		TestEqual(TEXT("Randomized limit"), Levels()[0].MaxRandomizedVariations, 2);
		TestEqual(TEXT("Mix limit"), Levels()[0].MaxMixVariations, 5);

		const int32 NumWavePlayers = Algo::CountIf(Container->AllNodes, [](const USoundNode* Node) { return Node && Node->IsA<USoundNodeWavePlayer>(); });
		TestEqual(TEXT("Wave players kept by the Randomized limit"), NumWavePlayers, 2);
	});

	It(TEXT("leaves Containers of a type whose limit didn't change alone"), [this]()
	{
		USoundCueContainer* MixContainer = NewObject<USoundCueContainer>(GetTransientPackage());
		MixContainer->ContainerType = ESoundContainerType::Mix;
		MixContainer->Variations.Add(NewObject<USoundWave>(GetTransientPackage()));
		MixContainer->RebuildGraph(*MixContainer);
		const USoundNode* RootBefore = MixContainer->FirstNode;

		const FSoundCueTemplateQualitySettings& Original = OriginalLevels[0];
		Subsystem->SetTemplateQualitySettings(0, Original.MaxConcatenatedVariations, Original.MaxRandomizedVariations + 1, Original.MaxMixVariations);

		TestTrue(TEXT("Mix Container not rebuilt"), MixContainer->FirstNode == RootBefore);
	});

	It(TEXT("rejects an out of range quality level or a limit outside 1 to 32"), [this]()
	{
		const int32 NumLevels = Levels().Num();
		ExpectRaise(TEXT("is out of range"), [this, NumLevels]() { Subsystem->SetTemplateQualitySettings(NumLevels, 2, 2, 2); });
		ExpectRaise(TEXT("must be at least 1"), [this]() { Subsystem->SetTemplateQualitySettings(0, 2, 0, 2); });
		ExpectRaise(TEXT("must be at most 32"), [this]() { Subsystem->SetTemplateQualitySettings(0, 2, 33, 2); });
		TestEqual(TEXT("Randomized limit"), Levels()[0].MaxRandomizedVariations, OriginalLevels[0].MaxRandomizedVariations);
	});

	// Saves through the same helper as SaveTemplateQualitySettings, pointed at a temp file so the project's DefaultGame.ini is untouched.
	It(TEXT("saves the limits to config"), [this]()
	{
		const FString ConfigFile = FPaths::CreateTempFilename(*FPaths::AutomationTransientDir(), TEXT("SoundCueTemplateSettingsSpec"), TEXT(".ini"));
		ON_SCOPE_EXIT
		{
			IFileManager::Get().Delete(*ConfigFile);
		};

		Subsystem->SetTemplateQualitySettings(0, 3, 6, 7);
		FScopedScriptExceptionCapture Capture;
		FScopedScriptExceptionCapture::CallWithinScriptContext([&ConfigFile]()
		{
			UE::Audio::EditorScripting::SaveDefaultConfig(TEXT("SaveTemplateQualitySettings"), *GetMutableDefault<USoundCueTemplateSettings>(), ConfigFile);
		});
		TestEqual(TEXT("Raised error"), Capture.GetCapturedMessage(), FString());

		FString Saved;
		TestTrue(TEXT("Config file written"), FFileHelper::LoadFileToString(Saved, *ConfigFile));
		TestTrue(TEXT("Saved limits"), Saved.Contains(TEXT("MaxConcatenatedVariations=3,MaxRandomizedVariations=6,MaxMixVariations=7")));
	});

	It(TEXT("refuses to save where the editor hides Project Settings"), [this]()
	{
		const FName Owner(TEXT("SoundCueTemplateQualitySettingsSpec"));
		TSharedRef<FNamePermissionList>& TabPermissions = FGlobalTabmanager::Get()->GetTabPermissionList();
		TabPermissions->AddDenyListItem(Owner, FName(TEXT("ProjectSettings")));
		ON_SCOPE_EXIT
		{
			TabPermissions->UnregisterOwner(Owner);
		};

		// A temp file, so a broken gate can't write the project's DefaultGame.ini.
		const FString ConfigFile = FPaths::CreateTempFilename(*FPaths::AutomationTransientDir(), TEXT("SoundCueTemplateSettingsSpec"), TEXT(".ini"));
		ExpectRaise(TEXT("Project Settings aren't available"), [&ConfigFile]()
		{
			UE::Audio::EditorScripting::SaveDefaultConfig(TEXT("SaveTemplateQualitySettings"), *GetMutableDefault<USoundCueTemplateSettings>(), ConfigFile);
		});
		TestFalse(TEXT("Config file written"), FPaths::FileExists(ConfigFile));
		IFileManager::Get().Delete(*ConfigFile);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
