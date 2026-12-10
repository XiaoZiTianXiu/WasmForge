// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ExtensionLibraries/MovieSceneSectionExtensions.h"
#include "Channels/IMovieSceneChannelOverrideProvider.h"
#include "Channels/MovieSceneChannelOverrideContainer.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "Channels/MovieSceneDoublePerlinNoiseChannelContainer.h"
#include "Channels/MovieSceneFloatPerlinNoiseChannelContainer.h"
#include "Channels/MovieSceneSectionChannelOverrideRegistry.h"
#include "MovieSceneSection.h"
#include "MovieSceneTracksComponentTypes.h"
#include "SequencerScriptingAccess.h"

namespace
{
	/** A section and its override provider, after the access check. */
	struct FOverridableSection
	{
		UMovieSceneSection* Section = nullptr;
		IMovieSceneChannelOverrideProvider* Provider = nullptr;
	};

	FOverridableSection GetOverridableSection(UMovieSceneSection* Section, bool bRequireWritable, const TCHAR* NullMessage)
	{
		if (!UE::SequencerScripting::CheckObjectAccessForScripting(Section, bRequireWritable, NullMessage))
		{
			return FOverridableSection();
		}
		IMovieSceneChannelOverrideProvider* Provider = Cast<IMovieSceneChannelOverrideProvider>(Section);
		if (!Provider)
		{
			UE::SequencerScripting::RaiseScriptingChannelError(FString::Printf(TEXT("%s does not support channel overrides"), *Section->GetClass()->GetName()));
			return FOverridableSection();
		}
		return FOverridableSection{ Section, Provider };
	}

	/** Returns the channel that currently animates ChannelName, which is the override's channel when one is set. */
	FMovieSceneChannel* FindChannelByName(UMovieSceneSection& Section, FName ChannelName)
	{
#if WITH_EDITOR
		for (const FMovieSceneChannelEntry& Entry : Section.GetChannelProxy().GetAllEntries())
		{
			TArrayView<const FMovieSceneChannelMetaData> MetaData = Entry.GetMetaData();
			TArrayView<FMovieSceneChannel* const> Channels = Entry.GetChannels();
			for (int32 Index = 0; Index < MetaData.Num() && Index < Channels.Num(); ++Index)
			{
				if (MetaData[Index].Name == ChannelName)
				{
					return Channels[Index];
				}
			}
		}
		UE::SequencerScripting::RaiseScriptingChannelError(FString::Printf(TEXT("The section has no channel named %s"), *ChannelName.ToString()));
#else
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Channel overrides can only be scripted in the editor"));
#endif
		return nullptr;
	}

	/** Returns the override container for ChannelName, raising when the channel is not overridden. */
	UMovieSceneChannelOverrideContainer* FindOverride(const FOverridableSection& Overridable, FName ChannelName)
	{
		if (!FindChannelByName(*Overridable.Section, ChannelName))
		{
			return nullptr;
		}
		const UMovieSceneSectionChannelOverrideRegistry* Registry = Overridable.Provider->GetChannelOverrideRegistry(false);
		UMovieSceneChannelOverrideContainer* Container = Registry ? Registry->GetChannel(ChannelName) : nullptr;
		if (!Container)
		{
			UE::SequencerScripting::RaiseScriptingChannelError(FString::Printf(TEXT("Channel %s is not overridden"), *ChannelName.ToString()));
		}
		return Container;
	}

	/** Returns the noise parameters of a Perlin override, raising for any other override. */
	FPerlinNoiseParams* FindPerlinNoiseParams(UMovieSceneChannelOverrideContainer* Container)
	{
		if (UMovieSceneFloatPerlinNoiseChannelContainer* FloatContainer = Cast<UMovieSceneFloatPerlinNoiseChannelContainer>(Container))
		{
			return &static_cast<FMovieSceneFloatPerlinNoiseChannel*>(FloatContainer->GetChannel())->PerlinNoiseParams;
		}
		if (UMovieSceneDoublePerlinNoiseChannelContainer* DoubleContainer = Cast<UMovieSceneDoublePerlinNoiseChannelContainer>(Container))
		{
			return &static_cast<FMovieSceneDoublePerlinNoiseChannel*>(DoubleContainer->GetChannel())->PerlinNoiseParams;
		}
		UE::SequencerScripting::RaiseScriptingChannelError(FString::Printf(TEXT("%s is not a Perlin noise override"), *Container->GetClass()->GetName()));
		return nullptr;
	}
}

TArray<FName> UMovieSceneSectionExtensions::GetOverriddenChannelNames(UMovieSceneSection* Section)
{
	const FOverridableSection Overridable = GetOverridableSection(Section, false, TEXT("Cannot call GetOverriddenChannelNames on a null section"));
	if (!Overridable.Provider)
	{
		return {};
	}
	TArray<FName> Names;
#if WITH_EDITOR
	const UMovieSceneSectionChannelOverrideRegistry* Registry = Overridable.Provider->GetChannelOverrideRegistry(false);
	if (Registry)
	{
		for (const FMovieSceneChannelEntry& Entry : Section->GetChannelProxy().GetAllEntries())
		{
			for (const FMovieSceneChannelMetaData& MetaData : Entry.GetMetaData())
			{
				if (Registry->ContainsChannel(MetaData.Name))
				{
					Names.AddUnique(MetaData.Name);
				}
			}
		}
	}
#else
	UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Channel overrides can only be scripted in the editor"));
#endif
	return Names;
}

