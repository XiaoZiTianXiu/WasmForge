// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Internationalization/LocTesting.h"
#include "Internationalization/ICustomCulture.h"

#if ENABLE_LOC_TESTING

class FLeetCulture : public ICustomCulture
{
public:
	explicit FLeetCulture(const FCultureRef& InInvariantCulture);

	static const FString& StaticGetName();

	//~ ICustomCulture interface
	virtual FCultureRef GetBaseCulture() const override { return InvariantCulture; }
	virtual FString GetDisplayName() const override { return FLeetCulture::StaticGetName(); }
	virtual FString GetEnglishName() const override { return FLeetCulture::StaticGetName(); }
	virtual FString GetName() const override { return FLeetCulture::StaticGetName(); }
	virtual FString GetNativeName() const override { return FLeetCulture::StaticGetName(); }
	virtual FString GetUnrealLegacyThreeLetterISOLanguageName() const override { return TEXT("INT"); }
	virtual FString GetThreeLetterISOLanguageName() const override { return FLeetCulture::StaticGetName(); }
	virtual FString GetTwoLetterISOLanguageName() const override { return FLeetCulture::StaticGetName(); }
	virtual FString GetNativeLanguage() const override { return FLeetCulture::StaticGetName(); }
	virtual FString GetNativeRegion() const override { return FString(); }
	virtual FString GetRegion() const override { return FString(); }
	virtual FString GetScript() const override { return FString(); }
	virtual FString GetVariant() const override { return FString(); }
	virtual bool IsRightToLeft() const override { return false; }

private:
	FCultureRef InvariantCulture;
};

#endif
