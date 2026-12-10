// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

/** Defines edit modes for parameters in the view model. */
enum class ENiagaraParameterEditMode
{
	/** User can edit all aspects include name, type, and value, and can also add and remove. */
	EditAll,
	/** The user can only edit the value of the parameters. */
	EditValueOnly
};