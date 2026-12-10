// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ExtensionLibraries/MovieSceneSectionExtensions.h"

#include "Channels/MovieSceneChannelProxy.h"
#include "Channels/MovieSceneDoubleChannel.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "Curves/KeyHandle.h"
#include "KeysAndChannels/MovieSceneScriptingDouble.h"
#include "KeysAndChannels/MovieSceneScriptingFloat.h"
#include "MovieScene.h"
#include "MovieSceneScriptingChannel.h"
#include "MovieSceneSection.h"
#include "MovieSceneSequence.h"
#include "SequencerScriptingAccess.h"
#include "SequencerScriptingFrameConversion.h"

namespace
{
	using namespace UE::SequencerScripting;

	uint32 GetKeyHandleId(const FKeyHandle& KeyHandle)
	{
		// FKeyHandle hashes to its unique index.
		return GetTypeHash(KeyHandle);
	}

	bool IsSameChannel(const FMovieSceneNumericChannelDescriptor& Left, const FMovieSceneNumericChannelDescriptor& Right)
	{
		return Left.Section == Right.Section
			&& Left.ChannelType == Right.ChannelType
			&& Left.ChannelIndex == Right.ChannelIndex
			&& Left.ChannelName == Right.ChannelName;
	}

	bool HasUniqueChannelName(const TArray<UMovieSceneScriptingChannel*>& Channels, FName ChannelName)
	{
		int32 MatchingNames = 0;
		for (const UMovieSceneScriptingChannel* Channel : Channels)
		{
			if (Channel->ChannelName == ChannelName)
			{
				++MatchingNames;
			}
		}
		return MatchingNames == 1;
	}

	int32 FindChannelIndexByName(const FMovieSceneChannelProxy& ChannelProxy, FName ChannelTypeName, FName ChannelName)
	{
#if WITH_EDITOR
		const FMovieSceneChannelEntry* Entry = ChannelProxy.FindEntry(ChannelTypeName);
		if (Entry)
		{
			const TArrayView<const FMovieSceneChannelMetaData> MetaData = Entry->GetMetaData();
			for (int32 Index = 0; Index < MetaData.Num(); ++Index)
			{
				if (MetaData[Index].bEnabled && MetaData[Index].Name == ChannelName)
				{
					return Index;
				}
			}
		}
#endif
		return INDEX_NONE;
	}

	FMovieSceneNumericKeyDescriptor MakeKeyDescriptor(const FMovieSceneNumericChannelDescriptor& Channel, const UMovieSceneScriptingKey* Key)
	{
		FMovieSceneNumericKeyDescriptor Descriptor;
		Descriptor.Channel = Channel;
		if (Key)
		{
			Descriptor.KeyHandleId = GetKeyHandleId(Key->KeyHandle);
		}
		return Descriptor;
	}

	UMovieSceneScriptingChannel* ResolveChannel(const FMovieSceneNumericChannelDescriptor& Descriptor, bool bRequireWritable)
	{
		UMovieSceneSection* Section = Descriptor.Section.Get();
		if (!IsValid(Section))
		{
			RaiseScriptingChannelError(TEXT("The numeric channel's section is no longer valid"));
			return nullptr;
		}
		if (Descriptor.ChannelIndex < 0)
		{
			RaiseScriptingChannelError(TEXT("Invalid numeric channel index"));
			return nullptr;
		}
		if (!CheckScriptingChannelAccess(Section->GetTypedOuter<UMovieSceneSequence>(), Section, bRequireWritable))
		{
			return nullptr;
		}

		UClass* ChannelClass = nullptr;
		FName ChannelTypeName;
		switch (Descriptor.ChannelType)
		{
		case EMovieSceneNumericChannelType::Float:
			ChannelClass = UMovieSceneScriptingFloatChannel::StaticClass();
			ChannelTypeName = FMovieSceneFloatChannel::StaticStruct()->GetFName();
			break;
		case EMovieSceneNumericChannelType::Double:
			ChannelClass = UMovieSceneScriptingDoubleChannel::StaticClass();
			ChannelTypeName = FMovieSceneDoubleChannel::StaticStruct()->GetFName();
			break;
		default:
			RaiseScriptingChannelError(TEXT("Invalid numeric channel type"));
			return nullptr;
		}

		FMovieSceneChannelProxy& ChannelProxy = Section->GetChannelProxy();
		const TArray<UMovieSceneScriptingChannel*> Channels = UMovieSceneSectionExtensions::GetChannelsByType(Section, ChannelClass);
		if (!HasUniqueChannelName(Channels, Descriptor.ChannelName))
		{
			RaiseScriptingChannelError(TEXT("The numeric channel name is missing or ambiguous in its section"));
			return nullptr;
		}
		for (UMovieSceneScriptingChannel* Channel : Channels)
		{
			if (Channel->ChannelName != Descriptor.ChannelName)
			{
				continue;
			}
			if (FindChannelIndexByName(ChannelProxy, ChannelTypeName, Channel->ChannelName) == Descriptor.ChannelIndex)
			{
				return Channel;
			}
		}
		RaiseScriptingChannelError(TEXT("The numeric channel is no longer present in its section"));
		return nullptr;
	}

