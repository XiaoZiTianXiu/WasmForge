// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modes/DoodleEditorDefaultMode.h"
#include "Algo/AnyOf.h"
#include "Color/DoodleEditorColor.h"
#include "Color/SDoodleEditorColorBar.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "DoodleEditorAnalytics.h"
#include "DoodleEditorCommands.h"
#include "DoodleEditorSettings.h"
#include "DoodleEditorStyle.h"
#include "DoodleEditorToolboxCategories.h"
#include "DoodleEditorToolboxNames.h"
#include "DoodleScene.h"
#include "DoodleSceneChange.h"
#include "DoodleSceneFunctions.h"
#include "DoodleSceneProvider.h"
#include "DoodleSceneProviderRegistry.h"
#include "Framework/Commands/GenericCommands.h"
#include "Framework/Commands/UICommandInfo.h"
#include "Framework/Commands/UICommandList.h"
#include "Misc/Attribute.h"
#include "Misc/ITransaction.h"
#include "Modes/DoodleEditorContext.h"
#include "ScopedTransaction.h"
#include "ToolMenus.h"
#include "Tools/DoodleSlatePressureCurve.h"
#include "Tools/DoodleSlateToolSettings.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Layout/SBox.h"

#define LOCTEXT_NAMESPACE "DoodleEditorDefaultMode"

