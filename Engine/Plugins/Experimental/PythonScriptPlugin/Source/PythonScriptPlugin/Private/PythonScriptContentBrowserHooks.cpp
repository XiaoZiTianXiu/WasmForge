// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PythonScriptContentBrowserHooks.h"

#if WITH_EDITOR

namespace PythonScriptContentBrowserHooks
{
	FOnPythonFileEvent& OnPythonFileCreated()
	{
		static FOnPythonFileEvent Delegate;
		return Delegate;
	}

	FOnPythonFileEvent& OnPythonFileRun()
	{
		static FOnPythonFileEvent Delegate;
		return Delegate;
	}
}

#endif	// WITH_EDITOR
