// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

/** Menu type available */
enum class ECEEditorClonerMenuType : uint8
{
	/** Enable the cloner */
	Enable = 1 << 0,
	/** Disable the cloner */
	Disable = 1 << 1,
	/** Creates a cloner linked effector */
	CreateEffector = 1 << 2,
	/** Converts cloner to specific mesh */
	Convert = 1 << 3,
	/** Creates a cloner and attaches actors below it */
	CreateCloner = 1 << 4
};