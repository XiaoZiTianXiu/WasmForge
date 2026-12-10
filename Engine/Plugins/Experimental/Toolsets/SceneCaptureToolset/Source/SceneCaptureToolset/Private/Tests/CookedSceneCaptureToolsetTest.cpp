// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SceneCaptureToolset.h"

#include "Camera/CameraActor.h"
#include "Engine/World.h"
#include "HAL/PlatformProperties.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Misc/AutomationTest.h"
#include "Misc/Base64.h"
#include "Modules/ModuleManager.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"
#include "ToolsetRegistry/UToolsetRegistry.h"
#include "UObject/Class.h"

#if WITH_DEV_AUTOMATION_TESTS && !WITH_EDITOR

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSceneCaptureCookedEditorCallsTest, "AIAssistant.Toolsets.SceneCaptureCooked.ExcludesEditorCalls",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FSceneCaptureCookedEditorCallsTest::RunTest(const FString& Parameters)
{
	UClass* ToolsetClass = USceneCaptureToolset::StaticClass();
	TestTrue(TEXT("CookedDataRequired"), FPlatformProperties::RequiresCookedData());
	TestTrue(TEXT("RuntimeToolsetRegistered"), UToolsetRegistry::IsToolsetClassRegistered(ToolsetClass));
	TestNull(TEXT("EditorSnapshot_NotCompiled"), ToolsetClass->FindFunctionByName("GetActiveEditorView"));
	TestNull(TEXT("EditorCapture_NotCompiled"), ToolsetClass->FindFunctionByName("CaptureActiveEditorView"));
	TestNull(TEXT("EditorViewports_NotCompiled"), ToolsetClass->FindFunctionByName("ListEditorViewports"));
	TestNull(TEXT("EditorFramebuffer_NotCompiled"), ToolsetClass->FindFunctionByName("CaptureEditorViewport"));
	const FString Schema = UToolsetRegistry::GetToolsetJsonSchema(ToolsetClass);
	TestTrue(TEXT("RuntimeCapture_StillAdvertised"), Schema.Contains(TEXT("SceneCaptureToolset.SceneCaptureToolset.Capture")));
	TestFalse(TEXT("EditorSnapshot_NotAdvertised"), Schema.Contains(TEXT("SceneCaptureToolset.SceneCaptureToolset.GetActiveEditorView")));
	TestFalse(TEXT("EditorCapture_NotAdvertised"), Schema.Contains(TEXT("SceneCaptureToolset.SceneCaptureToolset.CaptureActiveEditorView")));
	TestFalse(TEXT("EditorFramebuffer_NotAdvertised"), Schema.Contains(TEXT("SceneCaptureToolset.SceneCaptureToolset.CaptureEditorViewport")));
	TestFalse(TEXT("EditorViewports_NotAdvertised"), Schema.Contains(TEXT("SceneCaptureToolset.SceneCaptureToolset.ListEditorViewports")));
	// Runtime tools, so a cooked build advertises them too.
	for (const TCHAR* RecordingTool : { TEXT("StartViewportRecording"), TEXT("StopViewportRecording"), TEXT("RecordViewport"), TEXT("ListViewportRecordings") })
	{
		TestTrue(FString::Printf(TEXT("RecordingTools_StillAdvertised: %s"), RecordingTool),
			Schema.Contains(FString::Printf(TEXT("SceneCaptureToolset.SceneCaptureToolset.%s"), RecordingTool)));
	}
	return true;
}

namespace
{
	FIntPoint GetCookedCapturePngSize(const FSceneCaptureResult& Result)
	{
		TArray<uint8> Bytes;
		if (!FBase64::Decode(Result.Image.Data, Bytes) || Bytes.IsEmpty())
		{
			return FIntPoint::ZeroValue;
		}
		IImageWrapperModule& Module = FModuleManager::LoadModuleChecked<IImageWrapperModule>("ImageWrapper");
		const TSharedPtr<IImageWrapper> Wrapper = Module.CreateImageWrapper(EImageFormat::PNG);
		if (!Wrapper || !Wrapper->SetCompressed(Bytes.GetData(), Bytes.Num()))
		{
			return FIntPoint::ZeroValue;
		}
		TArray<uint8> Pixels;
		if (!Wrapper->GetRaw(ERGBFormat::BGRA, 8, Pixels)
			|| Pixels.Num() != Wrapper->GetWidth() * Wrapper->GetHeight() * 4)
		{
			return FIntPoint::ZeroValue;
		}
		return FIntPoint(Wrapper->GetWidth(), Wrapper->GetHeight());
	}
}

