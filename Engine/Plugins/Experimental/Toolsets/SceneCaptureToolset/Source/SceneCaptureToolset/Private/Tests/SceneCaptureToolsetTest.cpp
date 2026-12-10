// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SceneCaptureToolset.h"

#include "CoreTypes.h"
#include "Misc/AutomationTest.h"
#include "Misc/App.h"
#include "Misc/Base64.h"
#include "Misc/CoreMiscDefines.h"
#include "Misc/ScopedCVar.h"
#include "Misc/ScopeExit.h"

#include <limits>

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/CameraTypes.h"
#include "Camera/PlayerCameraManager.h"
#include "BufferVisualizationData.h"
#include "CineCameraActor.h"
#include "CineCameraComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Containers/Array.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "DebugViewModeHelpers.h"
#include "Engine/Engine.h"
#include "Engine/EngineTypes.h"
#include "Engine/PointLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "Engine/WorldInitializationValues.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformProperties.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "MaterialDomain.h"
#include "Materials/Material.h"
#include "Materials/MaterialInterface.h"
#include "Math/Color.h"
#include "Math/IntPoint.h"
#include "Math/Rotator.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector.h"
#include "Math/Vector2D.h"
#include "Modules/ModuleManager.h"
#include "RenderUtils.h"
#include "RHIFeatureLevel.h"
#include "RHIShaderPlatform.h"
#include "ShaderCore.h"
#include "ShowFlags.h"
#include "SubstrateVisualizationData.h"
#include "Templates/Casts.h"
#include "Templates/SharedPointer.h"
#include "Templates/Tuple.h"
#include "Templates/UniquePtr.h"
#include "UObject/Class.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectMacros.h"
#include "UObject/Package.h"
#include "UObject/Stack.h"
#include "UObject/UObjectGlobals.h"

#include "ToolsetRegistry/ToolCallExceptionHandler.h"
#include "ToolsetRegistry/UToolsetRegistry.h"

#if WITH_EDITOR
#include "Materials/MaterialExpressionConstant3Vector.h"
#endif

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	class FScopedSceneCaptureTestWorld
	{
	public:
		FScopedSceneCaptureTestWorld(EWorldType::Type WorldType = EWorldType::Editor)
		{
			const FName WorldName = MakeUniqueObjectName(
				nullptr, UWorld::StaticClass(), NAME_None, EUniqueObjectNameOptions::GloballyUnique);
			const UWorld::InitializationValues InitializationValues = UWorld::InitializationValues()
				.AllowAudioPlayback(false)
				.CreateNavigation(false)
				.CreateAISystem(false)
				.ShouldSimulatePhysics(false)
				.SetTransactional(false);
			World = UWorld::CreateWorld(WorldType, false, WorldName, GetTransientPackage(),
#if UE59_COMPAT // 5.8's UWorld::CreateWorld takes a feature level
				/*bAddToRoot=*/true, GMaxRHIFeatureLevel, &InitializationValues);
#else
				/*bAddToRoot=*/true, GMaxRHIShaderPlatform, &InitializationValues);
#endif
			if (World)
			{
				GEngine->CreateNewWorldContext(WorldType).SetCurrentWorld(World);
			}
		}

		~FScopedSceneCaptureTestWorld()
		{
			if (World)
			{
				GEngine->ShutdownWorldNetDriver(World);
				World->DestroyWorld(false);
				GEngine->DestroyWorldContext(World);
				World->RemoveFromRoot();
			}
		}

		UWorld* GetWorld() const
		{
			return World;
		}

	private:
		// CreateWorld roots this world until the fixture tears it down.
		UWorld* World = nullptr;
	};

	// Returns zero dimensions if the PNG cannot be decoded.
	FIntPoint DecodePngDimensions(const FString& Base64Data)
	{
		TArray<uint8> Bytes;
		if (!FBase64::Decode(Base64Data, Bytes) || Bytes.IsEmpty())
		{
			return FIntPoint::ZeroValue;
		}

		IImageWrapperModule& Module = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
		TSharedPtr<IImageWrapper> Wrapper = Module.CreateImageWrapper(EImageFormat::PNG);
		if (!Wrapper || !Wrapper->SetCompressed(Bytes.GetData(), Bytes.Num()))
		{
			return FIntPoint::ZeroValue;
		}

		return FIntPoint(Wrapper->GetWidth(), Wrapper->GetHeight());
	}

	// The first Editor world ListWorlds reports, or null when none is available.
	UWorld* FindEditorWorld()
	{
		for (const FSceneCaptureWorldInfo& W : USceneCaptureToolset::ListWorlds())
		{
			if (W.WorldType == EWorldType::Editor)
			{
				return W.World;
			}
		}
		return nullptr;
	}

	// Rendering tests skip modes that are unavailable in the current configuration.
	bool IsModeAvailable(const FString& Name)
	{
		for (const FSceneCaptureMode& M : USceneCaptureToolset::ListModes())
		{
			if (M.Name == Name)
			{
				return M.bAvailable;
			}
		}
		return false;
	}

	// Camera 200 units back along -X looking toward +X, so geometry at the origin is in frame.
	FSceneCaptureCamera MakeDefaultCamera()
	{
		FSceneCaptureCamera Cam;
		Cam.Location       = FVector(-200.f, 0.f, 0.f);
		Cam.Rotation       = FRotator::ZeroRotator;
		Cam.ProjectionMode = ECameraProjectionMode::Perspective;
		Cam.FOV            = 90.f;
		return Cam;
	}

} // namespace

