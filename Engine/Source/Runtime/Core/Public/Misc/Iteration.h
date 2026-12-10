// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

/** Enum that can be used as an explicit result for iterations. E.g. as the return value of visitor functions. */
enum class EIteration
{
	/** The loop should be stopped. */
	Break,

	/** The loop should continue. */
	Continue,
};
