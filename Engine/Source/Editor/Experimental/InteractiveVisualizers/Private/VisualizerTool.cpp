// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VisualizerTool.h"

#include "BaseBehaviors/MouseHoverBehavior.h"
#include "BaseBehaviors/SingleClickOrDragBehavior.h"
#include "BaseBehaviors/SingleKeyCaptureBehavior.h"
#include "BaseGizmos/CombinedTransformGizmo.h"
#include "BaseGizmos/TransformGizmoUtil.h"
#include "ContextObjectStore.h"
#include "ConvexVolume.h"
#include "CoreMinimal.h"
#include "DataStorage/Features.h"
#include "Elements/Columns/TypedElementCompatibilityColumns.h"
#include "Elements/Framework/TypedElementQueryBuilder.h"
#include "EngineUtils.h"
#include "Features/IModularFeatures.h"
#include "Framework/Application/MenuStack.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Commands/UICommandList.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "InteractiveToolManager.h"
#include "Overlay/SDraggableBoxOverlay.h"
#include "PrimitiveDrawingUtils.h"
#include "PrimitiveDrawInterface.h"
#include "SceneView.h"
#include "ToolTargetManager.h"
#include "Tools/AssetEditorContextInterface.h"
#include "Toolkits/IToolkitHost.h"
#include "UnrealClient.h"
#include "UObject/UObjectIterator.h"
#include "ViewportPanelStyle.h"
#include "VisualizerColumns.h"
#include "VisualizerInterfaces.h"
#include "Widgets/Layout/SBorder.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(VisualizerTool)

#define LOCTEXT_NAMESPACE "VisualizerTool"

DEFINE_LOG_CATEGORY_STATIC(LogVisualizerTool, Log, All);

namespace UE::InteractiveVisualizers
{
	static int32 GPivotOrientationOverride = -1;
	static FAutoConsoleVariableRef CVarPivotOrientationOverride(
		TEXT("UE.InteractiveVisualizers.PivotOrientationOverride"),
		GPivotOrientationOverride,
		TEXT("Pivot Orientation Mode Override\n")
		TEXT("0 = World\n")
		TEXT("1 = Local\n")
		TEXT("2 = Normal\n")
		TEXT("Otherwise disabled\n")
	);

	static int32 GPivotOriginOverride = -1;
	static FAutoConsoleVariableRef CVarPivotOriginOverride(
		TEXT("UE.InteractiveVisualizers.PivotOriginOverride"),
		GPivotOriginOverride,
		TEXT("Pivot Origin Mode Override\n")
		TEXT("0 = Bounding Box Center\n")
		TEXT("1 = Mean\n")
		TEXT("2 = Per Target\n")
		TEXT("3 = Last Target\n")
		TEXT("Otherwise disabled\n")
	);

	static bool GDrawPivots = false;
	static FAutoConsoleVariableRef CVarDrawPivots(
		TEXT("UE.InteractiveVisualizers.DrawPivots"),
		GDrawPivots,
		TEXT("If true, pivots will be rendered.\n")
	);

	EPivotOrientationMode GetPivotOrientationMode(EToolContextCoordinateSystem ToolContextCoordinateSystem)
	{
		switch (GPivotOrientationOverride)
		{
			case 0: return EPivotOrientationMode::World;
			case 1: return EPivotOrientationMode::Local;
			case 2: return EPivotOrientationMode::Normal;
			default: break;
		}

		switch (ToolContextCoordinateSystem)
		{
			default:
			case EToolContextCoordinateSystem::World: return EPivotOrientationMode::World;
			case EToolContextCoordinateSystem::Local: return EPivotOrientationMode::Local;
		}
	}

	EPivotOriginMode GetPivotOriginMode()
	{
		switch (GPivotOriginOverride)
		{
			case 0: return EPivotOriginMode::BoundingBoxCenter;
			case 1: return EPivotOriginMode::Mean;
			case 2: return EPivotOriginMode::PerTarget;
			case 3: return EPivotOriginMode::LastTarget;
			default: break;
		}

		return EPivotOriginMode::BoundingBoxCenter;
	}
}

namespace
{
	FVector RayPlaneIntersect(const FRay& Ray, const FVector& PlaneOrigin, const FVector& PlaneNormal)
	{
		const double Denom = FVector::DotProduct(PlaneNormal, Ray.Direction);
		if (FMath::IsNearlyZero(Denom))
		{
			return Ray.Origin;
		}
		const double t = FVector::DotProduct(PlaneNormal, PlaneOrigin - Ray.Origin) / Denom;
		return Ray.Origin + Ray.Direction * t;
	}
}

