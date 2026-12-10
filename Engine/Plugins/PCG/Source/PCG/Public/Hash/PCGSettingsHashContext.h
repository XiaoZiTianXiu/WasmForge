// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_EDITOR

#include "Hash/PCGObjectHash.h"

class UPCGSettings;
class UPCGSettingsInterface;
enum class EPCGChangeType : uint32;

class FPCGSettingsHashContext : public FPCGObjectHashContext
{
public:
	FPCGSettingsHashContext(UPCGSettingsInterface* InSettings);
	virtual ~FPCGSettingsHashContext();

	static FPCGObjectHashContext* MakeInstance(UObject* InObject);

protected:
	void OnSettingsChanged(UPCGSettings* InSettings, EPCGChangeType ChangeType);
};

class FPCGSettingsHashPolicy : public FPCGObjectHashPolicyPCGNoHash
{
public:
	using Super = FPCGObjectHashPolicyPCGNoHash;

	FPCGSettingsHashPolicy() = default;

	virtual bool ShouldHashProperty(const UObject* InObject, const FProperty* InProperty) const override;
};

#endif // WITH_EDITOR