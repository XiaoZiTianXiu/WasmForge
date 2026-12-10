// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Factories/IRCDefaultValueFactory.h"

/**
 * A specialized default value factory for handling light components.
 */
class FLightIntensityDefaultValueFactory : public IRCDefaultValueFactory
{
public:
	static TSharedRef<IRCDefaultValueFactory> MakeInstance();

	//~ Begin IRCDefaultValueFactory interface
	virtual bool CanResetToDefaultValue(UObject* InObject, const FRCResetToDefaultArgs& InArgs) const override;
	virtual void ResetToDefaultValue(UObject* InObject, FRCResetToDefaultArgs& InArgs) override;
	virtual bool SupportsClass(const UClass* InObjectClass) const override;
	virtual bool SupportsProperty(const FProperty* InProperty) const override;
	//~ End IRCDefaultValueFactory interface
};

class FOverrideMaterialsDefaultValueFactory : public IRCDefaultValueFactory
{
public:
	static TSharedRef<IRCDefaultValueFactory> MakeInstance();

	//~ Begin IRCDefaultValueFactory interface
	virtual bool CanResetToDefaultValue(UObject* InObject, const FRCResetToDefaultArgs& InArgs) const override;
	virtual void ResetToDefaultValue(UObject* InObject, FRCResetToDefaultArgs& InArgs) override;
	virtual bool SupportsClass(const UClass* InObjectClass) const override;
	virtual bool SupportsProperty(const FProperty* InProperty) const override;
	//~ End IRCDefaultValueFactory interface
};