	// Creates the scripting key object for the one key with KeyHandleId, rather than one object per key in the channel.
	UMovieSceneScriptingKey* FindKeyByHandleId(const FMovieSceneNumericChannelDescriptor& Descriptor,
		const UMovieSceneScriptingChannel* ScriptingChannel, uint32 KeyHandleId)
	{
		UMovieSceneSection* Section = Descriptor.Section.Get();
		if (!IsValid(Section))
		{
			return nullptr;
		}
		// The descriptor's index is the channel's position in the section's entry for its precision, as ResolveChannel verified.
		TArray<FKeyHandle> Handles;
		if (Descriptor.ChannelType == EMovieSceneNumericChannelType::Float)
		{
			if (FMovieSceneFloatChannel* Native = Section->GetChannelProxy().GetChannel<FMovieSceneFloatChannel>(Descriptor.ChannelIndex))
			{
				Native->GetKeys(TRange<FFrameNumber>(), nullptr, &Handles);
			}
		}
		else if (FMovieSceneDoubleChannel* Native = Section->GetChannelProxy().GetChannel<FMovieSceneDoubleChannel>(Descriptor.ChannelIndex))
		{
			Native->GetKeys(TRange<FFrameNumber>(), nullptr, &Handles);
		}
		const int32 Index = Handles.IndexOfByPredicate([KeyHandleId](const FKeyHandle& Handle) { return GetKeyHandleId(Handle) == KeyHandleId; });
		if (Index == INDEX_NONE)
		{
			return nullptr;
		}
		TArray<UMovieSceneScriptingKey*> Keys = ScriptingChannel->GetKeysByIndex({ Index });
		return Keys.IsEmpty() ? nullptr : Keys[0];
	}

	// A display-rate key frame is converted to ticks by the channel, so it must fit there; a tick frame already is one.
	bool CheckKeyFrameFitsTicks(const FMovieSceneNumericChannelDescriptor& Descriptor, FFrameNumber Frame, EMovieSceneTimeUnit TimeUnit)
	{
		if (TimeUnit != EMovieSceneTimeUnit::DisplayRate)
		{
			return true;
		}
		const UMovieSceneSection* Section = Descriptor.Section.Get();
		const UMovieScene* MovieScene = Section ? Section->GetTypedOuter<UMovieScene>() : nullptr;
		FFrameNumber UnusedTick;
		return !MovieScene || UE::SequencerScripting::Private::TryConvertDisplayFrameToTicks(Frame.Value, MovieScene->GetDisplayRate(), MovieScene->GetTickResolution(), UnusedTick);
	}

