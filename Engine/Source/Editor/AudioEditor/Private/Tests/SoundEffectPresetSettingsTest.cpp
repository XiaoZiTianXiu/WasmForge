// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "Misc/Guid.h"
#include "ScopedTransaction.h"
#include "SubmixEffects/AudioMixerSubmixEffectDynamicsProcessor.h"
#include "Sound/SoundEffectPreset.h"
#include "SubmixEffects/AudioMixerSubmixEffectReverb.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/Package.h"
#include "UObject/Script.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"

namespace UE::Audio::SoundEffectPresetSettings::Tests
{
	struct FScopedUndoBuffer
	{
		FScopedUndoBuffer()
			: OriginalBuffer(GEditor->Trans.Get())
			, TestBuffer(MakeBuffer())
			, BufferGuard(GEditor->Trans, TestBuffer.Get())
		{
		}

		static UTransBuffer* MakeBuffer()
		{
			UTransBuffer* Buffer = NewObject<UTransBuffer>(GetTransientPackage());
			Buffer->Initialize(1024 * 1024);
			return Buffer;
		}

		// Keeps the original undo buffer referenced while the guard swaps it out.
		TStrongObjectPtr<UTransactor> OriginalBuffer;
		TStrongObjectPtr<UTransBuffer> TestBuffer;
		TGuardValue<TObjectPtr<UTransactor>> BufferGuard;
	};

	struct FReverbSetSettingsParams
	{
		FSubmixEffectReverbSettings Settings;
	};
}

BEGIN_DEFINE_SPEC(
	FSoundEffectPresetSettingsSpec,
	TEXT("Audio.Editor.SoundEffectPreset.SetSettings"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	TArray<TWeakObjectPtr<USoundEffectPreset>> Created;

	template <typename PresetType>
	PresetType* NewPreset()
	{
		UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Temp/SoundEffectPresetSpec_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Short)));
		PresetType* Preset = NewObject<PresetType>(Package, NAME_None, RF_Public | RF_Transactional);
		Package->SetDirtyFlag(false);
		Created.Add(Preset);
		return Preset;
	}

	static FSubmixEffectDynamicsProcessorSettings ChangedDynamicsSettings()
	{
		FSubmixEffectDynamicsProcessorSettings Settings;
		Settings.ThresholdDb = -20.0f;
		Settings.OutputGainDb = 3.0f;
		return Settings;
	}

	static FSubmixEffectReverbSettings ChangedReverbSettings()
	{
		FSubmixEffectReverbSettings Settings;
		Settings.DecayTime = 4.0f;
		Settings.Density = 0.5f;
		return Settings;
	}

END_DEFINE_SPEC(FSoundEffectPresetSettingsSpec)

