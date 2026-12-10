// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Containers/Array.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Templates/SharedPointer.h"
#include "ToolsetRegistry/ToolCallAsyncResultImages.h"
#include "ToolsetRegistry/ToolsetImage.h"
#include "Tests/ToolCallAsyncResultTest.h"

#if WITH_DEV_AUTOMATION_TESTS

UE_TOOLSET_REGISTRY_TOOL_CALL_ASYNC_RESULT_WITH_VALUE_SPEC(
    RenderedImages, UToolCallAsyncResultImages, TArray<FToolsetImage>,
    []() -> TArray<FToolsetImage>
    {
        FToolsetImage Image;
        Image.MimeType = TEXT("image/png");
        Image.Data = TEXT("abc123");
        Image.CameraPosition = FVector(100.f, 200.f, 300.f);
        Image.CameraRotation = FRotator(10.f, 20.f, 0.f);
        return TArray<FToolsetImage>{Image};
    },
    [](const TArray<FToolsetImage>& ExpectedValue) -> TSharedPtr<FJsonValue>
    {
        TArray<TSharedPtr<FJsonValue>> JsonImages;
        for (const FToolsetImage& Img : ExpectedValue)
        {
            TSharedRef<FJsonObject> JsonObject = MakeShared<FJsonObject>();
            JsonObject->SetStringField(TEXT("mimeType"), Img.MimeType);
            JsonObject->SetStringField(TEXT("data"), Img.Data);

            if (Img.CameraPosition.IsSet())
            {
                TSharedRef<FJsonObject> CamPos = MakeShared<FJsonObject>();
                CamPos->SetNumberField(TEXT("x"), Img.CameraPosition.GetValue().X);
                CamPos->SetNumberField(TEXT("y"), Img.CameraPosition.GetValue().Y);
                CamPos->SetNumberField(TEXT("z"), Img.CameraPosition.GetValue().Z);
                JsonObject->SetObjectField(TEXT("cameraPosition"), CamPos);
            }

            if (Img.CameraRotation.IsSet())
            {
                TSharedRef<FJsonObject> CamRot = MakeShared<FJsonObject>();
                CamRot->SetNumberField(TEXT("pitch"), Img.CameraRotation.GetValue().Pitch);
                CamRot->SetNumberField(TEXT("yaw"),   Img.CameraRotation.GetValue().Yaw);
                CamRot->SetNumberField(TEXT("roll"),  Img.CameraRotation.GetValue().Roll);
                JsonObject->SetObjectField(TEXT("cameraRotation"), CamRot);
            }

            JsonImages.Add(MakeShared<FJsonValueObject>(JsonObject));
        }
        return MakeShared<FJsonValueArray>(JsonImages);
    })

#endif  // WITH_DEV_AUTOMATION_TESTS
