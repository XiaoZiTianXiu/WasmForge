// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AvaSequenceDirectorShared.h"
#include "Containers/Array.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "UObject/Package.h"
#include "AvaSequenceDirectorGeneratedClass.generated.h"

class UAvaSequenceDirector;

UCLASS(MinimalAPI)
class UAvaSequenceDirectorGeneratedClass : public UBlueprintGeneratedClass
{
	GENERATED_BODY()

public:
	void UpdateProperties(UAvaSequenceDirector* InDirector);

	UPROPERTY()
	TArray<FAvaSequenceInfo> SequenceInfos;
};
