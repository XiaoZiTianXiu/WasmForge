// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

enum class EAvaTransitionEditorMode : uint8
{
	/** Simplified view of the State Tree. Core features for most Transition Logic Needs */
	Default,

	/** All the features in State Tree */
	Advanced,

	/** Only Parameters shown */
	Parameter,
};
