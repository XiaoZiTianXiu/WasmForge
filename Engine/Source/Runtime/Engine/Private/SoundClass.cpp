// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "Sound/SoundClass.h"
#include "Engine/AssetUserData.h"
#include "Engine/Engine.h"
#include "Sound/AudioOutputTarget.h"
#include "UObject/ObjectKey.h"
#include "UObject/UObjectIterator.h"
#include "AudioDevice.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SoundClass)

#if WITH_EDITOR
#include "Framework/Notifications/NotificationManager.h"
#include "Widgets/Notifications/SNotificationList.h"
#endif // WITH_EDITOR

FSoundClassProperties::FSoundClassProperties()
	: Volume(1.0f)
	, Pitch(1.0f)
	, LowPassFilterFrequency(MAX_FILTER_FREQUENCY)
	, AttenuationDistanceScale(1.0f)
	, LFEBleed(0.0f)
	, VoiceCenterChannelVolume(0.0f)
	, RadioFilterVolume(0.0f)
	, RadioFilterVolumeThreshold(0.0f)
	, bApplyEffects(false)
	, bAlwaysPlay(false)
	, bIsUISound(false)
	, bIsMusic(false)
	, bCenterChannelOnly(false)
	, bApplyAmbientVolumes(false)
	, bReverb(true)
	, Default2DReverbSendAmount(0.0f)
	, OutputTarget(EAudioOutputTarget::Speaker)
	, LoadingBehavior(ESoundWaveLoadingBehavior::Inherited)
	, DefaultSubmix(nullptr)
{
}

/*-----------------------------------------------------------------------------
	USoundClass implementation.
-----------------------------------------------------------------------------*/

#if WITH_EDITOR
TSharedPtr<ISoundClassAudioEditor> USoundClass::SoundClassAudioEditor = nullptr;
#endif

