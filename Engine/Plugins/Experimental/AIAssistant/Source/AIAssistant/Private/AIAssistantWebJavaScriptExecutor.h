// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Containers/UnrealString.h"

namespace UE::AIAssistant
{
	// Executes JavaScript in a web browser.
	class IWebJavaScriptExecutor
	{
	public:
		virtual ~IWebJavaScriptExecutor() = default;

		// Execute JavaScript in a web browser without getting the result.
		// Use UAIAssistantWebJavaScriptResultDelegate to get the result of a JavaScript execution
		// in C++.
		virtual void ExecuteJavaScript(const FString& JavaScriptText) = 0;
	};
}