// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ExtensionLibraries/MovieSceneSectionExtensions.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "KeysAndChannels/MovieSceneScriptingActorReference.h"
#include "KeysAndChannels/MovieSceneScriptingAudioTrigger.h"
#include "KeysAndChannels/MovieSceneScriptingBool.h"
#include "KeysAndChannels/MovieSceneScriptingByte.h"
#include "KeysAndChannels/MovieSceneScriptingCameraShakeSourceTrigger.h"
#include "KeysAndChannels/MovieSceneScriptingDouble.h"
#include "KeysAndChannels/MovieSceneScriptingEvent.h"
#include "KeysAndChannels/MovieSceneScriptingFloat.h"
#include "KeysAndChannels/MovieSceneScriptingInteger.h"
#include "KeysAndChannels/MovieSceneScriptingObjectPath.h"
#include "KeysAndChannels/MovieSceneScriptingParticle.h"
#include "KeysAndChannels/MovieSceneScriptingString.h"
#include "KeysAndChannels/MovieSceneScriptingText.h"
#include "MovieScene.h"
#include "MovieSceneScriptingChannel.h"
#include "MovieSceneSection.h"
#include "MovieSceneSequence.h"
#include "SequencerScriptingAccess.h"
#include "SequencerScriptingFrameConversion.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UObject/Class.h"

namespace
{
	using namespace UE::SequencerScripting;

	UMovieSceneScriptingChannel* FindChannel(UMovieSceneSection* Section, FName ChannelName, bool bRequireWritable = false)
	{
		if (!IsValid(Section))
		{
			RaiseScriptingChannelError(TEXT("A live section is required"));
			return nullptr;
		}
		if (!CheckScriptingChannelAccess(Section->GetTypedOuter<UMovieSceneSequence>(), Section, bRequireWritable))
		{
			return nullptr;
		}
		UMovieSceneScriptingChannel* Found = nullptr;
		for (UMovieSceneScriptingChannel* Channel : UMovieSceneSectionExtensions::GetAllChannels(Section))
		{
			if (Channel->ChannelName == ChannelName)
			{
				if (Found)
				{
					RaiseScriptingChannelError(TEXT("The channel name is ambiguous in its section"));
					return nullptr;
				}
				Found = Channel;
			}
		}
		if (!Found)
		{
			RaiseScriptingChannelError(TEXT("The named channel is not present in its section"));
		}
		return Found;
	}

	const TCHAR* const InaccessibleAssetText = TEXT("<inaccessible asset>");

	template<typename T>
	TSharedRef<FJsonValue> ExportStructValue(const T& Value)
	{
		FString Exported;
		T::StaticStruct()->ExportText(Exported, &Value, nullptr, nullptr, PPF_None, nullptr);
		return MakeShared<FJsonValueString>(MoveTemp(Exported));
	}