	UMovieSceneScriptingKey* ResolveKey(const FMovieSceneNumericChannelDescriptor& Channel,
		const FMovieSceneNumericKeyDescriptor& Key, bool bRequireWritable)
	{
		if (!IsSameChannel(Channel, Key.Channel))
		{
			RaiseScriptingChannelError(TEXT("The key descriptor belongs to another numeric channel"));
			return nullptr;
		}
		if (Key.KeyHandleId == 0)
		{
			RaiseScriptingChannelError(TEXT("Invalid numeric key handle"));
			return nullptr;
		}
		UMovieSceneScriptingChannel* ScriptingChannel = ResolveChannel(Channel, bRequireWritable);
		if (!ScriptingChannel)
		{
			return nullptr;
		}
		if (UMovieSceneScriptingKey* ScriptingKey = FindKeyByHandleId(Channel, ScriptingChannel, Key.KeyHandleId))
		{
			return ScriptingKey;
		}
		RaiseScriptingChannelError(TEXT("The key is no longer present in this numeric channel"));
		return nullptr;
	}

	void NotifyKeyChanged(const FMovieSceneNumericChannelDescriptor& Descriptor, FFrameNumber PreviousTickFrame, FFrameNumber CurrentTickFrame)
	{
#if WITH_EDITOR
		UMovieSceneSection* Section = Descriptor.Section.Get();
		UMovieSceneSequence* Sequence = Section ? Section->GetTypedOuter<UMovieSceneSequence>() : nullptr;
		if (!Sequence || !Sequence->GetMovieScene())
		{
			return;
		}
		const FName ChannelTypeName = Descriptor.ChannelType == EMovieSceneNumericChannelType::Float
			? FMovieSceneFloatChannel::StaticStruct()->GetFName()
			: FMovieSceneDoubleChannel::StaticStruct()->GetFName();
		const FMovieSceneChannelEntry* Entry = Section->GetChannelProxy().FindEntry(ChannelTypeName);
		if (!Entry)
		{
			return;
		}
		const TArrayView<const FMovieSceneChannelMetaData> MetaData = Entry->GetMetaData();
		if (!MetaData.IsValidIndex(Descriptor.ChannelIndex) || MetaData[Descriptor.ChannelIndex].Name != Descriptor.ChannelName)
		{
			return;
		}
		TArray<FFrameNumber> Frames;
		Frames.Add(PreviousTickFrame);
		if (CurrentTickFrame != PreviousTickFrame)
		{
			Frames.Add(CurrentTickFrame);
		}
		Sequence->GetMovieScene()->OnChannelChangedWithTime().Broadcast(Frames, &MetaData[Descriptor.ChannelIndex], Section);
#endif
	}
}