UE::InteractiveVisualizers::EPivotOrientationMode UVisualizerTool::GetPivotOrientationMode() const
{
	return UE::InteractiveVisualizers::GetPivotOrientationMode(GetToolManager()->GetContextQueriesAPI()->GetCurrentCoordinateSystem());
}

UE::InteractiveVisualizers::EPivotOriginMode UVisualizerTool::GetPivotOriginMode() const
{
	return UE::InteractiveVisualizers::GetPivotOriginMode();
}

void UVisualizerTool::Setup()
{
	using namespace UE::Editor::DataStorage;
	using namespace UE::Editor::DataStorage::Queries;

	auto OnEditorDataStorageFeaturesReady = [this]()
	{
		ICoreProvider* DataStorage = GetMutableDataStorageFeature<ICoreProvider>(StorageFeatureName);

		ROVisualizerQuery = DataStorage->RegisterQuery(
			Select()
			.ReadOnly<FITFVisualizerColumn, FTypedElementWorldColumn>()
			.Compile()
		);

		RWVisualizerQuery = DataStorage->RegisterQuery(
			Select()
			.ReadWrite<FITFVisualizerColumn>()
			.ReadOnly<FTypedElementWorldColumn>()
			.Compile()
		);

		CreateVisualizerObserverQuery = DataStorage->RegisterQuery(
			Select(TEXT("Update gizmo on selector creation"),
				FObserver::OnAdd<FITFVisualizerColumn>(),
				[WeakThis = TWeakObjectPtr<UVisualizerTool>(this)](IQueryContext&, RowHandle)
				{
					if (UVisualizerTool* ResolvedThis = WeakThis.Get())
					{
						ResolvedThis->bTransformGizmoDirty = true;
					}
				})
			.Compile());

		DestroyVisualizerObserverQuery = DataStorage->RegisterQuery(
			Select(TEXT("Update gizmo on selector destruction"),
				FObserver::OnRemove<FITFVisualizerColumn>(),
				[WeakThis = TWeakObjectPtr<UVisualizerTool>(this)](IQueryContext&, RowHandle)
				{
					if (UVisualizerTool* ResolvedThis = WeakThis.Get())
					{
						ResolvedThis->bTransformGizmoDirty = true;
					}
				})
			.Compile());

		if (OnEditorDataStorageFeaturesEnabledHandle.IsValid())
		{
			OnEditorDataStorageFeaturesEnabled().Remove(OnEditorDataStorageFeaturesEnabledHandle);
			OnEditorDataStorageFeaturesEnabledHandle.Reset();
		}
	};

	if (AreEditorDataStorageFeaturesEnabled())
	{
		OnEditorDataStorageFeaturesReady();
	}
	else
	{
		OnEditorDataStorageFeaturesEnabledHandle = OnEditorDataStorageFeaturesEnabled().AddWeakLambda(this, OnEditorDataStorageFeaturesReady);
	}

	ClickBehavior = NewObject<UViewportClickBehavior>(this);
	ClickBehavior->SetBindings({ UE::Editor::ViewportInteractions::FButtonBinding(EKeys::LeftMouseButton).TriggersStart() });
	ClickBehavior->SetAllowsCaptureStealing(true);
	ClickBehavior->Initialize(this);
	FInputCapturePriority DefaultClickPriority = ClickBehavior->UInputBehavior::GetPriority();	// non-virtual call to guarantee we're just accessing the member
	ClickBehavior->SetDefaultPriority(DefaultClickPriority.MakeHigher());
	AddInputBehavior(ClickBehavior, this);

	IModifierToggleBehaviorTarget* ModifierTarget = static_cast<IModifierToggleBehaviorTarget*>(this);

	USingleKeyCaptureBehavior* MoveKeyBehavior = NewObject<USingleKeyCaptureBehavior>(this);
	MoveKeyBehavior->Initialize(ModifierTarget, MoveModifierID, EKeys::G);
	AddInputBehavior(MoveKeyBehavior, this);

	USingleKeyCaptureBehavior* CancelKeyBehavior = NewObject<USingleKeyCaptureBehavior>(this);
	CancelKeyBehavior->Initialize(ModifierTarget, CancelModifierID, EKeys::Escape);
	AddInputBehavior(CancelKeyBehavior, this);

	ULocalMouseHoverBehavior* HoverBehavior = NewObject<ULocalMouseHoverBehavior>(this);
	HoverBehavior->BeginHitTestFunc = [](const FInputDeviceRay&) { return FInputRayHit(0.0f); };
	HoverBehavior->OnUpdateHoverFunc = [this](const FInputDeviceRay& DevicePos) -> bool
	{
		if (!MouseTransformState.IsSet())
		{
			// Dispatch hover to selectors while no drag transform is in progress.
			const IToolsContextQueriesAPI* QueriesAPI = GetToolManager()->GetContextQueriesAPI();
			ISelector* BestSelector = nullptr;
			float BestDepth = TNumericLimits<float>::Max();

			ForEachSelector([&BestSelector, &BestDepth, &DevicePos, QueriesAPI](ISelector* Selector)
			{
				const FInputRayHit Hit = Selector->HoverHitTest(DevicePos, QueriesAPI);
				if (Hit.bHit && Hit.HitDepth < BestDepth)
				{
					BestDepth = Hit.HitDepth;
					BestSelector = Selector;
				}
			});

			if (HoverOwner != BestSelector)
			{
				UE_LOG(LogVisualizerTool, Verbose, TEXT("Hover transition: %p -> %p"),
					HoverOwner, BestSelector);
				if (HoverOwner)
				{
					HoverOwner->OnHoverExit();
				}
				HoverOwner = BestSelector;
			}

			if (HoverOwner)
			{
				HoverOwner->OnHoverUpdate(DevicePos, QueriesAPI);
			}

			return true;
		}

		FViewCameraState CamState;
		GetToolManager()->GetContextQueriesAPI()->GetCurrentViewState(CamState);

		const FVector PlanePoint = MouseTransformState->InitialTransform.GetTranslation();
		const FVector CurrentHitPos = RayPlaneIntersect(DevicePos.WorldRay, PlanePoint, CamState.Forward());

		if (!MouseTransformState->PlaneOrigin.IsSet())
		{
			MouseTransformState->PlaneOrigin = CurrentHitPos;
			return true;
		}

		const FVector TotalOffset = CurrentHitPos - MouseTransformState->PlaneOrigin.GetValue();

		FTransform NewTransform = MouseTransformState->InitialTransform;
		NewTransform.AddToTranslation(TotalOffset);
		TransformProxy->SetTransform(NewTransform);

		return true;
	};
	HoverBehavior->OnEndHoverFunc = [this]()
	{
		if (HoverOwner)
		{
			UE_LOG(LogVisualizerTool, Verbose, TEXT("Hover end: clearing owner=%p"), HoverOwner);
			HoverOwner->OnHoverExit();
			HoverOwner = nullptr;
		}
	};
	HoverBehavior->Initialize();
	AddInputBehavior(HoverBehavior, this);

	TransformProxy = NewObject<UTransformProxy>(this);
	TransformProxy->OnBeginTransformEdit.AddUObject(this, &UVisualizerTool::BeginTransform);
	TransformProxy->OnTransformChanged.AddUObject(this, &UVisualizerTool::UpdateTransform);
	TransformProxy->OnEndTransformEdit.AddUObject(this, &UVisualizerTool::EndTransform);

	TransformGizmo = UE::TransformGizmoUtil::CreateCustomRepositionableTransformGizmo(
		GetToolManager()->GetPairedGizmoManager(), ETransformGizmoSubElements::FullTranslateRotateScale,
		this);
	TransformGizmo->SetIsNonUniformScaleAllowedFunction([]() { return true; });
	TransformGizmo->SetActiveTarget(TransformProxy, nullptr);
	// The gizmo is in the Local coordinate system mode. We have various paths to align its coordinate system with world, targets, or selections in UpdateGizmo.
	// We do this because we want gizmo deltas in the frame of the gizmo, and
	TransformGizmo->bUseContextCoordinateSystem = false;

	UpdateGizmo(true);

	Super::Setup();
}

