// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ContainersFwd.h"
#include "Delegates/Delegate.h"

class FName;


#if WITH_EDITOR


namespace PythonScriptContentBrowserHooks
{
	/**
	 * @param InFilePath Content Browser internal path of the file, eg "/MyPlugin/Python/my_script.py".
	 * @param InFilename Absolute filesystem path of the file.
	 */
	DECLARE_MULTICAST_DELEGATE_TwoParams(FOnPythonFileEvent, const FName /*InFilePath*/, const FString& /*InFilename*/);

	/** Called after a Python file has been created on disk from the Content Browser. */
	PYTHONSCRIPTPLUGIN_API FOnPythonFileEvent& OnPythonFileCreated();

	/** Called before a Python file is run from the Content Browser, either from its context menu or by opening it. */
	PYTHONSCRIPTPLUGIN_API FOnPythonFileEvent& OnPythonFileRun();
}


#endif	// WITH_EDITOR
