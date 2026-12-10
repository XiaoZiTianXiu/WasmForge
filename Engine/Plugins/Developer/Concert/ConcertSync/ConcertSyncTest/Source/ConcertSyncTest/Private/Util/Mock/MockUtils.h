// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/AssertionMacros.h"

namespace UE::ConcertSyncTests
{
	// Utility functions used to detect when a non-mocked function is called, so that we can mock it properly when required.
	template<typename T> T NotMocked(T Ret) { check(false); return Ret; }
	template<typename T> T NotMocked()      { check(false); return T(); }
}