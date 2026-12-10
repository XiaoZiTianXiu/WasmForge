// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Internationalization/CulturePointer.h"

/**
 * Interface for a custom culture.
 * @note See FCulture for the API description.
 */
class ICustomCulture
{
public:
	virtual ~ICustomCulture() = default;

	virtual FCultureRef GetBaseCulture() const = 0;
	virtual FString GetDisplayName() const = 0;
	virtual FString GetEnglishName() const = 0;
	virtual FString GetName() const = 0;
	virtual FString GetNativeName() const = 0;
	virtual FString GetUnrealLegacyThreeLetterISOLanguageName() const = 0;
	virtual FString GetThreeLetterISOLanguageName() const = 0;
	virtual FString GetTwoLetterISOLanguageName() const = 0;
	virtual FString GetNativeLanguage() const = 0;
	virtual FString GetNativeRegion() const = 0;
	virtual FString GetRegion() const = 0;
	virtual FString GetScript() const = 0;
	virtual FString GetVariant() const = 0;
	virtual bool IsRightToLeft() const = 0;
};