BEGIN_DEFINE_SPEC(FCookedSceneCaptureToolsetSpec, "AIAssistant.Toolsets.SceneCaptureCooked",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
	UWorld* World = nullptr;
	FSceneCaptureCamera Camera;
	bool bReady = false;
END_DEFINE_SPEC(FCookedSceneCaptureToolsetSpec)

void FCookedSceneCaptureToolsetSpec::Define()
{
	BeforeEach([this]()
	{
		bReady = false;
		World = nullptr;
		for (const FSceneCaptureWorldInfo& Info : USceneCaptureToolset::ListWorlds())
		{
			if (Info.WorldType == EWorldType::Game && Info.bCanCapture
				&& Info.MapPath == TEXT("/Game/Tests/Toolsets/SceneCaptureToolset/SceneCaptureToolset"))
			{
				World = Info.World;
				break;
			}
		}
		if (!TestNotNull(TEXT("CookedSceneCapture_MapLoaded"), World))
		{
			return;
		}
		const TArray<FSceneCaptureCameraInfo> Views = USceneCaptureToolset::ListViews(World);
		const FSceneCaptureCameraInfo* View = Views.FindByPredicate([](const FSceneCaptureCameraInfo& Candidate)
		{
			return Candidate.SourceActor && Candidate.SourceActor->IsA<ACameraActor>();
		});
		if (!TestNotNull(TEXT("CookedSceneCapture_AuthoredCameraSurvivedCook"), View))
		{
			return;
		}
		Camera = View->Camera;
		bReady = true;
	});

	It(TEXT("LoadsRuntimeToolManifest"), [this]()
	{
		if (!bReady)
		{
			return;
		}
		TestTrue(TEXT("RequiresCookedData"), FPlatformProperties::RequiresCookedData());
		TestTrue(TEXT("RuntimeToolsetRegistered"), UToolsetRegistry::IsToolsetClassRegistered(USceneCaptureToolset::StaticClass()));
		const FString Schema = UToolsetRegistry::GetToolsetJsonSchema(USceneCaptureToolset::StaticClass());
		for (const FString& Method : { FString(TEXT("ListWorlds")), FString(TEXT("ListViews")), FString(TEXT("ListModes")),
			FString(TEXT("DescribeMode")), FString(TEXT("Capture")), FString(TEXT("CaptureGameViewport")) })
		{
			TestTrue(Method + TEXT("_InCookedManifest"), Schema.Contains(Method));
		}
		TestTrue(TEXT("CookedManifestKeepsDescription"), Schema.Contains(TEXT("Description")));
		TestTrue(TEXT("CookedManifestKeepsFidelityDocumentation"), Schema.Contains(TEXT("no temporal history")));
	});

	It(TEXT("CapturesEveryAvailableModeAndRejectsUnavailableModes"), [this]()
	{
		if (!bReady)
		{
			return;
		}
		FSceneCaptureOptions Options;
		Options.Width = 320;
		Options.Height = 240;
		int32 CapturedCount = 0;
		for (const FSceneCaptureMode& Mode : USceneCaptureToolset::ListModes(true))
		{
			const FSceneCaptureModeDetails Details = USceneCaptureToolset::DescribeMode(Mode.Name);
			TestFalse(Mode.Name + TEXT("_Description"), Details.Description.IsEmpty());
			UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
			FSceneCaptureResult Result;
			Handler.CaptureErrorsIn([this, &Result, &Mode, &Options]()
			{
				Result = USceneCaptureToolset::Capture(World, Camera, Mode.Name, Options);
			});
			if (Mode.bAvailable)
			{
				++CapturedCount;
				TestTrue(Mode.Name + TEXT("_NoError"), Handler.GetException().IsEmpty());
				TestEqual(Mode.Name + TEXT("_PngSize"), GetCookedCapturePngSize(Result), FIntPoint(320, 240));
				TestEqual(Mode.Name + TEXT("_World"), Result.Metadata.World.World.Get(), World);
				TestEqual(Mode.Name + TEXT("_Mode"), Result.Metadata.Mode, Mode.Name);
				TestEqual(Mode.Name + TEXT("_DefaultSubMode"), Result.Metadata.VisualizationSubMode, Details.DefaultSubMode);
			}
			else
			{
				TestEqual(Mode.Name + TEXT("_AdvertisedError"), Handler.GetException(), Mode.UnavailableReason);
				TestTrue(Mode.Name + TEXT("_NoImage"), Result.Image.Data.IsEmpty());
			}
		}
		TestTrue(TEXT("RenderedModesRatherThanOnlyRejections"), CapturedCount > 0);
	});

	It(TEXT("DoesNotAdvertiseEditorSceneDiagnostics"), [this]()
	{
		if (!bReady)
		{
			return;
		}
		const FSceneCaptureModeDetails Details = USceneCaptureToolset::DescribeMode(TEXT("StationaryLightOverlap"));
		TestFalse(TEXT("StationaryOverlapUnavailable"), Details.Mode.bAvailable);
		TestTrue(TEXT("EditorSceneReason"), Details.Mode.UnavailableReason.Contains(TEXT("requires an editor scene")));
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		FSceneCaptureResult Result;
		Handler.CaptureErrorsIn([this, &Result]()
		{
			Result = USceneCaptureToolset::Capture(World, Camera, TEXT("StationaryLightOverlap"), FSceneCaptureOptions{});
		});
		TestEqual(TEXT("AdvertisedRejection"), Handler.GetException(), Details.Mode.UnavailableReason);
		TestTrue(TEXT("NoMisleadingImage"), Result.Image.Data.IsEmpty());
	});

	It(TEXT("RejectsLightingProbesWithoutEditorData"), [this]()
	{
		if (!bReady)
		{
			return;
		}
		const FSceneCaptureModeDetails Details = USceneCaptureToolset::DescribeMode(TEXT("VisualizeLightingOnProbes"));
		TestFalse(TEXT("ProbesUnavailableInCookedClient"), Details.Mode.bAvailable);
		TestTrue(TEXT("ProbesEditorDataReason"), Details.Mode.UnavailableReason.Contains(TEXT("editor-only renderer data")));
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		FSceneCaptureResult Result;
		Handler.CaptureErrorsIn([this, &Result]()
		{
			Result = USceneCaptureToolset::Capture(World, Camera, TEXT("VisualizeLightingOnProbes"), FSceneCaptureOptions{});
		});
		TestEqual(TEXT("ProbesAdvertisedRejection"), Handler.GetException(), Details.Mode.UnavailableReason);
		TestTrue(TEXT("ProbesNoMisleadingImage"), Result.Image.Data.IsEmpty());
	});

	It(TEXT("DoesNotAdvertiseEditorSessionDiagnostics"), [this]()
	{
		if (!bReady)
		{
			return;
		}
		for (const FString& Name : { FString(TEXT("VisualizeSkyAtmosphere")), FString(TEXT("VisualizeSkyLightIlluminance")),
			FString(TEXT("VisualizeLocalFogVolumes")) })
		{
			const FSceneCaptureModeDetails Details = USceneCaptureToolset::DescribeMode(Name);
			TestFalse(Name + TEXT("_Unavailable"), Details.Mode.bAvailable);
			TestTrue(Name + TEXT("_EditorSessionReason"), Details.Mode.UnavailableReason.Contains(TEXT("requires an editor session")));
			UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
			FSceneCaptureResult Result;
			Handler.CaptureErrorsIn([this, &Result, &Name]()
			{
				Result = USceneCaptureToolset::Capture(World, Camera, Name, FSceneCaptureOptions{});
			});
			TestEqual(Name + TEXT("_AdvertisedRejection"), Handler.GetException(), Details.Mode.UnavailableReason);
			TestTrue(Name + TEXT("_NoMisleadingImage"), Result.Image.Data.IsEmpty());
		}
	});

	It(TEXT("RejectsModesRequiringEditorShaderStatistics"), [this]()
	{
		if (!bReady)
		{
			return;
		}
		for (const FString& Name : { FString(TEXT("ShaderComplexity")), FString(TEXT("ShaderComplexityWithQuads")) })
		{
			const FSceneCaptureModeDetails Details = USceneCaptureToolset::DescribeMode(Name);
			TestFalse(Name + TEXT("_Unavailable"), Details.Mode.bAvailable);
			UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
			FSceneCaptureResult Result;
			Handler.CaptureErrorsIn([this, &Result, &Name]()
			{
				Result = USceneCaptureToolset::Capture(World, Camera, Name, FSceneCaptureOptions{});
			});
			TestEqual(Name + TEXT("_AdvertisedRejection"), Handler.GetException(), Details.Mode.UnavailableReason);
			TestTrue(Name + TEXT("_NoMisleadingImage"), Result.Image.Data.IsEmpty());
		}
	});

	It(TEXT("CapturesTheRealGameFramebuffer"), [this]()
	{
		if (!bReady)
		{
			return;
		}
		const FSceneCaptureResult Result = USceneCaptureToolset::CaptureGameViewport(World);
		if (!TestTrue(TEXT("ViewportNonEmpty"), Result.Width > 0 && Result.Height > 0))
		{
			return;
		}
		TestEqual(TEXT("ViewportPngSize"), GetCookedCapturePngSize(Result), FIntPoint(Result.Width, Result.Height));
		TestEqual(TEXT("ViewportProvenance"), Result.Metadata.Path, ESceneCapturePath::GameViewport);
		TestEqual(TEXT("ViewportWorld"), Result.Metadata.World.World.Get(), World);
		TestFalse(TEXT("NoInventedCamera"), Result.Metadata.Camera.IsSet());
		TestFalse(TEXT("NoInventedImageCameraPosition"), Result.Image.CameraPosition.IsSet());
		TestFalse(TEXT("NoInventedImageCameraRotation"), Result.Image.CameraRotation.IsSet());
		TestFalse(TEXT("NoInventedImageFOV"), Result.Image.FOVDegrees.IsSet());
		TestFalse(TEXT("NoAnnotationsForPassiveReadback"), Result.Annotations.IsSet());
		TestFalse(TEXT("NoInventedResolutionFraction"), Result.Metadata.ScreenPercentage.IsSet());
		TestTrue(TEXT("NoInventedMode"), Result.Metadata.Mode.IsEmpty());

		const int32 MaxResolution = 256;
		const FSceneCaptureResult Scaled = USceneCaptureToolset::CaptureGameViewport(World, MaxResolution);
		TestTrue(TEXT("ScaledViewportFitsMaxResolution"), Scaled.Width > 0 && Scaled.Height > 0 && FMath::Max(Scaled.Width, Scaled.Height) <= MaxResolution);
		TestEqual(TEXT("ScaledViewportPngSize"), GetCookedCapturePngSize(Scaled), FIntPoint(Scaled.Width, Scaled.Height));
		// Each side is rounded to a whole pixel, so allow one pixel of difference from the exact scale.
		const double Scale = static_cast<double>(FMath::Max(Scaled.Width, Scaled.Height)) / FMath::Max(Result.Width, Result.Height);
		TestTrue(TEXT("ScaledViewportKeepsAspectRatio"),
			FMath::Abs(Scaled.Width - Result.Width * Scale) <= 1.0 && FMath::Abs(Scaled.Height - Result.Height * Scale) <= 1.0);

		const FSceneCaptureResult Resolved = USceneCaptureToolset::CaptureGameViewport();
		TestEqual(TEXT("UnsetWorldResolvesGameWorld"), Resolved.Metadata.World.World.Get(), World);
	});

	It(TEXT("KeepsAliasesAndResolutionWarnings"), [this]()
	{
		if (!bReady)
		{
			return;
		}
		FSceneCaptureOptions Options;
		Options.Width = 128;
		Options.Height = 96;
		Options.ScreenPercentage = 2.0f;
		const FSceneCaptureResult Result = USceneCaptureToolset::Capture(World, Camera, TEXT("Unlit"), Options);
		TestEqual(TEXT("PngSize"), GetCookedCapturePngSize(Result), FIntPoint(128, 96));
		TestEqual(TEXT("ClampedFraction"), Result.Metadata.ScreenPercentage.Get(0.0f), 1.0f);
		TestTrue(TEXT("AdjustmentReported"), Result.Warnings.ContainsByPredicate([](const FString& Warning)
		{
			return Warning.Contains(TEXT("ScreenPercentage clamped"));
		}));
		TestEqual(TEXT("NormalAlias"), USceneCaptureToolset::DescribeMode(TEXT("WorldNormal")).Mode.Name, FString(TEXT("Normal")));
	});

	It(TEXT("RejectsHiddenAndUnknownModesWithoutImages"), [this]()
	{
		if (!bReady)
		{
			return;
		}
		const TArray<FSceneCaptureMode> Modes = USceneCaptureToolset::ListModes();
		for (const FString& Name : { FString(TEXT("SceneDepthWorldUnits")), FString(TEXT("CustomDepthWorldUnits")),
			FString(TEXT("__unknown__")), FString(TEXT("lit")) })
		{
			TestFalse(Name + TEXT("_NotListed"), Modes.ContainsByPredicate([&Name](const FSceneCaptureMode& Mode)
			{
				return Mode.Name.Equals(Name, ESearchCase::CaseSensitive);
			}));
			UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
			FSceneCaptureResult Result;
			Handler.CaptureErrorsIn([this, &Result, &Name]()
			{
				Result = USceneCaptureToolset::Capture(World, Camera, Name, FSceneCaptureOptions{});
			});
			TestFalse(Name + TEXT("_Rejected"), Handler.GetException().IsEmpty());
			TestTrue(Name + TEXT("_NoImage"), Result.Image.Data.IsEmpty());
		}
	});

	It(TEXT("RejectsInvalidDimensionsBeforeRendering"), [this]()
	{
		if (!bReady)
		{
			return;
		}
		FSceneCaptureOptions Options;
		Options.Width = 0;
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		FSceneCaptureResult Result;
		Handler.CaptureErrorsIn([this, &Result, &Options]()
		{
			Result = USceneCaptureToolset::Capture(World, Camera, TEXT("Lit"), Options);
		});
		TestFalse(TEXT("DimensionsRejected"), Handler.GetException().IsEmpty());
		TestTrue(TEXT("NoImage"), Result.Image.Data.IsEmpty());
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS && !WITH_EDITOR
