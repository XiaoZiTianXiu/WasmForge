// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Blueprints/DisplayClusterBlueprint.h"
#include "Camera/CameraComponent.h"
#include "Components/DisplayClusterICVFXCameraComponent.h"
#include "Containers/Ticker.h"
#include "DisplayClusterConfigurationTypes.h"
#include "DisplayClusterRootActor.h"
#include "DisplayClusterScriptTestUtils.h"
#include "DisplayClusterTestUtils.h"
#include "Editor.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::DisplayCluster::Script::Tests::StageActor
{
	/** ICVFX cameras added to the test stage, in creation order */
	constexpr int32 NumCameras = 3;
	const TCHAR* const CameraNames[NumCameras] = { TEXT("ICVFXCamera_A"), TEXT("ICVFXCamera_B"), TEXT("ICVFXCamera_C") };

	/** Camera names as one string, for readable test messages */
	FString JoinNames(const TArray<FString>& Names)
	{
		return FString::Join(Names, TEXT(", "));
	}

	/** Camera component the preview test's viewport renders from */
	const TCHAR* const PreviewCameraName = TEXT("PreviewCamera");

	/** Adds a registered instance component of type T named Name to Stage */
	template <typename T>
	T* AddInstanceComponent(ADisplayClusterRootActor* Stage, const TCHAR* Name)
	{
		if (Stage == nullptr)
		{
			return nullptr;
		}

		T* Component = NewObject<T>(Stage, Name, RF_Transactional);
		if (Component == nullptr)
		{
			return nullptr;
		}

		Component->SetupAttachment(Stage->GetRootComponent());
		Stage->AddInstanceComponent(Component);
		Component->RegisterComponent();
		return Component;
	}
}

