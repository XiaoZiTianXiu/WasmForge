// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Channels/IntegerChannelKeyProxy.h"

#include "Channels/MovieSceneIntegerChannel.h"
#include "Channels/MovieSceneChannelHandle.h"

#include "Math/NumericLimits.h"
#include "Math/UnrealMathUtility.h"

#include "HAL/PlatformCrt.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(IntegerChannelKeyProxy)

struct FPropertyChangedEvent;

void UIntegerChannelKeyProxy::Initialize(FKeyHandle InKeyHandle, TMovieSceneChannelHandle<FMovieSceneIntegerChannel> InChannelHandle, TWeakObjectPtr<UMovieSceneSection> InWeakSection)
{
	KeyHandle     = InKeyHandle;
	ChannelHandle = InChannelHandle;
	WeakSection   = InWeakSection;
}

void UIntegerChannelKeyProxy::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	int32 NewValue = Value;

	if (ChannelHandle.GetMetaData() != nullptr && ChannelHandle.GetMetaData()->bInvertValue)
	{
		NewValue = -NewValue;
	}

	Super::PostEditChangeProperty(PropertyChangedEvent);

	OnProxyValueChanged(ChannelHandle, WeakSection.Get(), KeyHandle, NewValue, Time);
}

void UIntegerChannelKeyProxy::UpdateValuesFromRawData()
{
	RefreshCurrentValue(ChannelHandle, KeyHandle, Value, Time);

	if (ChannelHandle.GetMetaData() != nullptr && ChannelHandle.GetMetaData()->bInvertValue)
	{
		Value = -Value;
	}
}

FKeyValueScalarAccessor UIntegerChannelKeyProxy::GetKeyValueAccessor()
{
	FKeyValueScalarAccessor Accessor;
	Accessor.Get = [this]() { return static_cast<double>(Value); };
	Accessor.Set = [this](double InValue)
	{
		// Clamp the lower bound to -Max, so PostEditChangeProperty can negate Value for an inverted channel without overflow
		constexpr double MaxValue = static_cast<double>(TNumericLimits<int32>::Max());
		constexpr double MinValue = -MaxValue;
		Value = static_cast<int32>(FMath::RoundToInt(FMath::Clamp(InValue, MinValue, MaxValue)));
	};
	return Accessor;
}
