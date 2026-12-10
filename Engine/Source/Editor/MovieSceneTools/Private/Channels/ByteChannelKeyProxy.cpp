// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Channels/ByteChannelKeyProxy.h"

#include "Channels/MovieSceneByteChannel.h"
#include "HAL/PlatformCrt.h"
#include "Math/UnrealMathUtility.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ByteChannelKeyProxy)

struct FPropertyChangedEvent;

void UByteChannelKeyProxy::Initialize(FKeyHandle InKeyHandle, TMovieSceneChannelHandle<FMovieSceneByteChannel> InChannelHandle, TWeakObjectPtr<UMovieSceneSection> InWeakSection)
{
	KeyHandle     = InKeyHandle;
	ChannelHandle = InChannelHandle;
	WeakSection   = InWeakSection;
}

void UByteChannelKeyProxy::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	OnProxyValueChanged(ChannelHandle, WeakSection.Get(), KeyHandle, Value, Time);
}

void UByteChannelKeyProxy::UpdateValuesFromRawData()
{
	RefreshCurrentValue(ChannelHandle, KeyHandle, Value, Time);
}

FKeyValueScalarAccessor UByteChannelKeyProxy::GetKeyValueAccessor()
{
	// When the channel holds an enum, return no accessor, so a scalar edit cannot write a byte that matches no enumerator
	const FMovieSceneByteChannel* const Channel = ChannelHandle.Get();
	if (Channel && Channel->GetEnum())
	{
		return FKeyValueScalarAccessor();
	}

	FKeyValueScalarAccessor Accessor;
	Accessor.Get = [this]() { return static_cast<double>(Value); };
	Accessor.Set = [this](double InValue)
	{
		Value = static_cast<uint8>(FMath::RoundToInt(FMath::Clamp(InValue, 0.0, 255.0)));
	};
	return Accessor;
}
