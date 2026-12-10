// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ExtensionLibraries/MovieSceneTrackExtensions.h"
#include "Decorations/IMovieSceneSectionProviderDecoration.h"
#include "Decorations/MovieSceneDecorationContainer.h"
#include "EntitySystem/IMovieSceneBlenderSystemSupport.h"
#include "EntitySystem/MovieSceneBlenderSystem.h"
#include "MovieSceneNameableTrack.h"
#include "MovieSceneSection.h"
#include "MovieSceneTrack.h"
#include "Tracks/MovieSceneVectorTrack.h"
#include "SequencerScriptingAccess.h"
#include "Tracks/MovieSceneCameraCutTrack.h"
#include "UObject/Stack.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieSceneTrackExtensions)

void UMovieSceneTrackExtensions::SetDisplayName(UMovieSceneTrack* Track, const FText& InName)
{
	if (!UE::SequencerScripting::CheckObjectAccessForScripting(Track, true, TEXT("Cannot call SetDisplayName on a null track")))
	{
		return;
	}

	// An empty name restores the track's default display name.
	if (UMovieSceneNameableTrack* NameableTrack = Cast<UMovieSceneNameableTrack>(Track))
	{
#if WITH_EDITORONLY_DATA
		NameableTrack->Modify();
		NameableTrack->SetDisplayName(InName);
#endif
	}
}

FText UMovieSceneTrackExtensions::GetDisplayName(UMovieSceneTrack* Track)
{
	if (!UE::SequencerScripting::CheckObjectAccessForScripting(Track, false, TEXT("Cannot call GetDisplayName on a null track")))
	{
		return FText::GetEmpty();
	}

#if WITH_EDITORONLY_DATA
	return Track->GetDisplayName();
#else
	return FText::GetEmpty();
#endif
}

void UMovieSceneTrackExtensions::SetTrackRowDisplayName(UMovieSceneTrack* Track, const FText& InName, int32 RowIndex)
{
	if (!Track)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call SetTrackRowDisplayName on a null track"), ELogVerbosity::Error);
		return;
	}

	if (UMovieSceneNameableTrack* NameableTrack = Cast<UMovieSceneNameableTrack>(Track))
	{
#if WITH_EDITORONLY_DATA
		NameableTrack->SetTrackRowDisplayName(InName, RowIndex);
#endif
	}
}

FText UMovieSceneTrackExtensions::GetTrackRowDisplayName(UMovieSceneTrack* Track, int32 RowIndex)
{
	if (!Track)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call GetTrackRowDisplayName on a null track"), ELogVerbosity::Error);
		return FText::GetEmpty();
	}

#if WITH_EDITORONLY_DATA
	return Track->GetTrackRowDisplayName(RowIndex);
#else
	return FText::GetEmpty();
#endif
}

namespace
{
	/** Vector sections assert on a channel count outside 2-4, and a vector track created from script starts with none. */
	bool CanCreateVectorSection(const UMovieSceneTrack* Track)
	{
		int32 NumChannelsUsed = 0;
		if (const UMovieSceneFloatVectorTrack* FloatVectorTrack = Cast<UMovieSceneFloatVectorTrack>(Track))
		{
			NumChannelsUsed = FloatVectorTrack->GetNumChannelsUsed();
		}
		else if (const UMovieSceneDoubleVectorTrack* DoubleVectorTrack = Cast<UMovieSceneDoubleVectorTrack>(Track))
		{
			NumChannelsUsed = DoubleVectorTrack->GetNumChannelsUsed();
		}
		else
		{
			return true;
		}
		return NumChannelsUsed >= 2 && NumChannelsUsed <= 4;
	}
}