	TSharedPtr<FJsonValue> ReadValue(UMovieSceneScriptingKey* Key)
	{
		if (UMovieSceneScriptingDoubleKey* Typed = Cast<UMovieSceneScriptingDoubleKey>(Key))
		{
			return MakeShared<FJsonValueNumber>(Typed->GetValue());
		}
		if (UMovieSceneScriptingFloatKey* Typed = Cast<UMovieSceneScriptingFloatKey>(Key))
		{
			return MakeShared<FJsonValueNumber>(Typed->GetValue());
		}
		if (UMovieSceneScriptingBoolKey* Typed = Cast<UMovieSceneScriptingBoolKey>(Key))
		{
			return MakeShared<FJsonValueBoolean>(Typed->GetValue());
		}
		if (UMovieSceneScriptingIntegerKey* Typed = Cast<UMovieSceneScriptingIntegerKey>(Key))
		{
			return MakeShared<FJsonValueNumber>(Typed->GetValue());
		}
		if (UMovieSceneScriptingByteKey* Typed = Cast<UMovieSceneScriptingByteKey>(Key))
		{
			return MakeShared<FJsonValueNumber>(Typed->GetValue());
		}
		if (UMovieSceneScriptingStringKey* Typed = Cast<UMovieSceneScriptingStringKey>(Key))
		{
			return MakeShared<FJsonValueString>(Typed->GetValue());
		}
		if (UMovieSceneScriptingTextKey* Typed = Cast<UMovieSceneScriptingTextKey>(Key))
		{
			return MakeShared<FJsonValueString>(Typed->GetValue().ToString());
		}
		if (UMovieSceneScriptingObjectPathKey* Typed = Cast<UMovieSceneScriptingObjectPathKey>(Key))
		{
			const UObject* Value = Typed->GetValue();
			if (!Value)
			{
				return MakeShared<FJsonValueNull>();
			}
			// A key may reference an asset in a folder the editor hides, so that path is not reported.
			FString Unused;
			return MakeShared<FJsonValueString>(IsAssetAccessibleForScripting(Value, false, Unused) ? Value->GetPathName() : FString(InaccessibleAssetText));
		}
		if (UMovieSceneScriptingActorReferenceKey* Typed = Cast<UMovieSceneScriptingActorReferenceKey>(Key))
		{
			return ExportStructValue(Typed->GetValue());
		}
		if (Key->IsA<UMovieSceneScriptingEventKey>())
		{
			// Opaque event text contains Director Blueprint references that cannot be field-filtered over MCP.
			return MakeShared<FJsonValueString>(TEXT("MovieSceneEvent"));
		}
		if (UMovieSceneScriptingParticleKey* Typed = Cast<UMovieSceneScriptingParticleKey>(Key))
		{
			return MakeShared<FJsonValueNumber>(static_cast<int32>(Typed->GetValue()));
		}
		if (UMovieSceneScriptingCameraShakeSourceTriggerKey* Typed = Cast<UMovieSceneScriptingCameraShakeSourceTriggerKey>(Key))
		{
			const FMovieSceneCameraShakeSourceTrigger Value = Typed->GetUncheckedValue();
			TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
			const UClass* ShakeClass = Value.ShakeClass.Get();
			FString Unused;
			if (!ShakeClass)
			{
				Object->SetField(TEXT("shakeClass"), MakeShared<FJsonValueNull>());
			}
			else
			{
				// A Blueprint shake may live in a folder the editor hides, so that path is not reported.
				Object->SetStringField(TEXT("shakeClass"), IsAssetAccessibleForScripting(ShakeClass, false, Unused) ? ShakeClass->GetPathName() : FString(InaccessibleAssetText));
			}
			Object->SetNumberField(TEXT("playScale"), Value.PlayScale);
			Object->SetStringField(TEXT("playSpace"), StaticEnum<ECameraShakePlaySpace>()->GetNameStringByValue(static_cast<int64>(Value.PlaySpace)));
			TSharedRef<FJsonObject> PlaySpaceRotation = MakeShared<FJsonObject>();
			PlaySpaceRotation->SetNumberField(TEXT("pitch"), Value.UserDefinedPlaySpace.Pitch);
			PlaySpaceRotation->SetNumberField(TEXT("yaw"), Value.UserDefinedPlaySpace.Yaw);
			PlaySpaceRotation->SetNumberField(TEXT("roll"), Value.UserDefinedPlaySpace.Roll);
			Object->SetObjectField(TEXT("userDefinedPlaySpace"), PlaySpaceRotation);
			return MakeShared<FJsonValueObject>(Object);
		}
		if (Key->IsA<UMovieSceneScriptingAudioTriggerKey>())
		{
			// A trigger key has no value of its own; true is what the channel stores for every key.
			return MakeShared<FJsonValueBoolean>(true);
		}
		RaiseScriptingChannelError(TEXT("This scripting key type does not support a value snapshot"));
		return nullptr;
	}

