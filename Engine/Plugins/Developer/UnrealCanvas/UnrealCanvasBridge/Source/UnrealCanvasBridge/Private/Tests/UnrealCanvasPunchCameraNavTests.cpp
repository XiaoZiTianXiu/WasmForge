// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS

#include "AssetViewerSettings.h"
#include "Components/DirectionalLightComponent.h"
#include "HolePunch/UnrealCanvasHolePunchBinding.h"
#include "HolePunch/UnrealCanvasPunchPreviewScene.h"
#include "Misc/ScopeExit.h"
#include "Templates/UniquePtr.h"
#include "UObject/StrongObjectPtr.h"

namespace UE::UnrealCanvasBridge::Tests::PunchCameraNav
{
	const TCHAR* OrbitRect = TEXT("{\"seq\":1,\"x\":0,\"y\":0,\"w\":100,\"h\":100,\"dpr\":1,\"vis\":true,"
		"\"view\":\"mesh\",\"file\":\"C:/meshes/chair.glb\",\"hash\":\"a\",\"nav\":\"orbit\",\"file2\":\"C:/meshes/table.glb\",\"hash2\":\"b\","
		"\"extra\":[{\"x\":200,\"y\":0,\"w\":50,\"h\":50,\"vis\":true,\"view\":\"mesh\",\"file\":\"C:/meshes/lamp.glb\",\"hash\":\"c\",\"nav\":\"fly\"},"
		"{\"x\":300,\"y\":0,\"w\":50,\"h\":50,\"vis\":true,\"view\":\"mesh\",\"file\":\"C:/meshes/rug.glb\",\"hash\":\"d\"}]}");

	const TCHAR* FlyRect = TEXT("{\"seq\":2,\"x\":0,\"y\":0,\"w\":100,\"h\":100,\"dpr\":1,\"vis\":true,"
		"\"view\":\"mesh\",\"file\":\"C:/meshes/chair.glb\",\"hash\":\"a\",\"nav\":\"fly\"}");

	const TCHAR* StandInRect = TEXT("{\"seq\":3,\"x\":0,\"y\":0,\"w\":100,\"h\":100,\"dpr\":1,\"vis\":true,"
		"\"view\":\"mesh\",\"file\":\"C:/meshes/chair.glb\",\"hash\":\"a\",\"file2\":\"C:/meshes/table.glb\",\"hash2\":\"b\","
		"\"standInCam\":{\"loc\":[0.5,1,0.1],\"look\":[0,0,0.05]}}");

	const TCHAR* HalfStandInRect = TEXT("{\"seq\":4,\"x\":0,\"y\":0,\"w\":100,\"h\":100,\"dpr\":1,\"vis\":true,"
		"\"view\":\"mesh\",\"file\":\"C:/meshes/chair.glb\",\"hash\":\"a\",\"standInCam\":{\"loc\":[0.5,1,0.1]}}");

	const TCHAR* LitRect = TEXT("{\"seq\":5,\"x\":0,\"y\":0,\"w\":100,\"h\":100,\"dpr\":1,\"vis\":true,"
		"\"view\":\"mesh\",\"file\":\"C:/meshes/chair.glb\",\"hash\":\"a\","
		"\"light\":{\"intensity\":50,\"yaw\":10,\"pitch\":-120,\"floor\":false}}");

	const TCHAR* HalfLitRect = TEXT("{\"seq\":6,\"x\":0,\"y\":0,\"w\":100,\"h\":100,\"dpr\":1,\"vis\":true,"
		"\"view\":\"mesh\",\"file\":\"C:/meshes/chair.glb\",\"hash\":\"a\",\"light\":{\"intensity\":3,\"yaw\":10}}");
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasPunchCameraNav,
	"UnrealCanvas.HolePunch.CameraNav",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasPunchCameraNav::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::Tests::PunchCameraNav;

