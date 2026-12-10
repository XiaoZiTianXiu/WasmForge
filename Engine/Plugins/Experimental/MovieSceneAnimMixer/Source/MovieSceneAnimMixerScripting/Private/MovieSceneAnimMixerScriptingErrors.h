// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"

namespace UE::MovieSceneAnimMixerScripting::Private
{
	/**
	 * Reports a scripting failure on the executing script frame, or logs it as a script error when no
	 * script is running. Does not unwind: callers must return immediately afterwards.
	 */
	void RaiseScriptError(const FString& Message);
}
