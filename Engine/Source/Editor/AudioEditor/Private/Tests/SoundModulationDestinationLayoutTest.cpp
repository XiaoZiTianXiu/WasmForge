// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetToolsModule.h"
#include "Editor.h"
#include "Factories/SoundSubmixFactory.h"
#include "IAudioModulation.h"
#include "ISinglePropertyView.h"
#include "Misc/Guid.h"
#include "Modules/ModuleManager.h"
#include "ObjectTools.h"
#include "PropertyEditorModule.h"
#include "PropertyHandle.h"
#include "Sound/SoundModulationDestination.h"
#include "Sound/SoundSubmix.h"
#include "SoundModulationDestinationLayout.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectIterator.h"
#include "UObject/UnrealType.h"

BEGIN_DEFINE_SPEC(
	FSoundModulationDestinationLayoutSpec,
	TEXT("Audio.Editor.SoundModulationDestinationLayout"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	TStrongObjectPtr<USoundSubmix> Submix;
	TStrongObjectPtr<USoundModulatorBase> Modulator;
	TSharedPtr<ISinglePropertyView> PropertyView;
	TSharedPtr<IPropertyHandle> EnablementHandle;
	TSharedPtr<IPropertyHandle> ModulatorsHandle;

	// The modulator classes live in plugins, so use whichever one is loaded.
	static UClass* FindModulatorClass()
	{
		for (TObjectIterator<UClass> It; It; ++It)
		{
			if (It->IsChildOf(USoundModulatorBase::StaticClass()) && !It->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists))
			{
				return *It;
			}
		}
		return nullptr;
	}

	// Mirrors a script's set_editor_property: change notifications around a write to the destination, with modulation left unticked.
	void AssignModulatorFromScript()
	{
		FProperty* Property = FindFProperty<FProperty>(USoundSubmix::StaticClass(), GET_MEMBER_NAME_CHECKED(USoundSubmix, OutputVolumeModulation));
		static_cast<UObject*>(Submix.Get())->PreEditChange(Property);
		Submix->OutputVolumeModulation.Modulators.Add(Modulator.Get());
		FPropertyChangedEvent ChangedEvent(Property, EPropertyChangeType::ValueSet);
		static_cast<UObject*>(Submix.Get())->PostEditChangeProperty(ChangedEvent);
	}

	bool IsModulated() const
	{
		return ModDestinationLayoutUtils::IsDestinationModulated(EnablementHandle.ToSharedRef(), ModulatorsHandle.ToSharedRef());
	}

END_DEFINE_SPEC(FSoundModulationDestinationLayoutSpec)

void FSoundModulationDestinationLayoutSpec::Define()
{
	BeforeEach([this]()
	{
		UClass* ModulatorClass = FindModulatorClass();
		if (!ModulatorClass)
		{
			AddWarning(TEXT("Skipped: no modulator class is loaded. Enable the Audio Modulation plugin to run these tests."));
			return;
		}

		// An asset rather than a transient object, so undo records it.
		const FString Name = FString::Printf(TEXT("SM_ModDestSpec_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Short));
		IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
		Submix.Reset(Cast<USoundSubmix>(AssetTools.CreateAsset(Name, TEXT("/Game/SoundModulationDestinationLayoutSpec"), USoundSubmix::StaticClass(), NewObject<USoundSubmixFactory>())));
		if (!TestNotNull(TEXT("Submix"), Submix.Get()))
		{
			return;
		}
		Modulator.Reset(NewObject<USoundModulatorBase>(Submix.Get(), ModulatorClass));

		FPropertyEditorModule& PropertyEditorModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
		PropertyView = PropertyEditorModule.CreateSingleProperty(Submix.Get(), GET_MEMBER_NAME_CHECKED(USoundSubmix, OutputVolumeModulation), FSinglePropertyParams());
		TSharedPtr<IPropertyHandle> DestinationHandle = PropertyView.IsValid() ? PropertyView->GetPropertyHandle() : nullptr;
		if (TestTrue(TEXT("Output volume modulation handle"), DestinationHandle.IsValid()))
		{
			EnablementHandle = DestinationHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FSoundModulationDestinationSettings, bEnableModulation), false);
			ModulatorsHandle = DestinationHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FSoundModulationDestinationSettings, Modulators), false);
		}
		TestTrue(TEXT("Enable and modulator handles"), EnablementHandle.IsValid() && ModulatorsHandle.IsValid());
	});

	AfterEach([this]()
	{
		EnablementHandle.Reset();
		ModulatorsHandle.Reset();
		PropertyView.Reset();
		Modulator.Reset();
		if (Submix.IsValid())
		{
			ObjectTools::ForceDeleteObjects({ Submix.Get() }, false /* bShowConfirmation */);
		}
		Submix.Reset();
	});

	It(TEXT("keeps a modulator assigned from script with modulation unticked"), [this]()
	{
		if (!EnablementHandle.IsValid() || !ModulatorsHandle.IsValid())
		{
			return;
		}

		AssignModulatorFromScript();
		TestTrue(TEXT("Modulator kept"), Submix->OutputVolumeModulation.Modulators.Contains(Modulator.Get()));
		TestFalse(TEXT("Modulate flag"), Submix->OutputVolumeModulation.bEnableModulation);
	});

	It(TEXT("shows a destination with modulators as modulated"), [this]()
	{
		if (!EnablementHandle.IsValid() || !ModulatorsHandle.IsValid())
		{
			return;
		}

		TestFalse(TEXT("Modulated before the assignment"), IsModulated());
		AssignModulatorFromScript();
		TestTrue(TEXT("Modulated after the assignment"), IsModulated());
	});

	It(TEXT("unticking clears modulators assigned from script and stays unticked"), [this]()
	{
		if (!EnablementHandle.IsValid() || !ModulatorsHandle.IsValid())
		{
			return;
		}

		AssignModulatorFromScript();
		ModDestinationLayoutUtils::DisableDestinationModulation(EnablementHandle.ToSharedRef(), ModulatorsHandle.ToSharedRef());
		TestEqual(TEXT("Modulators"), Submix->OutputVolumeModulation.Modulators.Num(), 0);
		TestFalse(TEXT("Modulate flag"), Submix->OutputVolumeModulation.bEnableModulation);
		TestFalse(TEXT("Modulated"), IsModulated());
	});

	It(TEXT("unticking after ticking clears the modulators"), [this]()
	{
		if (!EnablementHandle.IsValid() || !ModulatorsHandle.IsValid())
		{
			return;
		}

		EnablementHandle->SetValue(true);
		AssignModulatorFromScript();
		TestTrue(TEXT("Modulated"), IsModulated());

		ModDestinationLayoutUtils::DisableDestinationModulation(EnablementHandle.ToSharedRef(), ModulatorsHandle.ToSharedRef());
		TestEqual(TEXT("Modulators"), Submix->OutputVolumeModulation.Modulators.Num(), 0);
		TestFalse(TEXT("Modulated"), IsModulated());
	});

	It(TEXT("undoing an untick restores the modulators"), [this]()
	{
		if (!EnablementHandle.IsValid() || !ModulatorsHandle.IsValid())
		{
			return;
		}

		AssignModulatorFromScript();
		ModDestinationLayoutUtils::DisableDestinationModulation(EnablementHandle.ToSharedRef(), ModulatorsHandle.ToSharedRef());
		TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
		TestTrue(TEXT("Modulator restored"), Submix->OutputVolumeModulation.Modulators.Contains(Modulator.Get()));
		TestTrue(TEXT("Modulated after undo"), IsModulated());
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