void UVisualizerTool::Shutdown(EToolShutdownType ShutdownType)
{
	using namespace UE::Editor::DataStorage;
	using namespace UE::Editor::DataStorage::Queries;

	if (ICoreProvider* DataStorage = GetMutableDataStorageFeature<ICoreProvider>(StorageFeatureName))
	{
		DataStorage->UnregisterQuery(ROVisualizerQuery);
		DataStorage->UnregisterQuery(RWVisualizerQuery);
		DataStorage->UnregisterQuery(CreateVisualizerObserverQuery);
		DataStorage->UnregisterQuery(DestroyVisualizerObserverQuery);
	}

	GetToolManager()->GetPairedGizmoManager()->DestroyAllGizmosByOwner(this);

	Super::Shutdown(ShutdownType);
}

void UVisualizerTool::Render(IToolsContextRenderAPI* RenderAPI)
{
	Super::Render(RenderAPI);

	// Pass render API to all registered visualizers
	// todo: investigate moving to processor
	ForEachVisualizer([RenderAPI](const IVisualizer* Visualizer)
	{
		Visualizer->Render(RenderAPI);
	});

	if (UE::InteractiveVisualizers::GDrawPivots)
	{
		using namespace UE::Geometry;

		auto RenderFrame = [RenderAPI](const FFrame3d& Frame, const FLinearColor& FrameColor)
		{
			FPrimitiveDrawInterface* PDI = RenderAPI->GetPrimitiveDrawInterface();

			FVector X = Frame.Rotation.AxisX();
			FVector Y = Frame.Rotation.AxisY();
			FVector Z = Frame.Rotation.AxisZ();

			PDI->DrawLine(Frame.Origin, Frame.Origin + X * 200.f, FrameColor, SDPG_World, 10.f);
			PDI->DrawLine(Frame.Origin, Frame.Origin - Y * 200.f, FrameColor, SDPG_World, 10.f);
			PDI->DrawLine(Frame.Origin, Frame.Origin + Z * 200.f, FrameColor, SDPG_World, 10.f);
		};

		ForEachSelectorWithVisualizer([RenderFrame](ISelector* Selector, const IVisualizer* Visualizer)
		{
			const FTransform LocalToWorld = Visualizer->GetTargetLocalToWorld();

			FFrame3d TargetFrame(LocalToWorld);
			RenderFrame(TargetFrame, FLinearColor::Red);

			FFrame3d SelectionFrame(Selector->GetSelectionFrame());
			SelectionFrame.Transform(LocalToWorld);
			RenderFrame(SelectionFrame, FLinearColor::Blue);

			Selector->EnumerateTransformTargets([RenderFrame, &LocalToWorld](const FTransformTarget& TransformTarget)
			{
				FFrame3d TransformTargetFrame(TransformTarget.TargetFrame);
				TransformTargetFrame.Transform(LocalToWorld);
				RenderFrame(TransformTargetFrame, FLinearColor::Green);
			});
		});
	}
}

