// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "Chaos/ChaosDebugName.h"
#include "CoreTypes.h"

namespace Chaos
{
	TSharedPtr<FString, ESPMode::ThreadSafe> FSharedDebugName::DefaultName = TSharedPtr<FString, ESPMode::ThreadSafe>(new FString(TEXT("NoName")));
}