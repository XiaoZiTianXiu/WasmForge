// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

namespace UE::ConcertSyncCore
{
	/**
	 * A sequence ID is associated with every update made to a replicated object.
	 * Every time a replicated change is sent, the ID is incremented by the original data source.
	 * This is used primarily for tracing object replication performance.
	 */
	using FSequenceId = uint32;
}