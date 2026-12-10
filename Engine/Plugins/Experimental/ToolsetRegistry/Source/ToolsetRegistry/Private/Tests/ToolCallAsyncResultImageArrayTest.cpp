// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Templates/SharedPointer.h"
#include "ToolsetRegistry/ToolCallAsyncResultImageArray.h"
#include "ToolsetRegistry/ToolsetImage.h"
#include "Tests/ToolCallAsyncResultTest.h"

#if WITH_DEV_AUTOMATION_TESTS

UE_TOOLSET_REGISTRY_TOOL_CALL_ASYNC_RESULT_WITH_VALUE_SPEC(
	ImageArray, UToolCallAsyncResultImageArray, TArray<FToolsetImage>,
	[]() -> TArray<FToolsetImage>
	{
		// Two distinct images so the test would catch a result that drops or reorders entries.
		TArray<FToolsetImage> Images;
		FToolsetImage First;
		First.MimeType = TEXT("image/png");
		First.Data = TEXT("abc123");
		Images.Add(First);
		FToolsetImage Second;
		Second.MimeType = TEXT("image/png");
		Second.Data = TEXT("def456");
		Images.Add(Second);
		return Images;
	},
	[](const TArray<FToolsetImage>& ExpectedValue) -> TSharedPtr<FJsonValue>
	{
		TArray<TSharedPtr<FJsonValue>> JsonImages;
		for (const FToolsetImage& Image : ExpectedValue)
		{
			TSharedRef<FJsonObject> JsonObject = MakeShared<FJsonObject>();
			JsonObject->SetStringField(TEXT("mimeType"), Image.MimeType);
			JsonObject->SetStringField(TEXT("data"), Image.Data);
			JsonImages.Add(MakeShared<FJsonValueObject>(JsonObject));
		}
		return MakeShared<FJsonValueArray>(JsonImages);
	})

#endif  // WITH_DEV_AUTOMATION_TESTS