TArray<TSubclassOf<UMovieSceneChannelOverrideContainer>> UMovieSceneSectionExtensions::GetChannelOverrideClasses(UMovieSceneSection* Section, FName ChannelName)
{
	const FOverridableSection Overridable = GetOverridableSection(Section, false, TEXT("Cannot call GetChannelOverrideClasses on a null section"));
	if (!Overridable.Provider || !FindChannelByName(*Section, ChannelName))
	{
		return {};
	}
	// The name is validated above because the provider traits assert on an unknown channel name.
	const FName DefaultChannelTypeName = Overridable.Provider->GetChannelOverrideProviderTraits()->GetDefaultChannelTypeName(ChannelName);
	UMovieSceneChannelOverrideContainer::FOverrideCandidates Candidates;
	UMovieSceneChannelOverrideContainer::GetOverrideCandidates(DefaultChannelTypeName, Candidates);
	return TArray<TSubclassOf<UMovieSceneChannelOverrideContainer>>(Candidates);
}

TSubclassOf<UMovieSceneChannelOverrideContainer> UMovieSceneSectionExtensions::GetChannelOverrideClass(UMovieSceneSection* Section, FName ChannelName)
{
	const FOverridableSection Overridable = GetOverridableSection(Section, false, TEXT("Cannot call GetChannelOverrideClass on a null section"));
	if (!Overridable.Provider || !FindChannelByName(*Section, ChannelName))
	{
		return nullptr;
	}
	const UMovieSceneSectionChannelOverrideRegistry* Registry = Overridable.Provider->GetChannelOverrideRegistry(false);
	const UMovieSceneChannelOverrideContainer* Container = Registry ? Registry->GetChannel(ChannelName) : nullptr;
	return Container ? Container->GetClass() : nullptr;
}

void UMovieSceneSectionExtensions::AddChannelOverride(UMovieSceneSection* Section, FName ChannelName, TSubclassOf<UMovieSceneChannelOverrideContainer> OverrideClass)
{
	const FOverridableSection Overridable = GetOverridableSection(Section, true, TEXT("Cannot call AddChannelOverride on a null section"));
	if (!Overridable.Provider)
	{
		return;
	}
	FMovieSceneChannel* Channel = FindChannelByName(*Section, ChannelName);
	if (!Channel)
	{
		return;
	}
	if (!GetChannelOverrideClasses(Section, ChannelName).Contains(OverrideClass))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(FString::Printf(TEXT("%s cannot override channel %s; use GetChannelOverrideClasses"),
			*GetNameSafe(OverrideClass.Get()), *ChannelName.ToString()));
		return;
	}

	Section->Modify();
	UMovieSceneSectionChannelOverrideRegistry* Registry = Overridable.Provider->GetChannelOverrideRegistry(true);
	if (Registry->ContainsChannel(ChannelName))
	{
		Registry->RemoveChannel(ChannelName);
	}
	UMovieSceneChannelOverrideContainer* Container = NewObject<UMovieSceneChannelOverrideContainer>(Registry, OverrideClass.Get(), NAME_None, RF_Transactional);
	Container->InitializeOverride(Channel);
	Registry->AddChannel(ChannelName, Container);
	Overridable.Provider->OnChannelOverridesChanged();
}

void UMovieSceneSectionExtensions::RemoveChannelOverride(UMovieSceneSection* Section, FName ChannelName)
{
	const FOverridableSection Overridable = GetOverridableSection(Section, true, TEXT("Cannot call RemoveChannelOverride on a null section"));
	if (!Overridable.Provider || !FindOverride(Overridable, ChannelName))
	{
		return;
	}

	Section->Modify();
	Overridable.Provider->GetChannelOverrideRegistry(false)->RemoveChannel(ChannelName);
	Overridable.Provider->OnChannelOverridesChanged();
}

FPerlinNoiseParams UMovieSceneSectionExtensions::GetPerlinNoiseParams(UMovieSceneSection* Section, FName ChannelName)
{
	const FOverridableSection Overridable = GetOverridableSection(Section, false, TEXT("Cannot call GetPerlinNoiseParams on a null section"));
	UMovieSceneChannelOverrideContainer* Container = Overridable.Provider ? FindOverride(Overridable, ChannelName) : nullptr;
	const FPerlinNoiseParams* Params = Container ? FindPerlinNoiseParams(Container) : nullptr;
	return Params ? *Params : FPerlinNoiseParams();
}

void UMovieSceneSectionExtensions::SetPerlinNoiseParams(UMovieSceneSection* Section, FName ChannelName, const FPerlinNoiseParams& Params)
{
	const FOverridableSection Overridable = GetOverridableSection(Section, true, TEXT("Cannot call SetPerlinNoiseParams on a null section"));
	UMovieSceneChannelOverrideContainer* Container = Overridable.Provider ? FindOverride(Overridable, ChannelName) : nullptr;
	FPerlinNoiseParams* ExistingParams = Container ? FindPerlinNoiseParams(Container) : nullptr;
	if (!ExistingParams)
	{
		return;
	}
	if (!FMath::IsFinite(Params.Frequency) || Params.Frequency < 0.f || !FMath::IsFinite(Params.Amplitude) || !FMath::IsFinite(Params.Offset))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Perlin noise parameters must be finite, with a non-negative frequency"));
		return;
	}

	// The editor's noise parameter panel records undo on the override container, not the section.
	Container->Modify();
	*ExistingParams = Params;
}
