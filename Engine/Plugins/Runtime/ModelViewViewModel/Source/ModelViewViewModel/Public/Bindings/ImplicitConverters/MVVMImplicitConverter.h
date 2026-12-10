// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

class FProperty;

/**
 * Base class to support converting between simple types in MVVM bindings without the need for a conversion function
 */
class FMVVMImplicitConverter
{
public:
	FMVVMImplicitConverter() = default;
	virtual ~FMVVMImplicitConverter() = default;
	
	virtual bool CanConvertImplicitly(const FProperty* Source, const FProperty* Destination) = 0;
	virtual void ConvertImplicitly(const FProperty* Source, const FProperty* Destination, void* Data) = 0;
};
