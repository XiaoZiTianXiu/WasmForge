// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Map.h"

enum class EValidatorOptionType
{
	Standard,
	FilePath,
	Invalid
};

class FValidatorOptionsProvider
{
public:
	FValidatorOptionsProvider(const FName& InValidatorId);

	void InitializeValidatorOptions(
		const FString& InOptionName,
		const TMap<FString, FString>& InOptions,
		const FString& InSelectedOption,
		const EValidatorOptionType InOptionType);

	const TMap<FString, TMap<FString, FString>>& GetValidatorOptions() const;
	const TMap<FString, FString>& GetSelectedOptions() const;

	const FString GetSelectedOptionKey(const FString& InOptionName) const;
	const FString GetSelectedOptionValue(const FString& InOptionName) const;
	EValidatorOptionType GetOptionType(const FString& InOptionName) const;

	void SetSelectedOption(const FString& InOptionName, const FString& InOptionValue);
	FString GetUserPrefsKey(const FString& InOptionName) const;

private:
	const FName ValidatorId;
	TMap<FString, TMap<FString, FString>> Options;
	TMap<FString, FString> SelectedOptions;
	TMap<FString, EValidatorOptionType> OptionTypes;
};