void UVisualizerTool::DrawHUD(FCanvas* Canvas, IToolsContextRenderAPI* RenderAPI)
{
	Super::DrawHUD(Canvas, RenderAPI);

	// Pass render API to all registered visualizers
	ForEachVisualizer([Canvas, RenderAPI](const IVisualizer* Visualizer)
	{
		Visualizer->DrawHUD(Canvas, RenderAPI);
	});
}

void UVisualizerTool::OnTick(float DeltaTime)
{
	if (Transformers.Num() == 0)
	{
		if (bTransformGizmoDirty)
		{
			UpdateGizmo(/* bSilent = */ true);
		}
	}
}

FInputRayHit UVisualizerTool::IsHitByClick(const FInputDeviceRay& InClickPos)
{
	// Always capture clicks during mouse transform mode (LMB = confirm)
	if (MouseTransformState.IsSet())
	{
		return FInputRayHit(0.0);
	}

	const IToolsContextQueriesAPI* QueriesAPI = GetToolManager()->GetContextQueriesAPI();
	ISelector* HittingSelector = nullptr;

	// ask all selectors if they are hit by click
	ForEachSelector([&HittingSelector, InClickPos, QueriesAPI](ISelector* Selector)
	{
		if (!HittingSelector && Selector->HitTest(InClickPos, QueriesAPI))
		{
			HittingSelector = Selector;
		}
	});

	UE_LOG(LogVisualizerTool, Verbose, TEXT("IsHitByClick: hitter=%p"), HittingSelector);
	return HittingSelector ? FInputRayHit(0.0) : FInputRayHit();
}

void UVisualizerTool::OnClickDown(const FInputDeviceRay& InClickPos)
{
}

