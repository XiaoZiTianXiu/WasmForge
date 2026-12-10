// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class FConcertLocalIdentifierTable;

typedef TSharedRef<FConcertLocalIdentifierTable, ESPMode::ThreadSafe> FConcertLocalIdentifierTableRef;
typedef TSharedPtr<FConcertLocalIdentifierTable, ESPMode::ThreadSafe> FConcertLocalIdentifierTablePtr;
typedef TSharedRef<const FConcertLocalIdentifierTable, ESPMode::ThreadSafe> FConcertLocalIdentifierTableConstRef;
typedef TSharedPtr<const FConcertLocalIdentifierTable, ESPMode::ThreadSafe> FConcertLocalIdentifierTableConstPtr;