	FString SnapshotKeys(const TArray<UMovieSceneScriptingKey*>& Keys, const TArray<int32>& Indices)
	{
		TArray<TSharedPtr<FJsonValue>> Values;
		for (int32 Index = 0; Index < Keys.Num(); ++Index)
		{
			TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
			Entry->SetNumberField(TEXT("index"), Indices[Index]);
			UMovieSceneScriptingKey* Key = Keys[Index];
			if (!Key)
			{
				Entry->SetField(TEXT("frame"), MakeShared<FJsonValueNull>());
				Entry->SetField(TEXT("value"), MakeShared<FJsonValueNull>());
			}
			else
			{
				const FFrameTime Time = Key->GetTime();
				Entry->SetNumberField(TEXT("frame"), Time.GetFrame().Value);
				Entry->SetNumberField(TEXT("subframe"), Time.GetSubFrame());
				TSharedPtr<FJsonValue> Value = ReadValue(Key);
				if (!Value)
				{
					return {};
				}
				Entry->SetField(TEXT("value"), MoveTemp(Value));
				ERichCurveInterpMode Mode = RCIM_None;
				if (UMovieSceneScriptingDoubleKey* DoubleKey = Cast<UMovieSceneScriptingDoubleKey>(Key))
				{
					Mode = DoubleKey->GetInterpolationMode();
				}
				else if (UMovieSceneScriptingFloatKey* FloatKey = Cast<UMovieSceneScriptingFloatKey>(Key))
				{
					Mode = FloatKey->GetInterpolationMode();
				}
				if (Mode != RCIM_None)
				{
					Entry->SetStringField(TEXT("interpolation"), Mode == RCIM_Constant ? TEXT("constant")
						: Mode == RCIM_Linear ? TEXT("linear") : TEXT("cubic"));
				}
			}
			Values.Add(MakeShared<FJsonValueObject>(MoveTemp(Entry)));
		}
		FString Json;
		FJsonSerializer::Serialize(Values, TJsonWriterFactory<>::Create(&Json));
		return Json;
	}

	enum class EKeyRemoval : uint8
	{
		/** The channel is not of the attempted scripting type. */
		WrongType,
		/** The key is no longer in the channel. */
		Removed,
		/** RemoveKey raised, leaving the key in place. */
		Failed,
	};

	bool ContainsKeyHandle(const UMovieSceneScriptingChannel* Channel, FKeyHandle KeyHandle)
	{
		for (const UMovieSceneScriptingKey* Remaining : Channel->GetKeys())
		{
			if (Remaining && Remaining->KeyHandle == KeyHandle)
			{
				return true;
			}
		}
		return false;
	}

	template<typename TChannel>
	EKeyRemoval TryRemoveKey(UMovieSceneScriptingChannel* Channel, UMovieSceneScriptingKey* Key)
	{
		TChannel* Typed = Cast<TChannel>(Channel);
		if (!Typed)
		{
			return EKeyRemoval::WrongType;
		}
		// RemoveKey reports failures as script errors only, so the result is confirmed against the channel.
		Typed->RemoveKey(Key);
		return ContainsKeyHandle(Channel, Key->KeyHandle) ? EKeyRemoval::Failed : EKeyRemoval::Removed;
	}

	template<typename... TChannels>
	EKeyRemoval TryRemoveKeyFromAnyType(UMovieSceneScriptingChannel* Channel, UMovieSceneScriptingKey* Key)
	{
		// Stops at the first type that matches the channel.
		EKeyRemoval Result = EKeyRemoval::WrongType;
		(void)(((Result = TryRemoveKey<TChannels>(Channel, Key)) != EKeyRemoval::WrongType) || ...);
		return Result;
	}
}

TArray<FString> UMovieSceneSectionExtensions::GetChannelNames(UMovieSceneSection* Section)
{
	if (!IsValid(Section))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("A live section is required"));
		return {};
	}
	if (!UE::SequencerScripting::CheckScriptingChannelAccess(Section->GetTypedOuter<UMovieSceneSequence>(), Section, false))
	{
		return {};
	}
	TArray<FString> Names;
	for (UMovieSceneScriptingChannel* Channel : GetAllChannels(Section))
	{
		Names.Add(Channel->ChannelName.ToString());
	}
	return Names;
}

FString UMovieSceneSectionExtensions::GetChannelKeys(UMovieSceneSection* Section, FName ChannelName)
{
	UMovieSceneScriptingChannel* Channel = FindChannel(Section, ChannelName);
	if (!Channel)
	{
		return {};
	}
	const TArray<UMovieSceneScriptingKey*> Keys = Channel->GetKeys();
	TArray<int32> Indices;
	for (int32 Index = 0; Index < Keys.Num(); ++Index)
	{
		Indices.Add(Index);
	}
	return SnapshotKeys(Keys, Indices);
}

