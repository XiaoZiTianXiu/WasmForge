// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Features/RecordingFeatures.h"
#include "Features/IModularFeatures.h"

namespace UE::RecordFeatures
{

namespace Private
{

static const FName NameRecorderFeature = TEXT("TakeRecorderRecorderFeature");

} // namespace Private

bool FRecordingFeatures::IsRecorderFeatureAvailable()
{
	return IModularFeatures::Get().IsModularFeatureAvailable(Private::NameRecorderFeature);
}

IRecorderFeature* FRecordingFeatures::GetRecorderFeature()
{
	return IsRecorderFeatureAvailable()
		? &IModularFeatures::Get().GetModularFeature<IRecorderFeature>(Private::NameRecorderFeature)
		: nullptr;
}

} // namespace UE::RecordFeatures