	TStrongObjectPtr<UUnrealCanvasHolePunchBinding> Binding(NewObject<UUnrealCanvasHolePunchBinding>());
	TestTrue(TEXT("The punch says its surfaces follow a camera mode"), Binding->GetPunchFeatures().Contains(TEXT("\"cameraNav\"")));

	Binding->SetRect(OrbitRect);
	const FUnrealCanvasHolePunchRect Orbiting = Binding->GetLatest();
	TestEqual(TEXT("The surface takes its camera mode"), Orbiting.Nav, FString(TEXT("orbit")));
	TestEqual(TEXT("A wipe's second side navigates as its first"), UUnrealCanvasHolePunchBinding::WipeSideB(Orbiting).Nav, FString(TEXT("orbit")));
	const TArray<FUnrealCanvasHolePunchRect> Surfaces = Binding->GetSurfaces();
	if (TestEqual(TEXT("Both extra surfaces are parsed"), Surfaces.Num(), 2))
	{
		TestEqual(TEXT("An extra surface takes its own camera mode"), Surfaces[0].Nav, FString(TEXT("fly")));
		TestTrue(TEXT("A surface without one has none, so it flies as before"), Surfaces[1].Nav.IsEmpty());
	}

	Binding->SetRect(FlyRect);
	const FUnrealCanvasHolePunchRect Flying = Binding->GetLatest();
	TestEqual(TEXT("A new mode replaces the old one"), Flying.Nav, FString(TEXT("fly")));
	TestEqual(TEXT("The camera mode is not part of what the surface shows"),
		UUnrealCanvasHolePunchBinding::MakeSignature(Flying), UUnrealCanvasHolePunchBinding::MakeSignature(Orbiting));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasPunchStandInCamera,
	"UnrealCanvas.HolePunch.StandInCamera",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasPunchStandInCamera::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::Tests::PunchCameraNav;

	TStrongObjectPtr<UUnrealCanvasHolePunchBinding> Binding(NewObject<UUnrealCanvasHolePunchBinding>());
	Binding->SetRect(FlyRect);
	const FUnrealCanvasHolePunchRect Plain = Binding->GetLatest();
	TestFalse(TEXT("A surface with no page view standing in has no stand-in camera"), Plain.bHasStandInCamera);

	Binding->SetRect(StandInRect);
	const FUnrealCanvasHolePunchRect StandingIn = Binding->GetLatest();
	TestTrue(TEXT("The page view's camera is taken"), StandingIn.bHasStandInCamera);
	TestEqual(TEXT("Its camera, in framing units"), StandingIn.StandInCameraLocation, FVector(0.5, 1.0, 0.1));
	TestEqual(TEXT("Its pivot, in framing units"), StandingIn.StandInCameraLookAt, FVector(0.0, 0.0, 0.05));
	TestFalse(TEXT("A wipe's second side shows other content, which the page view did not stand in for"),
		UUnrealCanvasHolePunchBinding::WipeSideB(StandingIn).bHasStandInCamera);
	TestEqual(TEXT("The stand-in camera is not part of what the surface shows"),
		UUnrealCanvasHolePunchBinding::MakeSignature(StandingIn), UUnrealCanvasHolePunchBinding::MakeSignature(Plain));

	Binding->SetRect(HalfStandInRect);
	TestFalse(TEXT("A stand-in camera without its pivot is none"), Binding->GetLatest().bHasStandInCamera);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasPunchPageLight,
	"UnrealCanvas.HolePunch.PageLight",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasPunchPageLight::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::Tests::PunchCameraNav;

	TStrongObjectPtr<UUnrealCanvasHolePunchBinding> Binding(NewObject<UUnrealCanvasHolePunchBinding>());
	int32 LightChanges = 0;
	const FDelegateHandle LightChangedHandle = Binding->OnLightChanged.AddLambda([&LightChanges]() { ++LightChanges; });
	Binding->SetRect(FlyRect);
	const FUnrealCanvasHolePunchRect Unlit = Binding->GetLatest();
	TestFalse(TEXT("A rect with no light leaves the profile's"), Unlit.Light.IsSet());
	TestEqual(TEXT("No light where there was none is no change"), LightChanges, 0);

