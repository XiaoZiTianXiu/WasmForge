// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include <StylusInputInstance.h>
#include <Templates/SharedPointer.h>

class SWindow;

namespace UE::StylusInput
{
	/**
	 * Creates a stylus input instance for a given window.
	 * Any call to this function that returns a valid instance pointer should have a corresponding call to @see #ReleaseInstance.
	 *
	 * @param Window The window the stylus input is mapped to.
	 * @returns The stylus input instance for the given window or a nullptr if no valid interface is available or the instance could not be initialized.
	 */
	STYLUSINPUT_API IStylusInputInstance* CreateInstance(SWindow& Window);

	/**
	 * Creates a stylus input instance for a given window and a requested interface.
	 * Any call to this function that returns a valid instance pointer should have a corresponding call to @see #ReleaseInstance.
	 *
	 * @param Window The window the stylus input is mapped to.
	 * @param Interface Request a specific interface to be used for handling stylus input.
	 * @param bRequestedInterfaceOnly Only use the requested stylus input interface, and return nullptr if this interface is not available.
	 * @returns The stylus input instance for the given window or a nullptr if no valid interface is available or the instance could not be initialized.
	 */
	STYLUSINPUT_API IStylusInputInstance* CreateInstance(SWindow& Window, FName Interface, bool bRequestedInterfaceOnly);

	/**
	 * Releases any resources held for the given stylus input instance.
	 * This function should be called for any corresponding successful call to @see #CreateInstance, e.g. when stylus input is no longer needed or the window
	 * related to the instance is destroyed.
	 *
	 * @param Instance The stylus input instance to be released.
	 * @returns True if the given instance is not a nullptr and was successfully released. 
	 */
	STYLUSINPUT_API bool ReleaseInstance(IStylusInputInstance* Instance);
}