TArray<FMovieSceneNumericChannelDescriptor> UMovieSceneSectionExtensions::GetNumericChannels(UMovieSceneSection* Section)
{
	TArray<FMovieSceneNumericChannelDescriptor> Descriptors;
	if (!IsValid(Section))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Cannot get numeric channels from an invalid section"));
		return Descriptors;
	}
	if (!UE::SequencerScripting::CheckScriptingChannelAccess(Section->GetTypedOuter<UMovieSceneSequence>(), Section, false))
	{
		return Descriptors;
	}

	FMovieSceneChannelProxy& ChannelProxy = Section->GetChannelProxy();
	const TArray<UMovieSceneScriptingChannel*> FloatChannels = UMovieSceneSectionExtensions::GetChannelsByType(Section, UMovieSceneScriptingFloatChannel::StaticClass());
	for (UMovieSceneScriptingChannel* Channel : FloatChannels)
	{
		UMovieSceneScriptingFloatChannel* FloatChannel = Cast<UMovieSceneScriptingFloatChannel>(Channel);
		if (!FloatChannel)
		{
			continue;
		}
		if (!HasUniqueChannelName(FloatChannels, FloatChannel->ChannelName))
		{
			UE::SequencerScripting::RaiseScriptingChannelError(TEXT("A float channel name is ambiguous in its section"));
			return {};
		}
		const int32 ChannelIndex = FindChannelIndexByName(ChannelProxy,
			FMovieSceneFloatChannel::StaticStruct()->GetFName(), FloatChannel->ChannelName);
		if (ChannelIndex == INDEX_NONE)
		{
			UE::SequencerScripting::RaiseScriptingChannelError(TEXT("A float channel has no live entry index"));
			return {};
		}
		FMovieSceneNumericChannelDescriptor& Descriptor = Descriptors.AddDefaulted_GetRef();
		Descriptor.Section = Section;
		Descriptor.ChannelType = EMovieSceneNumericChannelType::Float;
		Descriptor.ChannelIndex = ChannelIndex;
		Descriptor.ChannelName = FloatChannel->ChannelName;
	}
	const TArray<UMovieSceneScriptingChannel*> DoubleChannels = UMovieSceneSectionExtensions::GetChannelsByType(Section, UMovieSceneScriptingDoubleChannel::StaticClass());
	for (UMovieSceneScriptingChannel* Channel : DoubleChannels)
	{
		UMovieSceneScriptingDoubleChannel* DoubleChannel = Cast<UMovieSceneScriptingDoubleChannel>(Channel);
		if (!DoubleChannel)
		{
			continue;
		}
		if (!HasUniqueChannelName(DoubleChannels, DoubleChannel->ChannelName))
		{
			UE::SequencerScripting::RaiseScriptingChannelError(TEXT("A double channel name is ambiguous in its section"));
			return {};
		}
		const int32 ChannelIndex = FindChannelIndexByName(ChannelProxy,
			FMovieSceneDoubleChannel::StaticStruct()->GetFName(), DoubleChannel->ChannelName);
		if (ChannelIndex == INDEX_NONE)
		{
			UE::SequencerScripting::RaiseScriptingChannelError(TEXT("A double channel has no live entry index"));
			return {};
		}
		FMovieSceneNumericChannelDescriptor& Descriptor = Descriptors.AddDefaulted_GetRef();
		Descriptor.Section = Section;
		Descriptor.ChannelType = EMovieSceneNumericChannelType::Double;
		Descriptor.ChannelIndex = ChannelIndex;
		Descriptor.ChannelName = DoubleChannel->ChannelName;
	}
	return Descriptors;
}

FMovieSceneNumericKeyDescriptor UMovieSceneSectionExtensions::AddFloatKey(FMovieSceneNumericChannelDescriptor Channel, FFrameNumber InTime,
	float NewValue, float SubFrame, EMovieSceneTimeUnit TimeUnit, EMovieSceneKeyInterpolation InInterpolation)
{
	if (Channel.ChannelType != EMovieSceneNumericChannelType::Float)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("A float numeric channel is required"));
		return {};
	}
	UMovieSceneScriptingFloatChannel* FloatChannel = Cast<UMovieSceneScriptingFloatChannel>(ResolveChannel(Channel, true));
	if (!FloatChannel)
	{
		return {};
	}
	if (!CheckKeyFrameFitsTicks(Channel, InTime, TimeUnit))
	{
		return {};
	}
	UMovieSceneScriptingFloatKey* Key = FloatChannel->AddKey(InTime, NewValue, SubFrame, TimeUnit, InInterpolation);
	if (!Key)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("The float key could not be added"));
		return {};
	}
	return MakeKeyDescriptor(Channel, Key);
}

FMovieSceneNumericKeyDescriptor UMovieSceneSectionExtensions::AddDoubleKey(FMovieSceneNumericChannelDescriptor Channel, FFrameNumber InTime,
	double NewValue, float SubFrame, EMovieSceneTimeUnit TimeUnit, EMovieSceneKeyInterpolation InInterpolation)
{
	if (Channel.ChannelType != EMovieSceneNumericChannelType::Double)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("A double numeric channel is required"));
		return {};
	}
	UMovieSceneScriptingDoubleChannel* DoubleChannel = Cast<UMovieSceneScriptingDoubleChannel>(ResolveChannel(Channel, true));
	if (!DoubleChannel)
	{
		return {};
	}
	if (!CheckKeyFrameFitsTicks(Channel, InTime, TimeUnit))
	{
		return {};
	}
	UMovieSceneScriptingDoubleKey* Key = DoubleChannel->AddKey(InTime, NewValue, SubFrame, TimeUnit, InInterpolation);
	if (!Key)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("The double key could not be added"));
		return {};
	}
	return MakeKeyDescriptor(Channel, Key);
}