UMovieSceneSection* UMovieSceneTrackExtensions::AddSection(UMovieSceneTrack* Track)
{
	if (!UE::SequencerScripting::CheckObjectAccessForScripting(Track, true, TEXT("Cannot call AddSection on a null track")))
	{
		return nullptr;
	}

	if (!CanCreateVectorSection(Track))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Call SetNumChannelsUsed (set_num_channels_used in Python) with 2, 3 or 4 on a vector track before adding a section"));
		return nullptr;
	}

	UMovieSceneSection* NewSection = Track->CreateNewSection();

	if (!NewSection)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Failed to create a section for this track"));
		return nullptr;
	}

	Track->Modify();
	Track->AddSection(*NewSection);
	return NewSection;
}

UMovieSceneSection* UMovieSceneTrackExtensions::AddSectionOfClass(UMovieSceneTrack* Track, TSubclassOf<UMovieSceneSection> SectionClass)
{
	if (!UE::SequencerScripting::CheckObjectAccessForScripting(Track, true, TEXT("Cannot call AddSectionOfClass on a null track")))
	{
		return nullptr;
	}
	UClass* Class = SectionClass.Get();
	if (!Class || Class->HasAnyClassFlags(CLASS_Abstract) || !Track->SupportsType(Class))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(FString::Printf(TEXT("%s is not a section type this track supports"), *GetNameSafe(Class)));
		return nullptr;
	}
	if (!UE::SequencerScripting::CheckAssetReferenceForScripting(Track, Class))
	{
		return nullptr;
	}
	if (!CanCreateVectorSection(Track))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Call SetNumChannelsUsed (set_num_channels_used in Python) with 2, 3 or 4 on a vector track before adding a section"));
		return nullptr;
	}

	// The track's own section creation applies its setup, such as a vector section's channel count, so it is used
	// whenever it makes the requested type; other supported types are created directly, as the add-section menu does.
	UMovieSceneSection* NewSection = Track->CreateNewSection();
	if (!NewSection || NewSection->GetClass() != Class)
	{
		NewSection = NewObject<UMovieSceneSection>(Track, Class, NAME_None, RF_Transactional);
	}

	Track->Modify();
	Track->AddSection(*NewSection);
	return NewSection;
}

TArray<UMovieSceneSection*> UMovieSceneTrackExtensions::GetSections(UMovieSceneTrack* Track)
{
	if (!UE::SequencerScripting::CheckObjectAccessForScripting(Track, false, TEXT("Cannot call GetSections on a null track")))
	{
		return TArray<UMovieSceneSection*>();
	}

	for (UMovieSceneSection* Section : Track->GetAllSections())
	{
		if (Section && !UE::SequencerScripting::CheckObjectAccessForScripting(Section, false, TEXT("Cannot access a null section")))
		{
			return {};
		}
	}
	return Track->GetAllSections();
}

void UMovieSceneTrackExtensions::RemoveSection(UMovieSceneTrack* Track, UMovieSceneSection* Section)
{
	if (!UE::SequencerScripting::CheckObjectAccessForScripting(Track, true, TEXT("Cannot call RemoveSection on a null track")))
	{
		return;
	}

	if (!UE::SequencerScripting::CheckObjectAccessForScripting(Section, true, TEXT("Cannot call RemoveSection with a null section")))
	{
		return;
	}
	if (Section->GetOuter() != Track)
	{
		UObject* Decoration = Section->GetOuter();
		UMovieSceneDecorationContainerObject* Container = Decoration && Cast<IMovieSceneSectionProviderDecoration>(Decoration)
			? Cast<UMovieSceneDecorationContainerObject>(Decoration->GetOuter()) : nullptr;
		if (!Container || Section->GetTypedOuter<UMovieSceneTrack>() != Track)
		{
			UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Section does not belong to the given track"));
			return;
		}
		Container->RemoveDecorationSection(*Section);
		return;
	}
	if (!Track->HasSection(*Section))
	{
		return;
	}

	Track->Modify();
	Track->RemoveSection(*Section);
}

