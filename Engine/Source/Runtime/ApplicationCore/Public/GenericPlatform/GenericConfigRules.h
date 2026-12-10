// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

DECLARE_LOG_CATEGORY_EXTERN(LogConfigRules, Log, All);

class FGenericConfigRules
{
public:
    /** Parses a rule file based on PredefinedVariables and returns the Variable Map. */
    static APPLICATIONCORE_API TMap<FString, FString> ParseConfigRules(TConstArrayView<uint8> ConfigRulesData, TMap<FString, FString>&& PredefinedVariables);
};