void UVisualizerTool::OnClickUp(const FInputDeviceRay& InClickPos)
{
	// Confirm mouse transform mode on LMB
	if (MouseTransformState.IsSet())
	{
		MouseTransformState.Reset();
		TransformProxy->EndTransformEditSequence();  // fires EndTransform → End() on transformers, clears, updates gizmo
		TransformGizmo->SetActiveTarget(TransformProxy, nullptr);
		TransformGizmo->SetVisibility(true);
		return;
	}

	const IToolsContextQueriesAPI* QueriesAPI = GetToolManager()->GetContextQueriesAPI();
	ISelector* HandlingSelector = nullptr;

	GetToolManager()->BeginUndoTransaction(LOCTEXT("VisualizerSelect", "Select"));

	// Pass click to selectors sequentially until one handles it
	// Todo: consider selector priorities & equal priority resolution (probably by hit depth)
	ForEachSelector([&HandlingSelector, InClickPos, QueriesAPI](ISelector* Selector)
	{
		if (!HandlingSelector && Selector->HandleClick(InClickPos, QueriesAPI))
		{
			HandlingSelector = Selector;
		}
	});

	GetToolManager()->EndUndoTransaction();

	UE_LOG(LogVisualizerTool, Verbose, TEXT("OnClickUp: handler=%p"), HandlingSelector);

	if (HandlingSelector)
	{
		UpdateGizmo(/* bSilent = */ true);
		GetToolManager()->PostInvalidation();
	}
}

FInputRayHit UVisualizerTool::CanBeginClickDragSequence(const FInputDeviceRay& InClickPos)
{
	return FInputRayHit(0.f);
}

void UVisualizerTool::OnDragStart(const FInputDeviceRay& InDragStartPos)
{
}

void UVisualizerTool::OnDrag(const FDragArgs& InDrag)
{
}

void UVisualizerTool::OnDragEnd(const FInputDeviceRay& InDragEndPos)
{
}

void UVisualizerTool::OnUpdateModifierState(int ModifierID, bool bIsOn)
{
	// Escape cancels mouse transform
	if (ModifierID == CancelModifierID && bIsOn && MouseTransformState.IsSet())
	{
		ForEachTransformer([](ITransformer* Transformer, const UE::Geometry::FFrame3d&)
		{
			Transformer->Cancel();
		});
		Transformers.Empty();
		TransformProxy->EndTransformEditSequence();  // balance the BeginTransformEditSequence that started this mode
		TransformGizmo->SetActiveTarget(TransformProxy, nullptr);
		UpdateGizmo(/* bSilent = */ true);
		MouseTransformState.Reset();
		return;
	}

	if (ModifierID != MoveModifierID)
	{
		return;
	}

	if (bIsOn && !MouseTransformState.IsSet())
	{
		// Begin screen-plane drag if there's an active selection
		bool bHasSelection = false;
		ForEachSelector([&bHasSelection](ISelector* Selector)
		{
			if (!bHasSelection && Selector->HasSelection())
			{
				bHasSelection = true;
			}
		});

		if (!bHasSelection)
		{
			return;
		}

		TransformGizmo->ClearActiveTarget();
		TransformGizmo->SetVisibility(false);

		TransformProxy->BeginTransformEditSequence();

		check(LastProxyTransform.IsSet());
		MouseTransformState = FMouseTransformState{ LastProxyTransform.GetValue() };
	}
}

void UVisualizerTool::OnStateUpdated(const FInputDeviceState& InInputDeviceState)
{
}

