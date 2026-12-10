// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RCTypeHandler.h"

class FRCFloatHandler : public FRCTypeHandler
{
public:
	virtual void Apply(const bool& InValue, URCVirtualPropertyBase* InVirtualProperty) override;
	virtual void Apply(const uint8& InValue, URCVirtualPropertyBase* InVirtualProperty) override;
	virtual void Apply(const double& InValue, URCVirtualPropertyBase* InVirtualProperty) override;
	virtual void Apply(const float& InValue, URCVirtualPropertyBase* InVirtualProperty) override;
	virtual void Apply(const int32& InValue, URCVirtualPropertyBase* InVirtualProperty) override;
	virtual void Apply(const int64& InValue, URCVirtualPropertyBase* InVirtualProperty) override;
	virtual void Apply(const FName& InValue, URCVirtualPropertyBase* InVirtualProperty) override;
	virtual void Apply(const FString& InValue, URCVirtualPropertyBase* InVirtualProperty) override;
	virtual void Apply(const FText& InValue, URCVirtualPropertyBase* InVirtualProperty) override;

protected:
	static void UpdateValue(URCVirtualPropertyBase* InVirtualProperty, const float InValue);
	~FRCFloatHandler() = default;
};