BEGIN_DEFINE_SPEC(FSceneCaptureToolsetSpec, "AIAssistant.Toolsets.SceneCaptureToolset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
	TUniquePtr<FScopedSceneCaptureTestWorld> TestWorld;
	ACameraActor* TestCameraActor = nullptr;
	APlayerCameraManager* TestPlayerCameraManager = nullptr;
	AStaticMeshActor* TestMeshActor = nullptr;
END_DEFINE_SPEC(FSceneCaptureToolsetSpec)

void FSceneCaptureToolsetSpec::Define()
{
	Describe(TEXT("NativeErrorReporting"), [this]()
	{
		It(TEXT("LogsValidationErrorsWithoutScriptFrame"), [this]()
		{
			if (!TestNull(TEXT("NativeErrors_NoScriptFrame"), FFrame::GetThreadLocalTopStackFrame()))
			{
				return;
			}

			AddExpectedError(TEXT("Capture: the given world"), EAutomationExpectedErrorFlags::Contains, 1);
			const FSceneCaptureResult Capture = USceneCaptureToolset::Capture(nullptr, MakeDefaultCamera(), TEXT("Lit"), FSceneCaptureOptions{});
			TestTrue(TEXT("NativeErrors_CaptureHasNoImage"), Capture.Image.Data.IsEmpty());

			AddExpectedError(TEXT("CaptureGameViewport: the given world"), EAutomationExpectedErrorFlags::Contains, 1);
			const FSceneCaptureResult Viewport = USceneCaptureToolset::CaptureGameViewport(nullptr);
			TestTrue(TEXT("NativeErrors_ViewportHasNoImage"), Viewport.Image.Data.IsEmpty());

			AddExpectedError(TEXT("ListViews: the given world"), EAutomationExpectedErrorFlags::Contains, 1);
			TestTrue(TEXT("NativeErrors_ListViewsIsEmpty"), USceneCaptureToolset::ListViews(nullptr).IsEmpty());

			AddExpectedError(TEXT("DescribeMode: unrecognized mode"), EAutomationExpectedErrorFlags::Contains, 1);
			const FSceneCaptureModeDetails Mode = USceneCaptureToolset::DescribeMode(TEXT("__invalid_native_capture_mode__"));
			TestTrue(TEXT("NativeErrors_DescribeModeIsEmpty"), Mode.Mode.Name.IsEmpty());
		});

		It(TEXT("DoesNotLogAgainWhenScriptErrorIsCaptured"), [this]()
		{
			UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
			TArray<FSceneCaptureCameraInfo> Views;
			Handler.CaptureErrorsIn([&Views]()
			{
				Views = USceneCaptureToolset::ListViews(nullptr);
			});
			TestTrue(TEXT("ScriptErrors_ReportedToHandler"), Handler.GetException().Contains(TEXT("ListViews: the given world")));
			TestTrue(TEXT("ScriptErrors_ListViewsIsEmpty"), Views.IsEmpty());
		});
	});

	Describe(TEXT("ReviewRegressions"), [this]()
	{
		It(TEXT("MatchesViewModeFlagSupport"), [this]()
		{
			const TPair<FString, FString> Modes[] = {
				{ TEXT("DetailLighting"), TEXT("OverrideDiffuseAndSpecular") },
				{ TEXT("LightingOnly"), TEXT("LightingOnlyOverride") },
				{ TEXT("Reflections"), TEXT("ReflectionOverride") },
				{ TEXT("LightComplexity"), TEXT("VisualizeLightCulling") },
			};
			for (const TPair<FString, FString>& Mode : Modes)
			{
				FEngineShowFlags Flags(ESFIM_Game);
				const int32 Index = FEngineShowFlags::FindIndexByName(*Mode.Value);
				if (!TestTrue(Mode.Key + TEXT("_FlagExists"), Index >= 0))
				{
					continue;
				}
				Flags.SetSingleFlag(static_cast<uint32>(Index), true);
				const FSceneCaptureModeDetails Details = USceneCaptureToolset::DescribeMode(Mode.Key);
				TestEqual(Mode.Key + TEXT("_CompiledFlagSupport"), Details.Mode.bAvailable,
					Flags.GetSingleFlag(static_cast<uint32>(Index)));
			}
		});

		It(TEXT("MatchesLightingProbeSupport"), [this]()
		{
			const bool bSupported = !UE_BUILD_SHIPPING && WITH_EDITORONLY_DATA
				&& FPlatformProperties::HasEditorOnlyData()
				&& IsFeatureLevelSupported(GMaxRHIShaderPlatform, ERHIFeatureLevel::SM6);
			const FSceneCaptureModeDetails Details = USceneCaptureToolset::DescribeMode(TEXT("VisualizeLightingOnProbes"));
			TestEqual(TEXT("Probes_ActualRendererSupport"), Details.Mode.bAvailable, bSupported);
			TestEqual(TEXT("Probes_ReasonMatchesSupport"), Details.Mode.UnavailableReason.IsEmpty(), bSupported);
		});

		It(TEXT("MatchesVisualizationBuildSupport"), [this]()
		{
			const bool bBuildSupportsVisualization = WITH_EDITOR || !UE_BUILD_SHIPPING;
			TestEqual(TEXT("Nanite_VisualizationBuildSupport"),
				USceneCaptureToolset::DescribeMode(TEXT("VisualizeNanite")).Mode.bAvailable,
				bBuildSupportsVisualization && UseNanite(GMaxRHIShaderPlatform));
			TestEqual(TEXT("VSM_VisualizationBuildSupport"),
				USceneCaptureToolset::DescribeMode(TEXT("VisualizeVirtualShadowMap")).Mode.bAvailable,
				bBuildSupportsVisualization && UseVirtualShadowMaps(GMaxRHIShaderPlatform));
		});

		It(TEXT("MatchesStaticBufferMaterialAvailability"), [this]()
		{
			const TPair<FString, FName> Modes[] = {
				{ TEXT("BaseColor"), "BaseColor" }, { TEXT("Normal"), "WorldNormal" },
				{ TEXT("SceneDepth"), "SceneDepth" }, { TEXT("AmbientOcclusion"), "AmbientOcclusion" },
				{ TEXT("Specular"), "Specular" },
			};
			for (const TPair<FString, FName>& Mode : Modes)
			{
				UMaterialInterface* Interface = GetBufferVisualizationData().GetMaterial(Mode.Value);
				const UMaterial* Material = Interface ? Interface->GetMaterial() : nullptr;
				const bool bSupported = AllowDebugViewmodes() && Material && Material->IsPostProcessMaterial();
				const FSceneCaptureModeDetails Details = USceneCaptureToolset::DescribeMode(Mode.Key);
				TestEqual(Mode.Key + TEXT("_MaterialAvailability"), Details.Mode.bAvailable, bSupported);
				if (!bSupported && AllowDebugViewmodes())
				{
					TestTrue(Mode.Key + TEXT("_MaterialReason"), Details.Mode.UnavailableReason.Contains(TEXT("material")));
					FScopedSceneCaptureTestWorld World;
					UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
					FSceneCaptureResult Result;
					FSceneCaptureOptions Options;
					Options.Width = 32;
					Options.Height = 32;
					Handler.CaptureErrorsIn([&World, &Mode, &Result, &Options]()
					{
						Result = USceneCaptureToolset::Capture(World.GetWorld(), MakeDefaultCamera(), Mode.Key, Options);
					});
					TestFalse(Mode.Key + TEXT("_MissingMaterialRejected"), Handler.GetException().IsEmpty());
					TestTrue(Mode.Key + TEXT("_MissingMaterialNoImage"), Result.Image.Data.IsEmpty());
				}
			}
		});

		It(TEXT("RejectsUnrepresentableOrthographicClipIntervals"), [this]()
		{
			const FVector2D InvalidPlanes[] = {
				FVector2D(100.0, 100.0000001),
				FVector2D(-3.0e38, 3.0e38),
				FVector2D(0.0, 1.0e-44),
			};
			for (const FVector2D& Planes : InvalidPlanes)
			{
				FSceneCaptureCamera Camera = MakeDefaultCamera();
				Camera.ProjectionMode = ECameraProjectionMode::Orthographic;
				Camera.OrthographicClipPlanes = Planes;
				UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
				FSceneCaptureResult Result;
				// A null world keeps the unfixed path out of rendering; camera validation must reject first.
				Handler.CaptureErrorsIn([&Result, &Camera]()
				{
					Result = USceneCaptureToolset::Capture(nullptr, Camera, TEXT("Unlit"), FSceneCaptureOptions{});
				});
				TestTrue(TEXT("OrthoInterval_CameraError"), Handler.GetException().Contains(TEXT("invalid camera")));
				TestTrue(TEXT("OrthoInterval_NoImage"), Result.Image.Data.IsEmpty());
			}
			FSceneCaptureCamera ValidCamera = MakeDefaultCamera();
			ValidCamera.ProjectionMode = ECameraProjectionMode::Orthographic;
			ValidCamera.OrthographicClipPlanes = FVector2D(-100.0, 1000.0);
			UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
			Handler.CaptureErrorsIn([&ValidCamera]()
			{
				USceneCaptureToolset::Capture(nullptr, ValidCamera, TEXT("Unlit"), FSceneCaptureOptions{});
			});
			TestTrue(TEXT("OrthoInterval_ValidPlanesReachWorldValidation"), Handler.GetException().Contains(TEXT("given world")));
		});
	});

	It(TEXT("RegisteredAfterLoad"), [this]()
	{
		TestTrue("USceneCaptureToolset registered",
			UToolsetRegistry::IsToolsetClassRegistered(USceneCaptureToolset::StaticClass()));
	});

	Describe(TEXT("Discovery"), [this]()
	{
		It(TEXT("ExposesAgentFacingSchema"), [this]()
		{
			const FString Schema = UToolsetRegistry::GetToolsetJsonSchema(USceneCaptureToolset::StaticClass());
			TestTrue(TEXT("Schema_DescribeMode"), Schema.Contains(TEXT("DescribeMode")));
			TestTrue(TEXT("Schema_AvailabilityReason"), Schema.Contains(TEXT("UnavailableReason")));
			TestTrue(TEXT("Schema_SubModes"), Schema.Contains(TEXT("SubModes")));
			TestTrue(TEXT("Schema_Provenance"), Schema.Contains(TEXT("RequestFrameNumber")));
			TestTrue(TEXT("Schema_ClipPlanes"), Schema.Contains(TEXT("OrthographicClipPlanes")));
		});

		It(TEXT("SeparatesModeDescriptionFromCaptureMetadata"), [this]()
		{
			const UScriptStruct* DetailsStruct = FSceneCaptureModeDetails::StaticStruct();
			TestNotNull(TEXT("Mode_Description"), DetailsStruct->FindPropertyByName("Description"));
			TestNull(TEXT("Mode_NoPurposeField"), DetailsStruct->FindPropertyByName("Purpose"));
			TestNull(TEXT("Mode_NoInterpretationField"), DetailsStruct->FindPropertyByName("Interpretation"));
			TestNull(TEXT("Mode_NoLimitationsField"), DetailsStruct->FindPropertyByName("Limitations"));
			const UScriptStruct* MetadataStruct = FSceneCaptureMetadata::StaticStruct();
			TestNull(TEXT("Metadata_NoLimitationsField"), MetadataStruct->FindPropertyByName("Limitations"));
			TestNull(TEXT("Metadata_NoDescriptionField"), MetadataStruct->FindPropertyByName("Description"));
			TestNotNull(TEXT("Result_PerCallWarnings"), FSceneCaptureResult::StaticStruct()->FindPropertyByName("Warnings"));
		});

		It(TEXT("ListsOnlyAvailableModes"), [this]()
		{
			const TArray<FSceneCaptureMode> Listed = USceneCaptureToolset::ListModes();
			for (const FSceneCaptureMode& Mode : USceneCaptureToolset::ListModes(true))
			{
				const bool bListed = Listed.ContainsByPredicate([&Mode](const FSceneCaptureMode& Candidate) { return Candidate.Name == Mode.Name; });
				TestEqual(Mode.Name + TEXT("_ListedIffAvailable"), bListed, Mode.bAvailable);
			}
		});

		It(TEXT("ExplainsEveryMode"), [this]()
		{
			for (const FSceneCaptureMode& Mode : USceneCaptureToolset::ListModes(true))
			{
				TestEqual(Mode.Name + TEXT("_AvailabilityReason"), Mode.UnavailableReason.IsEmpty(), Mode.bAvailable);
				const FSceneCaptureModeDetails Details = USceneCaptureToolset::DescribeMode(Mode.Name);
				TestEqual(Mode.Name + TEXT("_CanonicalName"), Details.Mode.Name, Mode.Name);
				TestEqual(Mode.Name + TEXT("_SameAvailability"), Details.Mode.bAvailable, Mode.bAvailable);
				TestEqual(Mode.Name + TEXT("_SameReason"), Details.Mode.UnavailableReason, Mode.UnavailableReason);
				TestFalse(Mode.Name + TEXT("_Description"), Details.Description.IsEmpty());
				if (!Details.DefaultSubMode.IsEmpty())
				{
					TestTrue(Mode.Name + TEXT("_DefaultIsListed"), Details.SubModes.ContainsByPredicate([&Details](const FSceneCaptureSubMode& SubMode)
					{
						return SubMode.Name == Details.DefaultSubMode;
					}));
				}
				for (int32 Index = 1; Index < Details.SubModes.Num(); ++Index)
				{
					TestTrue(Mode.Name + TEXT("_SubModesSortedUnique"), Details.SubModes[Index - 1].Name < Details.SubModes[Index].Name);
				}
			}
		});

		It(TEXT("HonorsCompiledShowFlagValues"), [this]()
		{
			const int32 FlagIndex = FEngineShowFlags::FindIndexByName(TEXT("VisualizeShadingModels"));
			if (!TestTrue(TEXT("ShippingFixedFlag_HasIndex"), FlagIndex >= 0))
			{
				return;
			}
			FEngineShowFlags Flags(ESFIM_Game);
			Flags.SetSingleFlag(static_cast<uint32>(FlagIndex), true);
			const FSceneCaptureModeDetails Details = USceneCaptureToolset::DescribeMode(TEXT("VisualizeShadingModels"));
			TestEqual(TEXT("ShowFlag_AvailabilityMatchesEffectiveValue"), Details.Mode.bAvailable,
				Flags.GetSingleFlag(static_cast<uint32>(FlagIndex)));
#if UE_BUILD_OPTIMIZED_SHOWFLAGS
			TestFalse(TEXT("ShippingFixedFlag_Unavailable"), Details.Mode.bAvailable);
			TestTrue(TEXT("ShippingFixedFlag_Explained"), Details.Mode.UnavailableReason.Contains(TEXT("fixes off")));
#else
			TestTrue(TEXT("MutableShowFlag_Available"), Details.Mode.bAvailable);
#endif
		});

		It(TEXT("DescribesAliasesCanonically"), [this]()
		{
			TestEqual(TEXT("WorldNormal_CanonicalName"), USceneCaptureToolset::DescribeMode(TEXT("WorldNormal")).Mode.Name, FString(TEXT("Normal")));
			TestEqual(TEXT("WorldNormal_Description"), USceneCaptureToolset::DescribeMode(TEXT("WorldNormal")).Description,
				USceneCaptureToolset::DescribeMode(TEXT("Normal")).Description);
		});

		It(TEXT("DistinguishesDiagnosticInterpretations"), [this]()
		{
			const FSceneCaptureModeDetails Shader = USceneCaptureToolset::DescribeMode(TEXT("ShaderComplexity"));
			const FSceneCaptureModeDetails Quads = USceneCaptureToolset::DescribeMode(TEXT("QuadOverdraw"));
			const FSceneCaptureModeDetails Lights = USceneCaptureToolset::DescribeMode(TEXT("LightComplexity"));
			TestTrue(TEXT("Shader_InstructionEstimate"), Shader.Description.Contains(TEXT("shader-instruction")));
			TestTrue(TEXT("Shader_NotGpuTiming"), Shader.Description.Contains(TEXT("nor GPU time")));
			TestTrue(TEXT("Quads_QuadWork"), Quads.Description.Contains(TEXT("quad work")));
			TestTrue(TEXT("Quads_InstabilityCaveat"), Quads.Description.Contains(TEXT("Coverage atomics")));
			TestNotEqual(TEXT("ShaderAndQuads_DifferentGuidance"), Shader.Description, Quads.Description);
			TestTrue(TEXT("Lights_LegendWarning"), Lights.Description.Contains(TEXT("MaxShaderComplexityCount")));
			TestTrue(TEXT("Lights_NotLiteralLightCount"), Lights.Description.Contains(TEXT("not a literal visible-light count")));
			const FSceneCaptureModeDetails Depth = USceneCaptureToolset::DescribeMode(TEXT("SceneDepth"));
			TestTrue(TEXT("Depth_NonMonotonicMapping"), Depth.Description.Contains(TEXT("brightness need not increase")));
			TestTrue(TEXT("Depth_NotCentimetres"), Depth.Description.Contains(TEXT("not a distance in centimetres")));
			const FSceneCaptureModeDetails Stack = USceneCaptureToolset::DescribeMode(TEXT("VisualizePostProcessStack"));
			TestTrue(TEXT("PostProcess_EffectiveWeights"), Stack.Description.Contains(TEXT("zero effective weight")));
			TestTrue(TEXT("PostProcess_ClippingWarning"), Stack.Description.Contains(TEXT("can clip")));
			TestTrue(TEXT("PostProcess_PassActivationCaveat"), Stack.Description.Contains(TEXT("does not verify pass activation")));
			const FSceneCaptureModeDetails ColorGrading = USceneCaptureToolset::DescribeMode(TEXT("VisualizeColorGrading"));
			TestTrue(TEXT("ColorGrading_ScopeInterpretation"), ColorGrading.Description.Contains(TEXT("vectorscope")));
			TestTrue(TEXT("ColorGrading_NotRawHDR"), ColorGrading.Description.Contains(TEXT("not raw HDR")));
		});

		It(TEXT("SuppliesNaniteGuidanceOrExplicitFallback"), [this]()
		{
			const FSceneCaptureModeDetails Details = USceneCaptureToolset::DescribeMode(TEXT("VisualizeNanite"));
			TestFalse(TEXT("Nanite_SubModesPresent"), Details.SubModes.IsEmpty());
			for (const FSceneCaptureSubMode& SubMode : Details.SubModes)
			{
				TestFalse(SubMode.Name + TEXT("_GuidanceOrFallback"), SubMode.Description.IsEmpty());
				if (SubMode.Name.Equals(TEXT("Triangles"), ESearchCase::IgnoreCase))
				{
					TestTrue(TEXT("Nanite_TrianglesAreCategorical"), SubMode.Description.Contains(TEXT("Categorical")));
				}
			}
		});

		It(TEXT("RejectsUnknownMode"), [this]()
		{
			for (const FString& Name : { FString(TEXT("__unknown__")), FString(TEXT("lit")) })
			{
				UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
				FSceneCaptureModeDetails Details;
				Handler.CaptureErrorsIn([&Details, &Name]()
				{
					Details = USceneCaptureToolset::DescribeMode(Name);
				});
				TestFalse(TEXT("UnknownMode_Error"), Handler.GetException().IsEmpty());
				TestTrue(TEXT("UnknownMode_NoDescription"), Details.Mode.Name.IsEmpty());
			}
		});

		It(TEXT("ReportsWorldIdentityAndCapturePrerequisites"), [this]()
		{
			FScopedSceneCaptureTestWorld World;
			const TArray<FSceneCaptureWorldInfo> Worlds = USceneCaptureToolset::ListWorlds();
			const FSceneCaptureWorldInfo* Found = Worlds.FindByPredicate([&World](const FSceneCaptureWorldInfo& Info)
			{
				return Info.World == World.GetWorld();
			});
			if (!TestNotNull(TEXT("WorldDiscovery_FixtureFound"), Found))
			{
				return;
			}
			TestEqual(TEXT("WorldDiscovery_MapPath"), Found->MapPath, World.GetWorld()->GetPackage()->GetName());
			TestEqual(TEXT("WorldDiscovery_NotPIE"), Found->PIEInstance, INDEX_NONE);
			TestEqual(TEXT("WorldDiscovery_CapturePrerequisites"), Found->bCanCapture, FApp::CanEverRender() && World.GetWorld()->Scene != nullptr);
		});
	});

	It(TEXT("ListWorldsIncludesEditorWorld"), [this]()
	{
		TArray<FSceneCaptureWorldInfo> Worlds = USceneCaptureToolset::ListWorlds();
		TestTrue("At least one world", Worlds.Num() > 0);

		bool bFoundEditor = false;
		for (const FSceneCaptureWorldInfo& W : Worlds)
		{
			TestNotNull("World non-null", W.World.Get());
			if (W.WorldType == EWorldType::Editor)
			{
				bFoundEditor = true;
			}
		}
		TestTrue("Editor world present", bFoundEditor);
	});

	It(TEXT("ListWorldsStableAcrossCalls"), [this]()
	{
		TArray<FSceneCaptureWorldInfo> First  = USceneCaptureToolset::ListWorlds();
		TArray<FSceneCaptureWorldInfo> Second = USceneCaptureToolset::ListWorlds();
		TestEqual("Same count", First.Num(), Second.Num());
		for (int32 i = 0; i < FMath::Min(First.Num(), Second.Num()); ++i)
		{
			TestEqual("World stable", First[i].World.Get(), Second[i].World.Get());
		}
	});

	It(TEXT("ListViewsEmptyWorldNoError"), [this]()
	{
		if (!GEngine)
		{
			AddInfo(TEXT("Skipped: no GEngine."));
			return;
		}

		// Create the world first: destroying a null world context could remove an unrelated context.
		const FName WorldName = MakeUniqueObjectName(
			nullptr, UWorld::StaticClass(), NAME_None, EUniqueObjectNameOptions::GloballyUnique);
		UWorld* EmptyWorld = UWorld::CreateWorld(EWorldType::Editor, false, WorldName, GetTransientPackage());
		if (!TestNotNull("Empty world created", EmptyWorld))
		{
			return;
		}
		EmptyWorld->AddToRoot();

		FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Editor);
		WorldContext.SetCurrentWorld(EmptyWorld);

		ON_SCOPE_EXIT
		{
			GEngine->ShutdownWorldNetDriver(EmptyWorld);
			EmptyWorld->DestroyWorld(true);
			GEngine->DestroyWorldContext(EmptyWorld);
			EmptyWorld->RemoveFromRoot();
		};

		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		TArray<FSceneCaptureCameraInfo> Views;
		Handler.CaptureErrorsIn([&]()
		{
			Views = USceneCaptureToolset::ListViews(EmptyWorld);
		});
		TestTrue("No exception for empty camera list", Handler.GetException().IsEmpty());
		TestEqual("Empty view list", Views.Num(), 0);
	});

	It(TEXT("ListViewsErrorsOnUnusableWorld"), [this]()
	{
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		TArray<FSceneCaptureCameraInfo> Views;
		Handler.CaptureErrorsIn([&]()
		{
			Views = USceneCaptureToolset::ListViews(nullptr);
		});
		TestFalse("Script error raised", Handler.GetException().IsEmpty());
		TestEqual("Empty view list", Views.Num(), 0);
	});

	It(TEXT("ListViewsFindsSpawnedCamera"), [this]()
	{
		UWorld* World = FindEditorWorld();
		if (!World)
		{
			AddInfo(TEXT("Skipped: no Editor world available."));
			return;
		}

		// An off-origin location the surrounding tests never use, so the match is unambiguous.
		const FVector SpawnLocation(1234.f, -567.f, 89.f);
		ACameraActor* CameraActor = World->SpawnActor<ACameraActor>(ACameraActor::StaticClass(), SpawnLocation, FRotator::ZeroRotator);
		if (!TestNotNull("Camera spawned", CameraActor))
		{
			return;
		}
		ON_SCOPE_EXIT { CameraActor->Destroy(); };

		bool bFoundSpawned = false;
		for (const FSceneCaptureCameraInfo& View : USceneCaptureToolset::ListViews(World))
		{
			TestEqual("View carries the queried world", View.World.Get(), World);
			if (View.Camera.Location.Equals(SpawnLocation))
			{
				bFoundSpawned = true;
				TestTrue(TEXT("CameraDiscovery_SourceKind"), View.Source == ESceneCaptureViewSource::ActorCamera);
				TestEqual(TEXT("CameraDiscovery_SourceActor"), View.SourceActor.Get(), static_cast<AActor*>(CameraActor));
			}
		}
		TestTrue("Spawned camera present in view list", bFoundSpawned);
	});

	Describe(TEXT("CameraClippingDiscovery"), [this]()
	{
		It(TEXT("PreservesCineCameraNearPlane"), [this]()
		{
			FScopedSceneCaptureTestWorld World;
			ACineCameraActor* CameraActor = World.GetWorld()->SpawnActor<ACineCameraActor>();
			if (!TestNotNull(TEXT("CineCamera_Created"), CameraActor))
			{
				return;
			}
			UCineCameraComponent* Component = CameraActor->GetCineCameraComponent();
			Component->bOverride_CustomNearClippingPlane = true;
			Component->SetCustomNearClippingPlane(75.0f);
			const TArray<FSceneCaptureCameraInfo> Views = USceneCaptureToolset::ListViews(World.GetWorld());
			if (!TestEqual(TEXT("CineCamera_OneView"), Views.Num(), 1))
			{
				return;
			}
			TestEqual(TEXT("CineCamera_CustomNearPreserved"), Views[0].Camera.PerspectiveNearClipPlane.Get(-1.0f), 75.0f);
			TestFalse(TEXT("CineCamera_NoInactiveOrthoPlanes"), Views[0].Camera.OrthographicClipPlanes.IsSet());

			Component->bOverride_CustomNearClippingPlane = false;
			const TArray<FSceneCaptureCameraInfo> DefaultViews = USceneCaptureToolset::ListViews(World.GetWorld());
			if (TestEqual(TEXT("CineCamera_DefaultOneView"), DefaultViews.Num(), 1))
			{
				TestFalse(TEXT("CineCamera_DefaultNearRemainsUnset"), DefaultViews[0].Camera.PerspectiveNearClipPlane.IsSet());
			}
		});

		It(TEXT("PreservesExplicitOrthographicPlanes"), [this]()
		{
			FScopedSceneCaptureTestWorld World;
			ACameraActor* CameraActor = World.GetWorld()->SpawnActor<ACameraActor>();
			if (!TestNotNull(TEXT("OrthoCamera_Created"), CameraActor))
			{
				return;
			}
			UCameraComponent* Component = CameraActor->GetCameraComponent();
			Component->SetProjectionMode(ECameraProjectionMode::Orthographic);
			Component->SetAutoCalculateOrthoPlanes(false);
			Component->SetOrthoNearClipPlane(-25.0f);
			Component->SetOrthoFarClipPlane(450.0f);
			const TArray<FSceneCaptureCameraInfo> Views = USceneCaptureToolset::ListViews(World.GetWorld());
			if (!TestEqual(TEXT("OrthoCamera_OneView"), Views.Num(), 1))
			{
				return;
			}
			TestEqual(TEXT("OrthoCamera_ExplicitPlanes"), Views[0].Camera.OrthographicClipPlanes.Get(FVector2D::ZeroVector),
				FVector2D(-25.0, 450.0));
			TestFalse(TEXT("OrthoCamera_NoInactivePerspectivePlane"), Views[0].Camera.PerspectiveNearClipPlane.IsSet());
			Component->SetAutoCalculateOrthoPlanes(true);
			const TArray<FSceneCaptureCameraInfo> AutomaticViews = USceneCaptureToolset::ListViews(World.GetWorld());
			if (TestEqual(TEXT("OrthoCamera_AutomaticOneView"), AutomaticViews.Num(), 1))
			{
				TestFalse(TEXT("OrthoCamera_AutomaticPlanesRemainUnset"), AutomaticViews[0].Camera.OrthographicClipPlanes.IsSet());
			}
		});
	});

	Describe(TEXT("PlayerViews"), [this]()
	{
		BeforeEach([this]()
		{
			TestWorld = MakeUnique<FScopedSceneCaptureTestWorld>();
			UWorld* World = TestWorld->GetWorld();
			if (!TestNotNull(TEXT("PlayerViews_WorldCreated"), World))
			{
				return;
			}

			TestCameraActor = World->SpawnActor<ACameraActor>();
			APlayerController* PlayerController = World->SpawnActor<APlayerController>();
			if (!TestNotNull(TEXT("PlayerViews_CameraCreated"), TestCameraActor)
				|| !TestNotNull(TEXT("PlayerViews_ControllerCreated"), PlayerController))
			{
				return;
			}

			if (!PlayerController->PlayerCameraManager)
			{
				PlayerController->PlayerCameraManager = World->SpawnActor<APlayerCameraManager>();
			}
			TestPlayerCameraManager = PlayerController->PlayerCameraManager;
			if (!TestNotNull(TEXT("PlayerViews_CameraManagerCreated"), TestPlayerCameraManager))
			{
				return;
			}

			FMinimalViewInfo CameraView;
			TestCameraActor->CalcCamera(0.0f, CameraView);
			TestPlayerCameraManager->SetCameraCachePOV(CameraView);
		});

		AfterEach([this]()
		{
			TestCameraActor = nullptr;
			TestPlayerCameraManager = nullptr;
			TestWorld.Reset();
		});

		It(TEXT("DeduplicatesMatchingProjection"), [this]()
		{
			if (!TestPlayerCameraManager)
			{
				return;
			}
			TestEqual(TEXT("MatchingPerspective_ListedOnce"), USceneCaptureToolset::ListViews(TestWorld->GetWorld()).Num(), 1);

			TestCameraActor->GetCameraComponent()->SetProjectionMode(ECameraProjectionMode::Orthographic);
			TestCameraActor->GetCameraComponent()->SetOrthoWidth(768.0f);
			FMinimalViewInfo CameraView;
			TestCameraActor->CalcCamera(0.0f, CameraView);
			TestPlayerCameraManager->SetCameraCachePOV(CameraView);
			TestEqual(TEXT("MatchingOrthographic_ListedOnce"), USceneCaptureToolset::ListViews(TestWorld->GetWorld()).Num(), 1);
		});

		It(TEXT("ListsPlayerViewFirst"), [this]()
		{
			if (!TestPlayerCameraManager)
			{
				return;
			}
			ACameraActor* PlayerCameraActor = TestWorld->GetWorld()->SpawnActor<ACameraActor>(FVector(500.0, 0.0, 0.0), FRotator::ZeroRotator);
			if (!TestNotNull(TEXT("PlayerFirst_CameraCreated"), PlayerCameraActor))
			{
				return;
			}
			FMinimalViewInfo CameraView;
			PlayerCameraActor->CalcCamera(0.0f, CameraView);
			TestPlayerCameraManager->SetCameraCachePOV(CameraView);

			const TArray<FSceneCaptureCameraInfo> Views = USceneCaptureToolset::ListViews(TestWorld->GetWorld());
			if (!TestEqual(TEXT("PlayerFirst_TwoViews"), Views.Num(), 2))
			{
				return;
			}
			TestTrue(TEXT("PlayerFirst_MatchedActorFirst"), Views[0].SourceActor.Get() == PlayerCameraActor);
			TestTrue(TEXT("PlayerFirst_MatchedActorIsPlayerView"), Views[0].Source == ESceneCaptureViewSource::PlayerCamera);
			TestTrue(TEXT("PlayerFirst_OtherActorAfter"), Views[1].SourceActor.Get() == TestCameraActor);
			TestTrue(TEXT("PlayerFirst_OtherActorIsActorCamera"), Views[1].Source == ESceneCaptureViewSource::ActorCamera);

			FMinimalViewInfo PlayerOnlyView = CameraView;
			PlayerOnlyView.Location = FVector(0.0, 900.0, 0.0);
			TestPlayerCameraManager->SetCameraCachePOV(PlayerOnlyView);
			const TArray<FSceneCaptureCameraInfo> PlayerOnlyViews = USceneCaptureToolset::ListViews(TestWorld->GetWorld());
			if (TestEqual(TEXT("PlayerFirst_ThreeViews"), PlayerOnlyViews.Num(), 3))
			{
				TestTrue(TEXT("PlayerFirst_PlayerCameraFirst"), PlayerOnlyViews[0].Source == ESceneCaptureViewSource::PlayerCamera);
			}
		});

		It(TEXT("PreservesOrthographicPlayerCamera"), [this]()
		{
			if (!TestPlayerCameraManager)
			{
				return;
			}
			TestCameraActor->GetCameraComponent()->Deactivate();
			FMinimalViewInfo PlayerView = TestPlayerCameraManager->GetCameraCacheView();
			PlayerView.Location = FVector(100.0, 200.0, 300.0);
			PlayerView.Rotation = FRotator(-30.0, 40.0, 0.0);
			PlayerView.ProjectionMode = ECameraProjectionMode::Orthographic;
			PlayerView.OrthoWidth = 768.0f;
			PlayerView.bAutoCalculateOrthoPlanes = false;
			PlayerView.OrthoNearClipPlane = -50.0f;
			PlayerView.OrthoFarClipPlane = 700.0f;
			TestPlayerCameraManager->SetCameraCachePOV(PlayerView);

			const TArray<FSceneCaptureCameraInfo> Views = USceneCaptureToolset::ListViews(TestWorld->GetWorld());
			if (!TestEqual(TEXT("OrthographicPlayer_OneView"), Views.Num(), 1))
			{
				return;
			}
			TestTrue(TEXT("OrthographicPlayer_ProjectionPreserved"), Views[0].Camera.ProjectionMode == ECameraProjectionMode::Orthographic);
			TestEqual(TEXT("OrthographicPlayer_WidthPreserved"), Views[0].Camera.OrthoWidth, PlayerView.OrthoWidth);
			TestEqual(TEXT("OrthographicPlayer_LocationPreserved"), Views[0].Camera.Location, PlayerView.Location);
			TestEqual(TEXT("OrthographicPlayer_RotationPreserved"), Views[0].Camera.Rotation, PlayerView.Rotation);
			TestTrue(TEXT("OrthographicPlayer_SourceKind"), Views[0].Source == ESceneCaptureViewSource::PlayerCamera);
			TestNotNull(TEXT("OrthographicPlayer_SourceActor"), Views[0].SourceActor.Get());
			TestEqual(TEXT("OrthographicPlayer_PlanesPreserved"), Views[0].Camera.OrthographicClipPlanes.Get(FVector2D::ZeroVector),
				FVector2D(-50.0, 700.0));
		});

		It(TEXT("KeepsDifferentPerspectiveNearPlanes"), [this]()
		{
			if (!TestPlayerCameraManager)
			{
				return;
			}
			FMinimalViewInfo PlayerView = TestPlayerCameraManager->GetCameraCacheView();
			PlayerView.PerspectiveNearClipPlane = 40.0f;
			TestPlayerCameraManager->SetCameraCachePOV(PlayerView);
			const TArray<FSceneCaptureCameraInfo> Views = USceneCaptureToolset::ListViews(TestWorld->GetWorld());
			TestEqual(TEXT("DifferentNearPlanes_TwoViews"), Views.Num(), 2);
			TestTrue(TEXT("PlayerNearPlane_Preserved"), Views.ContainsByPredicate([](const FSceneCaptureCameraInfo& View)
			{
				return View.Source == ESceneCaptureViewSource::PlayerCamera && View.Camera.PerspectiveNearClipPlane.Get(-1.0f) == 40.0f;
			}));
			PlayerView.PerspectiveNearClipPlane = -1.0f;
			TestPlayerCameraManager->SetCameraCachePOV(PlayerView);
			TestEqual(TEXT("MatchingDefaultNear_ListedOnce"), USceneCaptureToolset::ListViews(TestWorld->GetWorld()).Num(), 1);
		});

		It(TEXT("KeepsDifferentOrthographicPlanes"), [this]()
		{
			if (!TestPlayerCameraManager)
			{
				return;
			}
			UCameraComponent* Component = TestCameraActor->GetCameraComponent();
			Component->SetProjectionMode(ECameraProjectionMode::Orthographic);
			Component->SetAutoCalculateOrthoPlanes(false);
			Component->SetOrthoNearClipPlane(10.0f);
			Component->SetOrthoFarClipPlane(500.0f);
			FMinimalViewInfo PlayerView;
			TestCameraActor->CalcCamera(0.0f, PlayerView);
			TestPlayerCameraManager->SetCameraCachePOV(PlayerView);
			TestEqual(TEXT("MatchingOrthoPlanes_ListedOnce"), USceneCaptureToolset::ListViews(TestWorld->GetWorld()).Num(), 1);
			PlayerView.OrthoFarClipPlane = 900.0f;
			TestPlayerCameraManager->SetCameraCachePOV(PlayerView);
			const TArray<FSceneCaptureCameraInfo> Views = USceneCaptureToolset::ListViews(TestWorld->GetWorld());
			TestEqual(TEXT("DifferentOrthoPlanes_TwoViews"), Views.Num(), 2);
			TestTrue(TEXT("PlayerOrthoPlanes_Preserved"), Views.ContainsByPredicate([](const FSceneCaptureCameraInfo& View)
			{
				return View.Source == ESceneCaptureViewSource::PlayerCamera
					&& View.Camera.OrthographicClipPlanes.Get(FVector2D::ZeroVector) == FVector2D(10.0, 900.0);
			}));
		});

		It(TEXT("KeepsDifferentPerspectiveFOV"), [this]()
		{
			if (!TestPlayerCameraManager)
			{
				return;
			}
			FMinimalViewInfo PlayerView = TestPlayerCameraManager->GetCameraCacheView();
			PlayerView.FOV = 45.0f;
			TestPlayerCameraManager->SetCameraCachePOV(PlayerView);

			const TArray<FSceneCaptureCameraInfo> Views = USceneCaptureToolset::ListViews(TestWorld->GetWorld());
			TestEqual(TEXT("DifferentFOV_TwoViews"), Views.Num(), 2);
			TestTrue(TEXT("DifferentFOV_PlayerLensPreserved"), Views.ContainsByPredicate([](const FSceneCaptureCameraInfo& View)
			{
				return View.Camera.ProjectionMode == ECameraProjectionMode::Perspective && View.Camera.FOV == 45.0f;
			}));
		});

		It(TEXT("KeepsDifferentOrthographicWidth"), [this]()
		{
			if (!TestPlayerCameraManager)
			{
				return;
			}
			TestCameraActor->GetCameraComponent()->SetProjectionMode(ECameraProjectionMode::Orthographic);
			TestCameraActor->GetCameraComponent()->SetOrthoWidth(512.0f);
			FMinimalViewInfo PlayerView;
			TestCameraActor->CalcCamera(0.0f, PlayerView);
			PlayerView.OrthoWidth = 768.0f;
			TestPlayerCameraManager->SetCameraCachePOV(PlayerView);

			const TArray<FSceneCaptureCameraInfo> Views = USceneCaptureToolset::ListViews(TestWorld->GetWorld());
			TestEqual(TEXT("DifferentOrthoWidth_TwoViews"), Views.Num(), 2);
			TestTrue(TEXT("DifferentOrthoWidth_PlayerLensPreserved"), Views.ContainsByPredicate([](const FSceneCaptureCameraInfo& View)
			{
				return View.Camera.ProjectionMode == ECameraProjectionMode::Orthographic && View.Camera.OrthoWidth == 768.0f;
			}));
		});

		It(TEXT("KeepsDifferentProjectionModes"), [this]()
		{
			if (!TestPlayerCameraManager)
			{
				return;
			}
			FMinimalViewInfo PlayerView = TestPlayerCameraManager->GetCameraCacheView();
			PlayerView.ProjectionMode = ECameraProjectionMode::Orthographic;
			TestPlayerCameraManager->SetCameraCachePOV(PlayerView);

			const TArray<FSceneCaptureCameraInfo> Views = USceneCaptureToolset::ListViews(TestWorld->GetWorld());
			TestEqual(TEXT("DifferentProjection_TwoViews"), Views.Num(), 2);
			TestTrue(TEXT("DifferentProjection_OrthographicPlayerPresent"), Views.ContainsByPredicate([](const FSceneCaptureCameraInfo& View)
			{
				return View.Camera.ProjectionMode == ECameraProjectionMode::Orthographic;
			}));
		});
	});

	It(TEXT("CaptureCompletesWithImageForGBufferSource"), [this]()
	{
		if (!FApp::CanEverRender())
		{
			AddInfo(TEXT("Skipped: rendering not available."));
			return;
		}

		UWorld* World = FindEditorWorld();
		if (!World)
		{
			AddInfo(TEXT("Skipped: no Editor world available."));
			return;
		}

		ACameraActor* CameraActor = World->SpawnActor<ACameraActor>(ACameraActor::StaticClass());
		if (!TestNotNull("Camera spawned", CameraActor))
		{
			return;
		}
		ON_SCOPE_EXIT { CameraActor->Destroy(); };

		FMinimalViewInfo ViewInfo;
		CameraActor->CalcCamera(0.f, ViewInfo);
		FSceneCaptureCamera Cam;
		Cam.Location       = ViewInfo.Location;
		Cam.Rotation       = ViewInfo.Rotation;
		Cam.ProjectionMode = ViewInfo.ProjectionMode;
		Cam.FOV            = ViewInfo.FOV > 0.f ? ViewInfo.FOV : 90.f;

		FSceneCaptureResult Result = USceneCaptureToolset::Capture(World, Cam, TEXT("BaseColor"), FSceneCaptureOptions{});
		TestFalse("Image data non-empty", Result.Image.Data.IsEmpty());
		TestEqual("MIME type", Result.Image.MimeType, FString(TEXT("image/png")));
	});

	It(TEXT("FSceneCaptureOptionsDefaultedYieldsSquareCapture"), [this]()
	{
		if (!FApp::CanEverRender())
		{
			AddInfo(TEXT("Skipped: rendering not available."));
			return;
		}

		UWorld* World = FindEditorWorld();
		if (!World)
		{
			AddInfo(TEXT("Skipped: no Editor world available."));
			return;
		}

		FSceneCaptureResult Result = USceneCaptureToolset::Capture(
			World, MakeDefaultCamera(), TEXT("BaseColor"), FSceneCaptureOptions{});
		TestFalse("Image data non-empty", Result.Image.Data.IsEmpty());

		const FIntPoint Dims = DecodePngDimensions(Result.Image.Data);
		TestEqual("Width is 1024", Dims.X, 1024);
		TestEqual("Height is 1024", Dims.Y, 1024);
		TestEqual("Result.Width is 1024", Result.Width, 1024);
		TestEqual("Result.Height is 1024", Result.Height, 1024);
	});

	It(TEXT("CaptureHonoursRequestedDimensions"), [this]()
	{
		if (!FApp::CanEverRender())
		{
			AddInfo(TEXT("Skipped: rendering not available."));
			return;
		}

		UWorld* World = FindEditorWorld();
		if (!World)
		{
			AddInfo(TEXT("Skipped: no Editor world available."));
			return;
		}

		FSceneCaptureOptions Opts;
		Opts.Width  = 800;
		Opts.Height = 600;

		FSceneCaptureResult Result = USceneCaptureToolset::Capture(
			World, MakeDefaultCamera(), TEXT("BaseColor"), Opts);
		TestFalse("Image data non-empty", Result.Image.Data.IsEmpty());

		const FIntPoint Dims = DecodePngDimensions(Result.Image.Data);
		TestEqual("Width is 800", Dims.X, 800);
		TestEqual("Height is 600", Dims.Y, 600);
		TestEqual("Result.Width is 800", Result.Width, 800);
		TestEqual("Result.Height is 600", Result.Height, 600);
	});

	It(TEXT("CaptureClampsOverCapDimensionsAndSucceeds"), [this]()
	{
		if (!FApp::CanEverRender())
		{
			AddInfo(TEXT("Skipped: rendering not available."));
			return;
		}

		UWorld* World = FindEditorWorld();
		if (!World)
		{
			AddInfo(TEXT("Skipped: no Editor world available."));
			return;
		}

		FSceneCaptureOptions Opts;
		Opts.Width  = 99999;
		Opts.Height = 99999;

		FSceneCaptureResult Result = USceneCaptureToolset::Capture(
			World, MakeDefaultCamera(), TEXT("BaseColor"), Opts);
		TestFalse("Image data non-empty (over-cap is clamped, not rejected)", Result.Image.Data.IsEmpty());

		// Use the configured limit rather than assuming the default.
		IConsoleVariable* MaxResCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.SceneCaptureToolset.MaxResolution"));
		if (!TestNotNull("r.SceneCaptureToolset.MaxResolution is registered", MaxResCVar))
		{
			return;
		}

		const int32 ExpectedDim = FMath::Max(1, MaxResCVar->GetInt());
		const FIntPoint Dims = DecodePngDimensions(Result.Image.Data);
		TestEqual("Width clamped to MaxResolution", Dims.X, ExpectedDim);
		TestEqual("Height clamped to MaxResolution", Dims.Y, ExpectedDim);
		TestEqual("Result.Width clamped to MaxResolution", Result.Width, ExpectedDim);
	});

	It(TEXT("CaptureErrorsOnNonPositiveDimensions"), [this]()
	{
		TArray<FSceneCaptureWorldInfo> Worlds = USceneCaptureToolset::ListWorlds();
		if (!TestTrue("World available", Worlds.Num() > 0))
		{
			return;
		}
		UWorld* World = Worlds[0].World;

		{
			FSceneCaptureOptions Opts;
			Opts.Width = 0;
			UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
			FSceneCaptureResult Result;
			Handler.CaptureErrorsIn([&]()
			{
				Result = USceneCaptureToolset::Capture(World, MakeDefaultCamera(), TEXT("BaseColor"), Opts);
			});
			TestFalse("Script error raised (Width=0)", Handler.GetException().IsEmpty());
			TestTrue("Image data empty (Width=0)", Result.Image.Data.IsEmpty());
		}

		{
			FSceneCaptureOptions Opts;
			Opts.Height = -10;
			UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
			FSceneCaptureResult Result;
			Handler.CaptureErrorsIn([&]()
			{
				Result = USceneCaptureToolset::Capture(World, MakeDefaultCamera(), TEXT("BaseColor"), Opts);
			});
			TestFalse("Script error raised (Height=-10)", Handler.GetException().IsEmpty());
			TestTrue("Image data empty (Height=-10)", Result.Image.Data.IsEmpty());
		}
	});

	It(TEXT("CaptureErrorsOnNonPositiveScreenPercentage"), [this]()
	{
		TArray<FSceneCaptureWorldInfo> Worlds = USceneCaptureToolset::ListWorlds();
		if (!TestTrue("World available", Worlds.Num() > 0))
		{
			return;
		}

		FSceneCaptureOptions Opts;
		Opts.ScreenPercentage = 0.f;

		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		FSceneCaptureResult Result;
		Handler.CaptureErrorsIn([&]()
		{
			Result = USceneCaptureToolset::Capture(Worlds[0].World, MakeDefaultCamera(), TEXT("BaseColor"), Opts);
		});
		TestFalse("Script error raised", Handler.GetException().IsEmpty());
		TestTrue("Image data empty", Result.Image.Data.IsEmpty());
	});

	// Non-finite fractions must fail validation before reaching the screen-percentage driver.
	It(TEXT("CaptureErrorsOnNonFiniteScreenPercentage"), [this]()
	{
		TArray<FSceneCaptureWorldInfo> Worlds = USceneCaptureToolset::ListWorlds();
		if (!TestTrue("World available", Worlds.Num() > 0))
		{
			return;
		}

		const TArray<float> BadValues = {
			std::numeric_limits<float>::quiet_NaN(),
			std::numeric_limits<float>::infinity()
		};

		for (const float Bad : BadValues)
		{
			FSceneCaptureOptions Opts;
			Opts.ScreenPercentage = Bad;

			UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
			FSceneCaptureResult Result;
			Handler.CaptureErrorsIn([&]()
			{
				Result = USceneCaptureToolset::Capture(Worlds[0].World, MakeDefaultCamera(), TEXT("BaseColor"), Opts);
			});
			TestFalse("Script error raised for non-finite ScreenPercentage", Handler.GetException().IsEmpty());
			TestTrue("Image data empty for non-finite ScreenPercentage", Result.Image.Data.IsEmpty());
		}
	});

	Describe(TEXT("IsolatedRendering"), [this]()
	{
		BeforeEach([this]()
		{
			if (!FApp::CanEverRender())
			{
				AddInfo(TEXT("Skipped: rendering not available."));
				return;
			}

			TestWorld = MakeUnique<FScopedSceneCaptureTestWorld>();
			UWorld* World = TestWorld->GetWorld();
			if (!TestNotNull(TEXT("Rendering_WorldCreated"), World))
			{
				return;
			}

			UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
			if (!TestNotNull(TEXT("Rendering_CubeLoaded"), Cube))
			{
				return;
			}
			TestMeshActor = World->SpawnActor<AStaticMeshActor>();
			if (!TestNotNull(TEXT("Rendering_MeshActorCreated"), TestMeshActor))
			{
				return;
			}
			TestMeshActor->SetMobility(EComponentMobility::Movable);
			TestMeshActor->GetStaticMeshComponent()->SetStaticMesh(Cube);
			TestMeshActor->GetStaticMeshComponent()->SetMaterial(0, UMaterial::GetDefaultMaterial(MD_Surface));
			TestMeshActor->SetActorRotation(FRotator(19.0, 17.0, 11.0));
		});

		AfterEach([this]()
		{
			TestMeshActor = nullptr;
			TestWorld.Reset();
		});

#if WITH_EDITOR
		It(TEXT("CapturesNewMaterialsInPreviouslyCapturedWorld"), [this]()
		{
			if (!TestMeshActor)
			{
				return;
			}
			UWorld* World = TestWorld->GetWorld();
			const FSceneCaptureCamera Camera = MakeDefaultCamera();
			FSceneCaptureOptions Options;
			Options.Width = 128;
			Options.Height = 128;
			const FSceneCaptureResult Original = USceneCaptureToolset::Capture(World, Camera, TEXT("Unlit"), Options);
			TestFalse(TEXT("NewMaterial_OriginalCaptureSucceeded"), Original.Image.Data.IsEmpty());

			UMaterial* Material = NewObject<UMaterial>();
			Material->SetShadingModel(MSM_Unlit);
			UMaterialExpressionConstant3Vector* Color = NewObject<UMaterialExpressionConstant3Vector>(Material);
			Color->Constant = FLinearColor(0.11f, 0.73f, 0.29f);
			Material->GetExpressionCollection().AddExpression(Color);
			Material->GetEditorOnlyData()->EmissiveColor.Connect(0, Color);
			Material->PostEditChange();

			AStaticMeshActor* NewActor = World->SpawnActor<AStaticMeshActor>();
			if (!TestNotNull(TEXT("NewMaterial_ActorCreated"), NewActor))
			{
				return;
			}
			NewActor->SetMobility(EComponentMobility::Movable);
			NewActor->SetActorRotation(TestMeshActor->GetActorRotation());
			UStaticMeshComponent* Component = NewActor->GetStaticMeshComponent();
			Component->bDisallowNanite = true;
			Component->SetStaticMesh(TestMeshActor->GetStaticMeshComponent()->GetStaticMesh());
			Component->SetMaterial(0, Material);
			TestMeshActor->SetActorHiddenInGame(true);

			const FSceneCaptureResult First = USceneCaptureToolset::Capture(World, Camera, TEXT("Unlit"), Options);
			Material->EnsureIsComplete();
			const FSceneCaptureResult Reference = USceneCaptureToolset::Capture(World, Camera, TEXT("Unlit"), Options);
			TestFalse(TEXT("NewMaterial_FirstCaptureSucceeded"), First.Image.Data.IsEmpty());
			TestFalse(TEXT("NewMaterial_ReferenceCaptureSucceeded"), Reference.Image.Data.IsEmpty());
			TestNotEqual(TEXT("NewMaterial_ChangesImage"), Original.Image.Data, Reference.Image.Data);
			TestTrue(TEXT("NewMaterial_FirstCaptureMatchesCompiledMaterial"), First.Image.Data == Reference.Image.Data);
		});
#endif

		It(TEXT("ScreenPercentageChangesImageContentNotDimensions"), [this]()
		{
			if (!TestMeshActor)
			{
				return;
			}
			FSceneCaptureOptions HighOptions;
			HighOptions.Width = 256;
			HighOptions.Height = 192;
			FSceneCaptureOptions LowOptions = HighOptions;
			LowOptions.ScreenPercentage = 0.25f;

			const FSceneCaptureCamera Camera = MakeDefaultCamera();
			const FSceneCaptureResult High = USceneCaptureToolset::Capture(TestWorld->GetWorld(), Camera, TEXT("Unlit"), HighOptions);
			const FSceneCaptureResult Low = USceneCaptureToolset::Capture(TestWorld->GetWorld(), Camera, TEXT("Unlit"), LowOptions);
			TestFalse(TEXT("ScreenPercentage_FullResolutionImage"), High.Image.Data.IsEmpty());
			TestFalse(TEXT("ScreenPercentage_LowResolutionImage"), Low.Image.Data.IsEmpty());
			TestEqual(TEXT("ScreenPercentage_FullResolutionDimensions"), DecodePngDimensions(High.Image.Data), FIntPoint(256, 192));
			TestEqual(TEXT("ScreenPercentage_LowResolutionDimensions"), DecodePngDimensions(Low.Image.Data), FIntPoint(256, 192));
			TestNotEqual(TEXT("ScreenPercentage_ImageContentChanges"), High.Image.Data, Low.Image.Data);
		});

		It(TEXT("VSMFalseColorPassesBindSamplingData"), [this]()
		{
			if (!TestMeshActor)
			{
				return;
			}
			FScopedCVar<int32> EnableVSM(TEXT("r.Shadow.Virtual.Enable"), 1);
			FScopedCVar<int32> DisableRayTracedShadows(TEXT("r.RayTracing.Shadows"), 0);
			if (!UseVirtualShadowMaps(GMaxRHIShaderPlatform))
			{
				AddInfo(TEXT("Skipped: VSM is unsupported on this shader platform."));
				return;
			}

			APointLight* Light = TestWorld->GetWorld()->SpawnActor<APointLight>();
			if (!TestNotNull(TEXT("VSM_LightCreated"), Light))
			{
				return;
			}
			UPointLightComponent* LightComponent = CastChecked<UPointLightComponent>(Light->GetLightComponent());
			LightComponent->SetMobility(EComponentMobility::Movable);
			Light->SetActorLocation(FVector(-150.0, -100.0, 150.0));
			LightComponent->SetAttenuationRadius(1000.0f);
			LightComponent->SetIntensity(10000.0f);
			LightComponent->SetCastShadows(true);

			FSceneCaptureOptions Options;
			Options.Width = 512;
			Options.Height = 384;
			const FSceneCaptureCamera Camera = MakeDefaultCamera();
			const FSceneCaptureResult Lit = USceneCaptureToolset::Capture(TestWorld->GetWorld(), Camera, TEXT("Lit"), Options);
			TestFalse(TEXT("VSM_LitCaptureSucceeded"), Lit.Image.Data.IsEmpty());
			for (const FString& SubMode : { FString(TEXT("Overview")), FString(TEXT("cache")) })
			{
				Options.VisualizationSubMode = SubMode;
				const FSceneCaptureResult Debug = USceneCaptureToolset::Capture(TestWorld->GetWorld(), Camera, TEXT("VisualizeVirtualShadowMap"), Options);
				TestFalse(SubMode + TEXT("_ImageProduced"), Debug.Image.Data.IsEmpty());
				TestEqual(SubMode + TEXT("_Dimensions"), DecodePngDimensions(Debug.Image.Data), FIntPoint(512, 384));
				TestNotEqual(SubMode + TEXT("_DiagnosticNotLitFallback"), Debug.Image.Data, Lit.Image.Data);
			}
		});

		It(TEXT("OrthographicCaptureIncludesCorrectedNearPlane"), [this]()
		{
			if (!TestMeshActor)
			{
				return;
			}
			FScopedCVar<bool> AllowNearPlaneCorrection(TEXT("r.Ortho.AllowNearPlaneCorrection"), true);
			FScopedCVar<bool> AutoPlanes(TEXT("r.Ortho.AutoPlanes"), true);
			FScopedCVar<float> NearClipPlane(TEXT("r.Ortho.DefaultUpdateNearClipPlane"), 0.0f);
			FScopedCVar<float> PlaneShift(TEXT("r.Ortho.AutoPlanes.ShiftPlanes"), 0.0f);
			FSceneCaptureCamera Camera;
			Camera.Location = FVector(100.0, 200.0, 300.0);
			Camera.Rotation = FRotator(0.0, 37.0, 0.0);
			Camera.ProjectionMode = ECameraProjectionMode::Orthographic;
			Camera.OrthoWidth = 512.0f;
			// Inside the automatic near plane, but behind the uncorrected camera origin.
			TestMeshActor->SetActorLocation(Camera.Location - Camera.Rotation.Vector() * 100.0);

			FSceneCaptureOptions Options;
			Options.Width = 256;
			Options.Height = 256;
			TestMeshActor->GetStaticMeshComponent()->SetVisibility(false);
			const FSceneCaptureResult Hidden = USceneCaptureToolset::Capture(TestWorld->GetWorld(), Camera, TEXT("Unlit"), Options);
			TestMeshActor->GetStaticMeshComponent()->SetVisibility(true);
			const FSceneCaptureResult Visible = USceneCaptureToolset::Capture(TestWorld->GetWorld(), Camera, TEXT("Unlit"), Options);
			TestFalse(TEXT("Orthographic_HiddenCaptureSucceeded"), Hidden.Image.Data.IsEmpty());
			TestFalse(TEXT("Orthographic_VisibleCaptureSucceeded"), Visible.Image.Data.IsEmpty());
			TestEqual(TEXT("Orthographic_Dimensions"), DecodePngDimensions(Visible.Image.Data), FIntPoint(256, 256));
			TestNotEqual(TEXT("Orthographic_GeometryWithinNearPlaneVisible"), Visible.Image.Data, Hidden.Image.Data);
			TestTrue(TEXT("Orthographic_MetadataHasCamera"), Visible.Metadata.Camera.IsSet());
			TestFalse(TEXT("Orthographic_NoPerspectiveFOVMetadata"), Visible.Image.FOVDegrees.IsSet());
		});

		It(TEXT("ReportsEffectiveSettingsAndImageProvenance"), [this]()
		{
			if (!TestMeshActor)
			{
				return;
			}
			FScopedCVar<int32> MaxResolution(TEXT("r.SceneCaptureToolset.MaxResolution"), 64);
			FSceneCaptureOptions Options;
			Options.Width = 80;
			Options.Height = 48;
			Options.ScreenPercentage = 2.0f;
			Options.VisualizationSubMode = TEXT("IgnoredOnUnlit");
			const FSceneCaptureCamera Camera = MakeDefaultCamera();
			const FSceneCaptureResult Result = USceneCaptureToolset::Capture(TestWorld->GetWorld(), Camera, TEXT("Unlit"), Options);
			TestFalse(TEXT("Metadata_ImageSucceeded"), Result.Image.Data.IsEmpty());
			TestEqual(TEXT("Metadata_ClampedWidth"), Result.Width, 64);
			TestEqual(TEXT("Metadata_Height"), Result.Height, 48);
			TestTrue(TEXT("Metadata_OffscreenPath"), Result.Metadata.Path == ESceneCapturePath::Offscreen);
			TestEqual(TEXT("Metadata_World"), Result.Metadata.World.World.Get(), TestWorld->GetWorld());
			TestEqual(TEXT("Metadata_Mode"), Result.Metadata.Mode, FString(TEXT("Unlit")));
			TestTrue(TEXT("Metadata_NoResolvedSubMode"), Result.Metadata.VisualizationSubMode.IsEmpty());
			TestTrue(TEXT("Metadata_ScreenPercentagePresent"), Result.Metadata.ScreenPercentage.IsSet());
			TestEqual(TEXT("Metadata_ClampedScreenPercentage"), Result.Metadata.ScreenPercentage.Get(0.0f), 1.0f);
			TestTrue(TEXT("Metadata_CameraPresent"), Result.Metadata.Camera.IsSet());
			TestEqual(TEXT("Metadata_ImagePosition"), Result.Image.CameraPosition.Get(FVector::ZeroVector), Camera.Location);
			TestEqual(TEXT("Metadata_ImageFOV"), Result.Image.FOVDegrees.Get(0.0f), Camera.FOV);
			TestEqual(TEXT("Metadata_ImageLabel"), Result.Image.Label.Get(FString()), FString(TEXT("Unlit")));
			TestTrue(TEXT("Metadata_DimensionWarning"), Result.Warnings.ContainsByPredicate([](const FString& Warning)
			{
				return Warning.Contains(TEXT("dimensions clamped"));
			}));
			TestTrue(TEXT("Metadata_ResolutionWarning"), Result.Warnings.ContainsByPredicate([](const FString& Warning)
			{
				return Warning.Contains(TEXT("ScreenPercentage clamped"));
			}));
			TestTrue(TEXT("Metadata_IgnoredSubModeWarning"), Result.Warnings.ContainsByPredicate([](const FString& Warning)
			{
				return Warning.Contains(TEXT("ignored"));
			}));
		});

		It(TEXT("ReportsCanonicalModeAndDefaultSubMode"), [this]()
		{
			if (!TestMeshActor || !IsModeAvailable(TEXT("VisualizeNanite")))
			{
				return;
			}
			FSceneCaptureOptions Options;
			Options.Width = 64;
			Options.Height = 64;
			const FSceneCaptureModeDetails Details = USceneCaptureToolset::DescribeMode(TEXT("VisualizeNanite"));
			const FSceneCaptureResult Result = USceneCaptureToolset::Capture(TestWorld->GetWorld(), MakeDefaultCamera(), TEXT("VisualizeNanite"), Options);
			TestFalse(TEXT("DefaultSubMode_CaptureSucceeded"), Result.Image.Data.IsEmpty());
			TestEqual(TEXT("DefaultSubMode_ResolvedAsDescribed"), Result.Metadata.VisualizationSubMode, Details.DefaultSubMode);
			TestEqual(TEXT("DefaultSubMode_ImageLabel"), Result.Image.Label.Get(FString()), TEXT("VisualizeNanite/") + Details.DefaultSubMode);

			if (IsModeAvailable(TEXT("Normal")))
			{
				const FSceneCaptureResult AliasResult = USceneCaptureToolset::Capture(TestWorld->GetWorld(), MakeDefaultCamera(), TEXT("WorldNormal"), Options);
				TestEqual(TEXT("Alias_CanonicalMetadata"), AliasResult.Metadata.Mode, FString(TEXT("Normal")));
			}
		});
	});

	It(TEXT("ScreenPercentageAboveOneIsClampedToOne"), [this]()
	{
		if (!FApp::CanEverRender())
		{
			AddInfo(TEXT("Skipped: rendering not available."));
			return;
		}

		UWorld* World = FindEditorWorld();
		if (!World)
		{
			AddInfo(TEXT("Skipped: no Editor world available."));
			return;
		}

		FSceneCaptureOptions OptsOver;
		OptsOver.ScreenPercentage = 4.0f;

		FSceneCaptureOptions OptsOne;
		OptsOne.ScreenPercentage = 1.0f;

		FSceneCaptureResult ResultOver = USceneCaptureToolset::Capture(
			World, MakeDefaultCamera(), TEXT("BaseColor"), OptsOver);
		FSceneCaptureResult ResultOne = USceneCaptureToolset::Capture(
			World, MakeDefaultCamera(), TEXT("BaseColor"), OptsOne);

		TestFalse("Over-1 SP produced an image (clamped, not rejected)", ResultOver.Image.Data.IsEmpty());
		TestEqual("Data matches SP=1.0 (clamp is transparent)", ResultOver.Image.Data, ResultOne.Image.Data);
	});

	It(TEXT("PortraitCapturePreservesHorizontalFov"), [this]()
	{
		if (!FApp::CanEverRender())
		{
			AddInfo(TEXT("Skipped: rendering not available."));
			return;
		}

		UWorld* World = FindEditorWorld();
		if (!World)
		{
			AddInfo(TEXT("Skipped: no Editor world available."));
			return;
		}

		ACameraActor* CameraActor = World->SpawnActor<ACameraActor>(ACameraActor::StaticClass());
		if (!TestNotNull("Camera spawned", CameraActor))
		{
			return;
		}
		AStaticMeshActor* MeshActor = World->SpawnActor<AStaticMeshActor>(AStaticMeshActor::StaticClass());
		ON_SCOPE_EXIT
		{
			CameraActor->Destroy();
			if (MeshActor)
			{
				MeshActor->Destroy();
			}
		};

		CameraActor->SetActorLocationAndRotation(FVector(-200.f, 0.f, 0.f), FRotator::ZeroRotator);
		if (MeshActor)
		{
			MeshActor->SetActorLocation(FVector(200.f, 0.f, 0.f));
		}

		FMinimalViewInfo ViewInfo;
		CameraActor->CalcCamera(0.f, ViewInfo);
		FSceneCaptureCamera Cam;
		Cam.Location       = ViewInfo.Location;
		Cam.Rotation       = ViewInfo.Rotation;
		Cam.ProjectionMode = ViewInfo.ProjectionMode;
		Cam.FOV            = ViewInfo.FOV > 0.f ? ViewInfo.FOV : 90.f;

		FSceneCaptureOptions PortraitOpts;
		PortraitOpts.Width  = 400;
		PortraitOpts.Height = 800;

		FSceneCaptureOptions SquareOpts;
		SquareOpts.Width  = 400;
		SquareOpts.Height = 400;

		FSceneCaptureResult Portrait = USceneCaptureToolset::Capture(World, Cam, TEXT("BaseColor"), PortraitOpts);
		FSceneCaptureResult Square   = USceneCaptureToolset::Capture(World, Cam, TEXT("BaseColor"), SquareOpts);

		TestFalse("Portrait Data non-empty", Portrait.Image.Data.IsEmpty());
		// Different dimensions imply different PNGs; this assertion does not verify horizontal framing.
		TestFalse("Portrait differs from square", Portrait.Image.Data == Square.Image.Data);
	});

	It(TEXT("CaptureErrorsOnUnusableWorld"), [this]()
	{
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		FSceneCaptureResult Result;
		Handler.CaptureErrorsIn([&]()
		{
			Result = USceneCaptureToolset::Capture(
				nullptr, MakeDefaultCamera(), TEXT("BaseColor"), FSceneCaptureOptions{});
		});
		TestFalse("Script error raised", Handler.GetException().IsEmpty());
		TestTrue("Image data empty", Result.Image.Data.IsEmpty());
	});

	It(TEXT("PromotedModesListedUnderViewmodes"), [this]()
	{
		// Buffer-dispatched modes can belong to ViewModes. Availability is configuration-dependent.
		static const TCHAR* PromotedModes[] =
		{
			TEXT("VisualizeNanite"),
			TEXT("VisualizeMegaLights"),
			TEXT("VisualizeVirtualShadowMap"),
			TEXT("VisualizeSubstrate"),
			TEXT("AmbientOcclusion"),
			TEXT("Specular"),
		};

		TArray<FSceneCaptureMode> ViewmodesList = USceneCaptureToolset::ListModes(true);

		for (const TCHAR* ModeName : PromotedModes)
		{
			bool bFound = false;
			for (const FSceneCaptureMode& M : ViewmodesList)
			{
				if (M.Name == FString(ModeName))
				{
					bFound = true;
					TestTrue(FString::Printf(TEXT("'%s' group is ViewModes"), ModeName),
						M.Group == ESceneCaptureModeGroup::ViewModes);
					break;
				}
			}
			TestTrue(FString::Printf(TEXT("'%s' present in viewmodes list"), ModeName), bFound);
		}
	});

	It(TEXT("EveryListedModeAcceptedByCapture"), [this]()
	{
		if (!FApp::CanEverRender())
		{
			AddInfo(TEXT("Skipped: rendering not available."));
			return;
		}

		UWorld* World = FindEditorWorld();
		if (!World)
		{
			AddInfo(TEXT("Skipped: no Editor world available."));
			return;
		}

		ACameraActor* CameraActor = World->SpawnActor<ACameraActor>(ACameraActor::StaticClass());
		if (!TestNotNull("Camera spawned", CameraActor))
		{
			return;
		}
		AStaticMeshActor* MeshActor = World->SpawnActor<AStaticMeshActor>(AStaticMeshActor::StaticClass());
		ON_SCOPE_EXIT
		{
			CameraActor->Destroy();
			if (MeshActor)
			{
				MeshActor->Destroy();
			}
		};

		CameraActor->SetActorLocationAndRotation(FVector(-200.f, 0.f, 0.f), FRotator::ZeroRotator);
		if (MeshActor)
		{
			MeshActor->SetActorLocation(FVector(200.f, 0.f, 0.f));
		}

		FMinimalViewInfo ViewInfo;
		CameraActor->CalcCamera(0.f, ViewInfo);
		FSceneCaptureCamera Cam;
		Cam.Location       = ViewInfo.Location;
		Cam.Rotation       = ViewInfo.Rotation;
		Cam.ProjectionMode = ViewInfo.ProjectionMode;
		Cam.FOV            = ViewInfo.FOV > 0.f ? ViewInfo.FOV : 90.f;

		TArray<FSceneCaptureMode> AllModes = USceneCaptureToolset::ListModes();
		for (const FSceneCaptureMode& Mode : AllModes)
		{
			UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
			FSceneCaptureResult Result;
			Handler.CaptureErrorsIn([&]()
			{
				Result = USceneCaptureToolset::Capture(World, Cam, Mode.Name, FSceneCaptureOptions{});
			});

			TestTrue(FString::Printf(TEXT("'%s' no script error"), *Mode.Name), Handler.GetException().IsEmpty());
			TestFalse(FString::Printf(TEXT("'%s' data non-empty"), *Mode.Name), Result.Image.Data.IsEmpty());
		}
	});

	It(TEXT("CaptureUsesSetFromImageView"), [this]()
	{
		if (!FApp::CanEverRender())
		{
			AddInfo(TEXT("Skipped: rendering not available."));
			return;
		}

		UWorld* World = FindEditorWorld();
		if (!World)
		{
			AddInfo(TEXT("Skipped: no Editor world available."));
			return;
		}

		FSceneCaptureOptions Opts;
		Opts.Width  = 512;
		Opts.Height = 256;

		FSceneCaptureResult Result = USceneCaptureToolset::Capture(
			World, MakeDefaultCamera(), TEXT("BaseColor"), Opts);
		TestFalse("Image data non-empty", Result.Image.Data.IsEmpty());

		const FIntPoint Dims = DecodePngDimensions(Result.Image.Data);
		TestEqual("Decoded width matches requested", Dims.X, 512);
		TestEqual("Decoded height matches requested", Dims.Y, 256);
	});

	It(TEXT("CaptureGameViewportCompletesWithImageWhenViewportPresent"), [this]()
	{
		if (!FApp::CanEverRender())
		{
			AddInfo(TEXT("Skipped: rendering not available."));
			return;
		}

		// Some Game worlds have no game viewport (for example a UEFN edit session's world), so require one.
		UWorld* GameWorld = nullptr;
		for (const FSceneCaptureWorldInfo& W : USceneCaptureToolset::ListWorlds())
		{
			if ((W.WorldType == EWorldType::PIE || W.WorldType == EWorldType::Game) && W.World && W.World->GetGameViewport())
			{
				GameWorld = W.World;
				break;
			}
		}
		if (!GameWorld)
		{
			AddInfo(TEXT("Skipped: no PIE/Game world with a game viewport (start a PIE session to exercise this path)."));
			return;
		}

		// Pin the configured maximum above every request below, so only the requested MaxResolution limits the size.
		FScopedCVar<int32> ConfiguredMaxResolutionCVar(TEXT("r.SceneCaptureToolset.MaxResolution"), 4096);
		FSceneCaptureResult Result = USceneCaptureToolset::CaptureGameViewport(GameWorld);
		if (!TestFalse("Image data non-empty", Result.Image.Data.IsEmpty()))
		{
			return;
		}
		TestTrue("Default longest edge is at most 1024", FMath::Max(Result.Width, Result.Height) <= 1024);
		TestEqual("Decoded size matches reported size", DecodePngDimensions(Result.Image.Data), FIntPoint(Result.Width, Result.Height));

		// A smaller MaxResolution scales the viewport down further, keeping its aspect ratio.
		const int32 MaxResolution = 64;
		const FSceneCaptureResult Scaled = USceneCaptureToolset::CaptureGameViewport(GameWorld, MaxResolution);
		if (!TestFalse("Scaled image data non-empty", Scaled.Image.Data.IsEmpty()))
		{
			return;
		}
		const int32 LongestEdge = FMath::Max(Result.Width, Result.Height);
		const int32 ScaledLongestEdge = FMath::Max(Scaled.Width, Scaled.Height);
		TestEqual("Longest edge is MaxResolution", ScaledLongestEdge, FMath::Min(MaxResolution, LongestEdge));
		// Each side is rounded to a whole pixel, so allow one pixel of difference from the exact scale.
		const double Scale = static_cast<double>(ScaledLongestEdge) / LongestEdge;
		TestTrue("Aspect ratio kept", FMath::Abs(Scaled.Width - Result.Width * Scale) <= 1.0 && FMath::Abs(Scaled.Height - Result.Height * Scale) <= 1.0);
		TestEqual("Decoded scaled size matches reported size", DecodePngDimensions(Scaled.Image.Data), FIntPoint(Scaled.Width, Scaled.Height));
		const auto HasClampWarning = [](const FSceneCaptureResult& Capture)
		{
			return Capture.Warnings.ContainsByPredicate([](const FString& Warning)
			{
				return Warning.Contains(TEXT("MaxResolution clamped"));
			});
		};
		TestFalse("Requested scale-down is not a warning", HasClampWarning(Scaled));

		// A configured maximum below the requested MaxResolution wins, and is reported.
		const int32 ConfiguredMaxResolution = MaxResolution / 2;
		FScopedCVar<int32> LoweredMaxResolutionCVar(TEXT("r.SceneCaptureToolset.MaxResolution"), ConfiguredMaxResolution, TEXT("LoweredMaxResolution"));
		const FSceneCaptureResult Capped = USceneCaptureToolset::CaptureGameViewport(GameWorld, MaxResolution);
		if (!TestFalse("Capped image data non-empty", Capped.Image.Data.IsEmpty()))
		{
			return;
		}
		TestEqual("Longest edge is the configured maximum", FMath::Max(Capped.Width, Capped.Height), FMath::Min(ConfiguredMaxResolution, LongestEdge));
		TestEqual("Configured cap is a warning", HasClampWarning(Capped), LongestEdge > ConfiguredMaxResolution);
	});

	It(TEXT("CaptureGameViewportErrorsOnNonPositiveMaxResolution"), [this]()
	{
		// The editor world passes the world check, so MaxResolution is validated before any viewport is needed.
		UWorld* World = FindEditorWorld();
		if (!World)
		{
			AddInfo(TEXT("Skipped: no Editor world available."));
			return;
		}

		for (const int32 MaxResolution : { 0, -1 })
		{
			UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
			FSceneCaptureResult Result;
			Handler.CaptureErrorsIn([&Result, World, MaxResolution]()
			{
				Result = USceneCaptureToolset::CaptureGameViewport(World, MaxResolution);
			});
			TestTrue(FString::Printf(TEXT("MaxResolution %d is rejected"), MaxResolution),
				Handler.GetException().Contains(TEXT("MaxResolution must be greater than zero")));
			TestTrue(FString::Printf(TEXT("MaxResolution %d returns no image"), MaxResolution), Result.Image.Data.IsEmpty());
		}
	});

	It(TEXT("CaptureGameViewportErrorsWhenNoViewport"), [this]()
	{

		UWorld* World = FindEditorWorld();

		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		FSceneCaptureResult Result;
		Handler.CaptureErrorsIn([&]()
		{
			Result = USceneCaptureToolset::CaptureGameViewport(World);
		});
		TestFalse("Script error raised", Handler.GetException().IsEmpty());
		TestTrue("Image data empty", Result.Image.Data.IsEmpty());
	});

	It(TEXT("GBufferChannelsAliasEngineBufferVis"), [this]()
	{
		if (!FApp::CanEverRender())
		{
			AddInfo(TEXT("Skipped: rendering not available."));
			return;
		}

		UWorld* World = FindEditorWorld();
		if (!World)
		{
			AddInfo(TEXT("Skipped: no Editor world available."));
			return;
		}

		// Normal aliases WorldNormal; the other GBuffer names match their material keys.
		const TArray<TPair<FString, FString>> Aliases = {
			{ TEXT("Normal"), TEXT("WorldNormal") },
		};

		FSceneCaptureCamera Cam = MakeDefaultCamera();
		for (const TPair<FString, FString>& Alias : Aliases)
		{
			FSceneCaptureResult ViaAlias = USceneCaptureToolset::Capture(World, Cam, Alias.Key, FSceneCaptureOptions{});
			FSceneCaptureResult ViaKey   = USceneCaptureToolset::Capture(World, Cam, Alias.Value, FSceneCaptureOptions{});
			TestFalse(FString::Printf(TEXT("%s produced an image"), *Alias.Key), ViaAlias.Image.Data.IsEmpty());
			TestTrue(
				FString::Printf(TEXT("%s matches engine key %s"), *Alias.Key, *Alias.Value),
				ViaAlias.Image.Data == ViaKey.Image.Data);
		}
	});

	It(TEXT("ListModesAllCoversEveryGroup"), [this]()
	{
		TArray<FSceneCaptureMode> Modes = USceneCaptureToolset::ListModes();
		TestTrue("Non-empty result", Modes.Num() > 0);

		bool bHasGBuffer   = false;
		bool bHasViewModes = false;
		bool bHasBuffer    = false;
		for (const FSceneCaptureMode& M : Modes)
		{
			bHasGBuffer   |= (M.Group == ESceneCaptureModeGroup::GBuffer);
			bHasViewModes |= (M.Group == ESceneCaptureModeGroup::ViewModes);
			bHasBuffer    |= (M.Group == ESceneCaptureModeGroup::Buffer);
		}
		TestTrue("GBuffer group present",   bHasGBuffer);
		TestTrue("ViewModes group present", bHasViewModes);
		TestTrue("Buffer group present",    bHasBuffer);
	});

	It(TEXT("ListModesGroupsGbufferNamesUnderGbuffer"), [this]()
	{
		const TArray<FString> GBufferNames = {
			TEXT("BaseColor"), TEXT("Normal"), TEXT("SceneDepth")
		};

		for (const FSceneCaptureMode& M : USceneCaptureToolset::ListModes())
		{
			if (GBufferNames.Contains(M.Name))
			{
				TestTrue(FString::Printf(TEXT("%s: group is GBuffer"), *M.Name),
					M.Group == ESceneCaptureModeGroup::GBuffer);
			}
		}
	});

	// Static rows and their buffer aliases must not produce duplicate discovery entries.
	It(TEXT("ListModesNamesAreUnique"), [this]()
	{
		TArray<FSceneCaptureMode> AllModes = USceneCaptureToolset::ListModes();
		TestTrue("Non-empty result", AllModes.Num() > 0);

		TSet<FString> Seen;
		for (const FSceneCaptureMode& M : AllModes)
		{
			bool bAlreadySeen = false;
			Seen.Add(M.Name, &bAlreadySeen);
			TestFalse(FString::Printf(TEXT("'%s' listed only once"), *M.Name), bAlreadySeen);
		}
	});

	It(TEXT("ListModesBufferGroupOmitsNamesOwnedByOtherGroups"), [this]()
	{
		const TArray<FString> OwnedElsewhere = {
			TEXT("BaseColor"), TEXT("SceneDepth"), TEXT("AmbientOcclusion"),
			TEXT("Specular"), TEXT("WorldNormal")
		};

		int32 BufferModeCount = 0;
		for (const FSceneCaptureMode& M : USceneCaptureToolset::ListModes())
		{
			if (M.Group != ESceneCaptureModeGroup::Buffer)
			{
				continue;
			}
			++BufferModeCount;

			for (const FString& Owned : OwnedElsewhere)
			{
				TestFalse(FString::Printf(TEXT("buffer group must not re-list '%s'"), *Owned), M.Name == Owned);
			}
		}
		TestTrue("Non-empty buffer result", BufferModeCount > 0);
	});

	It(TEXT("CaptureRejectsUnknownAndWrongCaseModeName"), [this]()
	{
		TArray<FSceneCaptureWorldInfo> Worlds = USceneCaptureToolset::ListWorlds();
		if (!TestTrue("World available", Worlds.Num() > 0))
		{
			return;
		}

		{
			UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
			FSceneCaptureResult Result;
			Handler.CaptureErrorsIn([&]()
			{
				Result = USceneCaptureToolset::Capture(
					Worlds[0].World, MakeDefaultCamera(), TEXT("__not_a_mode__"), FSceneCaptureOptions{});
			});
			TestFalse("Script error raised for unknown mode", Handler.GetException().IsEmpty());
			TestTrue("Data empty for unknown mode", Result.Image.Data.IsEmpty());
		}

		{
			UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
			FSceneCaptureResult Result;
			Handler.CaptureErrorsIn([&]()
			{
				Result = USceneCaptureToolset::Capture(
					Worlds[0].World, MakeDefaultCamera(), TEXT("unlit"), FSceneCaptureOptions{});
			});
			TestFalse("Script error raised for wrong-case name", Handler.GetException().IsEmpty());
			TestTrue("Data empty for wrong-case name", Result.Image.Data.IsEmpty());
		}
	});

	It(TEXT("CaptureErrorsOnInvalidCamera"), [this]()
	{
		TArray<FSceneCaptureWorldInfo> Worlds = USceneCaptureToolset::ListWorlds();
		if (!TestTrue("World available", Worlds.Num() > 0))
		{
			return;
		}

		FSceneCaptureCamera BadCam;
		BadCam.ProjectionMode = ECameraProjectionMode::Perspective;
		BadCam.FOV = 0.f;

		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		FSceneCaptureResult Result;
		Handler.CaptureErrorsIn([&]()
		{
			Result = USceneCaptureToolset::Capture(
				Worlds[0].World, BadCam, TEXT("BaseColor"), FSceneCaptureOptions{});
		});
		TestFalse("Script error raised for invalid camera", Handler.GetException().IsEmpty());
		TestTrue("Data empty for invalid camera", Result.Image.Data.IsEmpty());
		TestTrue(TEXT("FailedSceneCapture_NoProvenance"), Result.Metadata.Path == ESceneCapturePath::Unknown);
		TestFalse(TEXT("FailedSceneCapture_NoImageLabel"), Result.Image.Label.IsSet());
	});

	It(TEXT("CaptureRejectsInvalidClipPlanes"), [this]()
	{
		FSceneCaptureCamera Camera = MakeDefaultCamera();
		Camera.PerspectiveNearClipPlane = -1.0f;
		UE::ToolsetRegistry::FToolCallExceptionHandler PerspectiveHandler;
		PerspectiveHandler.CaptureErrorsIn([&Camera]()
		{
			USceneCaptureToolset::Capture(nullptr, Camera, TEXT("Lit"), FSceneCaptureOptions{});
		});
		TestTrue(TEXT("NegativeNearPlane_RejectedBeforeWorld"), PerspectiveHandler.GetException().Contains(TEXT("invalid camera")));

		Camera.ProjectionMode = ECameraProjectionMode::Orthographic;
		Camera.OrthographicClipPlanes = FVector2D(100.0, 50.0);
		UE::ToolsetRegistry::FToolCallExceptionHandler OrthoHandler;
		OrthoHandler.CaptureErrorsIn([&Camera]()
		{
			USceneCaptureToolset::Capture(nullptr, Camera, TEXT("Lit"), FSceneCaptureOptions{});
		});
		TestTrue(TEXT("ReversedOrthoPlanes_RejectedBeforeWorld"), OrthoHandler.GetException().Contains(TEXT("invalid camera")));
	});

	It(TEXT("VisualizeSubModeSetsNamedMode"), [this]()
	{
		if (!FApp::CanEverRender())
		{
			AddInfo(TEXT("Skipped: rendering not available."));
			return;
		}

		UWorld* World = FindEditorWorld();
		if (!World)
		{
			AddInfo(TEXT("Skipped: no Editor world available."));
			return;
		}

		if (!IsModeAvailable(TEXT("VisualizeNanite")))
		{
			AddInfo(TEXT("Skipped: VisualizeNanite unavailable in this configuration."));
			return;
		}

		const FSceneCaptureCamera Cam = MakeDefaultCamera();

		FSceneCaptureOptions DefaultOpts;
		FSceneCaptureOptions SubModeOpts;
		SubModeOpts.VisualizationSubMode = TEXT("Triangles");

		UE::ToolsetRegistry::FToolCallExceptionHandler HandlerDefault;
		FSceneCaptureResult Default;
		HandlerDefault.CaptureErrorsIn([&]()
		{
			Default = USceneCaptureToolset::Capture(World, Cam, TEXT("VisualizeNanite"), DefaultOpts);
		});
		UE::ToolsetRegistry::FToolCallExceptionHandler HandlerSubMode;
		FSceneCaptureResult SubMode;
		HandlerSubMode.CaptureErrorsIn([&]()
		{
			SubMode = USceneCaptureToolset::Capture(World, Cam, TEXT("VisualizeNanite"), SubModeOpts);
		});
		TestTrue("Default no script error", HandlerDefault.GetException().IsEmpty());
		TestTrue("SubMode no script error", HandlerSubMode.GetException().IsEmpty());
		TestFalse("Default data non-empty", Default.Image.Data.IsEmpty());
		TestFalse("SubMode data non-empty", SubMode.Image.Data.IsEmpty());

		// Checks sub-mode acceptance, not rendering differences between sub-modes.
	});

	It(TEXT("InvalidVisualizationSubModeErrors"), [this]()
	{
		TArray<FSceneCaptureWorldInfo> Worlds = USceneCaptureToolset::ListWorlds();
		if (!TestTrue("World available", Worlds.Num() > 0))
		{
			return;
		}

		// Skip unavailable modes so the error exercises sub-mode validation, not the parent gate.
		if (!IsModeAvailable(TEXT("VisualizeNanite")))
		{
			AddInfo(TEXT("Skipped: VisualizeNanite unavailable in this configuration."));
			return;
		}

		FSceneCaptureOptions BadOpts;
		BadOpts.VisualizationSubMode = TEXT("__not_a_valid_submode_name__");

		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		FSceneCaptureResult Result;
		Handler.CaptureErrorsIn([&]()
		{
			Result = USceneCaptureToolset::Capture(
				Worlds[0].World, MakeDefaultCamera(), TEXT("VisualizeNanite"), BadOpts);
		});
		TestFalse("Script error raised for invalid sub-mode", Handler.GetException().IsEmpty());
		TestTrue("Data empty for invalid sub-mode", Result.Image.Data.IsEmpty());
	});

	It(TEXT("AvailabilityHonestForBuildConfig"), [this]()
	{
		TArray<FSceneCaptureMode> Modes = USceneCaptureToolset::ListModes(true);

		FEngineShowFlags Flags(ESFIM_Game);
		Flags.SetVisualizeLightCulling(true);
		for (const FSceneCaptureMode& M : Modes)
		{
			if (M.Name == TEXT("LightComplexity"))
			{
				TestEqual(TEXT("LightComplexity_CompiledFlagSupport"), M.bAvailable, Flags.VisualizeLightCulling != 0);
				break;
			}
		}

		// Use the renderer's runtime predicates, not just WITH_DEBUG_VIEW_MODES.
		struct FDebugViewModeGate
		{
			const TCHAR* Name;
			EDebugViewShaderMode ShaderMode;
		};
		const FDebugViewModeGate DebugViewModeGated[] = {
			{ TEXT("Wireframe"),                      DVSM_None },
			{ TEXT("PlayerCollision"),                DVSM_None },
			{ TEXT("VisibilityCollision"),            DVSM_None },
			{ TEXT("ShaderComplexity"),               DVSM_ShaderComplexity },
			{ TEXT("QuadOverdraw"),                   DVSM_QuadComplexity },
			{ TEXT("ShaderComplexityWithQuads"),      DVSM_ShaderComplexityContainedQuadOverhead },
			{ TEXT("StationaryLightOverlap"),         DVSM_None },
			{ TEXT("LightmapDensity"),                DVSM_None },
			{ TEXT("LODColoration"),                  DVSM_None },
			{ TEXT("HLODColoration"),                 DVSM_None },
		};
		for (const FDebugViewModeGate& Gate : DebugViewModeGated)
		{
			const bool bExpectedAvailable = AllowDebugViewmodes()
				&& (Gate.ShaderMode == DVSM_None
					|| AllowDebugViewShaderMode(Gate.ShaderMode, GMaxRHIShaderPlatform, GMaxRHIFeatureLevel));
			bool bFound = false;
			for (const FSceneCaptureMode& M : Modes)
			{
				if (M.Name == Gate.Name)
				{
					bFound = true;
					TestEqual(FString::Printf(TEXT("'%s' bAvailable tracks renderer gates"), Gate.Name),
						M.bAvailable, bExpectedAvailable);
					break;
				}
			}
			TestTrue(FString::Printf(TEXT("'%s' is a known mode"), Gate.Name), bFound);
		}

		// Nanite visualization must be unavailable when the renderer would skip it.
		for (const FSceneCaptureMode& M : Modes)
		{
			if (M.Name == TEXT("VisualizeNanite"))
			{
				TestEqual(TEXT("VisualizeNanite bAvailable tracks UseNanite()"),
					M.bAvailable, UseNanite(GMaxRHIShaderPlatform));
				break;
			}
		}

		// This editor check covers flag lookup, not whether scene content activates each pass.
		const TArray<FString> ShowFlagModes = {
			TEXT("VisualizeHDR"),
			TEXT("GBufferHints"),
			TEXT("VisualizeSkyAtmosphere"),
			TEXT("VisualizeSkyLightIlluminance"),
			TEXT("VisualizeLocalFogVolumes"),
			TEXT("VisualizePostProcessStack"),
		};
		for (const FString& Name : ShowFlagModes)
		{
			for (const FSceneCaptureMode& M : Modes)
			{
				if (M.Name == Name)
				{
					const bool bFlagReachable = FEngineShowFlags::FindIndexByName(*Name) >= 0;
					TestEqual(FString::Printf(TEXT("'%s' bAvailable matches show-flag reachability"), *Name),
						M.bAvailable, bFlagReachable);
					break;
				}
			}
		}
	});

	Describe(TEXT("WorldUnitDepthModes"), [this]()
	{
		It(TEXT("OmitsUnsupportedTargetsFromDiscovery"), [this]()
		{
			const TArray<FSceneCaptureMode> Modes = USceneCaptureToolset::ListModes();
			for (const FString& Name : { FString(TEXT("SceneDepthWorldUnits")), FString(TEXT("CustomDepthWorldUnits")) })
			{
				TestFalse(Name + TEXT("_NotListed"), Modes.ContainsByPredicate([&Name](const FSceneCaptureMode& Mode)
				{
					return Mode.Name == Name;
				}));
				UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
				FSceneCaptureModeDetails Details;
				Handler.CaptureErrorsIn([&Details, &Name]()
				{
					Details = USceneCaptureToolset::DescribeMode(Name);
				});
				TestTrue(Name + TEXT("_DescribeRejected"), Handler.GetException().Contains(TEXT("unrecognized mode")));
				TestTrue(Name + TEXT("_DescribeNoMode"), Details.Mode.Name.IsEmpty());
			}
			TestTrue(TEXT("NormalizedSceneDepthRemainsListed"), Modes.ContainsByPredicate([](const FSceneCaptureMode& Mode)
			{
				return Mode.Name == TEXT("SceneDepth");
			}));
			if (AllowDebugViewmodes())
			{
				TestTrue(TEXT("NormalizedCustomDepthRemainsListed"), Modes.ContainsByPredicate([](const FSceneCaptureMode& Mode)
				{
					return Mode.Name == TEXT("CustomDepth");
				}));
			}
		});

		It(TEXT("RejectsDirectCaptureRequests"), [this]()
		{
			if (!FApp::CanEverRender())
			{
				AddInfo(TEXT("Skipped capture rejection: rendering unavailable."));
				return;
			}
			FScopedSceneCaptureTestWorld World;
			for (const FString& Name : { FString(TEXT("SceneDepthWorldUnits")), FString(TEXT("CustomDepthWorldUnits")) })
			{
				UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
				FSceneCaptureResult Result;
				Handler.CaptureErrorsIn([&Result, &World, &Name]()
				{
					Result = USceneCaptureToolset::Capture(World.GetWorld(), MakeDefaultCamera(), Name, FSceneCaptureOptions{});
				});
				TestTrue(Name + TEXT("_CaptureRejected"), Handler.GetException().Contains(TEXT("encodes scene units")));
				TestTrue(Name + TEXT("_ExplainsOutputRequirement"), Handler.GetException().Contains(TEXT("floating-point output")));
				TestTrue(Name + TEXT("_SuggestsDiscovery"), Handler.GetException().Contains(TEXT("ListModes")));
				TestTrue(Name + TEXT("_NoImage"), Result.Image.Data.IsEmpty());
			}
		});
	});

	It(TEXT("StationaryOverlapRejectsGameScenes"), [this]()
	{
		if (!FApp::CanEverRender())
		{
			AddInfo(TEXT("Skipped capture rejection: rendering unavailable."));
			return;
		}
		FScopedSceneCaptureTestWorld World(EWorldType::Game);
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		FSceneCaptureResult Result;
		Handler.CaptureErrorsIn([&Result, &World]()
		{
			Result = USceneCaptureToolset::Capture(World.GetWorld(), MakeDefaultCamera(), TEXT("StationaryLightOverlap"), FSceneCaptureOptions{});
		});
		TestTrue(TEXT("StationaryOverlap_EditorSceneRequired"), Handler.GetException().Contains(TEXT("requires an editor scene")));
		TestTrue(TEXT("StationaryOverlap_NoImage"), Result.Image.Data.IsEmpty());
	});

	It(TEXT("SSRUnavailableWithoutViewState"), [this]()
	{
		TestFalse(TEXT("SSR_NoViewState_Unavailable"), IsModeAvailable(TEXT("VisualizeSSR")));
		if (!FApp::CanEverRender())
		{
			AddInfo(TEXT("Skipped capture rejection: rendering not available."));
			return;
		}
		FScopedSceneCaptureTestWorld World;
		if (!TestNotNull(TEXT("SSR_WorldCreated"), World.GetWorld()))
		{
			return;
		}
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		FSceneCaptureResult Result;
		Handler.CaptureErrorsIn([&Result, &World]()
		{
			Result = USceneCaptureToolset::Capture(World.GetWorld(), MakeDefaultCamera(), TEXT("VisualizeSSR"), FSceneCaptureOptions{});
		});
		TestTrue(TEXT("SSR_ExplainsMissingViewState"), Handler.GetException().Contains(TEXT("requires view state")));
		TestTrue(TEXT("SSR_NoImage"), Result.Image.Data.IsEmpty());
	});

	It(TEXT("SubstrateAvailabilityMatchesProjectSupport"), [this]()
	{
		const bool bSubstrateAvailable = Substrate::IsSubstrateEnabled()
			&& !GetSubstrateVisualizationData().GetModeMap().IsEmpty();
		TestEqual(TEXT("Substrate_Availability"), IsModeAvailable(TEXT("VisualizeSubstrate")), bSubstrateAvailable);
		if (bSubstrateAvailable || !FApp::CanEverRender())
		{
			return;
		}
		FScopedSceneCaptureTestWorld World;
		if (!TestNotNull(TEXT("Substrate_WorldCreated"), World.GetWorld()))
		{
			return;
		}
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		FSceneCaptureResult Result;
		Handler.CaptureErrorsIn([&Result, &World]()
		{
			Result = USceneCaptureToolset::Capture(World.GetWorld(), MakeDefaultCamera(), TEXT("VisualizeSubstrate"), FSceneCaptureOptions{});
		});
		TestTrue(TEXT("Substrate_ExplainsUnavailableMode"), Handler.GetException().Contains(TEXT("Substrate")));
		TestTrue(TEXT("Substrate_NoImage"), Result.Image.Data.IsEmpty());
	});

	It(TEXT("VSMAvailabilityMatchesRendererSupport"), [this]()
	{
		const FSceneCaptureModeDetails Details = USceneCaptureToolset::DescribeMode(TEXT("VisualizeVirtualShadowMap"));
		TestEqual(TEXT("VSM_Availability"), Details.Mode.bAvailable, UseVirtualShadowMaps(GMaxRHIShaderPlatform));
		if (!Details.Mode.bAvailable)
		{
			TestTrue(TEXT("VSM_ActionableReason"), Details.Mode.UnavailableReason.Contains(TEXT("r.Shadow.Virtual.Enable")));
		}
	});

	It(TEXT("ColorGradingAvailabilityMatchesSession"), [this]()
	{
		const FSceneCaptureModeDetails Details = USceneCaptureToolset::DescribeMode(TEXT("VisualizeColorGrading"));
		const bool bExpectedAvailable = !FApp::IsUnattended()
			&& IsFeatureLevelSupported(GMaxRHIShaderPlatform, ERHIFeatureLevel::SM6)
			&& FEngineShowFlags::FindIndexByName(TEXT("VisualizeColorGrading")) >= 0;
		TestEqual(TEXT("ColorGrading_Availability"), Details.Mode.bAvailable, bExpectedAvailable);
		if (FApp::IsUnattended())
		{
			TestTrue(TEXT("ColorGrading_ActionableReason"), Details.Mode.UnavailableReason.Contains(TEXT("unattended")));
		}
	});

	It(TEXT("UnavailableModeErrors"), [this]()
	{
		if (!FApp::CanEverRender())
		{
			AddInfo(TEXT("Skipped: rendering not available."));
			return;
		}

		UWorld* World = FindEditorWorld();
		if (!World)
		{
			AddInfo(TEXT("Skipped: no Editor world available."));
			return;
		}

		TArray<FSceneCaptureMode> AllModes = USceneCaptureToolset::ListModes(true);
		for (const FSceneCaptureMode& Mode : AllModes)
		{
			if (Mode.bAvailable)
			{
				continue;
			}

			UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
			FSceneCaptureResult Result;
			Handler.CaptureErrorsIn([&]()
			{
				Result = USceneCaptureToolset::Capture(World, MakeDefaultCamera(), Mode.Name, FSceneCaptureOptions{});
			});
			TestFalse(FString::Printf(TEXT("'%s' script error raised (unavailable must error)"), *Mode.Name), Handler.GetException().IsEmpty());
			TestTrue(FString::Printf(TEXT("'%s' data empty (unavailable must not return image)"), *Mode.Name), Result.Image.Data.IsEmpty());
		}
	});

	It(TEXT("RemovedModesAbsentAndError"), [this]()
	{
		TArray<FSceneCaptureMode> AllModes = USceneCaptureToolset::ListModes();

		// Unsupported or redundant modes must remain unlisted and reject capture.
		const TArray<FString> RemovedNames = {
			TEXT("DeviceDepth"),
			TEXT("GlobalIllumination"),
			TEXT("LumenReflections"),
			TEXT("ScreenSpaceReflections"),
		};
		for (const FString& Name : RemovedNames)
		{
			bool bFound = false;
			for (const FSceneCaptureMode& M : AllModes)
			{
				if (M.Name == Name)
				{
					bFound = true;
					break;
				}
			}
			TestFalse(FString::Printf(TEXT("'%s' absent from ListModes"), *Name), bFound);

			TArray<FSceneCaptureWorldInfo> Worlds = USceneCaptureToolset::ListWorlds();
			if (Worlds.Num() > 0)
			{
				UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
				FSceneCaptureResult Result;
				Handler.CaptureErrorsIn([&]()
				{
					Result = USceneCaptureToolset::Capture(Worlds[0].World, MakeDefaultCamera(), Name, FSceneCaptureOptions{});
				});
				TestFalse(FString::Printf(TEXT("'%s' script error raised"), *Name), Handler.GetException().IsEmpty());
				TestTrue(FString::Printf(TEXT("'%s' data empty"), *Name), Result.Image.Data.IsEmpty());
			}
		}
	});

}

#endif // WITH_DEV_AUTOMATION_TESTS
