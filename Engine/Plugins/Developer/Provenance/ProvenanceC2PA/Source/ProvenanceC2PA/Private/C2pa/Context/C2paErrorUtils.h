// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_C2PA

#include "Containers/UnrealString.h"

namespace UE::ProvenanceC2PA::C2paErrorUtils
{
/**
 * Reports the last error the library recorded, taking ownership of the string it hands back.
 *
 * The library keeps one error per thread and clears it here, so call this once per failure and log what it returns.
 * @return A message fit for a log line. Never empty, even when the library recorded nothing.
 */
FString ConsumeLastError();
}

#endif // WITH_C2PA
