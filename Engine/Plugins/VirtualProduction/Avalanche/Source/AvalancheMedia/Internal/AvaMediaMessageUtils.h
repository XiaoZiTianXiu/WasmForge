// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

namespace UE::AvaMediaMessageUtils
{
	/**
	 * Some of the message bus bridge have limitations to the size of the messages.
	 * This function returns the current largest message size that can "safely" be sent
	 * through the message bus without causing (known) issues.
	 */
	AVALANCHEMEDIA_API uint32 GetSafeMessageSizeLimit();
}