USoundClass::USoundClass(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
#if WITH_EDITORONLY_DATA
	, SoundClassGraph(nullptr)
#endif
{
}

void USoundClass::PostLoad()
{
	Super::PostLoad();

#if WITH_EDITORONLY_DATA
	for (int32 ChildIndex = ChildClasses.Num()-1; ChildIndex >= 0; ChildIndex--)
	{
		if (ChildClasses[ChildIndex] != NULL && ChildClasses[ChildIndex]->GetLinkerUEVersion() < VER_UE4_SOUND_CLASS_GRAPH_EDITOR)
		{
			// first come, first served
			if (ChildClasses[ChildIndex]->ParentClass == nullptr)
			{
				ChildClasses[ChildIndex]->ParentClass = this;
			}
			// if already set, we can't be a parent of this child
			else if (ChildClasses[ChildIndex]->ParentClass != this)
			{
				UE_LOGF(LogAudio, Warning, "SoundClass '%ls' - '%ls' removed from children as '%ls' is its parent.", *GetName(), *ChildClasses[ChildIndex]->GetName(), *ChildClasses[ChildIndex]->ParentClass->GetName());
				ChildClasses.RemoveAt(ChildIndex);
			}
		}
	}
#endif

	// Use the main/default audio device for storing and retrieving sound class properties
	FAudioDeviceManager* AudioDeviceManager = (GEngine ? GEngine->GetAudioDeviceManager() : nullptr);

	// Force the properties to be initialized for this SoundClass on all active audio devices
	if (AudioDeviceManager)
	{
		AudioDeviceManager->RegisterSoundClass(this);
	}
}

#if WITH_EDITOR

TArray<USoundClass*> BackupChildClasses;
ESoundWaveLoadingBehavior BackupLoadingBehavior;
// Per class, since a multi-object details edit runs every PreEditChange before any PostEditChangeProperty.
TMap<TObjectKey<USoundClass>, TWeakObjectPtr<USoundClass>> BackupParentClasses;

void USoundClass::PreEditChange(FProperty* PropertyAboutToChange)
{
	Super::PreEditChange(PropertyAboutToChange);

	static const FName NAME_ChildClasses = GET_MEMBER_NAME_CHECKED(USoundClass, ChildClasses);
	static const FName NAME_ParentClass = GET_MEMBER_NAME_CHECKED(USoundClass, ParentClass);
	static const FName NAME_Properties = GET_MEMBER_NAME_CHECKED(FSoundClassProperties, LoadingBehavior);

	if (PropertyAboutToChange && PropertyAboutToChange->GetFName() == NAME_ChildClasses)
	{
		// Take a copy of the current state of child classes
		BackupChildClasses = ChildClasses;
	}
	else if (PropertyAboutToChange && PropertyAboutToChange->GetFName() == NAME_ParentClass)
	{
		BackupParentClasses.Add(this, ParentClass.Get());
	}
	else if (PropertyAboutToChange && PropertyAboutToChange->GetFName() == NAME_Properties)
	{
		// Copy the current loading behavior in case it does not pass validation.
		BackupLoadingBehavior = Properties.LoadingBehavior;
	}
}

void USoundClass::PostEditChangeProperty(struct FPropertyChangedEvent& PropertyChangedEvent)
{
	if (PropertyChangedEvent.Property != NULL)
	{
		static const FName NAME_ChildClasses = GET_MEMBER_NAME_CHECKED(USoundClass, ChildClasses);
		static const FName NAME_ParentClass = GET_MEMBER_NAME_CHECKED(USoundClass, ParentClass);
		static const FName NAME_Properties = GET_MEMBER_NAME_CHECKED(FSoundClassProperties, LoadingBehavior);
		static const FName NAME_AttenuationDistanceScale = GET_MEMBER_NAME_CHECKED(FSoundClassProperties, AttenuationDistanceScale);

		if (PropertyChangedEvent.GetPropertyName() == NAME_ChildClasses)
		{
			// Find children that were changed/added. One edit can add several, e.g. a script setting the whole array.
			TArray<USoundClass*> AddedChildClasses;
			for (USoundClass* ChildClass : ChildClasses)
			{
				if (ChildClass && !BackupChildClasses.Contains(ChildClass))
				{
					AddedChildClasses.AddUnique(ChildClass);
				}
			}

			const bool bCreatesLoop = AddedChildClasses.ContainsByPredicate([this](USoundClass* ChildClass)
			{
				return ChildClass->RecurseCheckChild(this);
			});

			if (bCreatesLoop)
			{
				// Contains cycle so revert to old layout - launch notification to inform user
				UE_LOGF(LogAudio, Error, "Can't change the children of '%ls', as it would create a loop.", *GetPathName());
				FNotificationInfo Info( NSLOCTEXT("Engine", "UnableToChangeSoundClassChildDueToInfiniteLoopNotification", "Could not change SoundClass child as it would create a loop"));
				Info.ExpireDuration = 5.0f;
				Info.Image = FCoreStyle::Get().GetBrush(TEXT("MessageLog.Error"));
				FSlateNotificationManager::Get().AddNotification(Info);

				ChildClasses = BackupChildClasses;
			}
			else
			{
				// Update parentage
				for (USoundClass* ChildClass : AddedChildClasses)
				{
					ChildClass->SetParentClass(this);
				}
			}

			// Update old child's parent if it has been removed
			for (int32 ChildIndex = 0; ChildIndex < BackupChildClasses.Num(); ChildIndex++)
			{
				if (BackupChildClasses[ChildIndex] != NULL && !ChildClasses.Contains(BackupChildClasses[ChildIndex]))
				{
					BackupChildClasses[ChildIndex]->Modify();
					BackupChildClasses[ChildIndex]->ParentClass = NULL;
				}
			}

			RefreshAllGraphs(false);
		}
		else if (PropertyChangedEvent.GetPropertyName() == NAME_ParentClass)
		{
			TWeakObjectPtr<USoundClass> PreviousParentClass;
			BackupParentClasses.RemoveAndCopyValue(this, PreviousParentClass);

			// A loop makes Sound Mix adjusters and RecurseCheckChild recurse forever, so refuse it as a ChildClasses edit is refused.
			if (ParentClass && (ParentClass == this || RecurseCheckChild(ParentClass)))
			{
				UE_LOGF(LogAudio, Error, "Can't make '%ls' the parent of '%ls', as it would create a loop.",
					*ParentClass->GetPathName(), *GetPathName());

				FNotificationInfo Info(NSLOCTEXT("Engine", "UnableToChangeSoundClassParentDueToInfiniteLoopNotification",
					"Could not change SoundClass parent as it would create a loop"));
				Info.ExpireDuration = 5.0f;
				Info.Image = FCoreStyle::Get().GetBrush(TEXT("MessageLog.Error"));
				FSlateNotificationManager::Get().AddNotification(Info);

				ParentClass = PreviousParentClass.Get();
			}
			else
			{
				// Otherwise the class would still be listed under its old parent too.
				USoundClass* OldParentClass = PreviousParentClass.Get();
				if (OldParentClass && OldParentClass != ParentClass)
				{
					OldParentClass->Modify();
					OldParentClass->ChildClasses.Remove(this);
				}
			}

			// Add this sound class to the parent class if it's not already added
			if (ParentClass)
			{
				bool bIsChildClass = false;
				for (int32 i = 0; i < ParentClass->ChildClasses.Num(); ++i)
				{
					USoundClass* ChildClass = ParentClass->ChildClasses[i];
					if (ChildClass && ChildClass == this)
					{
						bIsChildClass = true;
						break;
					}
				}

				if (!bIsChildClass)
				{
					ParentClass->Modify();
					ParentClass->ChildClasses.Add(this);
				}
			}

			Modify();
			RefreshAllGraphs(false);
		}
		else if (PropertyChangedEvent.GetPropertyName() == NAME_Properties)
		{
			// Until we can check FSoundClassProperties during USoundWave::Serialize, we can't support ForceInline here.
			if (Properties.LoadingBehavior == ESoundWaveLoadingBehavior::ForceInline)
			{
				FNotificationInfo Info(NSLOCTEXT("Engine", "ForceInlineUnavailableOnSoundClass", "Using Force Inline on soundclasses is currently not supported. Set each Sound Wave to Force Inline individually instead."));
				Info.ExpireDuration = 5.0f;
				Info.Image = FCoreStyle::Get().GetBrush(TEXT("MessageLog.Error"));
				FSlateNotificationManager::Get().AddNotification(Info);

				Properties.LoadingBehavior = BackupLoadingBehavior;
			}
		}
		else if (PropertyChangedEvent.GetPropertyName() == NAME_AttenuationDistanceScale)
		{
			if (FAudioDeviceManager* AudioDeviceManager = FAudioDeviceManager::Get())
			{
				AudioDeviceManager->IterateOverAllDevices([this](Audio::FDeviceId DeviceId, FAudioDevice* InDevice)
				{
					InDevice->SetSoundClassDistanceScale(this, Properties.AttenuationDistanceScale, 0.2f);
				});
			}
		}
	}

	if (PropertyChangedEvent.ChangeType != EPropertyChangeType::Interactive && PropertyChangedEvent.MemberProperty)
	{
		if (PropertyChangedEvent.GetPropertyName() == GET_MEMBER_NAME_CHECKED(USoundClass,PassiveSoundMixModifiers))
		{
			TArray<USoundClass*> ProblemClasses;
			for (int32 Index = 0; Index < PassiveSoundMixModifiers.Num(); Index++)
			{
				const FPassiveSoundMixModifier& CurrentSoundMix = PassiveSoundMixModifiers[Index];

				// there may be many dependency loops but we're only concerned with the Sound Class being edited
				if (CurrentSoundMix.SoundMix && CurrentSoundMix.SoundMix->CausesPassiveDependencyLoop(ProblemClasses)
					&& ProblemClasses.Contains(this))
				{
					FFormatNamedArguments Arguments;
					Arguments.Add(TEXT("SoundClass"), FText::FromString(GetName()));
					Arguments.Add(TEXT("SoundMix"), FText::FromString(CurrentSoundMix.SoundMix->GetName()));
					FNotificationInfo Info(FText::Format(NSLOCTEXT("Engine", "PassiveSoundMixLoop", "Passive dependency created by Sound Class'{SoundClass}' and Sound Mix'{SoundMix}' - results may be undesirable"), Arguments));
					Info.ExpireDuration = 10.0f;
					Info.Image = FCoreStyle::Get().GetBrush(TEXT("MessageLog.Warning"));
					FSlateNotificationManager::Get().AddNotification(Info);
				}
			}
		}
	}

	// Use the main/default audio device for storing and retrieving sound class properties
	FAudioDeviceManager* AudioDeviceManager = (GEngine ? GEngine->GetAudioDeviceManager() : nullptr);

	// Force the properties to be initialized for this SoundClass on all active audio devices
	if (AudioDeviceManager)
	{
		AudioDeviceManager->RegisterSoundClass(this);
	}

	Super::PostEditChangeProperty(PropertyChangedEvent);
}
#endif

void USoundClass::Interpolate( float InterpValue, FSoundClassProperties& Current, const FSoundClassProperties& Start, const FSoundClassProperties& End )
{
	if( InterpValue >= 1.0f )
	{
		Current = End;
	}
	else if( InterpValue <= 0.0f )
	{
		Current = Start;
	}
	else
	{
		const float InvInterpValue = 1.0f - InterpValue;

		Current.Volume = ( Start.Volume * InvInterpValue ) + ( End.Volume * InterpValue );
		Current.Pitch = ( Start.Pitch * InvInterpValue ) + ( End.Pitch * InterpValue );
		Current.VoiceCenterChannelVolume = ( Start.VoiceCenterChannelVolume * InvInterpValue ) + ( End.VoiceCenterChannelVolume * InterpValue );
		Current.RadioFilterVolume = ( Start.RadioFilterVolume * InvInterpValue ) + ( End.RadioFilterVolume * InterpValue );
		Current.RadioFilterVolumeThreshold = ( Start.RadioFilterVolumeThreshold * InvInterpValue ) + ( End.RadioFilterVolumeThreshold * InterpValue );
	}
}

void USoundClass::Serialize( FArchive& Ar )
{
	Super::Serialize( Ar );

	if (Ar.UEVer() < VER_UE4_SOUND_CLASS_GRAPH_EDITOR)
	{
		// load this to match size and then throw away
		TMap<USoundClass*, FSoundClassEditorData>	EditorData_DEPRECATED;
		Ar << EditorData_DEPRECATED;
	}

#if WITH_EDITORONLY_DATA
	if (Ar.IsLoading())
	{
		Properties.ModulationSettings.VersionModulators();
	}
#endif // WITH_EDITORONLY_DATA
}

void USoundClass::BeginDestroy()
{
	Super::BeginDestroy();

	if (!GExitPurge && GEngine && GEngine->GetAudioDeviceManager())
	{
		GEngine->GetAudioDeviceManager()->UnregisterSoundClass(this);
	}
}

FString USoundClass::GetDesc( void )
{
	return( FString::Printf( TEXT( "Children: %d" ), ChildClasses.Num() ) );
}

void USoundClass::AddAssetUserData(UAssetUserData* InUserData)
{
	if (InUserData != nullptr)
	{
		UAssetUserData* ExistingData = GetAssetUserDataOfClass(InUserData->GetClass());
		if (ExistingData != nullptr)
		{
			AssetUserData.Remove(ExistingData);
		}
		AssetUserData.Add(InUserData);
	}
}

UAssetUserData* USoundClass::GetAssetUserDataOfClass(TSubclassOf<UAssetUserData> InUserDataClass)
{
	for (int32 DataIdx = 0; DataIdx < AssetUserData.Num(); DataIdx++)
	{
		UAssetUserData* Datum = AssetUserData[DataIdx];
		if (Datum != nullptr && Datum->IsA(InUserDataClass))
		{
			return Datum;
		}
	}
	return nullptr;
}

void USoundClass::RemoveUserDataOfClass(TSubclassOf<UAssetUserData> InUserDataClass)
{
	for (int32 DataIdx = 0; DataIdx < AssetUserData.Num(); DataIdx++)
	{
		UAssetUserData* Datum = AssetUserData[DataIdx];
		if (Datum != nullptr && Datum->IsA(InUserDataClass))
		{
			AssetUserData.RemoveAt(DataIdx);
			return;
		}
	}
}

const TArray<UAssetUserData*>* USoundClass::GetAssetUserDataArray() const
{
	return &ToRawPtrTArrayUnsafe(AssetUserData);
}

#if WITH_EDITOR
bool USoundClass::RecurseCheckChild( USoundClass* ChildSoundClass )
{
	// Walked with a visited set, as an asset saved before loops were refused can already contain one.
	TArray<USoundClass*, TInlineAllocator<16>> ToVisit(ChildClasses);
	TSet<USoundClass*> Visited;
	while (!ToVisit.IsEmpty())
	{
		USoundClass* Descendant = ToVisit.Pop(EAllowShrinking::No);
		if (!Descendant)
		{
			continue;
		}
		if (Descendant == ChildSoundClass)
		{
			return true;
		}
		bool bAlreadyVisited = false;
		Visited.Add(Descendant, &bAlreadyVisited);
		if (!bAlreadyVisited)
		{
			ToVisit.Append(Descendant->ChildClasses);
		}
	}

	return false;
}

void USoundClass::SetParentClass( USoundClass* InParentClass )
{
	if (ParentClass != InParentClass)
	{
		if (ParentClass != NULL)
		{
			ParentClass->Modify();
			ParentClass->ChildClasses.Remove(this);
		}

		Modify();
		ParentClass = InParentClass;
	}
}

void USoundClass::AddReferencedObjects(UObject* InThis, FReferenceCollector& Collector)
{
	USoundClass* This = CastChecked<USoundClass>(InThis);

	Collector.AddReferencedObject(This->SoundClassGraph, This);

	Super::AddReferencedObjects(InThis, Collector);
}

void USoundClass::RefreshAllGraphs(bool bIgnoreThis)
{
	if (SoundClassAudioEditor.IsValid())
	{
	// Update the graph representation of every SoundClass
	for (TObjectIterator<USoundClass> It; It; ++It)
	{
		USoundClass* SoundClass = *It;
		if (!bIgnoreThis || SoundClass != this)
		{
			if (SoundClass->SoundClassGraph)
			{
					SoundClassAudioEditor->RefreshGraphLinks(SoundClass->SoundClassGraph);
				}
			}
		}
	}
}

void USoundClass::SetSoundClassAudioEditor(TSharedPtr<ISoundClassAudioEditor> InSoundClassAudioEditor)
{
	check(!SoundClassAudioEditor.IsValid());
	SoundClassAudioEditor = InSoundClassAudioEditor;
}

TSharedPtr<ISoundClassAudioEditor> USoundClass::GetSoundClassAudioEditor()
{
	return SoundClassAudioEditor;
}

#endif

