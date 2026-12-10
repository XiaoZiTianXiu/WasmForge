// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Containers/Set.h"
#include "Containers/UnrealString.h"

enum class EBuildConfiguration : uint8;
enum class ELocalizationLoadFlags : uint8;

/** Cache of enabled/disabled cultures loaded from config data */
class FCultureFilter
{
public:
	/** Construct a culture filter based on the current build config and target, optionally filtering any loaded cultures against the set of available cultures */
	CORE_API explicit FCultureFilter(const TSet<FString>* AvailableCultures = nullptr);

	/** Construct a culture filter based on the given build config and target, optionally filtering any loaded cultures against the set of available cultures */
	CORE_API FCultureFilter(const EBuildConfiguration BuildConfig, const ELocalizationLoadFlags TargetFlags, const TSet<FString>* AvailableCultures = nullptr);

	/** Does the given culture pass this filter? */
	CORE_API bool IsCultureAllowed(const FString& Culture) const;

private:
	void Init(const EBuildConfiguration BuildConfig, const ELocalizationLoadFlags TargetFlags, const TSet<FString>* AvailableCultures);

	TSet<FString> EnabledCultures;
	TSet<FString> DisabledCultures;
};