TArray<FMovieSceneNumericKeyDescriptor> UMovieSceneSectionExtensions::GetKeys(FMovieSceneNumericChannelDescriptor Channel)
{
	TArray<FMovieSceneNumericKeyDescriptor> Descriptors;
	UMovieSceneScriptingChannel* ScriptingChannel = ResolveChannel(Channel, false);
	if (!ScriptingChannel)
	{
		return Descriptors;
	}
	for (UMovieSceneScriptingKey* Key : ScriptingChannel->GetKeys())
	{
		Descriptors.Add(MakeKeyDescriptor(Channel, Key));
	}
	return Descriptors;
}

void UMovieSceneSectionExtensions::RemoveKey(FMovieSceneNumericChannelDescriptor Channel, FMovieSceneNumericKeyDescriptor Key)
{
	if (!IsSameChannel(Channel, Key.Channel))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("The key descriptor belongs to another numeric channel"));
		return;
	}
	if (Key.KeyHandleId == 0)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Invalid numeric key handle"));
		return;
	}
	UMovieSceneScriptingChannel* ScriptingChannel = ResolveChannel(Channel, true);
	if (!ScriptingChannel)
	{
		return;
	}
	if (UMovieSceneScriptingKey* ScriptingKey = FindKeyByHandleId(Channel, ScriptingChannel, Key.KeyHandleId))
	{
		if (UMovieSceneScriptingFloatChannel* FloatChannel = Cast<UMovieSceneScriptingFloatChannel>(ScriptingChannel))
		{
			FloatChannel->RemoveKey(ScriptingKey);
		}
		else if (UMovieSceneScriptingDoubleChannel* DoubleChannel = Cast<UMovieSceneScriptingDoubleChannel>(ScriptingChannel))
		{
			DoubleChannel->RemoveKey(ScriptingKey);
		}
		return;
	}
	UE::SequencerScripting::RaiseScriptingChannelError(TEXT("The key is no longer present in this numeric channel"));
}

FFrameTime UMovieSceneSectionExtensions::GetKeyTime(FMovieSceneNumericChannelDescriptor Channel,
	FMovieSceneNumericKeyDescriptor Key, EMovieSceneTimeUnit TimeUnit)
{
	UMovieSceneScriptingKey* ScriptingKey = ResolveKey(Channel, Key, false);
	return ScriptingKey ? ScriptingKey->GetTime(TimeUnit) : FFrameTime();
}

void UMovieSceneSectionExtensions::SetKeyTime(FMovieSceneNumericChannelDescriptor Channel,
	FMovieSceneNumericKeyDescriptor Key, FFrameNumber NewFrameNumber, float SubFrame, EMovieSceneTimeUnit TimeUnit)
{
	UMovieSceneScriptingKey* ScriptingKey = ResolveKey(Channel, Key, true);
	if (!ScriptingKey || !CheckKeyFrameFitsTicks(Channel, NewFrameNumber, TimeUnit))
	{
		return;
	}
	const FFrameNumber PreviousTickFrame = ScriptingKey->GetTime(EMovieSceneTimeUnit::TickResolution).GetFrame();
	if (Channel.ChannelType == EMovieSceneNumericChannelType::Float)
	{
		UMovieSceneScriptingFloatKey* FloatKey = Cast<UMovieSceneScriptingFloatKey>(ScriptingKey);
		if (!FloatKey)
		{
			UE::SequencerScripting::RaiseScriptingChannelError(TEXT("The key is not a float key"));
			return;
		}
		FloatKey->SetTime(NewFrameNumber, SubFrame, TimeUnit);
	}
	else
	{
		UMovieSceneScriptingDoubleKey* DoubleKey = Cast<UMovieSceneScriptingDoubleKey>(ScriptingKey);
		if (!DoubleKey)
		{
			UE::SequencerScripting::RaiseScriptingChannelError(TEXT("The key is not a double key"));
			return;
		}
		DoubleKey->SetTime(NewFrameNumber, SubFrame, TimeUnit);
	}
	const FFrameNumber CurrentTickFrame = ScriptingKey->GetTime(EMovieSceneTimeUnit::TickResolution).GetFrame();
	NotifyKeyChanged(Channel, PreviousTickFrame, CurrentTickFrame);
}