void FSoundEffectPresetSettingsSpec::Define()
{
	AfterEach([this]()
	{
		for (const TWeakObjectPtr<USoundEffectPreset>& Preset : Created)
		{
			if (Preset.IsValid())
			{
				Preset->GetPackage()->SetDirtyFlag(false);
				Preset->MarkAsGarbage();
			}
		}
		Created.Reset();
	});

	Describe(TEXT("SubmixEffectDynamicsProcessorPreset"), [this]()
	{
		It(TEXT("saves the settings and dirties the package from an editor script"), [this]()
		{
			USubmixEffectDynamicsProcessorPreset* Preset = NewPreset<USubmixEffectDynamicsProcessorPreset>();
			{
				FEditorScriptExecutionGuard ScriptGuard;
				Preset->SetSettings(ChangedDynamicsSettings());
			}

			TestEqual(TEXT("Saved threshold"), Preset->Settings.ThresholdDb, -20.0f);
			TestEqual(TEXT("Saved output gain"), Preset->Settings.OutputGainDb, 3.0f);
			TestEqual(TEXT("Runtime threshold"), Preset->GetSettings().ThresholdDb, -20.0f);
			TestTrue(TEXT("Package dirty"), Preset->GetPackage()->IsDirty());
		});

		It(TEXT("changes only the runtime settings outside an editor script"), [this]()
		{
			USubmixEffectDynamicsProcessorPreset* Preset = NewPreset<USubmixEffectDynamicsProcessorPreset>();
			const float DefaultThresholdDb = Preset->Settings.ThresholdDb;

			Preset->SetSettings(ChangedDynamicsSettings());

			TestEqual(TEXT("Saved threshold"), Preset->Settings.ThresholdDb, DefaultThresholdDb);
			TestEqual(TEXT("Runtime threshold"), Preset->GetSettings().ThresholdDb, -20.0f);
			TestFalse(TEXT("Package dirty"), Preset->GetPackage()->IsDirty());
		});

		It(TEXT("changes only the runtime settings on a PIE copy"), [this]()
		{
			USubmixEffectDynamicsProcessorPreset* Preset = NewPreset<USubmixEffectDynamicsProcessorPreset>();
			Preset->GetPackage()->SetPIEInstanceID(0);
			const float DefaultThresholdDb = Preset->Settings.ThresholdDb;
			{
				FEditorScriptExecutionGuard ScriptGuard;
				Preset->SetSettings(ChangedDynamicsSettings());
			}

			TestEqual(TEXT("Saved threshold"), Preset->Settings.ThresholdDb, DefaultThresholdDb);
			TestEqual(TEXT("Runtime threshold"), Preset->GetSettings().ThresholdDb, -20.0f);
			TestFalse(TEXT("Package dirty"), Preset->GetPackage()->IsDirty());
		});

		It(TEXT("changes only the runtime settings from PIE game logic"), [this]()
		{
			USubmixEffectDynamicsProcessorPreset* Preset = NewPreset<USubmixEffectDynamicsProcessorPreset>();
			const float DefaultThresholdDb = Preset->Settings.ThresholdDb;
			{
				TGuardValue<bool> PlayInEditorWorld(GIsPlayInEditorWorld, true);
				FEditorScriptExecutionGuard ScriptGuard;
				Preset->SetSettings(ChangedDynamicsSettings());
			}

			TestEqual(TEXT("Saved threshold"), Preset->Settings.ThresholdDb, DefaultThresholdDb);
			TestEqual(TEXT("Runtime threshold"), Preset->GetSettings().ThresholdDb, -20.0f);
			TestFalse(TEXT("Package dirty"), Preset->GetPackage()->IsDirty());
		});

		// The first effect instance runs Init, which copies the saved settings over the runtime ones.
		It(TEXT("keeps the change when the first effect initializes"), [this]()
		{
			USubmixEffectDynamicsProcessorPreset* Preset = NewPreset<USubmixEffectDynamicsProcessorPreset>();
			{
				FEditorScriptExecutionGuard ScriptGuard;
				Preset->SetSettings(ChangedDynamicsSettings());
			}
			Preset->Init();

			TestEqual(TEXT("Runtime threshold"), Preset->GetSettings().ThresholdDb, -20.0f);
		});

		It(TEXT("undoes and redoes inside a transaction"), [this]()
		{
			if (!TestTrue(TEXT("No active transaction"), GEditor->Trans && !GEditor->Trans->IsActive() && !GIsTransacting))
			{
				return;
			}
			USubmixEffectDynamicsProcessorPreset* Preset = NewPreset<USubmixEffectDynamicsProcessorPreset>();
			const float DefaultThresholdDb = Preset->Settings.ThresholdDb;
			UE::Audio::SoundEffectPresetSettings::Tests::FScopedUndoBuffer UndoBuffer;
			{
				FScopedTransaction Transaction(INVTEXT("Set Settings"));
				FEditorScriptExecutionGuard ScriptGuard;
				Preset->SetSettings(ChangedDynamicsSettings());
			}

			TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
			TestEqual(TEXT("Saved threshold after undo"), Preset->Settings.ThresholdDb, DefaultThresholdDb);
			TestEqual(TEXT("Runtime threshold after undo"), Preset->GetSettings().ThresholdDb, DefaultThresholdDb);

			TestTrue(TEXT("Redo"), GEditor->RedoTransaction());
			TestEqual(TEXT("Saved threshold after redo"), Preset->Settings.ThresholdDb, -20.0f);
			TestEqual(TEXT("Runtime threshold after redo"), Preset->GetSettings().ThresholdDb, -20.0f);
		});
	});

	Describe(TEXT("SubmixEffectReverbPreset"), [this]()
	{
		It(TEXT("saves the settings from an editor script"), [this]()
		{
			USubmixEffectReverbPreset* Preset = NewPreset<USubmixEffectReverbPreset>();
			{
				FEditorScriptExecutionGuard ScriptGuard;
				Preset->SetSettings(ChangedReverbSettings());
			}

			TestEqual(TEXT("Saved decay time"), Preset->Settings.DecayTime, 4.0f);
			TestEqual(TEXT("Saved density"), Preset->Settings.Density, 0.5f);
			TestEqual(TEXT("Runtime decay time"), Preset->GetSettings().DecayTime, 4.0f);
		});

		// Python's set_settings reaches the preset through the reflected function, not the C++ call.
		It(TEXT("saves the settings when called through reflection"), [this]()
		{
			USubmixEffectReverbPreset* Preset = NewPreset<USubmixEffectReverbPreset>();
			UFunction* SetSettings = Preset->FindFunction(GET_FUNCTION_NAME_CHECKED(USubmixEffectReverbPreset, SetSettings));
			if (!TestNotNull(TEXT("SetSettings function"), SetSettings) || !TestEqual(TEXT("SetSettings parameters"), static_cast<int32>(SetSettings->NumParms), 1))
			{
				return;
			}
			UE::Audio::SoundEffectPresetSettings::Tests::FReverbSetSettingsParams Params{ ChangedReverbSettings() };
			{
				FEditorScriptExecutionGuard ScriptGuard;
				Preset->ProcessEvent(SetSettings, &Params);
			}

			TestEqual(TEXT("Saved decay time"), Preset->Settings.DecayTime, 4.0f);
		});
	});

	Describe(TEXT("Setters that write Settings before UpdateSettings"), [this]()
	{
		// The Delay preset lives in a plugin this module doesn't link, so the spec reaches it the way a script does.
		const auto ExpectUndoRestoresSetting = [this](const TCHAR* ClassPath, const TCHAR* FunctionName, const TCHAR* ParamName, const TCHAR* SettingName, float NewValue)
		{
			if (!TestTrue(TEXT("No active transaction"), GEditor->Trans && !GEditor->Trans->IsActive() && !GIsTransacting))
			{
				return;
			}
			UClass* PresetClass = FindObject<UClass>(nullptr, ClassPath);
			if (!TestNotNull(TEXT("Preset class"), PresetClass))
			{
				return;
			}
			UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Temp/SoundEffectPresetSpec_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Short)));
			USoundEffectPreset* Preset = NewObject<USoundEffectPreset>(Package, PresetClass, NAME_None, RF_Public | RF_Transactional);
			Package->SetDirtyFlag(false);
			Created.Add(Preset);

			UFunction* Setter = Preset->FindFunction(FName(FunctionName));
			const FStructProperty* SettingsProperty = FindFProperty<FStructProperty>(PresetClass, TEXT("Settings"));
			const FFloatProperty* SavedProperty = SettingsProperty ? FindFProperty<FFloatProperty>(SettingsProperty->Struct, SettingName) : nullptr;
			if (!Setter || !SettingsProperty || !SavedProperty)
			{
				TestNotNull(TEXT("Setter"), Setter);
				TestNotNull(TEXT("Saved setting"), SavedProperty);
				return;
			}
			const float* SavedValue = SavedProperty->ContainerPtrToValuePtr<float>(SettingsProperty->ContainerPtrToValuePtr<void>(Preset));
			const float DefaultValue = *SavedValue;

			FStructOnScope Params(Setter);
			const FStructProperty* SettingsParam = FindFProperty<FStructProperty>(Setter, FName(ParamName));
			if (!TestNotNull(TEXT("Settings parameter"), SettingsParam))
			{
				return;
			}
			void* ParamSettings = SettingsParam->ContainerPtrToValuePtr<void>(Params.GetStructMemory());
			SettingsProperty->Struct->CopyScriptStruct(ParamSettings, SettingsProperty->ContainerPtrToValuePtr<void>(Preset));
			SavedProperty->SetPropertyValue_InContainer(ParamSettings, NewValue);

			UE::Audio::SoundEffectPresetSettings::Tests::FScopedUndoBuffer UndoBuffer;
			{
				FScopedTransaction Transaction(INVTEXT("Set Settings"));
				FEditorScriptExecutionGuard ScriptGuard;
				Preset->ProcessEvent(Setter, Params.GetStructMemory());
			}
			TestEqual(TEXT("Saved value"), *SavedValue, NewValue);

			TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
			TestEqual(TEXT("Saved value after undo"), *SavedValue, DefaultValue);

			TestTrue(TEXT("Redo"), GEditor->RedoTransaction());
			TestEqual(TEXT("Saved value after redo"), *SavedValue, NewValue);
		};

		It(TEXT("undoes SubmixEffectDelayPreset SetDefaultSettings"), [ExpectUndoRestoresSetting]()
		{
			ExpectUndoRestoresSetting(TEXT("/Script/Synthesis.SubmixEffectDelayPreset"), TEXT("SetDefaultSettings"), TEXT("InSettings"), TEXT("DelayLength"), 1500.0f);
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
