// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

namespace UE::ConcertSyncCore { class FActivityDependencyGraph; }

class FConcertSyncSessionDatabase;

namespace UE::ConcertSyncCore
{
	/**
	 * Builds a dependency graph from the given session database.
	 */
	CONCERTSYNCCORE_API FActivityDependencyGraph BuildDependencyGraphFrom(const FConcertSyncSessionDatabase& SessionDatabase);
}
