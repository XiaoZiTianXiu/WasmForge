// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "UObject/NameTypes.h"

class UMetaSoundNodeClassSearchAsyncResult;

namespace Metasound::Editor::NodeClass
{
	/** Search arguments, held until the listing settles. */
	struct FSearchArgs
	{
		FString Pattern;
		TArray<FString> Inputs;
		TArray<FString> Outputs;
		bool bIncludeNonAddable = false;
		int32 MaxResults = 0;
		int32 FirstResult = 0;
		int32 MaxPerGroup = 0;
	};

	/** Completes before return if the listing is ready, else on a later tick. */
	UMetaSoundNodeClassSearchAsyncResult* StartSearch(FSearchArgs&& Args);

	/**
	 * Segment text, empty for none. "None" reads as a real name, and every variantless class would
	 * match "one".
	 */
	FString SegmentName(FName Segment);
}
