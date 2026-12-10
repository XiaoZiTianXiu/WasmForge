// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

/**
 * Compile-time gates for server-only / client-only code paths.
 *
 * WITH_SERVER_CODE is engine-defined: 1 for all builds except client-only.
 * UE_SERVER is engine-defined: 1 for dedicated-server builds.
 */

#ifndef UE_REPLICATION_COMPILE_SERVER_CODE
	#if WITH_SERVER_CODE
		#define UE_REPLICATION_COMPILE_SERVER_CODE 1
	#else
		#define UE_REPLICATION_COMPILE_SERVER_CODE 0
	#endif
#endif

#ifndef UE_REPLICATION_COMPILE_CLIENT_CODE
	#include "Misc/Build.h"
	#if !UE_SERVER
		#define UE_REPLICATION_COMPILE_CLIENT_CODE 1
	#else
		#define UE_REPLICATION_COMPILE_CLIENT_CODE 0
	#endif
#endif
