// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ExtensionLibraries/MovieSceneConditionExtensions.h"
#include "MovieScene.h"
#include "MovieSceneSection.h"
#include "MovieSceneTrack.h"
#include "Conditions/MovieSceneCondition.h"
#include "SequencerScriptingAccess.h"
#include "UObject/Class.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieSceneConditionExtensions)

namespace
{
	bool CanAccessConditionOwner(const UObject* Object, bool bRequireWritable)
	{
		FString Error;
		if (!UE::SequencerScripting::IsObjectAccessibleForScripting(Object, bRequireWritable, Error))
		{
			UE::SequencerScripting::RaiseScriptingChannelError(Error);
			return false;
		}
		return true;
	}

	// Scripting creates conditions directly rather than through the condition class picker, so it applies the
	// same editor class filter, in addition to requiring a concrete, current class.
	bool IsConditionClassAllowedForScripting(TSubclassOf<UMovieSceneCondition> ConditionClass)
	{
		if (ConditionClass && ConditionClass->HasAnyClassFlags(CLASS_Abstract))
		{
			UE::SequencerScripting::RaiseScriptingChannelError(FString::Printf(TEXT("Condition class %s is abstract"), *ConditionClass->GetName()));
			return false;
		}
		if (ConditionClass && ConditionClass->HasAnyClassFlags(CLASS_Deprecated | CLASS_NewerVersionExists))
		{
			UE::SequencerScripting::RaiseScriptingChannelError(FString::Printf(TEXT("Condition class %s is deprecated or superseded"), *ConditionClass->GetName()));
			return false;
		}

#if WITH_EDITOR
		if (ConditionClass && !UMovieScene::IsConditionClassAllowed(ConditionClass))
		{
			UE::SequencerScripting::RaiseScriptingChannelError(FString::Printf(TEXT("Condition class %s is not allowed in this editor"), *ConditionClass->GetName()));
			return false;
		}
#endif
		return true;
	}
}

// Section conditions

UMovieSceneCondition* UMovieSceneConditionExtensions::GetSectionCondition(UMovieSceneSection* Section)
{
	if (!Section)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Cannot get condition on a null section"));
		return nullptr;
	}
	if (!CanAccessConditionOwner(Section, false))
	{
		return nullptr;
	}
	return Section->ConditionContainer.Condition;
}

void UMovieSceneConditionExtensions::SetSectionCondition(UMovieSceneSection* Section, TSubclassOf<UMovieSceneCondition> ConditionClass)
{
	if (!Section)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Cannot set condition on a null section"));
		return;
	}
	if (!CanAccessConditionOwner(Section, true))
	{
		return;
	}

	if (!IsConditionClassAllowedForScripting(ConditionClass))
	{
		return;
	}

	Section->Modify();

	if (!ConditionClass)
	{
		Section->ConditionContainer.Condition = nullptr;
		return;
	}

	Section->ConditionContainer.Condition = NewObject<UMovieSceneCondition>(Section, ConditionClass);
}

void UMovieSceneConditionExtensions::ClearSectionCondition(UMovieSceneSection* Section)
{
	if (!Section)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Cannot clear condition on a null section"));
		return;
	}
	if (!CanAccessConditionOwner(Section, true))
	{
		return;
	}

	Section->Modify();
	Section->ConditionContainer.Condition = nullptr;
}

// Track conditions

UMovieSceneCondition* UMovieSceneConditionExtensions::GetTrackCondition(UMovieSceneTrack* Track)
{
	if (!Track)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Cannot get condition on a null track"));
		return nullptr;
	}
	if (!CanAccessConditionOwner(Track, false))
	{
		return nullptr;
	}
	return Track->ConditionContainer.Condition;
}

void UMovieSceneConditionExtensions::SetTrackCondition(UMovieSceneTrack* Track, TSubclassOf<UMovieSceneCondition> ConditionClass)
{
	if (!Track)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Cannot set condition on a null track"));
		return;
	}
	if (!CanAccessConditionOwner(Track, true))
	{
		return;
	}

	if (!IsConditionClassAllowedForScripting(ConditionClass))
	{
		return;
	}

	Track->Modify();

	if (!ConditionClass)
	{
		Track->ConditionContainer.Condition = nullptr;
		return;
	}

	Track->ConditionContainer.Condition = NewObject<UMovieSceneCondition>(Track, ConditionClass);
}

void UMovieSceneConditionExtensions::ClearTrackCondition(UMovieSceneTrack* Track)
{
	if (!Track)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Cannot clear condition on a null track"));
		return;
	}
	if (!CanAccessConditionOwner(Track, true))
	{
		return;
	}

	Track->Modify();
	Track->ConditionContainer.Condition = nullptr;
}

// Track row conditions

UMovieSceneCondition* UMovieSceneConditionExtensions::GetTrackRowCondition(UMovieSceneTrack* Track, int32 RowIndex)
{
	if (!Track)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Cannot get track row condition on a null track"));
		return nullptr;
	}
	if (!CanAccessConditionOwner(Track, false))
	{
		return nullptr;
	}

	const FMovieSceneTrackRowMetadata* RowMetadata = Track->FindTrackRowMetadata(RowIndex);
	if (!RowMetadata)
	{
		return nullptr;
	}
	return RowMetadata->ConditionContainer.Condition;
}

void UMovieSceneConditionExtensions::SetTrackRowCondition(UMovieSceneTrack* Track, int32 RowIndex, TSubclassOf<UMovieSceneCondition> ConditionClass)
{
	if (!Track)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Cannot set track row condition on a null track"));
		return;
	}
	if (!CanAccessConditionOwner(Track, true))
	{
		return;
	}

	if (!IsConditionClassAllowedForScripting(ConditionClass))
	{
		return;
	}

	Track->Modify();

	FMovieSceneTrackRowMetadata& RowMetadata = Track->FindOrAddTrackRowMetadata(RowIndex);

	if (!ConditionClass)
	{
		RowMetadata.ConditionContainer.Condition = nullptr;
		return;
	}

	RowMetadata.ConditionContainer.Condition = NewObject<UMovieSceneCondition>(Track, ConditionClass);
}

void UMovieSceneConditionExtensions::ClearTrackRowCondition(UMovieSceneTrack* Track, int32 RowIndex)
{
	if (!Track)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Cannot clear track row condition on a null track"));
		return;
	}
	if (!CanAccessConditionOwner(Track, true))
	{
		return;
	}

	FMovieSceneTrackRowMetadata* RowMetadata = Track->FindTrackRowMetadata(RowIndex);
	if (RowMetadata)
	{
		Track->Modify();
		RowMetadata->ConditionContainer.Condition = nullptr;
	}
}
