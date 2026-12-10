// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ExtensionLibraries/MovieScenePropertyTrackExtensions.h"
#include "SequencerScriptingAccess.h"
#include "Tracks/MovieSceneByteTrack.h"
#include "Tracks/MovieSceneEnumTrack.h"
#include "Tracks/MovieSceneObjectPropertyTrack.h"
#include "UObject/Stack.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieScenePropertyTrackExtensions)

void UMovieScenePropertyTrackExtensions::SetPropertyNameAndPath(UMovieScenePropertyTrack* Track, const FName& InPropertyName, const FString& InPropertyPath)
{
	if (!UE::SequencerScripting::CheckObjectAccessForScripting(Track, true, TEXT("Cannot call SetPropertyNameAndPath on a null track")))
	{
		return;
	}
	if (InPropertyName.IsNone() || InPropertyPath.IsEmpty())
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Property name and path must be non-empty"));
		return;
	}

	Track->Modify();
	Track->SetPropertyNameAndPath(InPropertyName, InPropertyPath);
}

FName UMovieScenePropertyTrackExtensions::GetPropertyName(UMovieScenePropertyTrack* Track)
{
	if (!Track)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call GetPropertyName on a null track"), ELogVerbosity::Error);
		return NAME_None;
	}

	return Track->GetPropertyName();
}

FString UMovieScenePropertyTrackExtensions::GetPropertyPath(UMovieScenePropertyTrack* Track)
{
	if (!Track)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call GetPropertyPath on a null track"), ELogVerbosity::Error);
		return FString();
	}

	return Track->GetPropertyPath().ToString();
}

FName UMovieScenePropertyTrackExtensions::GetUniqueTrackName(UMovieScenePropertyTrack* Track)
{
	if (!Track)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call GetUniqueTrackName on a null track"), ELogVerbosity::Error);
		return NAME_None;
	}

#if WITH_EDITORONLY_DATA
	return Track->GetTrackName();
#else
	return NAME_None;
#endif
}

void UMovieScenePropertyTrackExtensions::SetObjectPropertyClass(UMovieSceneObjectPropertyTrack* Track, UClass* PropertyClass, bool bInClassProperty)
{
	if (!Track)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call SetObjectPropertyClass on a null track"), ELogVerbosity::Error);
		return;
	}

	Track->Modify();
	Track->PropertyClass = PropertyClass;
#if WITH_EDITORONLY_DATA
	Track->bClassProperty = bInClassProperty;
#endif
}

UClass* UMovieScenePropertyTrackExtensions::GetObjectPropertyClass(UMovieSceneObjectPropertyTrack* Track)
{
	if (!Track)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call AddEventRepeaterSection on a null track"), ELogVerbosity::Error);
		return nullptr;
	}

	return Track->PropertyClass;
}

void UMovieScenePropertyTrackExtensions::SetByteTrackEnum(UMovieSceneByteTrack* Track, UEnum* InEnum)
{
	if (!UE::SequencerScripting::CheckObjectAccessForScripting(Track, true, TEXT("Cannot call SetByteTrackEnum on a null track")))
	{
		return;
	}

	Track->Modify();
	Track->SetEnum(InEnum);
}

UEnum* UMovieScenePropertyTrackExtensions::GetByteTrackEnum(UMovieSceneByteTrack* Track)
{
	if (!Track)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call GetByteTrackEnum on a null track"), ELogVerbosity::Error);
		return nullptr;
	}

	return Track->GetEnum();
}

void UMovieScenePropertyTrackExtensions::SetEnumTrackEnum(UMovieSceneEnumTrack* Track, UEnum* InEnum)
{
	if (!UE::SequencerScripting::CheckObjectAccessForScripting(Track, true, TEXT("Cannot call SetEnumTrackEnum on a null track")))
	{
		return;
	}
	if (!InEnum)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("An enum is required"));
		return;
	}
	if (!UE::SequencerScripting::CheckAssetReferenceForScripting(Track, InEnum))
	{
		return;
	}

	// SetEnum also updates the enum on every section of the track.
	Track->Modify();
	for (UMovieSceneSection* Section : Track->GetAllSections())
	{
		Section->Modify();
	}
	Track->SetEnum(InEnum);
}

UEnum* UMovieScenePropertyTrackExtensions::GetEnumTrackEnum(UMovieSceneEnumTrack* Track)
{
	if (!UE::SequencerScripting::CheckObjectAccessForScripting(Track, false, TEXT("Cannot call GetEnumTrackEnum on a null track")))
	{
		return nullptr;
	}
	UEnum* Enum = Track->GetEnum();
	FString AccessError;
	if (!UE::SequencerScripting::IsAssetAccessibleForScripting(Enum, false, AccessError))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("The track's enum is not visible in this editor"));
		return nullptr;
	}
	return Enum;
}



