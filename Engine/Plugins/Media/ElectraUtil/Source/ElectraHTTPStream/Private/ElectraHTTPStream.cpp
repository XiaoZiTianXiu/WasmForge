// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ElectraHTTPStream.h"
#include "Generic/GenericElectraHTTPStream.h"

TSharedPtr<IElectraHTTPStream, ESPMode::ThreadSafe> IElectraHTTPStream::Create(const Electra::FParamDict& InOptions)
{
	return FPlatformElectraHTTPStream::Create(InOptions);
}

