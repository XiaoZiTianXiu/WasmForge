// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ISequencerNumericTypeInterface.h"
#include "PropertyHandle.h"

namespace UE::Sequencer
{

int32 FSequencerNumericTypeInterface::GetRelevancyScore(const ISequencer& Sequencer, TSharedPtr<IPropertyHandle> Property) const
{
	if (Property)
	{
		const FString& MetaUIDisplayAsString = Property->GetMetaData(TEXT("UIFrameDisplayAs"));

		const bool bIsDurationProperty = MetaUIDisplayAsString.Contains(TEXT("Duration"), ESearchCase::IgnoreCase);

		// Don't use non-duration intents for duration properties and visa-versa
		if ((Intent == ENumericIntent::Duration) == bIsDurationProperty)
		{
			return 100;
		}
	}

	// By default, prefer position type interfaces.
	return Intent == ENumericIntent::Position ? 10 : 0;
}

} // namespace UE::Sequencer