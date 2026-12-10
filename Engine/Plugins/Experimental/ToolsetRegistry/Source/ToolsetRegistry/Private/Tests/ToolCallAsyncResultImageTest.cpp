// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Templates/SharedPointer.h"
#include "ToolsetRegistry/ToolCallAsyncResultImage.h"
#include "ToolsetRegistry/ToolsetImage.h"
#include "Tests/ToolCallAsyncResultTest.h"

#if WITH_DEV_AUTOMATION_TESTS

UE_TOOLSET_REGISTRY_TOOL_CALL_ASYNC_RESULT_WITH_VALUE_SPEC(
	Image, UToolCallAsyncResultImage, FToolsetImage,
	[]() -> FToolsetImage
	{
		FToolsetImage Image;
		Image.MimeType = TEXT("image/png");
		Image.Data = TEXT("abc123");
		return Image;
	},
	[](const FToolsetImage& ExpectedValue) -> TSharedPtr<FJsonValue>
	{
		TSharedRef<FJsonObject> JsonObject = MakeShared<FJsonObject>();
		JsonObject->SetStringField(TEXT("mimeType"), ExpectedValue.MimeType);
		JsonObject->SetStringField(TEXT("data"), ExpectedValue.Data);
		return MakeShared<FJsonValueObject>(JsonObject);
	})

#endif  // WITH_DEV_AUTOMATION_TESTS
