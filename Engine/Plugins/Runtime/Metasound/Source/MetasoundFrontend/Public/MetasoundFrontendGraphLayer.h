// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Algo/Transform.h"
#include "Containers/Array.h"
#include "MetasoundFrontendDocument.h"
#include "UObject/NoExportTypes.h"


#include "MetasoundFrontendGraphLayer.generated.h"


#define UE_API METASOUNDFRONTEND_API

USTRUCT()
struct FMetasoundFrontendGraphLayer
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<FMetasoundFrontendClass> Dependencies;

	UPROPERTY()
	FMetasoundFrontendGraph Graph;

	UPROPERTY()
	TArray<FMetasoundFrontendClassInput> Inputs;

	UPROPERTY()
	TArray<FMetasoundFrontendClassOutput> Outputs;
};

#undef UE_API
