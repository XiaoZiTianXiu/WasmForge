// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Bindings/ImplicitConverters/MVVMImplicitConverter.h"

/**
 * For converting between numeric types
 */
class FMVVMNumericImplicitConverter : public FMVVMImplicitConverter
{
public:
	virtual bool CanConvertImplicitly(const FProperty* Source, const FProperty* Destination) override;
	virtual void ConvertImplicitly(const FProperty* Source, const FProperty* Destination, void* Data) override;
};
