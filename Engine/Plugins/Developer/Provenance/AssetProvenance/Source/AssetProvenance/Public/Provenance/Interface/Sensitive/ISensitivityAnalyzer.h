// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"

struct FInstancedStruct;

namespace UE::AssetProvenance
{
struct FPrompt;

/** Adds to what the project settings and the recording marks make sensitive. It can only add. */
class ISensitivityAnalyzer
{
public:

	/** @return True to treat the prompt as sensitive. False leaves the decision to the marks and the settings. */
	virtual bool IsSensitivePrompt(const FPrompt& InPrompt) const = 0;

	/**
	 * @param InIdentifier The identifier the data was recorded under.
	 * @return True to treat the data as sensitive. False leaves the decision to the marks and the settings.
	 */
	virtual bool IsSensitiveCustomData(const FString& InIdentifier, const FInstancedStruct& InData) const = 0;

	virtual ~ISensitivityAnalyzer() = default;
};
}
