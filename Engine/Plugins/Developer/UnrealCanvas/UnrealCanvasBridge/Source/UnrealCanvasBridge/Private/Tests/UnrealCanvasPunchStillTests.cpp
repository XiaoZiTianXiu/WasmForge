// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/PlatformTime.h"
#include "HolePunch/UnrealCanvasPunchFraming.h"
#include "HolePunch/UnrealCanvasPunchStill.h"
#include "Misc/App.h"
#include "Misc/Base64.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Tests/AutomationCommon.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasPunchStillRequestTest,
	"UnrealCanvas.HolePunch.Still.Request",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasPunchStillRequestTest::RunTest(const FString& Parameters)
{
	FUnrealCanvasPunchStillRequest Request;
	TestTrue(TEXT("A marker's fields parse"), FUnrealCanvasPunchStillRequest::Parse(
		TEXT("{\"view\":\"mesh\",\"file\":\"C:/Storage/blobs/ab/ab.glb\",\"hash\":\"ABCD\",\"recenter\":true,\"w\":300,\"h\":200}"), Request));
	TestEqual(TEXT("The view"), Request.View, FString(TEXT("mesh")));
	TestEqual(TEXT("The hash is lowercase, as cache keys are"), Request.Hash, FString(TEXT("abcd")));
	TestTrue(TEXT("Center mesh at ground"), Request.bRecenter);
	TestEqual(TEXT("The size asked for"), Request.Size, FIntPoint(300, 200));
	const FString Key = Request.GetKey();

	TestTrue(TEXT("A large picture parses"), FUnrealCanvasPunchStillRequest::Parse(
		TEXT("{\"view\":\"splat\",\"file\":\"C:/Storage/blobs/cd/cd.ply\",\"w\":4096,\"h\":1024}"), Request));
	TestEqual(TEXT("A large picture shrinks to the longest side and keeps its shape"), Request.Size, FIntPoint(1024, 256));
	TestNotEqual(TEXT("Another request has another key"), Request.GetKey(), Key);

	TestTrue(TEXT("A strip parses"), FUnrealCanvasPunchStillRequest::Parse(
		TEXT("{\"view\":\"mesh\",\"file\":\"a.glb\",\"w\":2000,\"h\":1}"), Request));
	TestEqual(TEXT("A strip keeps the shortest side"), Request.Size, FIntPoint(1024, UE::UnrealCanvas::PunchStill::MinSize));

	TestTrue(TEXT("No size parses"), FUnrealCanvasPunchStillRequest::Parse(TEXT("{\"view\":\"mesh\",\"file\":\"a.glb\"}"), Request));
	TestEqual(TEXT("No size: the default"), Request.Size, FIntPoint(512, 512));
	TestFalse(TEXT("No recenter: off"), Request.bRecenter);
	TestFalse(TEXT("No light: the profile's"), Request.Light.IsSet());
	const FString ProfileLitKey = Request.GetKey();

	TestTrue(TEXT("A lit request parses"), FUnrealCanvasPunchStillRequest::Parse(
		TEXT("{\"view\":\"mesh\",\"file\":\"a.glb\",\"light\":{\"intensity\":4,\"yaw\":30,\"pitch\":-20,\"floor\":false}}"), Request));
	if (TestTrue(TEXT("The page's light is taken"), Request.Light.IsSet()))
	{
		TestEqual(TEXT("Its intensity"), Request.Light->Key.Intensity, 4.0f);
		TestFalse(TEXT("Its floor"), Request.Light->bFloor);
	}
	TestNotEqual(TEXT("A still in another light has another key"), Request.GetKey(), ProfileLitKey);

	TestFalse(TEXT("No file names no content"), FUnrealCanvasPunchStillRequest::Parse(TEXT("{\"view\":\"mesh\"}"), Request));
	TestFalse(TEXT("No view names no content"), FUnrealCanvasPunchStillRequest::Parse(TEXT("{\"file\":\"a.glb\"}"), Request));
	TestFalse(TEXT("Not JSON"), FUnrealCanvasPunchStillRequest::Parse(TEXT("mesh"), Request));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasPunchStillRenderTest,
	"UnrealCanvas.HolePunch.Still.Render",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasPunchStillRenderTest::RunTest(const FString& Parameters)
{
	if (!FApp::CanEverRender())
	{
		AddInfo(TEXT("Skipped: this process does not render."));
		return true;
	}

	// An engine mesh by reference: the whole path but the conversion, which needs an artifact on disk.
	FUnrealCanvasPunchStillRequest Request;
	Request.View = TEXT("uasset");
	Request.File = TEXT("/Engine/EditorMeshes/EditorShaderBall.EditorShaderBall");
	Request.Size = FIntPoint(256, 128);
	const TSharedRef<TOptional<FString>> Result = MakeShared<TOptional<FString>>();
	UE::UnrealCanvas::PunchStill::Render(Request, [Result](const FString& Json) { *Result = Json; });

	const double StartedAt = FPlatformTime::Seconds();
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Result, StartedAt]() -> bool
	{
		if (!Result->IsSet())
		{
			if (FPlatformTime::Seconds() - StartedAt > 60.0)
			{
				AddError(TEXT("No still after 60 s"));
				return true;
			}
			return false;
		}
		TSharedPtr<FJsonObject> Answer;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Result->GetValue());
		if (!FJsonSerializer::Deserialize(Reader, Answer) || !Answer.IsValid())
		{
			AddError(TEXT("The answer is not a JSON object"));
			return true;
		}
		FString Error;
		if (Answer->TryGetStringField(TEXT("error"), Error))
		{
			AddError(FString::Printf(TEXT("The still failed: %s"), *Error));
			return true;
		}
		FString Image;
		const FString JpegPrefix = TEXT("data:image/jpeg;base64,");
		if (TestTrue(TEXT("The still is a JPEG data URL"), Answer->TryGetStringField(TEXT("image"), Image) && Image.StartsWith(JpegPrefix)))
		{
			TArray<uint8> Jpeg;
			if (TestTrue(TEXT("The still holds a picture"), FBase64::Decode(Image.RightChop(JpegPrefix.Len()), Jpeg) && Jpeg.Num() > 0))
			{
				// Kept for a look at what the punch's first view renders.
				const FString Path = FPaths::AutomationTransientDir() / TEXT("UnrealCanvasPunchStill.jpg");
				FFileHelper::SaveArrayToFile(Jpeg, *Path);
				AddInfo(FString::Printf(TEXT("Still saved to %s"), *FPaths::ConvertRelativePathToFull(Path)));
			}
		}

		const TSharedPtr<FJsonObject>* Camera = nullptr;
		if (!Answer->TryGetObjectField(TEXT("camera"), Camera) || Camera == nullptr || !Camera->IsValid())
		{
			AddError(TEXT("The answer carries no camera"));
			return true;
		}
		TestTrue(TEXT("The camera has a location and a pivot"), (*Camera)->HasField(TEXT("loc")) && (*Camera)->HasField(TEXT("look")));
		const TArray<TSharedPtr<FJsonValue>>* Rotation = nullptr;
		if (!(*Camera)->TryGetArrayField(TEXT("rot"), Rotation) || Rotation == nullptr || Rotation->Num() != 3)
		{
			AddError(TEXT("The camera has no rotation"));
			return true;
		}
		// A mesh is first seen from the front, as the punch first shows it.
		TestEqual(TEXT("Pitch"), (*Rotation)[0]->AsNumber(), double(UE::UnrealCanvas::PunchFraming::FrontView.Pitch), 0.01);
		TestEqual(TEXT("Yaw"), (*Rotation)[1]->AsNumber(), double(UE::UnrealCanvas::PunchFraming::FrontView.Yaw), 0.01);
		return true;
	}));
	return true;
}

#endif // WITH_AUTOMATION_TESTS