void UVisualizerTool::UpdateGizmo(bool bSilent)
{
	using namespace UE::InteractiveVisualizers;

	if (!TransformGizmo->ActiveTarget ||
		!ensureAlwaysMsgf(Transformers.Num() == 0, TEXT("Cannot call UpdateGizmo while a transform is in progress!")))
	{
		return;
	}

	EPivotOrientationMode PivotOrientationMode = GetPivotOrientationMode();
	FTransform NewTransform = FTransform::Identity;
	int32 NumActiveSelections = 0;

	ForEachSelectorWithVisualizer([PivotOrientationMode, &NewTransform, &NumActiveSelections](ISelector* Selector, const IVisualizer* Visualizer)
	{
		if (Selector->HasSelection())
		{
			const FTransform TargetLocalToWorld = Visualizer->GetTargetLocalToWorld();

			switch (PivotOrientationMode)
			{
				default:
				case EPivotOrientationMode::World:
					// Already set to world (identity) transform
					break;

				case EPivotOrientationMode::Local:
					// arbitrary, we align gizmo with last selector.
					// instead, we need a robust mechanism for tracking most recently created selector which will define the gizmo frame in local mode.
					NewTransform.SetRotation(TargetLocalToWorld.GetRotation());
					break;

				case EPivotOrientationMode::Normal:
					Selector->EnumerateTransformTargets([&NewTransform, &TargetLocalToWorld](const FTransformTarget& TransformTarget)
					{
						NewTransform.SetRotation(TargetLocalToWorld.GetRotation() * static_cast<FQuat>(TransformTarget.TargetFrame.Rotation));
					});
					break;
			}

			// todo: respect PivotOriginMode
			NewTransform.SetTranslation(NewTransform.GetLocation() + TargetLocalToWorld.TransformPosition(Selector->GetSelectionFrame().Origin));
			NumActiveSelections++;
		}
	});

	// We only need to scale the origin if at least 2 selectors have any selection.
	if (NumActiveSelections > 1)
	{
		const float TranslationFactor = 1.f / static_cast<float>(NumActiveSelections);
		NewTransform.SetTranslation(TranslationFactor * NewTransform.GetTranslation());
	}

	if (bSilent)
	{
		TransformGizmo->ReinitializeGizmoTransform(NewTransform);
	}
	else
	{
		TransformGizmo->SetNewGizmoTransform(NewTransform);
	}

	TransformGizmo->SetVisibility(/* bHasSelection = */ NumActiveSelections > 0);

	bTransformGizmoDirty = false;
}

bool UVisualizerTool::GetAllowStandardEditorGizmos()
{
	return !TransformGizmo->IsVisible() && !MouseTransformState.IsSet();
}

void UVisualizerTool::BeginTransform(UTransformProxy* InTransformProxy)
{
	using namespace UE::InteractiveVisualizers;
	using namespace UE::Geometry;

	LastProxyTransform = InTransformProxy->GetTransform();

	// We build this information up as we iterate over selectors/visualizers in the tool world.
	FAxisAlignedBox3d WorldBoundingBox;
	FVector WorldMeanPoint = FVector::ZeroVector;

	struct FTransformerWithInfo
	{
		TSharedPtr<ITransformer> Transformer;
		FTransform LocalToWorld;
		FFrame3d TargetFrame;
	};

	TArray<FTransformerWithInfo> NewTransformers;

	ForEachSelectorWithVisualizer([&NewTransformers, &WorldMeanPoint, &WorldBoundingBox](ISelector* Selector, const IVisualizer* Visualizer)
	{
		const FTransform TargetLocalToWorld = Visualizer->GetTargetLocalToWorld();

		Selector->EnumerateTransformTargets([TargetLocalToWorld, &NewTransformers, &WorldMeanPoint, &WorldBoundingBox](const FTransformTarget& TransformTarget)
		{
			if (!TransformTarget.MakeTransformer)
			{
				return;
			}

			TSharedPtr<ITransformer> TargetTransformer = TransformTarget.MakeTransformer();
			if (!TargetTransformer)
			{
				return;
			}

			const FAxisAlignedBox3d WorldTransformTargetBounds(TransformTarget.TargetBounds, TargetLocalToWorld);
			const FVector WorldTransformTargetOrigin = TargetLocalToWorld.TransformPosition(TransformTarget.TargetFrame.Origin);

			WorldBoundingBox.Contain(WorldTransformTargetBounds);
			WorldMeanPoint += WorldTransformTargetOrigin;

			NewTransformers.Add({ TargetTransformer, TargetLocalToWorld, TransformTarget.TargetFrame });
		});
	});

	if (NewTransformers.Num() > 0)
	{
		WorldMeanPoint /= static_cast<float>(NewTransformers.Num());
	}

	// This produces a target-space pivot used to initialize the transformer
	auto GetLocalPivotForTransformer = [this, InTransformProxy, WorldBoundingBox, WorldMeanPoint](const FTransformerWithInfo& TransformerWithInfo) -> FFrame3d
	{
		const TSharedPtr<ITransformer>& Transformer = TransformerWithInfo.Transformer;
		const FTransform& LocalToWorld = TransformerWithInfo.LocalToWorld;
		const FTransform WorldToLocal = LocalToWorld.Inverse();
		const FFrame3d TargetFrame = TransformerWithInfo.TargetFrame;

		FVector Origin = FVector::ZeroVector;
		switch (GetPivotOriginMode())
		{
			case EPivotOriginMode::BoundingBoxCenter:
				Origin = WorldToLocal.TransformPosition(WorldBoundingBox.Center());
				break;

			default:
			case EPivotOriginMode::Mean:
				Origin = WorldToLocal.TransformPosition(WorldMeanPoint);
				break;

			case EPivotOriginMode::PerTarget:
				Origin = TargetFrame.Origin;	// already local, but not local frame origin
				break;

			// todo: .Last() is arbitrary here, we need a way of selecting the most recently created selector and getting its target transform
			case EPivotOriginMode::LastTarget:
				ensureAlwaysMsgf(false, TEXT("Unimplemented origin mode!"));
				break;
		}

		FQuat GizmoToWorld = InTransformProxy->GetTransform().GetRotation();
		FQuat GizmoToLocal = WorldToLocal.GetRotation() * GizmoToWorld;
		FQuat ElementLocalToLocal = static_cast<FQuat>(TargetFrame.Rotation);

		FQuat Orientation = FQuat::Identity;
		switch (GetPivotOrientationMode())
		{
			default:
			case EPivotOrientationMode::World:
			case EPivotOrientationMode::Local:
				Orientation = GizmoToLocal;
				break;

			case EPivotOrientationMode::Normal:
				Orientation = ElementLocalToLocal;
				break;
		}

		return FFrame3d(Origin, Orientation);
	};

	// Store transformers and their pivots
	Transformers.Empty(NewTransformers.Num());
	for (const FTransformerWithInfo& TransformerWithInfo : NewTransformers)
	{
		Transformers.Add({ TransformerWithInfo.Transformer, GetLocalPivotForTransformer(TransformerWithInfo) });
	}

	bool bAltPressed = false;
	if (FViewport* FocusedViewport = GetToolManager()->GetContextQueriesAPI()->GetFocusedViewport())
	{
		bAltPressed = IsAltDown(FocusedViewport);
	}

	// Begin the transform
	ForEachTransformer([bAltPressed](ITransformer* Transformer, const UE::Geometry::FFrame3d& Frame)
	{
		Transformer->Begin({ Frame, bAltPressed });
	});
}

