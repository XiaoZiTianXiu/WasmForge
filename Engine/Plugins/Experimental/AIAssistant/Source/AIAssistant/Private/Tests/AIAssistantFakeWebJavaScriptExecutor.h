// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"

#include "AIAssistantWebJavaScriptExecutor.h"

namespace UE::AIAssistant
{
	// Executes JavaScript in a web browser.
	struct FFakeWebJavaScriptExecutor : public IWebJavaScriptExecutor
	{	
		virtual ~FFakeWebJavaScriptExecutor() = default;

		void ExecuteJavaScript(const FString& JavaScriptText) override
		{
			ExecutedJavaScriptText.Add(JavaScriptText);
		}

		TArray<FString> ExecutedJavaScriptText;
	};
}