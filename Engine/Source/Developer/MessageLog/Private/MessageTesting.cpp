// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "HAL/IConsoleManager.h"
#include "Logging/MessageLog.h" 

static void TestMessages()
{
	FMessageLog PIELogger = FMessageLog(FName("SlateStyleLog"));
	PIELogger.Message(EMessageSeverity::Type::Warning, FText::FromString("This is a Warning Message"));
	PIELogger.Message(EMessageSeverity::Type::Error, FText::FromString("This is an Error Message"));
	PIELogger.Message(EMessageSeverity::Type::Info, FText::FromString("This is an Info Message"));
}

FAutoConsoleCommand TestMessageLogCommand(TEXT("Slate.TestMessageLog"), TEXT(""), FConsoleCommandDelegate::CreateStatic(&TestMessages));