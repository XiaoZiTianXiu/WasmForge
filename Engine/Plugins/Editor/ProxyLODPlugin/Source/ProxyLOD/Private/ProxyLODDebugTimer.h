// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#pragma once

#include "Misc/ScopedSlowTask.h"
#include "Stats/StatsMisc.h"



#if 0
	#define PROXYLOD_DEBUG_TIMER(name_) SCOPE_LOG_TIME(name_, nullptr)
#else
	#define PROXYLOD_DEBUG_TIMER(name_) (void)name_;
#endif