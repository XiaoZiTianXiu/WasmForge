// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS

#include "Dom/JsonObject.h"
#include "UnrealCanvasViewportCameraTools.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace UE::UnrealCanvasBridge::Tests::ViewportCamera
{
	using namespace UE::UnrealCanvasBridge::ViewportCamera;

	TSharedPtr<FJsonObject> Json(const TCHAR* Text)
	{
		TSharedPtr<FJsonObject> Object;
		FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Object);
		return Object;
	}

	/** ParseCameraRequest's reason for Text, empty when it takes it. */
	FString Refusal(const TCHAR* Text)
	{
		FCameraRequest Request;
		FString Error;
		ParseCameraRequest(*Json(Text), Request, Error);
		return Error;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasViewportCameraRequestPartial,
	"UnrealCanvas.ViewportCamera.Request.Partial",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasViewportCameraRequestPartial::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::Tests::ViewportCamera;

	FCameraRequest Request;
	FString Error;
	const bool bParsed = ParseCameraRequest(*Json(TEXT("{\"transform\": {\"location\": {\"z\": 120}, \"rotation\": {\"yaw\": 90}}}")), Request, Error);
	TestTrue(TEXT("a transform naming some axes is taken"), bParsed && Error.IsEmpty());
	TestTrue(TEXT("it names a pose"), Request.HasPose());
	TestFalse(TEXT("and no field of view"), Request.FieldOfView.IsSet());

	FVector Location(1.0, 2.0, 3.0);
	FRotator Rotation(5.0, 6.0, 7.0);
	ApplyCameraRequest(Request, Location, Rotation);
	TestEqual(TEXT("each location axis left out keeps its value"), Location, FVector(1.0, 2.0, 120.0));
	TestEqual(TEXT("each rotation axis left out keeps its value"), Rotation, FRotator(5.0, 90.0, 7.0));

	ParseCameraRequest(*Json(TEXT("{\"intrinsics\": {\"fov_h\": 2.3, \"fov_v\": 1.3}}")), Request, Error);
	TestFalse(TEXT("a field of view alone names no pose"), Request.HasPose());
	TestEqual(TEXT("a long lens's field of view is read as it is"), Request.FieldOfView.Get(0.0), 2.3);

	ParseCameraRequest(*Json(TEXT("{\"transform\": {\"location\": {\"x\": 1}}, \"intrinsics\": {\"fov_h\": 0}}")), Request, Error);
	TestFalse(TEXT("a field of view of 0, as a Camera pin without one carries, names none"), Request.FieldOfView.IsSet());
	TestTrue(TEXT("the transform beside it is still read"), Request.X.IsSet());

	ParseCameraRequest(*Json(TEXT("{\"transform\": {\"location\": {\"x\": 9}}}")), Request, Error);
	ParseCameraRequest(*Json(TEXT("{\"level\": \"/Game/Maps/Main\", \"platform\": \"\", \"pilot\": null}")), Request, Error);
	TestFalse(TEXT("a request starts empty, and a read camera's level, platform and pilot are no part of where to move"),
		Request.HasPose() || Request.FieldOfView.IsSet());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasViewportCameraRequestMalformed,
	"UnrealCanvas.ViewportCamera.Request.Malformed",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasViewportCameraRequestMalformed::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::Tests::ViewportCamera;

	TestEqual(TEXT("transform"), Refusal(TEXT("{\"transform\": []}")), FString(TEXT("transform must be an object with location and/or rotation.")));
	TestEqual(TEXT("location"), Refusal(TEXT("{\"transform\": {\"location\": 5}}")), FString(TEXT("transform.location must be an object with x, y, z.")));
	TestEqual(TEXT("rotation"), Refusal(TEXT("{\"transform\": {\"rotation\": \"up\"}}")), FString(TEXT("transform.rotation must be an object with pitch, yaw, roll.")));
	TestEqual(TEXT("an axis"), Refusal(TEXT("{\"transform\": {\"location\": {\"x\": \"1\"}}}")), FString(TEXT("transform.location.x must be a finite number.")));
	TestEqual(TEXT("intrinsics"), Refusal(TEXT("{\"intrinsics\": 60}")), FString(TEXT("intrinsics must be an object such as {\"fov_h\": 60}.")));
	TestEqual(TEXT("fov_h"), Refusal(TEXT("{\"intrinsics\": {\"fov_h\": true}}")), FString(TEXT("intrinsics.fov_h must be a finite number.")));
	TestEqual(TEXT("null parts are left out"), Refusal(TEXT("{\"transform\": {\"location\": null, \"rotation\": {\"roll\": null}}, \"intrinsics\": null}")), FString());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasViewportCameraFieldOfViewRange,
	"UnrealCanvas.ViewportCamera.FieldOfViewRange",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasViewportCameraFieldOfViewRange::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::Tests::ViewportCamera;

	const FString ViewportRange(TEXT("The viewport's own field of view must be 5 to 170 degrees."));
	TestTrue(TEXT("the viewport's own lens takes 5"), FieldOfViewRefusal(5.0, ELens::Viewport).IsEmpty());
	TestTrue(TEXT("and 170"), FieldOfViewRefusal(170.0, ELens::Viewport).IsEmpty());
	TestEqual(TEXT("but not a long lens's 2.3"), FieldOfViewRefusal(2.3, ELens::Viewport), ViewportRange);
	TestEqual(TEXT("nor 175"), FieldOfViewRefusal(175.0, ELens::Viewport), ViewportRange);

	const FString CameraRange(TEXT("A camera's field of view must be above 0 and below 180 degrees."));
	TestTrue(TEXT("a piloted camera takes a long lens's 2.3"), FieldOfViewRefusal(2.3, ELens::Camera).IsEmpty());
	TestTrue(TEXT("and 175"), FieldOfViewRefusal(175.0, ELens::Camera).IsEmpty());
	TestEqual(TEXT("but not 180"), FieldOfViewRefusal(180.0, ELens::Camera), CameraRange);
	TestEqual(TEXT("nor 0"), FieldOfViewRefusal(0.0, ELens::Camera), CameraRange);
	return true;
}

#endif // WITH_AUTOMATION_TESTS