BEGIN_DEFINE_SPEC(FStageActorScriptSpec, "DisplayCluster.Script.StageActor", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

	UDisplayClusterBlueprint* Blueprint = nullptr;
	UWorld* World = nullptr;
	ADisplayClusterRootActor* Stage = nullptr;

	/** A stage spawned into the editor world, which ticks (and so renders previews) every editor frame */
	ADisplayClusterRootActor* EditorWorldStage = nullptr;

	FTSTicker::FDelegateHandle TickerHandle;

	/** Creates Blueprint (1 node, 1 viewport) and Stage in a test world with three ICVFX cameras */
	bool CreateStageWithCameras();

	/** The stage's ICVFX camera called Name, or null */
	UDisplayClusterICVFXCameraComponent* FindCamera(const FString& Name) const;

	/** Calls SetInnerFrustumPriority through ProcessEvent and checks that it raises an error containing ExpectedError */
	void ExpectSetPriorityRaises(const TArray<FString>& Names, const FString& ExpectedError);

	/** Calls GetPreviewTexture through ProcessEvent; returns the texture (null if it raised) */
	UTextureRenderTarget2D* CallGetPreviewTexture(ADisplayClusterRootActor* Target, const FString& ViewportId, FString& OutError);

END_DEFINE_SPEC(FStageActorScriptSpec)

bool FStageActorScriptSpec::CreateStageWithCameras()
{
	using namespace UE::DisplayCluster::Script::Tests::StageActor;

	Blueprint = DisplayClusterScriptTestUtils::CreateTestConfigAsset(1, 1);
	World = DisplayClusterTestUtils::CreateWorld();
	Stage = DisplayClusterScriptTestUtils::PlaceTestStage(World, Blueprint);
	if (Stage == nullptr)
	{
		AddError(TEXT("Couldn't place the test stage"));
		return false;
	}

	for (const TCHAR* CameraName : CameraNames)
	{
		if (AddInstanceComponent<UDisplayClusterICVFXCameraComponent>(Stage, CameraName) == nullptr)
		{
			AddError(FString::Printf(TEXT("Couldn't add camera %s"), CameraName));
			return false;
		}
	}

	return true;
}

UDisplayClusterICVFXCameraComponent* FStageActorScriptSpec::FindCamera(const FString& Name) const
{
	return Stage ? Stage->GetComponentByName<UDisplayClusterICVFXCameraComponent>(Name) : nullptr;
}

void FStageActorScriptSpec::ExpectSetPriorityRaises(const TArray<FString>& Names, const FString& ExpectedError)
{
	DisplayClusterScriptTestUtils::FScriptCallParams Params(Stage, TEXT("SetInnerFrustumPriority"));
	Params.Set<TArray<FString>>(TEXT("CameraNames"), Names);

	const TArray<FString> PriorityBefore = Stage->GetInnerFrustumPriority();
	const int32 NumTransactionsBefore = DisplayClusterScriptTestUtils::GetNumUndoableTransactions();

	FString Error;
	using UE::DisplayCluster::Script::Tests::StageActor::JoinNames;
	const FString CaseDescription = JoinNames(Names);
	TestTrue(FString::Printf(TEXT("[%s] raises"), *CaseDescription), DisplayClusterScriptTestUtils::CallAndCaptureScriptError(Params, Error));
	TestTrue(FString::Printf(TEXT("[%s] error '%s' contains '%s'"), *CaseDescription, *Error, *ExpectedError), Error.Contains(ExpectedError));
	TestEqual(FString::Printf(TEXT("[%s] leaves the priority unchanged"), *CaseDescription), JoinNames(Stage->GetInnerFrustumPriority()), JoinNames(PriorityBefore));
	TestEqual(FString::Printf(TEXT("[%s] records no transaction"), *CaseDescription), DisplayClusterScriptTestUtils::GetNumUndoableTransactions(), NumTransactionsBefore);
}

UTextureRenderTarget2D* FStageActorScriptSpec::CallGetPreviewTexture(ADisplayClusterRootActor* Target, const FString& ViewportId, FString& OutError)
{
	DisplayClusterScriptTestUtils::FScriptCallParams Params(Target, TEXT("GetPreviewTexture"));
	Params.Set<FString>(TEXT("ViewportId"), ViewportId);

	if (DisplayClusterScriptTestUtils::CallAndCaptureScriptError(Params, OutError))
	{
		return nullptr;
	}

	UTextureRenderTarget2D** ReturnValue = Params.Find<UTextureRenderTarget2D*>(TEXT("ReturnValue"));
	return ReturnValue ? *ReturnValue : nullptr;
}

void FStageActorScriptSpec::Define()
{
	using namespace UE::DisplayCluster::Script::Tests::StageActor;

	AfterEach([this]()
	{
		if (TickerHandle.IsValid())
		{
			FTSTicker::GetCoreTicker().RemoveTicker(TickerHandle);
			TickerHandle.Reset();
		}

		DisplayClusterScriptTestUtils::ResetTransactions();

		if (EditorWorldStage)
		{
			if (UWorld* EditorWorld = EditorWorldStage->GetWorld())
			{
				EditorWorld->DestroyActor(EditorWorldStage);
			}
			EditorWorldStage = nullptr;
		}

		Stage = nullptr;

		if (World)
		{
			DisplayClusterTestUtils::CleanUpWorld(World);
			World = nullptr;
		}

		if (Blueprint)
		{
			DisplayClusterTestUtils::CleanUpAssetAndPackage(Blueprint);
			Blueprint = nullptr;
		}
	});

	Describe("SetInnerFrustumPriority", [this]()
	{
		It("reorders the priority and the cameras' render order", [this]()
		{
			if (!CreateStageWithCameras())
			{
				return;
			}

			const TArray<FString> NewOrder = { CameraNames[2], CameraNames[0], CameraNames[1] };
			Stage->SetInnerFrustumPriority(NewOrder);

			TestEqual(TEXT("GetInnerFrustumPriority returns the new order"), JoinNames(Stage->GetInnerFrustumPriority()), JoinNames(NewOrder));
			for (int32 Index = 0; Index < NewOrder.Num(); ++Index)
			{
				const UDisplayClusterICVFXCameraComponent* Camera = FindCamera(NewOrder[Index]);
				if (Camera == nullptr)
				{
					AddError(FString::Printf(TEXT("Camera %s is missing"), *NewOrder[Index]));
					return;
				}
				TestEqual(FString::Printf(TEXT("%s render order"), *NewOrder[Index]), Camera->CameraSettings.RenderSettings.RenderOrder, Index);
			}

			// Runtime rendering reads the list: the first camera gets the highest priority
			TestTrue(TEXT("The first camera has the highest runtime priority"),
				Stage->GetInnerFrustumPriority(NewOrder[0]) > Stage->GetInnerFrustumPriority(NewOrder[1]));
		});

		It("accepts names in any case and stores the component names", [this]()
		{
			if (!CreateStageWithCameras())
			{
				return;
			}

			Stage->SetInnerFrustumPriority({ FString(CameraNames[1]).ToUpper(), FString(CameraNames[2]).ToLower(), CameraNames[0] });
			const TArray<FString> Expected = { CameraNames[1], CameraNames[2], CameraNames[0] };
			TestEqualSensitive(TEXT("Names are stored as the components are named"), JoinNames(Stage->GetInnerFrustumPriority()), JoinNames(Expected));
		});

		It("records one transaction that undo and redo revert and reapply", [this]()
		{
			if (!CreateStageWithCameras())
			{
				return;
			}

			// Start from a set priority: with every render order unset (-1), rerunning the construction script (as undo does)
			// rebuilds the list from the tied render orders, so the unset state isn't one undo can return to
			Stage->SetInnerFrustumPriority({ CameraNames[0], CameraNames[1], CameraNames[2] });
			DisplayClusterScriptTestUtils::ResetTransactions();

			const TArray<FString> OriginalOrder = Stage->GetInnerFrustumPriority();
			TArray<int32> OriginalRenderOrders;
			for (const TCHAR* CameraName : CameraNames)
			{
				const UDisplayClusterICVFXCameraComponent* Camera = FindCamera(CameraName);
				OriginalRenderOrders.Add(Camera ? Camera->CameraSettings.RenderSettings.RenderOrder : INDEX_NONE);
			}

			const TArray<FString> NewOrder = { CameraNames[2], CameraNames[0], CameraNames[1] };
			TestNotEqual(TEXT("The new order differs from the original"), JoinNames(OriginalOrder), JoinNames(NewOrder));

			DisplayClusterScriptTestUtils::ExpectUndoRedo(*this,
				[this, NewOrder]()
				{
					Stage->SetInnerFrustumPriority(NewOrder);
				},
				[this, OriginalOrder, OriginalRenderOrders]()
				{
					TestEqual(TEXT("Undo restores the priority"), JoinNames(Stage->GetInnerFrustumPriority()), JoinNames(OriginalOrder));
					for (int32 Index = 0; Index < NumCameras; ++Index)
					{
						const UDisplayClusterICVFXCameraComponent* Camera = FindCamera(CameraNames[Index]);
						TestEqual(FString::Printf(TEXT("Undo restores %s's render order"), CameraNames[Index]),
							Camera ? Camera->CameraSettings.RenderSettings.RenderOrder : INDEX_NONE - 1, OriginalRenderOrders[Index]);
					}
				},
				[this, NewOrder]()
				{
					TestEqual(TEXT("The priority is the new order"), JoinNames(Stage->GetInnerFrustumPriority()), JoinNames(NewOrder));
					for (int32 Index = 0; Index < NewOrder.Num(); ++Index)
					{
						const UDisplayClusterICVFXCameraComponent* Camera = FindCamera(NewOrder[Index]);
						TestEqual(FString::Printf(TEXT("%s's render order"), *NewOrder[Index]),
							Camera ? Camera->CameraSettings.RenderSettings.RenderOrder : INDEX_NONE - 1, Index);
					}
				});
		});

		It("records the stage and its camera components for Multi-User", [this]()
		{
			if (!CreateStageWithCameras())
			{
				return;
			}

			Stage->SetInnerFrustumPriority({ CameraNames[1], CameraNames[2], CameraNames[0] });

			TestTrue(TEXT("The stage is in the transaction"), DisplayClusterScriptTestUtils::LastTransactionContainsNonTemplateConfigObject(Stage));
			for (const TCHAR* CameraName : CameraNames)
			{
				TestTrue(FString::Printf(TEXT("Camera %s is in the transaction"), CameraName),
					DisplayClusterScriptTestUtils::LastTransactionContainsNonTemplateConfigObject(FindCamera(CameraName)));
			}
		});

		It("raises for a missing, extra, duplicate or unknown camera", [this]()
		{
			if (!CreateStageWithCameras())
			{
				return;
			}

			ExpectSetPriorityRaises({ CameraNames[0], CameraNames[1] }, TEXT("missing: ICVFXCamera_C"));
			ExpectSetPriorityRaises({ CameraNames[0], CameraNames[1], CameraNames[2], TEXT("NoSuchCamera") }, TEXT("no ICVFX camera named 'NoSuchCamera'"));
			ExpectSetPriorityRaises({ CameraNames[0], CameraNames[1], CameraNames[1] }, TEXT("listed more than once"));
			ExpectSetPriorityRaises({ TEXT("NoSuchCamera") }, TEXT("no ICVFX camera named 'NoSuchCamera'"));
			ExpectSetPriorityRaises({}, TEXT("missing:"));
		});
	});

	Describe("GetInnerFrustumPriority", [this]()
	{
		It("falls back to render order before the list is built", [this]()
		{
			if (!CreateStageWithCameras())
			{
				return;
			}

			const int32 RenderOrders[NumCameras] = { 2, 0, 1 };
			for (int32 Index = 0; Index < NumCameras; ++Index)
			{
				if (UDisplayClusterICVFXCameraComponent* Camera = FindCamera(CameraNames[Index]))
				{
					Camera->CameraSettings.RenderSettings.RenderOrder = RenderOrders[Index];
				}
			}

			Stage->InnerFrustumPriority.Reset();
			const TArray<FString> Expected = { CameraNames[1], CameraNames[2], CameraNames[0] };
			TestEqual(TEXT("Cameras sorted by render order"), JoinNames(Stage->GetInnerFrustumPriority()), JoinNames(Expected));
		});
	});

	Describe("GetPreviewTexture", [this]()
	{
		It("raises for an unknown viewport, disabled previews and a preview that hasn't rendered", [this]()
		{
			Blueprint = DisplayClusterScriptTestUtils::CreateTestConfigAsset(1, 1);
			World = DisplayClusterTestUtils::CreateWorld();
			Stage = DisplayClusterScriptTestUtils::PlaceTestStage(World, Blueprint);
			if (Stage == nullptr)
			{
				AddError(TEXT("Couldn't place the test stage"));
				return;
			}

			const int32 NumTransactionsBefore = DisplayClusterScriptTestUtils::GetNumUndoableTransactions();

			FString Error;
			TestNull(TEXT("Unknown viewport returns null"), CallGetPreviewTexture(Stage, TEXT("NoSuchViewport"), Error));
			TestTrue(FString::Printf(TEXT("Unknown viewport error: %s"), *Error), Error.Contains(TEXT("has no viewport 'NoSuchViewport'")));

			// The test world never ticks, so the stage never renders a preview
			Stage->bPreviewEnable = true;
			TestNull(TEXT("A preview that hasn't rendered returns null"), CallGetPreviewTexture(Stage, TEXT("VP_0"), Error));
			TestTrue(FString::Printf(TEXT("Not-rendered error: %s"), *Error), Error.Contains(TEXT("has rendered yet")));

			Stage->bPreviewEnable = false;
			TestNull(TEXT("Disabled previews return null"), CallGetPreviewTexture(Stage, TEXT("VP_0"), Error));
			TestTrue(FString::Printf(TEXT("Disabled error: %s"), *Error), Error.Contains(TEXT("set preview_enable")));

			TestEqual(TEXT("GetPreviewTexture records no transaction"), DisplayClusterScriptTestUtils::GetNumUndoableTransactions(), NumTransactionsBefore);
		});

		LatentIt("returns the render target of a rendered viewport", FTimespan::FromSeconds(60), [this](const FDoneDelegate& Done)
		{
			UWorld* EditorWorld = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
			if (!FApp::CanEverRender() || EditorWorld == nullptr)
			{
				AddWarning(TEXT("Skipped: viewport previews need rendering (not -nullrhi) and an editor world"));
				Done.Execute();
				return;
			}

			Blueprint = DisplayClusterScriptTestUtils::CreateTestConfigAsset(1, 1);
			UDisplayClusterConfigurationData* AssetConfig = Blueprint ? Blueprint->GetOrLoadConfig() : nullptr;
			UDisplayClusterConfigurationClusterNode* AssetNode = (AssetConfig && AssetConfig->Cluster) ? AssetConfig->Cluster->Nodes.FindRef(TEXT("Node_0")).Get() : nullptr;
			UDisplayClusterConfigurationViewport* AssetViewport = AssetNode ? AssetNode->Viewports.FindRef(TEXT("VP_0")).Get() : nullptr;
			if (AssetViewport == nullptr)
			{
				AddError(TEXT("The test asset has no Node_0/VP_0"));
				Done.Execute();
				return;
			}

			// A camera projection that renders from a camera of the stage, so the preview has something to render
			AssetViewport->ProjectionPolicy.Type = TEXT("camera");
			AssetViewport->ProjectionPolicy.Parameters.Add(TEXT("camera_component"), PreviewCameraName);
			// The test asset's viewports have an empty region, which the preview renderer reports as an error
			AssetViewport->Region = FDisplayClusterConfigurationRectangle(0, 0, 1920, 1080);
			const FIntPoint ViewportSize(AssetViewport->Region.W, AssetViewport->Region.H);

			EditorWorldStage = DisplayClusterScriptTestUtils::PlaceTestStage(EditorWorld, Blueprint);
			if (EditorWorldStage == nullptr || AddInstanceComponent<UCameraComponent>(EditorWorldStage, PreviewCameraName) == nullptr)
			{
				AddError(TEXT("Couldn't place the test stage in the editor world"));
				Done.Execute();
				return;
			}

			EditorWorldStage->bPreviewEnable = true;
			EditorWorldStage->ViewportsPerFrame = 8;

			const double StartTime = FPlatformTime::Seconds();
			TickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([this, Done, StartTime, ViewportSize](float)
			{
				FString Error;
				UTextureRenderTarget2D* PreviewTexture = CallGetPreviewTexture(EditorWorldStage, TEXT("VP_0"), Error);
				if (PreviewTexture == nullptr && FPlatformTime::Seconds() - StartTime < 45.0)
				{
					// Not rendered yet; poll again next frame
					return true;
				}

				if (PreviewTexture == nullptr)
				{
					AddError(FString::Printf(TEXT("No preview rendered within 45 s: %s"), *Error));
				}
				else
				{
					TestTrue(TEXT("The preview texture has a size"), PreviewTexture->SizeX > 0 && PreviewTexture->SizeY > 0);
					TestTrue(FString::Printf(TEXT("The preview (%dx%d) is no larger than the viewport (%dx%d)"), PreviewTexture->SizeX, PreviewTexture->SizeY, ViewportSize.X, ViewportSize.Y),
						PreviewTexture->SizeX <= ViewportSize.X && PreviewTexture->SizeY <= ViewportSize.Y);
				}

				TickerHandle.Reset();
				Done.Execute();
				return false;
			}));
		});
	});
}

#endif