float UMovieSceneSectionExtensions::GetFloatKeyValue(FMovieSceneNumericChannelDescriptor Channel,
	FMovieSceneNumericKeyDescriptor Key)
{
	if (Channel.ChannelType != EMovieSceneNumericChannelType::Float)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("A float numeric channel is required"));
		return 0.f;
	}
	UMovieSceneScriptingFloatKey* FloatKey = Cast<UMovieSceneScriptingFloatKey>(ResolveKey(Channel, Key, false));
	return FloatKey ? FloatKey->GetValue() : 0.f;
}

void UMovieSceneSectionExtensions::SetFloatKeyValue(FMovieSceneNumericChannelDescriptor Channel,
	FMovieSceneNumericKeyDescriptor Key, float NewValue)
{
	if (Channel.ChannelType != EMovieSceneNumericChannelType::Float)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("A float numeric channel is required"));
		return;
	}
	UMovieSceneScriptingFloatKey* FloatKey = Cast<UMovieSceneScriptingFloatKey>(ResolveKey(Channel, Key, true));
	if (FloatKey)
	{
		const FFrameNumber TickFrame = FloatKey->GetTime(EMovieSceneTimeUnit::TickResolution).GetFrame();
		FloatKey->SetValue(NewValue);
		NotifyKeyChanged(Channel, TickFrame, TickFrame);
	}
}

double UMovieSceneSectionExtensions::GetDoubleKeyValue(FMovieSceneNumericChannelDescriptor Channel,
	FMovieSceneNumericKeyDescriptor Key)
{
	if (Channel.ChannelType != EMovieSceneNumericChannelType::Double)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("A double numeric channel is required"));
		return 0.0;
	}
	UMovieSceneScriptingDoubleKey* DoubleKey = Cast<UMovieSceneScriptingDoubleKey>(ResolveKey(Channel, Key, false));
	return DoubleKey ? DoubleKey->GetValue() : 0.0;
}

void UMovieSceneSectionExtensions::SetDoubleKeyValue(FMovieSceneNumericChannelDescriptor Channel,
	FMovieSceneNumericKeyDescriptor Key, double NewValue)
{
	if (Channel.ChannelType != EMovieSceneNumericChannelType::Double)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("A double numeric channel is required"));
		return;
	}
	UMovieSceneScriptingDoubleKey* DoubleKey = Cast<UMovieSceneScriptingDoubleKey>(ResolveKey(Channel, Key, true));
	if (DoubleKey)
	{
		const FFrameNumber TickFrame = DoubleKey->GetTime(EMovieSceneTimeUnit::TickResolution).GetFrame();
		DoubleKey->SetValue(NewValue);
		NotifyKeyChanged(Channel, TickFrame, TickFrame);
	}
}

bool UMovieSceneSectionExtensions::HasDefault(FMovieSceneNumericChannelDescriptor Channel)
{
	UMovieSceneScriptingChannel* ScriptingChannel = ResolveChannel(Channel, false);
	if (UMovieSceneScriptingFloatChannel* FloatChannel = Cast<UMovieSceneScriptingFloatChannel>(ScriptingChannel))
	{
		return FloatChannel->HasDefault();
	}
	if (UMovieSceneScriptingDoubleChannel* DoubleChannel = Cast<UMovieSceneScriptingDoubleChannel>(ScriptingChannel))
	{
		return DoubleChannel->HasDefault();
	}
	return false;
}

