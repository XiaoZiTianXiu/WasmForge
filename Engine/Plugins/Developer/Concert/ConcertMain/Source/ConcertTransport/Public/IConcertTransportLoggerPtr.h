// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class IConcertTransportLogger;

struct FConcertEndpointContext;

typedef TSharedRef<IConcertTransportLogger, ESPMode::ThreadSafe> IConcertTransportLoggerRef;
typedef TSharedPtr<IConcertTransportLogger, ESPMode::ThreadSafe> IConcertTransportLoggerPtr;

/**
 * Factory function used to create a concrete instance of IConcertTransportLogger.
 */
typedef TFunction<IConcertTransportLoggerRef(const FConcertEndpointContext&)> FConcertTransportLoggerFactory;
