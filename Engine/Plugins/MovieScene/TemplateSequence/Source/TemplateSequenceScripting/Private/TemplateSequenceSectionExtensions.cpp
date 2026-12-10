// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TemplateSequenceSectionExtensions.h"
#include "MovieScene.h"
#include "MovieSceneBindingProxy.h"
#include "MovieSceneSequence.h"
#include "SequencerScriptingAccess.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "Tracks/MovieSceneFloatTrack.h"
#include "Tracks/MovieScenePropertyTrack.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TemplateSequenceSectionExtensions)

int32 UTemplateSequenceSectionExtensions::AddPropertyScale(UTemplateSequenceSection* const Section, const FMovieSceneBindingProxy& Binding, const FString& PropertyPath, const ETemplateSectionPropertyScaleType PropertyScaleType)
{
	using namespace UE::SequencerScripting;

	if (!CheckObjectAccessForScripting(Section, true, TEXT("Cannot add a property multiplier to a null section")))
	{
		return INDEX_NONE;
	}

	UMovieSceneSequence* const SubSequence = Section->GetSequence(); //-V522
	if (!SubSequence)
	{
		RaiseScriptingChannelError(TEXT("Cannot add a property multiplier to a section without a template sequence"));
		return INDEX_NONE;
	}

	if (Binding.Sequence != SubSequence)
	{
		RaiseScriptingChannelError(TEXT("The binding must belong to the section's template sequence"));
		return INDEX_NONE;
	}

	// An unnamed property track has an empty path, so an empty request must not match it
	if (PropertyPath.IsEmpty())
	{
		RaiseScriptingChannelError(TEXT("Cannot add a property multiplier with an empty property path"));
		return INDEX_NONE;
	}

	FString Error;
	if (!IsObjectAccessibleForScripting(SubSequence, false, Error))
	{
		RaiseScriptingChannelError(Error);
		return INDEX_NONE;
	}

	const UMovieScene* const SubMovieScene = SubSequence->GetMovieScene();
	const FMovieSceneBinding* const SubBinding = SubMovieScene ? SubMovieScene->FindBinding(Binding.BindingID) : nullptr;
	if (!SubBinding)
	{
		RaiseScriptingChannelError(TEXT("Cannot find the binding in the template sequence"));
		return INDEX_NONE;
	}

	const FName PropertyPathName(*PropertyPath);
	const UMovieScenePropertyTrack* PropertyTrack = nullptr;
	for (const UMovieSceneTrack* const BindingTrack : SubBinding->GetTracks())
	{
		const UMovieScenePropertyTrack* const CandidateTrack = Cast<UMovieScenePropertyTrack>(BindingTrack);
		if (CandidateTrack && CandidateTrack->GetPropertyPath() == PropertyPathName)
		{
			if (PropertyTrack)
			{
				RaiseScriptingChannelError(FString::Printf(TEXT("The template sequence animates %s on this binding more than once"), *PropertyPath));
				return INDEX_NONE;
			}
			PropertyTrack = CandidateTrack;
		}
	}
	if (!PropertyTrack)
	{
		RaiseScriptingChannelError(FString::Printf(TEXT("The template sequence does not animate %s on this binding"), *PropertyPath));
		return INDEX_NONE;
	}

	bool bSupportedType = false;
	if (PropertyTrack->IsA<UMovieSceneFloatTrack>())
	{
		bSupportedType = PropertyScaleType == ETemplateSectionPropertyScaleType::FloatProperty;
	}
	else if (PropertyTrack->IsA<UMovieScene3DTransformTrack>())
	{
		bSupportedType = PropertyScaleType == ETemplateSectionPropertyScaleType::TransformPropertyLocationOnly
			|| PropertyScaleType == ETemplateSectionPropertyScaleType::TransformPropertyRotationOnly;
	}
	if (!bSupportedType)
	{
		RaiseScriptingChannelError(FString::Printf(TEXT("%s does not support this property multiplier type"), *PropertyPath));
		return INDEX_NONE;
	}

	FTemplateSectionPropertyScale NewPropertyScale;
	NewPropertyScale.ObjectBinding = Binding.BindingID;
	NewPropertyScale.PropertyBinding = PropertyTrack->GetPropertyBinding();
	NewPropertyScale.PropertyScaleType = PropertyScaleType;
	NewPropertyScale.FloatChannel.SetDefault(1.f);

	const bool bAlreadyAdded = Section->PropertyScales.ContainsByPredicate([&NewPropertyScale](const FTemplateSectionPropertyScale& PropertyScale)
		{
			return PropertyScale.ObjectBinding == NewPropertyScale.ObjectBinding
				&& PropertyScale.PropertyBinding == NewPropertyScale.PropertyBinding
				&& PropertyScale.PropertyScaleType == NewPropertyScale.PropertyScaleType;
		});
	if (bAlreadyAdded)
	{
		RaiseScriptingChannelError(FString::Printf(TEXT("A property multiplier already exists for %s"), *PropertyPath));
		return INDEX_NONE;
	}

	Section->Modify();
	Section->AddPropertyScale(NewPropertyScale);
	return Section->PropertyScales.Num() - 1;
}

void UTemplateSequenceSectionExtensions::RemovePropertyScale(UTemplateSequenceSection* const Section, const int32 Index)
{
	using namespace UE::SequencerScripting;

	if (!CheckObjectAccessForScripting(Section, true, TEXT("Cannot remove a property multiplier from a null section")))
	{
		return;
	}

	if (!Section->PropertyScales.IsValidIndex(Index)) //-V522
	{
		RaiseScriptingChannelError(FString::Printf(TEXT("Property multiplier index %d is out of range"), Index));
		return;
	}

	Section->Modify();
	Section->RemovePropertyScale(Index);
}

TArray<FTemplateSectionPropertyScale> UTemplateSequenceSectionExtensions::GetPropertyScales(UTemplateSequenceSection* const Section)
{
	if (!UE::SequencerScripting::CheckObjectAccessForScripting(Section, false, TEXT("Cannot read the property multipliers of a null section")))
	{
		return TArray<FTemplateSectionPropertyScale>();
	}

	return Section->PropertyScales; //-V522
}
