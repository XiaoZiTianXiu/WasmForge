// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

// C5105: macro expansion producing 'defined' has undefined behavior
// however, in all compilers we use, the behavior is as desired
#pragma warning(disable : 5105) 

// Used to allow control flow when direct header compiling to avoid issues with headers
// that typically expect to be included after another header
#ifndef UE_DIRECT_HEADER_COMPILING
	#define UE_DIRECT_HEADER_COMPILING(id) defined __COMPILING_##id
#endif