// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Logging/LogMacros.h"


/** Log category for the AvfMedia module. */
DECLARE_LOG_CATEGORY_EXTERN(LogAvfMedia, Log, All);


#if PLATFORM_MAC
	#define AVF_GAME_THREAD_BLOCK 
	#define AVF_GAME_THREAD_RETURN 
	#define AVF_GAME_THREAD_CALL(Block)	GameThreadCall(Block, false)
#else
	#define AVF_GAME_THREAD_BLOCK bool(void)
	#define AVF_GAME_THREAD_RETURN return true
	#define AVF_GAME_THREAD_CALL(Block) \
			[FAppleAsyncTask CreateTaskWithBlock: \
				Block	\
			]
#endif
