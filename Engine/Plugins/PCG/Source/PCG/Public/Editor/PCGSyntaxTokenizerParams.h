// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_EDITOR
#include "CoreMinimal.h"

/** Parameters to create a PCG syntax tokenizer. */
struct FPCGSyntaxTokenizerParams
{
	TArray<FString> AdditionalKeywords;
};
#endif
