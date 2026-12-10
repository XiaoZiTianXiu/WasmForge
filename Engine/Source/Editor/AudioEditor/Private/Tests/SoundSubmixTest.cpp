// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetToolsModule.h"
#include "Editor.h"
#include "Factories/SoundSubmixFactory.h"
#include "Misc/Guid.h"
#include "ObjectTools.h"
#include "ScopedTransaction.h"
#include "Sound/SoundSubmix.h"
#include "UObject/UnrealType.h"

BEGIN_DEFINE_SPEC(
	FSoundSubmixSpec,
	TEXT("Audio.Editor.SoundSubmix"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	TArray<TWeakObjectPtr<USoundSubmix>> Created;

	USoundSubmix* NewSoundSubmix()
	{
		const FString Name = FString::Printf(TEXT("SM_Spec_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Short));
		IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
		USoundSubmix* Submix = Cast<USoundSubmix>(AssetTools.CreateAsset(Name, TEXT("/Game/SoundSubmixSpec"), USoundSubmix::StaticClass(), NewObject<USoundSubmixFactory>()));
		Created.Add(Submix);
		return Submix;
	}

	// Python's set_editor_property and the details panel call PreEditChange and PostEditChangeProperty around the
	// write, with no Modify() of their own. The overrides are protected on the submix classes, so dispatch through UObject.
	void EditAsScriptWould(USoundSubmix* Submix, FName PropertyName, TFunctionRef<void(FProperty&)> Write)
	{
		FProperty* Property = FindFProperty<FProperty>(USoundSubmix::StaticClass(), PropertyName);
		if (!TestNotNull(*PropertyName.ToString(), Property))
		{
			return;
		}
		static_cast<UObject*>(Submix)->PreEditChange(Property);
		Write(*Property);
		FPropertyChangedEvent ChangedEvent(Property);
		static_cast<UObject*>(Submix)->PostEditChangeProperty(ChangedEvent);
	}

END_DEFINE_SPEC(FSoundSubmixSpec)

void FSoundSubmixSpec::Define()
{
	AfterEach([this]()
	{
		TArray<UObject*> ToDelete;
		for (const TWeakObjectPtr<USoundSubmix>& Submix : Created)
		{
			if (Submix.IsValid())
			{
				ToDelete.Add(Submix.Get());
			}
		}
		ObjectTools::ForceDeleteObjects(ToDelete, false /* bShowConfirmation */);
		Created.Reset();
	});

	// Parent changes from script go through SetSubmixParent, whose undo is covered in Audio.Editor.AudioAssetEditorSubsystem;
	// ParentSubmix and ChildSubmixes are read-only to Python.
	Describe(TEXT("Undo"), [this]()
	{
		It(TEXT("reverts a scripted edit to a property on the submix base class"), [this]()
		{
			USoundSubmix* Submix = NewSoundSubmix();
			const float OriginalTime = Submix->AutoDisableTime;
			{
				const FScopedTransaction Transaction(NSLOCTEXT("SoundSubmixSpec", "EditTime", "Edit Auto Disable Time"));
				EditAsScriptWould(Submix, GET_MEMBER_NAME_CHECKED(USoundSubmix, AutoDisableTime), [Submix, OriginalTime](FProperty&)
				{
					Submix->AutoDisableTime = OriginalTime + 1.0f;
				});
			}

			TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
			TestEqual(TEXT("Auto disable time after undo"), Submix->AutoDisableTime, OriginalTime);
		});

		It(TEXT("reverts a scripted edit to a Sound Submix property"), [this]()
		{
			USoundSubmix* Submix = NewSoundSubmix();
			const bool bOriginalMute = Submix->bMuteWhenBackgrounded;
			{
				const FScopedTransaction Transaction(NSLOCTEXT("SoundSubmixSpec", "EditMute", "Edit Mute When Backgrounded"));
				EditAsScriptWould(Submix, GET_MEMBER_NAME_CHECKED(USoundSubmix, bMuteWhenBackgrounded), [Submix, bOriginalMute](FProperty& Property)
				{
					CastFieldChecked<FBoolProperty>(&Property)->SetPropertyValue_InContainer(Submix, !bOriginalMute);
				});
			}

			TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
			TestEqual(TEXT("Mute when backgrounded after undo"), static_cast<bool>(Submix->bMuteWhenBackgrounded), bOriginalMute);
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