FString UMovieSceneSectionExtensions::GetChannelKeysByIndex(UMovieSceneSection* Section, FName ChannelName, const TArray<int32>& Indices)
{
	UMovieSceneScriptingChannel* Channel = FindChannel(Section, ChannelName);
	if (!Channel)
	{
		return {};
	}
	const TArray<UMovieSceneScriptingKey*> Keys = Channel->GetKeys();
	TArray<UMovieSceneScriptingKey*> Selected;
	Selected.Reserve(Indices.Num());
	for (int32 Index : Indices)
	{
		Selected.Add(Keys.IsValidIndex(Index) ? Keys[Index] : nullptr);
	}
	return SnapshotKeys(Selected, Indices);
}

bool UMovieSceneSectionExtensions::RemoveChannelKeyAtFrame(UMovieSceneSection* Section, FName ChannelName, int32 Frame)
{
	UMovieSceneScriptingChannel* Channel = FindChannel(Section, ChannelName, true);
	if (!Channel)
	{
		return false;
	}
	for (UMovieSceneScriptingKey* Key : Channel->GetKeys())
	{
		if (Key->GetTime().GetFrame().Value == Frame)
		{
			const EKeyRemoval Removal = TryRemoveKeyFromAnyType<
				UMovieSceneScriptingDoubleChannel,
				UMovieSceneScriptingFloatChannel,
				UMovieSceneScriptingBoolChannel,
				UMovieSceneScriptingByteChannel,
				UMovieSceneScriptingIntegerChannel,
				UMovieSceneScriptingStringChannel,
				UMovieSceneScriptingTextChannel,
				UMovieSceneScriptingObjectPathChannel,
				UMovieSceneScriptingActorReferenceChannel,
				UMovieSceneScriptingEventChannel,
				UMovieSceneScriptingParticleChannel,
				UMovieSceneScriptingCameraShakeSourceTriggerChannel,
				UMovieSceneScriptingAudioTriggerChannel>(Channel, Key);
			if (Removal == EKeyRemoval::WrongType)
			{
				UE::SequencerScripting::RaiseScriptingChannelError(TEXT("This scripting channel type does not support key removal"));
				return false;
			}
			return Removal == EKeyRemoval::Removed;
		}
	}
	return false;
}

TArray<double> UMovieSceneSectionExtensions::EvaluateChannelKeys(
	UMovieSceneSection* Section,
	FName ChannelName,
	int32 StartFrame,
	int32 EndFrame)
{
	UMovieSceneScriptingChannel* Channel = FindChannel(Section, ChannelName);
	if (!Channel)
	{
		return {};
	}
	if (EndFrame < StartFrame)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("The end frame must not precede the start frame"));
		return {};
	}
	if (static_cast<int64>(EndFrame) - StartFrame > MaxEvaluatedChannelSamples)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(FString::Printf(TEXT("The frame range exceeds the maximum of %d samples"), MaxEvaluatedChannelSamples));
		return {};
	}
	const UMovieScene* MovieScene = Section->GetTypedOuter<UMovieSceneSequence>()->GetMovieScene();
	const FFrameRate Rate = MovieScene->GetDisplayRate();
	// The range is sampled in ticks, so both ends must be representable there before the sample cap is meaningful.
	FFrameNumber StartTick;
	FFrameNumber EndTick;
	if (!UE::SequencerScripting::Private::TryConvertDisplayFrameToTicks(StartFrame, Rate, MovieScene->GetTickResolution(), StartTick)
		|| !UE::SequencerScripting::Private::TryConvertDisplayFrameToTicks(EndFrame, Rate, MovieScene->GetTickResolution(), EndTick))
	{
		return {};
	}
	const FSequencerScriptingRange Range = FSequencerScriptingRange::FromNative(
		TRange<FFrameNumber>(FFrameNumber(StartFrame), FFrameNumber(EndFrame)), Rate);
	if (UMovieSceneScriptingDoubleChannel* DoubleChannel = Cast<UMovieSceneScriptingDoubleChannel>(Channel))
	{
		return DoubleChannel->EvaluateKeys(Range, Rate);
	}
	if (UMovieSceneScriptingFloatChannel* FloatChannel = Cast<UMovieSceneScriptingFloatChannel>(Channel))
	{
		TArray<double> Values;
		for (float Value : FloatChannel->EvaluateKeys(Range, Rate))
		{
			Values.Add(Value);
		}
		return Values;
	}
	if (UMovieSceneScriptingBoolChannel* BoolChannel = Cast<UMovieSceneScriptingBoolChannel>(Channel))
	{
		TArray<double> Values;
		for (bool Value : BoolChannel->EvaluateKeys(Range, Rate))
		{
			Values.Add(Value ? 1.0 : 0.0);
		}
		return Values;
	}
	if (UMovieSceneScriptingIntegerChannel* IntegerChannel = Cast<UMovieSceneScriptingIntegerChannel>(Channel))
	{
		TArray<double> Values;
		for (int32 Value : IntegerChannel->EvaluateKeys(Range, Rate))
		{
			Values.Add(Value);
		}
		return Values;
	}
	if (UMovieSceneScriptingParticleChannel* ParticleChannel = Cast<UMovieSceneScriptingParticleChannel>(Channel))
	{
		TArray<double> Values;
		for (EParticleKey Value : ParticleChannel->EvaluateKeys(Range, Rate))
		{
			Values.Add(static_cast<double>(Value));
		}
		return Values;
	}
	UE::SequencerScripting::RaiseScriptingChannelError(TEXT("This channel does not support numeric sampling"));
	return {};
}

