// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"


/**
 * Hello message strings
 */
namespace DisplayClusterHelloMessageStrings
{
	constexpr static const TCHAR* ArgumentsDefaultCategory = TEXT("HC");

	namespace Hello
	{
		constexpr static const TCHAR* Name        = TEXT("Hello");
		constexpr static const TCHAR* TypeRequest = TEXT("Request");
		constexpr static const TCHAR* ArgNodeId   = TEXT("NodeId");
	};
};
