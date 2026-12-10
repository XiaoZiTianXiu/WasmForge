// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Internationalization/Text.h"

#define UE_API CAPTUREDATACONVERTER_API

class FCaptureDataConverterError
{
public:

	UE_API explicit FCaptureDataConverterError(TArray<FText> InErrors);
	UE_API ~FCaptureDataConverterError();

	UE_API TArray<FText> GetErrors() const;

private:

	TArray<FText> Errors;
};

#undef UE_API
