// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/NameTypes.h"
#include "UObject/SoftObjectPtr.h"
#include "AvaSequenceDirectorShared.generated.h"

class UAvaSequence;

USTRUCT()
struct FAvaSequenceInfo
{
	GENERATED_BODY()

	UPROPERTY()
	FName SequenceName;

	UPROPERTY()
	TSoftObjectPtr<UAvaSequence> Sequence;
};