int32 UMovieSceneTrackExtensions::GetSortingOrder(UMovieSceneTrack* Track) 
{ 
	if (!Track)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call GetSortingOrder on a null track"), ELogVerbosity::Error);
		return -1;
	}

#if WITH_EDITORONLY_DATA
	return Track->GetSortingOrder(); 
#else
	return 0;
#endif
}
 
void UMovieSceneTrackExtensions::SetSortingOrder(UMovieSceneTrack* Track, int32 SortingOrder) 
{
	if (!Track)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call SetSortingOrder on a null track"), ELogVerbosity::Error);
		return;
	}

#if WITH_EDITORONLY_DATA
	Track->SetSortingOrder(SortingOrder); 
#endif
}

FColor UMovieSceneTrackExtensions::GetColorTint(UMovieSceneTrack* Track) 
{ 
	if (!Track)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call GetColorTint on a null track"), ELogVerbosity::Error);
		return FColor();
	}

#if WITH_EDITORONLY_DATA
	return Track->GetColorTint(); 
#else
	return FColor();
#endif
}

void UMovieSceneTrackExtensions::SetColorTint(UMovieSceneTrack* Track, const FColor& ColorTint) 
{ 
	if (!Track)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call SetColorTint on a null track"), ELogVerbosity::Error);
		return;
	}

#if WITH_EDITORONLY_DATA
	Track->SetColorTint(ColorTint); 
#endif
}

UMovieSceneSection* UMovieSceneTrackExtensions::GetSectionToKey(UMovieSceneTrack* Track) 
{ 
	if (!UE::SequencerScripting::CheckObjectAccessForScripting(Track, false, TEXT("Cannot call GetSectionToKey on a null track")))
	{
		return nullptr;
	}

	return Track->GetSectionToKey(); 
}

void UMovieSceneTrackExtensions::SetSectionToKey(UMovieSceneTrack* Track, UMovieSceneSection* Section) 
{ 
	if (!Track)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call SetSectionToKey on a null track"), ELogVerbosity::Error);
		return;
	}

	Track->SetSectionToKey(Section); 
}

bool UMovieSceneTrackExtensions::IsDeactivated(UMovieSceneTrack* Track)
{
	if (!UE::SequencerScripting::CheckObjectAccessForScripting(Track, false, TEXT("Cannot call IsDeactivated on a null track")))
	{
		return false;
	}

	return Track->IsEvalDisabled(/*bInCheckLocal=*/false);
}

bool UMovieSceneTrackExtensions::GetCameraCutCanBlend(UMovieSceneCameraCutTrack* Track)
{
	if (!UE::SequencerScripting::CheckObjectAccessForScripting(Track, false, TEXT("Cannot call GetCameraCutCanBlend on a null track")))
	{
		return false;
	}
	return Track->bCanBlend;
}

void UMovieSceneTrackExtensions::SetCameraCutCanBlend(UMovieSceneCameraCutTrack* Track, bool bCanBlend)
{
	if (!UE::SequencerScripting::CheckObjectAccessForScripting(Track, true, TEXT("Cannot call SetCameraCutCanBlend on a null track")))
	{
		return;
	}
	if (Track->bCanBlend == bCanBlend)
	{
		return;
	}

	Track->Modify();
	Track->bCanBlend = bCanBlend;
	if (!bCanBlend)
	{
		Track->RearrangeAllSections();
	}
}

bool UMovieSceneTrackExtensions::GetCameraCutAutoArrangeSections(UMovieSceneCameraCutTrack* Track)
{
	if (!UE::SequencerScripting::CheckObjectAccessForScripting(Track, false, TEXT("Cannot call GetCameraCutAutoArrangeSections on a null track")))
	{
		return false;
	}
	return Track->IsAutoArrangeSectionsEnabled();
}

