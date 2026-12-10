// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Templates/SharedPointer.h"
#include "ParameterDictionary.h"

#define UE_API ELECTRAHTTPSTREAM_API

class IElectraHTTPStream;

class FPlatformElectraHTTPStreamGeneric
{
public:
	static UE_API void Startup();
	static UE_API void Shutdown();
	static UE_API TSharedPtr<IElectraHTTPStream, ESPMode::ThreadSafe> Create(const Electra::FParamDict& InOptions);
};

typedef FPlatformElectraHTTPStreamGeneric FPlatformElectraHTTPStream;

#undef UE_API