	Binding->SetRect(LitRect);
	const FUnrealCanvasHolePunchRect Lit = Binding->GetLatest();
	if (TestTrue(TEXT("The page's light is taken"), Lit.Light.IsSet()))
	{
		TestEqual(TEXT("Its intensity, clamped to the Lighting controls' range"), Lit.Light->Key.Intensity, 20.0f);
		TestEqual(TEXT("Its yaw"), Lit.Light->Key.Yaw, 10.0f);
		TestEqual(TEXT("Its pitch, clamped"), Lit.Light->Key.Pitch, -90.0f);
		TestFalse(TEXT("Its floor"), Lit.Light->bFloor);
	}
	TestEqual(TEXT("The light is not part of what the surface shows"),
		UUnrealCanvasHolePunchBinding::MakeSignature(Lit), UUnrealCanvasHolePunchBinding::MakeSignature(Unlit));

	TestEqual(TEXT("The page's light is announced as it arrives, for a viewport the editor throttles"), LightChanges, 1);
	Binding->SetRect(LitRect);
	TestEqual(TEXT("The same light again is no change"), LightChanges, 1);

	Binding->SetRect(HalfLitRect);
	TestFalse(TEXT("A light without its pitch is none"), Binding->GetLatest().Light.IsSet());
	TestEqual(TEXT("And its going is announced"), LightChanges, 2);
	Binding->OnLightChanged.Remove(LightChangedHandle);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasPunchPageLightScene,
	"UnrealCanvas.HolePunch.PageLightScene",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasPunchPageLightScene::RunTest(const FString& Parameters)
{
	TUniquePtr<FUnrealCanvasPunchPreviewScene> SceneOwner = MakeUnique<FUnrealCanvasPunchPreviewScene>();
	FUnrealCanvasPunchPreviewScene& Scene = *SceneOwner;
	FPreviewSceneProfile* Profile = Scene.GetCurrentProfile();
	UAssetViewerSettings* Settings = UAssetViewerSettings::Get();
	if (Profile == nullptr || Settings == nullptr)
	{
		AddError(TEXT("The scene reads no asset viewer profile"));
		return false;
	}
	// The profile is every asset editor's: put it back, and the other scenes' floors with it. The test's scene goes
	// first, and the refresh names the floor alone, so that no scene writes its light into the profile then.
	const FRotator SavedDirection = Profile->DirectionalLightRotation;
	const bool bSavedFloor = Profile->bShowFloor;
	const bool bSavedRig = Profile->bRotateLightingRig;
	const float SavedRigRotation = Profile->LightingRigRotation;
	const FName FloorProperty = GET_MEMBER_NAME_CHECKED(FPreviewSceneProfile, bShowFloor);
	const FName DirectionProperty = GET_MEMBER_NAME_CHECKED(FPreviewSceneProfile, DirectionalLightRotation);
	ON_SCOPE_EXIT
	{
		SceneOwner.Reset();
		Profile->DirectionalLightRotation = SavedDirection;
		Profile->bShowFloor = bSavedFloor;
		Profile->bRotateLightingRig = bSavedRig;
		Profile->LightingRigRotation = SavedRigRotation;
		Settings->OnAssetViewerSettingsChanged().Broadcast(FloorProperty);
	};
	const auto SameDirection = [](const FRotator& A, const FRotator& B)
	{
		return FMath::Abs(FRotator::NormalizeAxis(A.Pitch - B.Pitch)) < 0.01 && FMath::Abs(FRotator::NormalizeAxis(A.Yaw - B.Yaw)) < 0.01;
	};

	const FUnrealCanvasPunchKeyLight Key{ 5.0f, 30.0f, -20.0f };
	const FRotator KeyDirection(Key.Pitch, Key.Yaw, 0.0f);
	Scene.SetKeyLight(Key);
	TestTrue(TEXT("The key light shines the way it says"), SameDirection(Scene.GetLightDirection(), KeyDirection));
	TestEqual(TEXT("At its intensity"), Scene.DirectionalLight->Intensity, Key.Intensity);

	Settings->OnAssetViewerSettingsChanged().Broadcast(NAME_None);
	TestTrue(TEXT("A profile change keeps the profile's own light direction"), SameDirection(Profile->DirectionalLightRotation, SavedDirection));
	TestTrue(TEXT("And the key light"), SameDirection(Scene.GetLightDirection(), KeyDirection));
	TestEqual(TEXT("At its intensity"), Scene.DirectionalLight->Intensity, Key.Intensity);

	Scene.SetLightDirection(FRotator(-60.0, 120.0, 0.0));
	Scene.Tick(0.0f);
	TestTrue(TEXT("The editor's light rotation gives way to the key light"), SameDirection(Scene.GetLightDirection(), KeyDirection));

	// This property's refresh writes no scene's light into the profile, as a fuller one would.
	const FRotator EditedDirection(-35.0, 80.0, 0.0);
	Profile->DirectionalLightRotation = EditedDirection;
	Settings->OnAssetViewerSettingsChanged().Broadcast(DirectionProperty);
	Scene.SetKeyLight({});
	TestTrue(TEXT("With no key light, the profile's light as it is now, set in another asset editor"), SameDirection(Scene.GetLightDirection(), EditedDirection));
	TestEqual(TEXT("At its intensity"), Scene.DirectionalLight->Intensity, Profile->DirectionalLightIntensity);
	Profile->DirectionalLightRotation = SavedDirection;
	Settings->OnAssetViewerSettingsChanged().Broadcast(DirectionProperty);
	Scene.SetKeyLight(Key);

	Profile->bShowFloor = false;
	Settings->OnAssetViewerSettingsChanged().Broadcast(FloorProperty);
	TestFalse(TEXT("With no page light, the floor is the profile's"), Scene.GetFloorVisibility());
	FUnrealCanvasPunchLight PageLight;
	PageLight.Key = Key;
	PageLight.bFloor = true;
	Scene.SetFloor(PageLight, /*bSplat*/ false);
	TestTrue(TEXT("The page's floor shows where the profile hides it"), Scene.GetFloorVisibility());
	Settings->OnAssetViewerSettingsChanged().Broadcast(FloorProperty);
	TestTrue(TEXT("Over a profile change too"), Scene.GetFloorVisibility());
	Scene.SetFloor(PageLight, /*bSplat*/ true);
	TestFalse(TEXT("Not under a splat"), Scene.GetFloorVisibility());
	Scene.SetFloor({}, /*bSplat*/ false);
	TestFalse(TEXT("With no page light again, the profile's"), Scene.GetFloorVisibility());

	Profile->bRotateLightingRig = true;
	Scene.Tick(0.5f);
	TestTrue(TEXT("A turning lighting rig stays on in the profile"), Profile->bRotateLightingRig);
	Profile->bRotateLightingRig = bSavedRig;
	TestTrue(TEXT("This scene leaves the profile's light direction to the asset editors' scenes"), SameDirection(Profile->DirectionalLightRotation, SavedDirection));
	TestEqual(TEXT("And its rig's rotation"), Profile->LightingRigRotation, SavedRigRotation);
	TestTrue(TEXT("And the key light where it was"), SameDirection(Scene.GetLightDirection(), KeyDirection));
	Scene.SetKeyLight({});
	TestTrue(TEXT("With no key light, the profile's direction"), SameDirection(Scene.GetLightDirection(), SavedDirection));
	return true;
}

#endif // WITH_AUTOMATION_TESTS