void UVisualizerTool::UpdateTransform(UTransformProxy* InProxy, FTransform Transform)
{
	if (Transformers.Num() == 0)
	{
		return;
	}

	check(LastProxyTransform.IsSet());
	const FTransform GizmoDelta = Transform * LastProxyTransform.GetValue().Inverse();

	if (GizmoDelta.GetTranslation().IsNearlyZero() &&
		GizmoDelta.GetRotation().IsIdentity() &&
		GizmoDelta.GetScale3D().Equals(FVector::OneVector))
	{
		return;
	}

	LastProxyTransform = Transform;

	const FVector DeltaTranslateGizmoFrame = GizmoDelta.GetTranslation();
	const FQuat DeltaRotateGizmoFrame = GizmoDelta.GetRotation();
	const FVector DeltaScaleGizmoFrame = GizmoDelta.GetScale3D();

	// Pass deltas to all transformers
	ForEachTransformer([&DeltaTranslateGizmoFrame, &DeltaRotateGizmoFrame, &DeltaScaleGizmoFrame](ITransformer* Transformer, const UE::Geometry::FFrame3d& Frame)
	{
		// todo: pre-transform deltas into the target local space frame before applying.
		if (!DeltaScaleGizmoFrame.Equals(FVector::OneVector))
		{
			Transformer->ApplyScale(DeltaScaleGizmoFrame);
		}

		if (!DeltaRotateGizmoFrame.IsIdentity())
		{
			Transformer->ApplyRotation(DeltaRotateGizmoFrame);
		}

		if (!DeltaTranslateGizmoFrame.IsNearlyZero())
		{
			Transformer->ApplyTranslation(DeltaTranslateGizmoFrame);
		}

		Transformer->PostUpdate();
	});
}

void UVisualizerTool::EndTransform(UTransformProxy*)
{
	IToolsContextTransactionsAPI* TransactionsAPI = GetToolManager()->GetContextTransactionsAPI();

	// Notify all transformers of transform end
	ForEachTransformer([TransactionsAPI](ITransformer* Transformer, const UE::Geometry::FFrame3d& Frame)
	{
		Transformer->End(TransactionsAPI);
	});

	Transformers.Empty();
	LastProxyTransform.Reset();

	// We want to get the new frame according to all of the selectors after their frames have potentially (probably) change.
	UpdateGizmo(/* bSilent = */ true);
}

