// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"

namespace UE::NDIMedia
{
	/**
	 * Returns the full NDI name of a source, "MACHINE (Stream)", which receivers connect to.
	 * "localhost (Stream)" names that stream on this machine, and so does a name without the machine part, such as "Stream".
	 * A name with the "MACHINE (Stream)" form, ending in a space and a parenthesized part, is returned as is, so a stream on
	 * this machine whose own name has that form, such as "Camera (B)", is written "localhost (Camera (B))".
	 */
	FString GetFullSourceName(const FString& InSourceName);

	/** Returns the full NDI name of a source as above, with InMachineName as the name of this machine. */
	FString GetFullSourceName(const FString& InSourceName, const FString& InMachineName);

	/** Returns "localhost (Stream)" for the full name of a source on this machine, "MACHINE (Stream)", or an empty string otherwise. */
	FString GetLocalSourceName(const FString& InFullSourceName);

	/** Returns the local name of a source as above, with InMachineName as the name of this machine. */
	FString GetLocalSourceName(const FString& InFullSourceName, const FString& InMachineName);

	/**
	 * Returns the machine part the NDI runtime gives the names of this machine's sources, which can differ from the computer
	 * name, for example by including a domain. Returns the computer name if the runtime isn't loaded or can't tell.
	 */
	FString GetLocalMachineName();
}
