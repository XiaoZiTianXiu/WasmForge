// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Channels/FloatChannelKeyProxy.h"
#include "Channels/MovieSceneChannelHandle.h"

#include "HAL/PlatformCrt.h"
#include "Math/NumericLimits.h"
#include "Math/UnrealMathUtility.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(FloatChannelKeyProxy)

struct FPropertyChangedEvent;

void UFloatChannelKeyProxy::Initialize(FKeyHandle InKeyHandle, TMovieSceneChannelHandle<FMovieSceneFloatChannel> InChannelHandle, TWeakObjectPtr<UMovieSceneSection> InWeakSection)
{
	KeyHandle     = InKeyHandle;
	ChannelHandle = InChannelHandle;
	WeakSection   = InWeakSection;
}


void UFloatChannelKeyProxy::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	FMovieSceneFloatValue NewValue = Value;

	if (ChannelHandle.GetMetaData() != nullptr && ChannelHandle.GetMetaData()->bInvertValue)
	{
		NewValue.Value = -NewValue.Value;
	}

	Super::PostEditChangeProperty(PropertyChangedEvent);

	OnProxyValueChanged(ChannelHandle, WeakSection.Get(), KeyHandle, NewValue, Time);
}

void UFloatChannelKeyProxy::UpdateValuesFromRawData()
{
	RefreshCurrentValue(ChannelHandle, KeyHandle, Value, Time);

	if (ChannelHandle.GetMetaData() != nullptr && ChannelHandle.GetMetaData()->bInvertValue)
	{
		Value.Value = -Value.Value;
	}
}

FKeyValueScalarAccessor UFloatChannelKeyProxy::GetKeyValueAccessor()
{
	FKeyValueScalarAccessor Accessor;
	Accessor.Get = [this]() { return static_cast<double>(Value.Value); };
	Accessor.Set = [this](double InValue)
	{
		constexpr double MinValue = static_cast<double>(TNumericLimits<float>::Lowest());
		constexpr double MaxValue = static_cast<double>(TNumericLimits<float>::Max());
		Value.Value = static_cast<float>(FMath::Clamp(InValue, MinValue, MaxValue));
	};
	return Accessor;
}
