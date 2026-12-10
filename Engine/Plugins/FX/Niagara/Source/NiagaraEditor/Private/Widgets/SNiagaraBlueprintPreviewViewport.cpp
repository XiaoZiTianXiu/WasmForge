// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/SNiagaraBlueprintPreviewViewport.h"

#include "Preview/NiagaraBlueprintPreviewController.h"

#include "AdvancedPreviewScene.h"
#include "AdvancedPreviewSceneMenus.h"
#include "EditorViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "NiagaraEditorCommands.h"
#include "PreviewProfileController.h"
#include "ToolMenus.h"
#include "ViewportToolbar/UnrealEdViewportToolbar.h"

class FNiagaraBlueprintPreviewViewportClient : public FEditorViewportClient
{
public:
	FNiagaraBlueprintPreviewViewportClient(FAdvancedPreviewScene& InPreviewScene, const TSharedRef<SNiagaraBlueprintPreviewViewport>& InViewport, TWeakPtr<FNiagaraBlueprintPreviewController> InController)
		: FEditorViewportClient(nullptr, &InPreviewScene, StaticCastSharedRef<SEditorViewport>(InViewport))
		, ControllerWeak(InController)
	{
		DrawHelper.bDrawPivot = false;
		DrawHelper.bDrawWorldBox = false;
		DrawHelper.bDrawKillZ = false;
		DrawHelper.bDrawGrid = true;
		DrawHelper.GridColorAxis = FColor(80, 80, 80);
		DrawHelper.GridColorMajor = FColor(72, 72, 72);
		DrawHelper.GridColorMinor = FColor(64, 64, 64);
		DrawHelper.PerspectiveGridSize = UE_OLD_HALF_WORLD_MAX1;
		ShowWidget(false);

		FEditorViewportClient::SetViewMode(VMI_Lit);
		EngineShowFlags.SetSnap(0);

		OverrideNearClipPlane(1.0f);
		SetIsSimulateInEditorViewport(true);
		SetRealtime(true);
	}

	virtual ~FNiagaraBlueprintPreviewViewportClient() override = default;

	virtual bool ShouldOrbitCamera() const override { return bUsingOrbitCamera; }

	//~BEGIN: FEditorViewportClient
	virtual void Tick(float DeltaSeconds) override
	{
		FEditorViewportClient::Tick(DeltaSeconds);

		TSharedPtr<FNiagaraBlueprintPreviewController> Controller = ControllerWeak.Pin();
		if (!Controller.IsValid())
		{
			return;
		}
		if (Controller->IsPlaying())
		{
			if (UWorld* World = PreviewScene ? PreviewScene->GetWorld() : nullptr)
			{
				World->Tick(LEVELTICK_All, DeltaSeconds);
			}
		}
	}

	virtual bool CanSetWidgetMode(UE::Widget::EWidgetMode) const override { return false; }
	virtual bool CanCycleWidgetMode() const override { return false; }
	//~END: FEditorViewportClient

private:
	TWeakPtr<FNiagaraBlueprintPreviewController> ControllerWeak;
};

void SNiagaraBlueprintPreviewViewport::Construct(const FArguments& InArgs, TWeakPtr<FNiagaraBlueprintPreviewController> InController)
{
	ControllerWeak = InController;
	SEditorViewport::Construct(SEditorViewport::FArguments());

	if (ViewportClient.IsValid() && !ViewportClient->bUsingOrbitCamera)
	{
		ViewportClient->ToggleOrbitCamera(true);
	}

	FocusOnSpawnedActor(/*bInstant=*/ true);
}

SNiagaraBlueprintPreviewViewport::~SNiagaraBlueprintPreviewViewport()
{
	ViewportClient.Reset();
}

TSharedRef<FEditorViewportClient> SNiagaraBlueprintPreviewViewport::MakeEditorViewportClient()
{
	TSharedPtr<FNiagaraBlueprintPreviewController> Controller = ControllerWeak.Pin();
	check(Controller.IsValid());
	TSharedPtr<FAdvancedPreviewScene> PreviewScene = Controller->GetPreviewScene();
	check(PreviewScene.IsValid());

	ViewportClient = MakeShared<FNiagaraBlueprintPreviewViewportClient>(*PreviewScene, SharedThis(this), ControllerWeak);
	return ViewportClient.ToSharedRef();
}

void SNiagaraBlueprintPreviewViewport::BindCommands()
{
	SEditorViewport::BindCommands();

	const FNiagaraEditorCommands& Commands = FNiagaraEditorCommands::Get();
	CommandList->MapAction(
		Commands.ToggleOrbit,
		FExecuteAction::CreateSP(this, &SNiagaraBlueprintPreviewViewport::ToggleOrbit),
		FCanExecuteAction(),
		FIsActionChecked::CreateSP(this, &SNiagaraBlueprintPreviewViewport::IsOrbitChecked));
}

void SNiagaraBlueprintPreviewViewport::ToggleOrbit()
{
	if (ViewportClient.IsValid())
	{
		const bool bNew = !ViewportClient->bUsingOrbitCamera;
		ViewportClient->ToggleOrbitCamera(bNew);
	}
}

bool SNiagaraBlueprintPreviewViewport::IsOrbitChecked() const
{
	return ViewportClient.IsValid() && ViewportClient->bUsingOrbitCamera;
}

TSharedPtr<IPreviewProfileController> SNiagaraBlueprintPreviewViewport::CreatePreviewProfileController()
{
	return MakeShared<FPreviewProfileController>();
}