namespace UE::Doodle
{
namespace Private
{
namespace
{

/** Lowest eraser opacity */
constexpr float MinEraserOpacity = 0.25f;

} // Anonymous namespace
} // Private

FName TModeTraits<FDefaultMode>::GetModeName()
{
	static const FName ModeName("Default");
	return ModeName;
}

FModeMetadata TModeTraits<FDefaultMode>::GetMetadata()
{
	return
		{
			.DisplayName = LOCTEXT("DisplayName", "Doodle"),
			.ToolTip = LOCTEXT("ToolTip", "Draw 2D doodles on a canvas"),
			.Icon = FSlateIcon(FEditorStyle::Get().GetStyleSetName(), "DoodleEditor.DefaultMode"),
			.DisplayPriority = 100,
		};
}

FDefaultMode::FDefaultMode()
	: ToolboxCategories(MakeShared<FToolboxCategories>())
{
}

FDefaultMode::~FDefaultMode()
{
	ConditionallySaveToolSettings();
}

void FDefaultMode::OnInitialize(TSharedRef<IEditorContext> InContext)
{
	OverlayContext = InContext;

	if (const UDoodleEditorSettings* const Settings = GetDefault<UDoodleEditorSettings>())
	{
		ToolSettings = Settings->GetLastToolSettings();

		// Clamp opacities
		SetStrokeOpacity(ToolSettings.StrokeOpacity);
		SetFillOpacity(ToolSettings.FillOpacity);
		SetEraserOpacity(ToolSettings.EraserOpacity);
		SetEraserHardness(ToolSettings.EraserHardness);
	}

	InitializeToolbox();

	ScratchSceneObject = NewObject<UDoodleSceneObject>(GetTransientPackageAsObject(), NAME_None, RF_Transactional);
	SceneEntries.Add({ .bScratch = true });

	BindCommands();

	SAssignNew(DrawCanvas, SSlateCanvas)
		.VisitScenes(this, &FDefaultMode::VisitCanvasScenes)
		.ViewBox(TAttribute<FViewBox>::CreateSPLambda(this, [this]
			{
				return OverlayContext->GetViewBox().Get(SSlateCanvas::GetDefaultViewBox());
			}))
		.ViewRect(TAttribute<TOptional<FViewRect>>::CreateSPLambda(this, [this]
			{
				return bCapturing ? TOptional<FViewRect>() : OverlayContext->GetViewRect();
			}))
		.SizeMode(InContext, &IEditorContext::GetSizeMode)
		.OnBeginMoveSelection(FSimpleDelegate::CreateSPLambda(this, [this]
			{
				MoveSelectionTransaction = MakeShared<FScopedTransaction>(LOCTEXT("MoveSelected", "Move Selected"));
			}))
		.OnEndMoveSelection(FSimpleDelegate::CreateSPLambda(this, [this]
			{
				MoveSelectionTransaction.Reset();
			}))
		.OnModifyScenes(this, &FDefaultMode::ModifyScenes, /*bTransact*/true);

	UpdateCanvasBrushStyle();
	ActivateTool(ToolSettings.ToolType);
}

const FDoodleScene* FDefaultMode::GetScratchScene() const
{
	return ScratchSceneObject ? &ScratchSceneObject->GetScene() : nullptr;
}

UDoodleSceneObject* FDefaultMode::GetScratchSceneObject() const
{
	return ScratchSceneObject;
}

void FDefaultMode::ModifyScenes(FText InDescription, TFunctionRef<bool(FDoodleScene&)> InFunc, bool bInTransact)
{
	ModifyScenes(SceneEntries, MoveTemp(InDescription), InFunc, bInTransact,
		[this](const FSceneEntry& InEntry)
		{
			return IsSceneActive(InEntry);
		});
}

void FDefaultMode::ModifyScratchScene(FText InDescription, TFunctionRef<bool(FDoodleScene&)> InFunc, bool bInTransact)
{
	const FSceneEntry ScratchEntry{ .bScratch = true };
	ModifyScenes(MakeArrayView(&ScratchEntry, 1), MoveTemp(InDescription), InFunc, bInTransact,
		[](const FSceneEntry&)
		{
			return true;
		});
}

void FDefaultMode::ModifyScenes(TConstArrayView<FSceneEntry> InEntries, FText InDesc, TFunctionRef<bool(FDoodleScene&)> InModify, bool bInTransact, TFunctionRef<bool(const FSceneEntry&)> InFilter)
{
	FScopedTransaction Transaction(InDesc, bInTransact);

	// Store one scene change per transaction
	if (GUndo)
	{
		const FGuid TransactionId = GUndo->GetContext().TransactionId;
		if (TransactionId != UndoTransactionId)
		{
			UndoTransactionId = TransactionId;
			UndoStoredSceneObjects.Reset();
		}
	}

	for (const FSceneEntry& SceneEntry : InEntries)
	{
		UDoodleSceneObject* const SceneObject = GetSceneObject(SceneEntry);
		if (!SceneObject || !InFilter(SceneEntry))
		{
			continue;
		}

		TOptional<FDoodleScene> UndoScene;
		if (GUndo && SceneObject->HasAnyFlags(RF_Transactional) && !UndoStoredSceneObjects.Contains(FObjectKey(SceneObject)))
		{
			UndoScene.Emplace(SceneObject->GetScene());
		}

		if (!InModify(SceneObject->GetSceneMutable()))
		{
			continue;
		}

		if (UndoScene.IsSet())
		{
			GUndo->StoreUndo(SceneObject, MakeUnique<FSceneChange>(MoveTemp(*UndoScene)));
			UndoStoredSceneObjects.Add(FObjectKey(SceneObject));
		}

		SceneObject->Modify();
	}
}

void FDefaultMode::ResetDrawOrder()
{
	if (DrawCanvas.IsValid())
	{
		DrawCanvas->ResetDrawOrder();
	}
}

bool FDefaultMode::DrawsScene(const UDoodleSceneObject* InSceneObject) const
{
	if (!InSceneObject)
	{
		return false;
	}

	return Algo::AnyOf(SceneEntries,
		[this, InSceneObject](const FSceneEntry& InEntry)
		{
			return GetSceneObject(InEntry) == InSceneObject;
		});
}

FViewTransform FDefaultMode::MakeCanvasTransform(FVector2f InCanvasSize) const
{
	// The transform uses the view box, view rect and size mode that the draw canvas gets from the context
	const TOptional<FViewRect> ViewRect = bCapturing || !OverlayContext.IsValid()
		? TOptional<FViewRect>()
		: OverlayContext->GetViewRect();

	FViewport Viewport{ .Position = FVector2f::ZeroVector, .Size = InCanvasSize };
	if (ViewRect.IsSet())
	{
		Viewport = FViewport{ .Position = ViewRect->Position * InCanvasSize, .Size = ViewRect->Size * InCanvasSize };
	}

	return FViewTransform(
		{
			.ViewBox = OverlayContext.IsValid() ? OverlayContext->GetViewBox().Get(SSlateCanvas::GetDefaultViewBox()) : SSlateCanvas::GetDefaultViewBox(),
			.Viewport = Viewport,
			.SizeMode = OverlayContext.IsValid() ? OverlayContext->GetSizeMode() : ESizeMode::Stretch,
		});
}

void FDefaultMode::OnEnter()
{
	FSceneProviderRegistry& SceneProviderRegistry = FSceneProviderRegistry::Get();
	OnProvidersChangedHandle = SceneProviderRegistry.OnProvidersChanged().AddSP(this, &FDefaultMode::RefreshSceneEntries);
	OnSelectionChangedHandle = SceneProviderRegistry.OnSelectionChanged().AddSP(this, &FDefaultMode::RefreshSceneEntries);

	if (UDoodleEditorSettings* const Settings = GetMutableDefault<UDoodleEditorSettings>())
	{
		OnPressureCurvesChangedHandle = Settings->OnPressureCurvesChanged().AddSP(this, &FDefaultMode::ReactivateActiveTool);
	}

	// The pressure curves can change while the mode is not active
	ReactivateActiveTool();

	RefreshSceneEntries();
}

void FDefaultMode::OnExit()
{
	if (FSceneProviderRegistry* const SceneProviderRegistry = FSceneProviderRegistry::TryGet())
	{
		SceneProviderRegistry->OnProvidersChanged().Remove(OnProvidersChangedHandle);
		SceneProviderRegistry->OnSelectionChanged().Remove(OnSelectionChangedHandle);
	}
	OnProvidersChangedHandle.Reset();
	OnSelectionChangedHandle.Reset();

	if (UObjectInitialized())
	{
		if (UDoodleEditorSettings* const Settings = GetMutableDefault<UDoodleEditorSettings>())
		{
			Settings->OnPressureCurvesChanged().Remove(OnPressureCurvesChangedHandle);
		}
	}
	OnPressureCurvesChangedHandle.Reset();

	ConditionallySaveToolSettings();
}

TSharedPtr<SWidget> FDefaultMode::OnGetWidget() const
{
	return DrawCanvas;
}

void FDefaultMode::OnPopulateToolbox(UToolMenu* InToolMenu) const
{
	const FEditorCommands& Commands = FEditorCommands::Get();

	FToolMenuSection& ToolsSection = InToolMenu->FindOrAddSection(ToolsSectionName, LOCTEXT("ToolsSection", "Tools"));
	ToolsSection.AddEntry(FToolMenuEntry::InitToolBarButton(Commands.ToolSelect));

	ToolboxCategories->Populate(InToolMenu);

	FToolMenuSection& StyleSection = InToolMenu->FindOrAddSection(StyleSectionName, LOCTEXT("BrushColorSection", "Brush Color"));
	if (ColorBar.IsValid())
	{
		StyleSection.AddEntry(FToolMenuEntry::InitWidget(TEXT("Colors")
			, ColorBar.ToSharedRef()
			, LOCTEXT("ColorThemesLabel", "Colors")
			, /*NoIndent*/true
			, /*Searchable*/true
			, /*NoPadding*/false
			, LOCTEXT("ColorsTooltip", "Lists the available colors")));
	}
	StyleSection.AddEntry(FToolMenuEntry::InitToolBarButton(Commands.Reset));
}

TOptional<FReply> FDefaultMode::OnGetDefaultReply() const
{
	// Consume inputs while the canvas is active
	return FReply::Handled();
}

void FDefaultMode::OnBeginCapture()
{
	bCapturing = true;

	if (DrawCanvas.IsValid())
	{
		bWasCinematicModeBeforeCapture = DrawCanvas->IsCinematicMode();
		DrawCanvas->SetCinematicMode(true);
	}
}

void FDefaultMode::OnEndCapture()
{
	bCapturing = false;

	if (DrawCanvas.IsValid())
	{
		DrawCanvas->SetCinematicMode(bWasCinematicModeBeforeCapture);
	}
}

FString FDefaultMode::GetReferencerName() const
{
	return TEXT("UE::Doodle::FDefaultMode");
}

void FDefaultMode::AddReferencedObjects(FReferenceCollector& InCollector)
{
	InCollector.AddReferencedObject(ScratchSceneObject);
}

void FDefaultMode::InitializeToolbox()
{
	const FEditorCommands& Commands = FEditorCommands::Get();

	const FToolboxCategories::FSection BrushSizeSection = 
		{
			.Name = BrushSizesSectionName,
			.Info = Commands.BrushSizesCategory,
			.Commands = 
			{
				Commands.BrushSmall,
				Commands.BrushMedium,
				Commands.BrushLarge,
			}
		};

	ToolboxCategories->SetCategories(
	{
		// Free Draw Tools
		{
			.ParentSectionName = ToolsSectionName,
			.CategoryName = FreeDrawToolsSectionName,
			.ToolSection = 
				{
					.Name = FreeDrawToolsSectionName,
					.Info = Commands.FreeDrawToolsCategory,
					.Commands =
					{
						Commands.ToolFreeDraw,
						Commands.ToolLasso,
					},
				},
			.OtherSections =
				{
					// Settings
					{
						.Name = FreeDrawSettingsSectionName,
						.Info = Commands.FreeDrawSettingsCategory,
						.Commands =
						{
							Commands.ToolStrokeOpacity,
							Commands.ToolFillOpacity,
						},
					},
					BrushSizeSection,
				},
			.CurrentToolIndex = 0,
		},
		// Line Draw Tools
		{
			.ParentSectionName = ToolsSectionName,
			.CategoryName = LineDrawToolsSectionName,
			.ToolSection = 
				{
					.Name = LineDrawToolsSectionName,
					.Info = Commands.LineDrawToolsCategory,
					.Commands =
					{
						Commands.ToolLine,
						Commands.ToolArrow,
					},
				},
			.OtherSections = 
				{
					// Settings
					{
						.Name = LineDrawSettingsSectionName,
						.Info = Commands.LineDrawSettingsCategory,
						.Commands =
						{
							Commands.ToolStrokeOpacity,
							Commands.ToolArrowBidirectional,
						},
					},
					BrushSizeSection,
				},
			.CurrentToolIndex = 0,
		},
		// Shape Draw Tools
		{
			.ParentSectionName = ToolsSectionName,
			.CategoryName = ShapeDrawToolsSectionName,
			.ToolSection = 
				{
					.Name = ShapeDrawToolsSectionName,
					.Info = Commands.ShapeDrawToolsCategory,
					.Commands =
					{
						Commands.ToolEllipse,
						Commands.ToolRectangle,
						Commands.ToolTriangle,
					},
				},
			.OtherSections =
				{
					// Settings
					{
						.Name = ShapeDrawSettingsSectionName,
						.Info = Commands.ShapeDrawSettingsCategory,
						.Commands =
						{
							Commands.ToolStrokeOpacity,
							Commands.ToolFillOpacity,
						},
					},
					BrushSizeSection,
				},
			.CurrentToolIndex = 0,
		},
		// Eraser Tools
		{
			.ParentSectionName = ToolsSectionName,
			.CategoryName = EraserToolsSectionName,
			.ToolSection =
				{
					.Name = EraserToolsSectionName,
					.Info = Commands.EraserToolsCategory,
					.Commands =
					{
						Commands.ToolEraser,
					},
				},
			.OtherSections =
				{
					// Settings
					{
						.Name = EraserSettingsSectionName,
						.Info = Commands.EraserSettingsCategory,
						.Commands =
						{
							Commands.ToolEraserOpacity,
							Commands.ToolEraserHardness,
						},
					},
					{
						.Name = EraserSizesSectionName,
						.Info = Commands.EraserSizesCategory,
						.Commands =
						{
							Commands.EraserSmall,
							Commands.EraserMedium,
							Commands.EraserLarge,
						},
					},
				},
			.CurrentToolIndex = 0,
		},
	});

	ColorBar = SNew(SEditorColorBar)
		.InitialColor(ToolSettings.BrushColor)
		.OnColorChanged(this, &FDefaultMode::OnColorChanged);

	auto WrapWidget = [](TSharedRef<SWidget> InWidget)->TSharedRef<SWidget>
		{
			return SNew(SBox)
				.HAlign(HAlign_Right)
				.VAlign(VAlign_Fill)
				[
					SNew(SBox)
					.WidthOverride(64.f)
					.VAlign(VAlign_Fill)
					.HAlign(HAlign_Fill)
					[
						InWidget
					]
				];
		};

	ToolboxCategories->AddWidgetOverride(Commands.ToolStrokeOpacity, WrapWidget(SNew(SSpinBox<float>)
		.MinSliderValue(0.f)
		.MaxSliderValue(1.f)
		.MinFractionalDigits(2)
		.MaxFractionalDigits(2)
		.PreventThrottling(true)
		.RevertTextOnEscape(true)
		.Value(this, &FDefaultMode::GetStrokeOpacity)
		.OnValueChanged(this, &FDefaultMode::SetStrokeOpacity)
		.OnValueCommitted(this, &FDefaultMode::OnStrokeOpacityCommitted)));

	ToolboxCategories->AddWidgetOverride(Commands.ToolFillOpacity, WrapWidget(SNew(SSpinBox<float>)
		.MinSliderValue(0.f)
		.MaxSliderValue(1.f)
		.MinFractionalDigits(2)
		.MaxFractionalDigits(2)
		.PreventThrottling(true)
		.RevertTextOnEscape(true)
		.Value(this, &FDefaultMode::GetFillOpacity)
		.OnValueChanged(this, &FDefaultMode::SetFillOpacity)
		.OnValueCommitted(this, &FDefaultMode::OnFillOpacityCommitted)));

	ToolboxCategories->AddWidgetOverride(Commands.ToolEraserOpacity, WrapWidget(SNew(SSpinBox<float>)
		.MinSliderValue(Private::MinEraserOpacity)
		.MaxSliderValue(1.f)
		.MinFractionalDigits(2)
		.MaxFractionalDigits(2)
		.PreventThrottling(true)
		.RevertTextOnEscape(true)
		.Value(this, &FDefaultMode::GetEraserOpacity)
		.OnValueChanged(this, &FDefaultMode::SetEraserOpacity)
		.OnValueCommitted(this, &FDefaultMode::OnEraserOpacityCommitted)));

	ToolboxCategories->AddWidgetOverride(Commands.ToolEraserHardness, WrapWidget(SNew(SSpinBox<float>)
		.MinSliderValue(0.f)
		.MaxSliderValue(1.f)
		.MinFractionalDigits(2)
		.MaxFractionalDigits(2)
		.PreventThrottling(true)
		.RevertTextOnEscape(true)
		.Value(this, &FDefaultMode::GetEraserHardness)
		.OnValueChanged(this, &FDefaultMode::SetEraserHardness)
		.OnValueCommitted(this, &FDefaultMode::OnEraserHardnessCommitted)));
}

void FDefaultMode::BindCommands()
{
	const FEditorCommands& Commands = FEditorCommands::Get();
	const FGenericCommands& GenericCommands = FGenericCommands::Get();

	MapToolCommand(Commands.ToolSelect, EDoodleSlateToolType::Select);
	MapToolCommand(Commands.ToolEraser, EDoodleSlateToolType::Eraser);

	BindAreaDrawToolCommands(Commands);
	BindFreeDrawToolCommands(Commands);
	BindBrushCommands(Commands);

	GetCommandList()->MapAction(Commands.Reset
		, FExecuteAction::CreateSP(this, &FDefaultMode::ResetScene));

	GetCommandList()->MapAction(GenericCommands.Delete
		, FExecuteAction::CreateSPLambda(this, [this]()
		{
			if (DrawCanvas.IsValid())
			{
				DrawCanvas->RemoveSelectedPrimitives();
			}
		}));
}

void FDefaultMode::BindAreaDrawToolCommands(const FEditorCommands& InCommands)
{
	MapToolCommand(InCommands.ToolLine     , EDoodleSlateToolType::Line);
	MapToolCommand(InCommands.ToolArrow    , EDoodleSlateToolType::Arrow);
	MapToolCommand(InCommands.ToolEllipse  , EDoodleSlateToolType::Ellipse);
	MapToolCommand(InCommands.ToolRectangle, EDoodleSlateToolType::Rectangle);
	MapToolCommand(InCommands.ToolTriangle , EDoodleSlateToolType::Triangle);

	GetCommandList()->MapAction(InCommands.ToolArrowBidirectional
		, FExecuteAction::CreateSPLambda(this, [this]()
			{
				ToolSettings.bBidirectionalArrow = !ToolSettings.bBidirectionalArrow;
				RequestSaveToolSettings();

				if (IsToolActive(EDoodleSlateToolType::Arrow))
				{
					ReactivateActiveTool();
				}
			})
		, FCanExecuteAction()
		, FIsActionChecked::CreateSPLambda(this, [this]()
			{
				return ToolSettings.bBidirectionalArrow;
			}));
}

void FDefaultMode::BindFreeDrawToolCommands(const FEditorCommands& InCommands)
{
	MapToolCommand(InCommands.ToolFreeDraw, EDoodleSlateToolType::FreeDraw);
	MapToolCommand(InCommands.ToolLasso   , EDoodleSlateToolType::Lasso);
}

void FDefaultMode::BindBrushCommands(const FEditorCommands& InCommands)
{
	auto MapBrushSize = [This=this](const TSharedPtr<FUICommandInfo>& InCommand, EDoodleSlateBrushSize InBrushSize)
		{
			This->GetCommandList()->MapAction(InCommand
				, FExecuteAction::CreateSP(This, &FDefaultMode::SetBrushSize, InBrushSize)
				, FCanExecuteAction()
				, FIsActionChecked::CreateSPLambda(This,
					[This, InBrushSize]()->bool
					{
						return This->ToolSettings.BrushSize == InBrushSize;
					}));
		};

	MapBrushSize(InCommands.BrushSmall , EDoodleSlateBrushSize::Small);
	MapBrushSize(InCommands.BrushMedium, EDoodleSlateBrushSize::Medium);
	MapBrushSize(InCommands.BrushLarge , EDoodleSlateBrushSize::Large);

	auto MapEraserSize = [This=this](const TSharedPtr<FUICommandInfo>& InCommand, EDoodleSlateBrushSize InEraserSize)
		{
			This->GetCommandList()->MapAction(InCommand
				, FExecuteAction::CreateSP(This, &FDefaultMode::SetEraserSize, InEraserSize)
				, FCanExecuteAction()
				, FIsActionChecked::CreateSPLambda(This,
					[This, InEraserSize]()->bool
					{
						return This->ToolSettings.EraserSize == InEraserSize;
					}));
		};

	MapEraserSize(InCommands.EraserSmall , EDoodleSlateBrushSize::Small);
	MapEraserSize(InCommands.EraserMedium, EDoodleSlateBrushSize::Medium);
	MapEraserSize(InCommands.EraserLarge , EDoodleSlateBrushSize::Large);
}

void FDefaultMode::MapToolCommand(const TSharedPtr<FUICommandInfo>& InCommand, EDoodleSlateToolType InToolType)
{
	GetCommandList()->MapAction(InCommand
		, FExecuteAction::CreateSP(this, &FDefaultMode::ActivateTool, InToolType)
		, FCanExecuteAction()
		, FIsActionChecked::CreateSP(this, &FDefaultMode::IsToolActive, InToolType));
}

void FDefaultMode::ResetScene()
{
	ModifyScenes(LOCTEXT("ClearCanvas", "Clear Canvas"),
		[](FDoodleScene& InScene)
		{
			ResetPrimitives(InScene);
			return true;
		}
		, /*bTransact*/true);

	Analytics::RecordClearAll(OverlayContext.IsValid() ? OverlayContext->GetDescription() : FString());
}

void FDefaultMode::ActivateTool(EDoodleSlateToolType InToolType)
{
	if (IsToolActive(InToolType) || !DrawCanvas.IsValid())
	{
		return;
	}

	const bool bToolTypeChanged = ToolSettings.ToolType != InToolType;

	ActiveToolType = InToolType;
	ToolSettings.ToolType = InToolType;

	const UDoodleEditorSettings* const Settings = GetDefault<UDoodleEditorSettings>();

	const FSlatePressureCurves PressureCurves = Settings
		? Settings->GetPressureCurves()
		: MakeDefaultPressureCurves();

	DrawCanvas->SetCurrentTool(MakeSlateTool(ToolSettings, PressureCurves));
	UpdateToolboxLatestTools();

	if (bToolTypeChanged)
	{
		RequestSaveToolSettings();
	}
}

void FDefaultMode::ReactivateActiveTool()
{
	if (ActiveToolType.IsSet())
	{
		const EDoodleSlateToolType ToolType = *ActiveToolType;
		ActiveToolType.Reset();
		ActivateTool(ToolType);
	}
}

bool FDefaultMode::IsToolActive(EDoodleSlateToolType InToolType) const
{
	return ActiveToolType.IsSet() && *ActiveToolType == InToolType;
}

void FDefaultMode::SetBrushSize(EDoodleSlateBrushSize InBrushSize)
{
	if (ToolSettings.BrushSize != InBrushSize)
	{
		ToolSettings.BrushSize = InBrushSize;
		UpdateCanvasBrushStyle();
		UpdateToolboxLatestTools();
		RequestSaveToolSettings();
	}
}

void FDefaultMode::SetEraserSize(EDoodleSlateBrushSize InEraserSize)
{
	if (ToolSettings.EraserSize != InEraserSize)
	{
		ToolSettings.EraserSize = InEraserSize;
		RequestSaveToolSettings();

		if (IsToolActive(EDoodleSlateToolType::Eraser))
		{
			ReactivateActiveTool();
		}
	}
}

void FDefaultMode::OnColorChanged(const FDoodleEditorColor& InColor)
{
	const FLinearColor Color = InColor.GetColor();
	if (!Color.Equals(ToolSettings.BrushColor))
	{
		ToolSettings.BrushColor = Color;
		UpdateCanvasBrushStyle();
		RequestSaveToolSettings();
	}
}

float FDefaultMode::GetStrokeOpacity() const
{
	return ToolSettings.StrokeOpacity;
}

void FDefaultMode::SetStrokeOpacity(float InStrokeOpacity)
{
	ToolSettings.StrokeOpacity = FMath::Clamp(InStrokeOpacity, 0.f, 1.f);
}

void FDefaultMode::OnStrokeOpacityCommitted(float InStrokeOpacity, ETextCommit::Type InCommitType)
{
	SetStrokeOpacity(InStrokeOpacity);
	RequestSaveToolSettings();
	ReactivateActiveTool();
}

float FDefaultMode::GetFillOpacity() const
{
	return ToolSettings.FillOpacity;
}

void FDefaultMode::SetFillOpacity(float InFillOpacity)
{
	ToolSettings.FillOpacity = FMath::Clamp(InFillOpacity, 0.f, 1.f);
}

void FDefaultMode::OnFillOpacityCommitted(float InFillOpacity, ETextCommit::Type InCommitType)
{
	SetFillOpacity(InFillOpacity);
	RequestSaveToolSettings();
	ReactivateActiveTool();
}

float FDefaultMode::GetEraserOpacity() const
{
	return ToolSettings.EraserOpacity;
}

void FDefaultMode::SetEraserOpacity(float InEraserOpacity)
{
	ToolSettings.EraserOpacity = FMath::Clamp(InEraserOpacity, Private::MinEraserOpacity, 1.f);
}

void FDefaultMode::OnEraserOpacityCommitted(float InEraserOpacity, ETextCommit::Type InCommitType)
{
	SetEraserOpacity(InEraserOpacity);
	RequestSaveToolSettings();

	if (IsToolActive(EDoodleSlateToolType::Eraser))
	{
		ReactivateActiveTool();
	}
}

float FDefaultMode::GetEraserHardness() const
{
	return ToolSettings.EraserHardness;
}

void FDefaultMode::SetEraserHardness(float InEraserHardness)
{
	ToolSettings.EraserHardness = FMath::Clamp(InEraserHardness, 0.f, 1.f);
}

void FDefaultMode::OnEraserHardnessCommitted(float InEraserHardness, ETextCommit::Type InCommitType)
{
	SetEraserHardness(InEraserHardness);
	RequestSaveToolSettings();

	if (IsToolActive(EDoodleSlateToolType::Eraser))
	{
		ReactivateActiveTool();
	}
}

void FDefaultMode::UpdateToolboxLatestTools()
{
	ToolboxCategories->UpdateLatestTools(GetCommandList());
}

void FDefaultMode::UpdateCanvasBrushStyle()
{
	if (DrawCanvas.IsValid())
	{
		DrawCanvas->SetToolBrushStyle(MakeBrushStyle(ToolSettings));
	}
}

void FDefaultMode::RequestSaveToolSettings()
{
	if (bToolSettingsSaveRequested)
	{
		return;
	}

	bToolSettingsSaveRequested = true;

	// A request left pending is saved on exit or by the destructor
	if (DrawCanvas.IsValid())
	{
		DrawCanvas->RegisterActiveTimer(0.f, FWidgetActiveTimerDelegate::CreateSPLambda(this,
			[this](double, float)
			{
				ConditionallySaveToolSettings();
				return EActiveTimerReturnType::Stop;
			}));
	}
}

void FDefaultMode::ConditionallySaveToolSettings()
{
	if (!bToolSettingsSaveRequested)
	{
		return;
	}

	bToolSettingsSaveRequested = false;

	if (UObjectInitialized())
	{
		if (UDoodleEditorSettings* const Settings = GetMutableDefault<UDoodleEditorSettings>())
		{
			// When multiple canvases are opened, the last one to have modified the tool settings wins.
			Settings->SetLastToolSettings(ToolSettings);
		}
	}
}

void FDefaultMode::RefreshSceneEntries()
{
	TArray<TWeakInterfacePtr<const IDoodleSceneObjectProvider>> Providers;

	FSceneProviderRegistry& SceneProviderRegistry = FSceneProviderRegistry::Get();
	SceneProviderRegistry.ForEachProvider(GetProviderScope(),
		[&Providers](TWeakInterfacePtr<const IDoodleSceneObjectProvider> InProviderWeak)
		{
			Providers.Add(InProviderWeak);
		});

	SceneEntries.RemoveAll(
		[&Providers](const FSceneEntry& InEntry)
		{
			return !InEntry.bScratch && !Providers.Contains(InEntry.ProviderWeak);
		});

	for (const TWeakInterfacePtr<const IDoodleSceneObjectProvider>& ProviderWeak : Providers)
	{
		const bool bAlreadyAdded = SceneEntries.ContainsByPredicate(
			[&ProviderWeak](const FSceneEntry& InEntry)
			{
				return !InEntry.bScratch && InEntry.ProviderWeak == ProviderWeak;
			});

		if (!bAlreadyAdded)
		{
			SceneEntries.Add({ .ProviderWeak = ProviderWeak });
		}
	}

	ActiveProviders.Reset();
	SceneProviderRegistry.ForEachActiveProvider(GetProviderScope(),
		[&ActiveProviders=ActiveProviders](TWeakInterfacePtr<const IDoodleSceneObjectProvider> InProviderWeak)
		{
			ActiveProviders.Add(InProviderWeak);
		});

	if (DrawCanvas.IsValid())
	{
		DrawCanvas->ResetDrawOrder();
		DrawCanvas->Invalidate(EInvalidateWidgetReason::Paint);
	}
}

void FDefaultMode::VisitCanvasScenes(TFunctionRef<void(const FSlateCanvasScene&)> InFunc) const
{
	auto VisitScenes = [this, &InFunc](bool bActiveScene)
		{
			for (const FSceneEntry& SceneEntry : SceneEntries)
			{
				const UDoodleSceneObject* const SceneObject = GetSceneObject(SceneEntry);
				if (!SceneObject)
				{
					continue;
				}

				const FSlateCanvasScene CanvasScene =
					{
						.SceneObject = SceneObject,
						.bActive = IsSceneActive(SceneEntry)
					};
				if (CanvasScene.bActive == bActiveScene)
				{
					InFunc(CanvasScene);
				}
			}
		};

	VisitScenes(/*bActiveScene*/false);
	VisitScenes(/*bActiveScene*/true);
}

UDoodleSceneObject* FDefaultMode::GetSceneObject(const FSceneEntry& InEntry) const
{
	if (InEntry.bScratch)
	{
		return ScratchSceneObject;
	}

	const IDoodleSceneObjectProvider* const Provider = InEntry.ProviderWeak.Get();
	return Provider ? Provider->GetSceneObject() : nullptr;
}

bool FDefaultMode::IsSceneActive(const FSceneEntry& InEntry) const
{
	// Nothing active means only scratch entry should be active.
	if (ActiveProviders.IsEmpty())
	{
		return InEntry.bScratch;
	}
	return !InEntry.bScratch && ActiveProviders.Contains(InEntry.ProviderWeak);
}

UObject* FDefaultMode::GetProviderScope() const
{
	return OverlayContext.IsValid() ? OverlayContext->GetProviderScope() : nullptr;
}

} // UE::Doodle

#undef LOCTEXT_NAMESPACE