void UMovieSceneTrackExtensions::SetCameraCutAutoArrangeSections(UMovieSceneCameraCutTrack* Track, bool bAutoArrangeSections)
{
	if (!UE::SequencerScripting::CheckObjectAccessForScripting(Track, true, TEXT("Cannot call SetCameraCutAutoArrangeSections on a null track")))
	{
		return;
	}
	if (Track->IsAutoArrangeSectionsEnabled() == bAutoArrangeSections)
	{
		return;
	}

	Track->Modify();
	Track->SetIsAutoManagingSections(bAutoArrangeSections);
	if (Track->IsAutoManagingSections())
	{
		Track->RearrangeAllSections();
	}
}

bool UMovieSceneTrackExtensions::IsRowDeactivated(UMovieSceneTrack* Track, int32 RowIndex)
{
	if (!UE::SequencerScripting::CheckObjectAccessForScripting(Track, false, TEXT("Cannot call IsRowDeactivated on a null track")))
	{
		return false;
	}

	if (RowIndex < 0 || RowIndex > Track->GetMaxRowIndex())
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("IsRowDeactivated: the track has no row at the given index"));
		return false;
	}

	return Track->IsRowEvalDisabled(RowIndex, /*bInCheckLocal=*/false);
}

namespace
{
	IMovieSceneBlenderSystemSupport* GetBlenderSystemSupport(UMovieSceneTrack* Track, bool bRequireWritable, const TCHAR* NullMessage)
	{
		if (!UE::SequencerScripting::CheckObjectAccessForScripting(Track, bRequireWritable, NullMessage))
		{
			return nullptr;
		}
		IMovieSceneBlenderSystemSupport* BlenderSystemSupport = Cast<IMovieSceneBlenderSystemSupport>(Track);
		if (!BlenderSystemSupport)
		{
			UE::SequencerScripting::RaiseScriptingChannelError(FString::Printf(TEXT("%s has no choice of blender system"), *Track->GetClass()->GetName()));
		}
		return BlenderSystemSupport;
	}
}

TSubclassOf<UMovieSceneBlenderSystem> UMovieSceneTrackExtensions::GetBlenderSystem(UMovieSceneTrack* Track)
{
	IMovieSceneBlenderSystemSupport* BlenderSystemSupport = GetBlenderSystemSupport(Track, false, TEXT("Cannot call GetBlenderSystem on a null track"));
	return BlenderSystemSupport ? BlenderSystemSupport->GetBlenderSystem() : nullptr;
}

void UMovieSceneTrackExtensions::SetBlenderSystem(UMovieSceneTrack* Track, TSubclassOf<UMovieSceneBlenderSystem> BlenderSystem)
{
	IMovieSceneBlenderSystemSupport* BlenderSystemSupport = GetBlenderSystemSupport(Track, true, TEXT("Cannot call SetBlenderSystem on a null track"));
	if (!BlenderSystemSupport)
	{
		return;
	}
	TArray<TSubclassOf<UMovieSceneBlenderSystem>> SupportedSystems;
	BlenderSystemSupport->GetSupportedBlenderSystems(SupportedSystems);
	if (!BlenderSystem || !SupportedSystems.Contains(BlenderSystem))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(FString::Printf(TEXT("%s is not a supported blender system for this track"), *GetNameSafe(BlenderSystem.Get())));
		return;
	}

	Track->Modify();
	BlenderSystemSupport->SetBlenderSystem(BlenderSystem);
}

TArray<TSubclassOf<UMovieSceneBlenderSystem>> UMovieSceneTrackExtensions::GetSupportedBlenderSystems(UMovieSceneTrack* Track)
{
	TArray<TSubclassOf<UMovieSceneBlenderSystem>> SupportedSystems;
	if (IMovieSceneBlenderSystemSupport* BlenderSystemSupport = GetBlenderSystemSupport(Track, false, TEXT("Cannot call GetSupportedBlenderSystems on a null track")))
	{
		BlenderSystemSupport->GetSupportedBlenderSystems(SupportedSystems);
	}
	return SupportedSystems;
}