void UVisualizerTool::ForEachVisualizer(TFunction<void(const IVisualizer* Visualizer)> Callback) const
{
	using namespace UE::Editor::DataStorage;
	using namespace UE::Editor::DataStorage::Queries;

	ICoreProvider* DataStorage = GetMutableDataStorageFeature<ICoreProvider>(StorageFeatureName);
	if (!DataStorage || !Callback)
	{
		return;
	}

	DataStorage->RunQuery(ROVisualizerQuery, CreateDirectQueryCallbackBinding([&Callback, World = ToolWorld.Get()](
		const IDirectQueryContext& QueryContext,
		const FITFVisualizerColumn* VisualizerColumns,
		const FTypedElementWorldColumn* WorldColumns
	)
	{
		for (uint32 RowIdx = 0; RowIdx < QueryContext.GetRowCount(); ++RowIdx)
		{
			if (WorldColumns[RowIdx].World.Get() == World &&
				VisualizerColumns[RowIdx].Visualizer)
			{
				Callback(VisualizerColumns[RowIdx].Visualizer.Get());
			}
		}
	}));
}

void UVisualizerTool::ForEachSelector(TFunction<void(ISelector* Selector)> Callback) const
{
	using namespace UE::Editor::DataStorage;
	using namespace UE::Editor::DataStorage::Queries;

	ICoreProvider* DataStorage = GetMutableDataStorageFeature<ICoreProvider>(StorageFeatureName);
	if (!DataStorage || !Callback)
	{
		return;
	}

	DataStorage->RunQuery(RWVisualizerQuery, CreateDirectQueryCallbackBinding([&Callback, World = ToolWorld.Get()](
		const IDirectQueryContext& QueryContext,
		const FITFVisualizerColumn* VisualizerColumns,
		const FTypedElementWorldColumn* WorldColumns
	)
	{
		for (uint32 RowIdx = 0; RowIdx < QueryContext.GetRowCount(); ++RowIdx)
		{
			if (WorldColumns[RowIdx].World.Get() == World &&
				VisualizerColumns[RowIdx].Visualizer)
			{
				if (ISelector* Selector = VisualizerColumns[RowIdx].Visualizer->GetSelector())
				{
					Callback(Selector);
				}
			}
		}
	}));
}

void UVisualizerTool::ForEachSelectorWithVisualizer(TFunction<void(ISelector* Selector, const IVisualizer* Visualizer)> Callback) const
{
	using namespace UE::Editor::DataStorage;
	using namespace UE::Editor::DataStorage::Queries;

	ICoreProvider* DataStorage = GetMutableDataStorageFeature<ICoreProvider>(StorageFeatureName);
	if (!DataStorage || !Callback)
	{
		return;
	}

	DataStorage->RunQuery(RWVisualizerQuery, CreateDirectQueryCallbackBinding([&Callback, World = ToolWorld.Get()](
		const IDirectQueryContext& QueryContext,
		const FITFVisualizerColumn* VisualizerColumns,
		const FTypedElementWorldColumn* WorldColumns
	)
	{
		for (uint32 RowIdx = 0; RowIdx < QueryContext.GetRowCount(); ++RowIdx)
		{
			if (WorldColumns[RowIdx].World.Get() == World &&
				VisualizerColumns[RowIdx].Visualizer)
			{
				if (ISelector* Selector = VisualizerColumns[RowIdx].Visualizer->GetSelector())
				{
					Callback(Selector, VisualizerColumns[RowIdx].Visualizer.Get());
				}
			}
		}
	}));
}

void UVisualizerTool::ForEachTransformer(TFunction<void(ITransformer* Transformer, const UE::Geometry::FFrame3d& Frame)> Callback) const
{
	for (const TPair<TSharedPtr<ITransformer>, UE::Geometry::FFrame3d>& TransformerPivot : Transformers)
	{
		Callback(TransformerPivot.Key.Get(), TransformerPivot.Value);
	}
}

UInteractiveTool* UVisualizerToolBuilder::BuildTool(const FToolBuilderState& SceneState) const
{
	TObjectPtr<UVisualizerTool> NewTool = NewObject<UVisualizerTool>(SceneState.ToolManager);
	NewTool->SetToolWorld(SceneState.World);
	return NewTool;
}

#undef LOCTEXT_NAMESPACE