float UMovieSceneSectionExtensions::GetFloatDefault(FMovieSceneNumericChannelDescriptor Channel)
{
	if (Channel.ChannelType != EMovieSceneNumericChannelType::Float)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("A float numeric channel is required"));
		return 0.f;
	}
	UMovieSceneScriptingFloatChannel* FloatChannel = Cast<UMovieSceneScriptingFloatChannel>(ResolveChannel(Channel, false));
	return FloatChannel ? FloatChannel->GetDefault() : 0.f;
}

double UMovieSceneSectionExtensions::GetDoubleDefault(FMovieSceneNumericChannelDescriptor Channel)
{
	if (Channel.ChannelType != EMovieSceneNumericChannelType::Double)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("A double numeric channel is required"));
		return 0.0;
	}
	UMovieSceneScriptingDoubleChannel* DoubleChannel = Cast<UMovieSceneScriptingDoubleChannel>(ResolveChannel(Channel, false));
	return DoubleChannel ? DoubleChannel->GetDefault() : 0.0;
}

void UMovieSceneSectionExtensions::SetFloatDefault(FMovieSceneNumericChannelDescriptor Channel, float InDefaultValue)
{
	if (Channel.ChannelType != EMovieSceneNumericChannelType::Float)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("A float numeric channel is required"));
		return;
	}
	if (UMovieSceneScriptingFloatChannel* FloatChannel = Cast<UMovieSceneScriptingFloatChannel>(ResolveChannel(Channel, true)))
	{
		FloatChannel->SetDefault(InDefaultValue);
	}
}

void UMovieSceneSectionExtensions::SetDoubleDefault(FMovieSceneNumericChannelDescriptor Channel, double InDefaultValue)
{
	if (Channel.ChannelType != EMovieSceneNumericChannelType::Double)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("A double numeric channel is required"));
		return;
	}
	if (UMovieSceneScriptingDoubleChannel* DoubleChannel = Cast<UMovieSceneScriptingDoubleChannel>(ResolveChannel(Channel, true)))
	{
		DoubleChannel->SetDefault(InDefaultValue);
	}
}

void UMovieSceneSectionExtensions::RemoveDefault(FMovieSceneNumericChannelDescriptor Channel)
{
	UMovieSceneScriptingChannel* ScriptingChannel = ResolveChannel(Channel, true);
	if (UMovieSceneScriptingFloatChannel* FloatChannel = Cast<UMovieSceneScriptingFloatChannel>(ScriptingChannel))
	{
		FloatChannel->RemoveDefault();
	}
	else if (UMovieSceneScriptingDoubleChannel* DoubleChannel = Cast<UMovieSceneScriptingDoubleChannel>(ScriptingChannel))
	{
		DoubleChannel->RemoveDefault();
	}
}

bool UMovieSceneSectionExtensions::GetShowCurve(const FMovieSceneNumericChannelDescriptor Channel)
{
	UMovieSceneScriptingChannel* const ScriptingChannel = ResolveChannel(Channel, false);
	if (const UMovieSceneScriptingFloatChannel* const FloatChannel = Cast<UMovieSceneScriptingFloatChannel>(ScriptingChannel))
	{
		return FloatChannel->GetShowCurve();
	}
	if (const UMovieSceneScriptingDoubleChannel* const DoubleChannel = Cast<UMovieSceneScriptingDoubleChannel>(ScriptingChannel))
	{
		return DoubleChannel->GetShowCurve();
	}
	return false;
}

void UMovieSceneSectionExtensions::SetShowCurve(const FMovieSceneNumericChannelDescriptor Channel, const bool bInShowCurve)
{
	UMovieSceneScriptingChannel* const ScriptingChannel = ResolveChannel(Channel, true);
	if (UMovieSceneScriptingFloatChannel* const FloatChannel = Cast<UMovieSceneScriptingFloatChannel>(ScriptingChannel))
	{
		FloatChannel->SetShowCurve(bInShowCurve);
	}
	else if (UMovieSceneScriptingDoubleChannel* const DoubleChannel = Cast<UMovieSceneScriptingDoubleChannel>(ScriptingChannel))
	{
		DoubleChannel->SetShowCurve(bInShowCurve);
	}
}