namespace
{
	using namespace UE::SequencerScripting;

	template<typename TChannel>
	TChannel* FindTypedChannel(UMovieSceneSection* Section, FName ChannelName)
	{
		if (!IsValid(Section))
		{
			RaiseScriptingChannelError(TEXT("A live section is required to add a key"));
			return nullptr;
		}
		if (!CheckScriptingChannelAccess(Section->GetTypedOuter<UMovieSceneSequence>(), Section, true))
		{
			return nullptr;
		}
		TChannel* Found = nullptr;
		for (UMovieSceneScriptingChannel* Candidate : UMovieSceneSectionExtensions::GetChannelsByType(Section, TChannel::StaticClass()))
		{
			if (Candidate->ChannelName == ChannelName)
			{
				if (Found)
				{
					RaiseScriptingChannelError(TEXT("The typed channel name is ambiguous in its section"));
					return nullptr;
				}
				Found = Cast<TChannel>(Candidate);
			}
		}
		if (!Found)
		{
			RaiseScriptingChannelError(TEXT("The named typed channel is not present in its section"));
		}
		return Found;
	}

	template<typename TChannel, typename TValue>
	void AddTypedKey(UMovieSceneSection* Section, FName ChannelName, int32 Frame, const TValue& Value)
	{
		if (TChannel* Channel = FindTypedChannel<TChannel>(Section, ChannelName))
		{
			// The channel converts the display frame to ticks, so the frame must be representable there.
			const UMovieScene* MovieScene = Section->GetTypedOuter<UMovieScene>();
			FFrameNumber UnusedTick;
			if (!MovieScene || !UE::SequencerScripting::Private::TryConvertDisplayFrameToTicks(Frame, MovieScene->GetDisplayRate(), MovieScene->GetTickResolution(), UnusedTick))
			{
				return;
			}
			if (!Channel->AddKey(FFrameNumber(Frame), Value))
			{
				RaiseScriptingChannelError(TEXT("The typed key could not be added"));
			}
		}
	}
}

void UMovieSceneSectionExtensions::AddBoolKey(UMovieSceneSection* Section, FName ChannelName, int32 Frame, bool Value)
{
	AddTypedKey<UMovieSceneScriptingBoolChannel>(Section, ChannelName, Frame, Value);
}

void UMovieSceneSectionExtensions::AddIntegerKey(UMovieSceneSection* Section, FName ChannelName, int32 Frame, int32 Value)
{
	AddTypedKey<UMovieSceneScriptingIntegerChannel>(Section, ChannelName, Frame, Value);
}

void UMovieSceneSectionExtensions::AddStringKey(UMovieSceneSection* Section, FName ChannelName, int32 Frame, const FString& Value)
{
	AddTypedKey<UMovieSceneScriptingStringChannel>(Section, ChannelName, Frame, Value);
}
