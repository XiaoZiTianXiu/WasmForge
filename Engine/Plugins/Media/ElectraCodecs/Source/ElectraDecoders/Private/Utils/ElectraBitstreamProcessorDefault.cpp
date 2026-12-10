// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Utils/ElectraBitstreamProcessorDefault.h"


/*
class FElectraDecoderBitstreamProcessorDefault::FImpl
{
public:
};
*/

FElectraDecoderBitstreamProcessorDefault::~FElectraDecoderBitstreamProcessorDefault()
{
}

FElectraDecoderBitstreamProcessorDefault::FElectraDecoderBitstreamProcessorDefault()
{
//	Impl = MakePimpl<FImpl>();
}

bool FElectraDecoderBitstreamProcessorDefault::WillModifyBitstreamInPlace()
{
	return false;
}

void FElectraDecoderBitstreamProcessorDefault::Clear()
{
}

IElectraDecoderBitstreamProcessor::EProcessResult FElectraDecoderBitstreamProcessorDefault::ProcessInputForDecoding(TSharedPtr<IElectraDecoderBitstreamInfo, ESPMode::ThreadSafe>& OutBSI, FElectraDecoderInputAccessUnit& InOutAccessUnit, const TMap<FString, FVariant>& InAccessUnitSidebandData)
{
	InOutAccessUnit.Flags |= EElectraDecoderFlags::InputIsProcessed;
	return EProcessResult::Ok;
}

void FElectraDecoderBitstreamProcessorDefault::SetPropertiesOnOutput(TMap<FString, FVariant>& InOutProperties, TSharedPtr<IElectraDecoderBitstreamInfo, ESPMode::ThreadSafe> InBSI)
{
}

FString FElectraDecoderBitstreamProcessorDefault::GetLastError()
{
	return FString();
}