TSharedPtr<SWidget> SNiagaraBlueprintPreviewViewport::BuildViewportToolbar()
{
	const FName ViewportToolbarName = "NiagaraBlueprintPreview.ViewportToolbar";

	if (!UToolMenus::Get()->IsMenuRegistered(ViewportToolbarName))
	{
		UToolMenu* const ViewportToolbarMenu = UToolMenus::Get()->RegisterMenu(ViewportToolbarName, NAME_None, EMultiBoxType::SlimHorizontalToolBar);
		ViewportToolbarMenu->StyleName = "ViewportToolbar";

		FToolMenuSection& RightSection = ViewportToolbarMenu->AddSection("Right");
		RightSection.Alignment = EToolMenuSectionAlign::Last;

		{
			RightSection.AddEntry(UE::UnrealEd::CreateCameraSubmenu(UE::UnrealEd::FViewportCameraMenuOptions().ShowLensControls()));

			const FName CameraSubmenuName = UToolMenus::JoinMenuPaths(ViewportToolbarName, "Camera");
			UToolMenu* const Submenu = UToolMenus::Get()->ExtendMenu(CameraSubmenuName);
			Submenu->AddDynamicSection(
				"BlueprintPreviewCameraExtensionDynamicSection",
				FNewToolMenuDelegate::CreateLambda(
					[](UToolMenu* InDynamicMenu)
					{
						FToolMenuSection& NavSection = InDynamicMenu->FindOrAddSection(
							"NavigationOptions", NSLOCTEXT("SNiagaraBlueprintPreviewViewport", "NavigationOptionsLabel", "Navigation Options"));
						NavSection.AddMenuEntry(FNiagaraEditorCommands::Get().ToggleOrbit);
					}
				)
			);
		}

		{
			const FName ParentSubmenuName = "UnrealEd.ViewportToolbar.View";
			if (!UToolMenus::Get()->IsMenuRegistered(ParentSubmenuName))
			{
				UToolMenus::Get()->RegisterMenu(ParentSubmenuName);
			}
			UToolMenus::Get()->RegisterMenu("NiagaraBlueprintPreview.ViewportToolbar.ViewModes", ParentSubmenuName);
			RightSection.AddEntry(UE::UnrealEd::CreateViewModesSubmenu());
		}

		RightSection.AddEntry(UE::UnrealEd::CreatePerformanceAndScalabilitySubmenu());

		{
			const FName AssetViewerProfileMenuName = "NiagaraBlueprintPreview.ViewportToolbar.AssetViewerProfile";
			RightSection.AddEntry(UE::UnrealEd::CreateAssetViewerProfileSubmenu());
			UE::AdvancedPreviewScene::Menus::ExtendAdvancedPreviewSceneSettings(AssetViewerProfileMenuName);
			UE::UnrealEd::ExtendPreviewSceneSettingsWithTabEntry(AssetViewerProfileMenuName);
		}
	}

	FToolMenuContext ViewportToolbarContext;
	{
		TSharedPtr<FNiagaraBlueprintPreviewController> Controller = ControllerWeak.Pin();
		if (Controller.IsValid())
		{
			if (TSharedPtr<FAdvancedPreviewScene> PreviewScene = Controller->GetPreviewScene())
			{
				ViewportToolbarContext.AppendCommandList(PreviewScene->GetCommandList());
			}
		}
		ViewportToolbarContext.AppendCommandList(GetCommandList());

		UUnrealEdViewportToolbarContext* const ContextObject = NewObject<UUnrealEdViewportToolbarContext>();
		ContextObject->Viewport = SharedThis(this);

		ContextObject->IsViewModeSupported = UE::UnrealEd::IsViewModeSupportedDelegate::CreateLambda(
			[](EViewModeIndex ViewModeIndex) -> bool
			{
				switch (ViewModeIndex)
				{
					case VMI_PrimitiveDistanceAccuracy:
					case VMI_MaterialTextureScaleAccuracy:
					case VMI_RequiredTextureResolution:
					PRAGMA_DISABLE_DEPRECATION_WARNINGS
					case VMI_Lit_Wireframe:
					PRAGMA_ENABLE_DEPRECATION_WARNINGS
						return false;
					default:
						return true;
				}
			}
		);

		ViewportToolbarContext.AddObject(ContextObject);
	}

	return UToolMenus::Get()->GenerateWidget(ViewportToolbarName, ViewportToolbarContext);
}

void SNiagaraBlueprintPreviewViewport::OnFocusViewportToSelection()
{
	FocusOnSpawnedActor(/*bInstant=*/ false);
}

void SNiagaraBlueprintPreviewViewport::FocusOnSpawnedActor(bool bInstant)
{
	TSharedPtr<FNiagaraBlueprintPreviewController> Controller = ControllerWeak.Pin();
	AActor* Actor = Controller.IsValid() ? Controller->GetSpawnedActor() : nullptr;
	if (!Actor || !ViewportClient.IsValid())
	{
		return;
	}

	FBox Bounds = Actor->GetComponentsBoundingBox(/*bNonColliding=*/ true);

	const FVector Center = Bounds.IsValid ? Bounds.GetCenter() : Actor->GetActorLocation();
	const FVector MinExtent(50.0);
	Bounds += Center - MinExtent;
	Bounds += Center + MinExtent;

	const bool bWasOrbit = ViewportClient->bUsingOrbitCamera;
	ViewportClient->FocusViewportOnBox(Bounds, bInstant);
	if (bWasOrbit && !ViewportClient->bUsingOrbitCamera)
	{
		ViewportClient->ToggleOrbitCamera(true);
	}
}
