// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SkeletalMeshModelingToolsViewportToolbarExtension.h"

#include "Editor/Persona/Private/AnimViewportShowCommands.h"
#include "Editor/Persona/Private/ViewportToolbar/AnimationEditorMakeShowBonesMenuSection.h"
#include "Engine/SkeletalMesh.h"
#include "EditorModeManager.h"
#include "InteractiveToolManager.h"
#include "ISkeletalMeshEditor.h"
#include "ModelingToolsEditorModeStyle.h"
#include "ModelingToolsManagerActions.h"
#include "ModelingWidgets/DynamicMeshElementSelectionDisplayControls.h"
#include "Selection/GeometrySelectionManager.h"
#include "SkeletalMesh/SkeletalMeshModelingToolsEditorSettings.h"
#include "SkeletalMesh/SkinWeightsPaintTool.h"
#include "SkeletalMeshModelingToolsCommands.h"
#include "SkeletalMeshModelingToolsEditorMode.h"
#include "SkeletalMeshModelingToolsEditorModeToolkit.h"
#include "SkeletalMeshToolMenuContext.h"
#include "Styling/SlateIconFinder.h"
#include "Styling/SlateTypes.h"
#include "ToolMenu.h"
#include "ToolMenuDelegates.h"
#include "ToolMenus.h"
#include "ToolMenuSection.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Selection/GeometrySelector.h"

#define LOCTEXT_NAMESPACE "SkeletalMeshModelingToolsViewportToolbarExtension"

namespace UE::SkeletalMeshModelingTools
{
	namespace Private
	{
		/**
		 * Finds the editing tools mode of the skeletal mesh editor that owns the menu being built. The toolbar is shared
		 * by all skeletal mesh editors, so the mode must be resolved per menu instance rather than captured on registration.
		 */
		USkeletalMeshModelingToolsEditorMode* FindEditorMode(const FToolMenuContext& InMenuContext)
		{
			const USkeletalMeshToolMenuContext* Context = InMenuContext.FindContext<USkeletalMeshToolMenuContext>();
			const TSharedPtr<ISkeletalMeshEditor> SkeletalMeshEditor = Context ? Context->SkeletalMeshEditor.Pin() : nullptr;
			if (!SkeletalMeshEditor.IsValid())
			{
				return nullptr;
			}

			return Cast<USkeletalMeshModelingToolsEditorMode>(
				SkeletalMeshEditor->GetEditorModeManager().GetActiveScriptableMode(USkeletalMeshModelingToolsEditorMode::Id));
		}

		/** Returns the toolkit command list of the editing tools mode of the skeletal mesh editor that owns the menu being built */
		TSharedPtr<FUICommandList> FindEditorModeCommandList(const FToolMenuContext& InMenuContext)
		{
			if (USkeletalMeshModelingToolsEditorMode* EdMode = FindEditorMode(InMenuContext))
			{
				if (const TSharedPtr<FModeToolkit> Toolkit = EdMode->GetToolkit().Pin())
				{
					return Toolkit->GetToolkitCommands();
				}
			}

			return nullptr;
		}
	} //~ namespace Private

	// Creates the skeletal mesh editor menu
	namespace SkeletalMeshEditorMenu
	{
		/** Creates a slider widget */
		TSharedRef<SWidget> CreateFloatSliderWidget(
			const FText& TooltipText,
			const float MaxValue,
			const TAttribute<TOptional<float>>& ValueAttribute,
			const SNumericEntryBox<float>::FOnValueChanged& OnValueChangedDelegate)
		{
			return 
				SNew(SBox)
				.HAlign(HAlign_Right)
				[
					SNew(SBox)
					.Padding(FMargin(4.0f, 0.0f, 0.0f, 0.0f))
					.WidthOverride(100.0f)
					[
						SNew(SNumericEntryBox<float>)
						.Font(FAppStyle::GetFontStyle(TEXT("MenuItem.Font")))
						.AllowSpin(true)
						.MinSliderValue(0.0f)
						.MaxSliderValue(MaxValue)
						.Value(ValueAttribute)
						.OnValueChanged(OnValueChangedDelegate)
						.ToolTipText(TooltipText)
					]
				];			
		}
		
		/** Creates a widget to edit the axis length */
		TSharedRef<SWidget> MakeAxisLengthWidget()
		{
			const FText Tooltip = LOCTEXT("SkeletalMeshEditorAxesLengthTooltip", "Sets the length of displayed local rotation axes");
			constexpr float MaxValue = 25.f;
			
			return SkeletalMeshEditorMenu::CreateFloatSliderWidget(
				Tooltip,
				MaxValue,
				TAttribute<TOptional<float>>::CreateLambda([]()
					{
						return GetDefault<USkeletalMeshModelingToolsEditorSettings>()->GetLocalRotationAxisLength();
					}),
				SNumericEntryBox<float>::FOnValueChanged::CreateLambda([](float Value)
					{
						USkeletalMeshModelingToolsEditorSettings* Settings = GetMutableDefault<USkeletalMeshModelingToolsEditorSettings>();
						Settings->SetLocalRotationAxisLength(FMath::Max(0.f, Value));
						Settings->SaveConfig();
					})
				);
		}
		
		/** Creates a widget to edit the axis thickness */
		TSharedRef<SWidget> MakeAxisThicknessWidget()
		{
			const FText Tooltip = LOCTEXT("SkeletalMeshEditorAxesThicknessTooltip", "Sets the thickness of displayed local rotation axes");
			constexpr float MaxValue = 1.f;

			return SkeletalMeshEditorMenu::CreateFloatSliderWidget(
				Tooltip,
				MaxValue,
				TAttribute<TOptional<float>>::CreateLambda([]()
					{
						return GetDefault<USkeletalMeshModelingToolsEditorSettings>()->GetLocalRotationAxisThickness();
					}),
				SNumericEntryBox<float>::FOnValueChanged::CreateLambda([](float Value)
					{
						USkeletalMeshModelingToolsEditorSettings* Settings = GetMutableDefault<USkeletalMeshModelingToolsEditorSettings>();
						Settings->SetLocalRotationAxisThickness(FMath::Max(0.f, Value));
						Settings->SaveConfig();
					})
				);
		}

		/** The active Skin Weights paint tool for the mode, or null when a different tool (or none) is active. */
		USkinWeightsPaintTool* GetActiveSkinWeightsPaintTool(
			const TWeakObjectPtr<USkeletalMeshModelingToolsEditorMode>& InWeakEdMode)
		{
			USkeletalMeshModelingToolsEditorMode* const EdMode = InWeakEdMode.Get();
			UInteractiveToolManager* const ToolManager = EdMode ? EdMode->GetToolManager() : nullptr;
			UInteractiveTool* const ActiveTool = ToolManager ? ToolManager->GetActiveTool(EToolSide::Left) : nullptr;

			return Cast<USkinWeightsPaintTool>(ActiveTool);
		}

		/** The live property set of the active Skin Weights paint tool, or null when that tool is not active. */
		USkinWeightsPaintToolProperties* GetActiveSkinWeightsPaintToolProperties(
			const TWeakObjectPtr<USkeletalMeshModelingToolsEditorMode>& InWeakEdMode)
		{
			USkinWeightsPaintTool* const WeightTool = GetActiveSkinWeightsPaintTool(InWeakEdMode);

			return WeightTool ? WeightTool->GetWeightToolProperties() : nullptr;
		}

		/** Adds the selection-axis checkbox and length/thickness spinboxes for the active Skin Weights paint tool. */
		void AddSkinWeightsSelectionAxisEntries(
			FToolMenuSection& InSection,
			const TWeakObjectPtr<USkeletalMeshModelingToolsEditorMode>& InWeakEdMode)
		{
			// The tool renders the axis straight from these live properties each frame, so write them directly.
			FToolUIAction ShowSelectionAxisAction;
			ShowSelectionAxisAction.ExecuteAction = FToolMenuExecuteAction::CreateLambda(
				[InWeakEdMode](const FToolMenuContext&)
				{
					USkinWeightsPaintToolProperties* const Properties =
						GetActiveSkinWeightsPaintToolProperties(InWeakEdMode);
					if (!Properties)
					{
						return;
					}

					Properties->bShowSelectionAxis = !Properties->bShowSelectionAxis;
					Properties->SaveConfig();
				});
			ShowSelectionAxisAction.GetActionCheckState = FToolMenuGetActionCheckState::CreateLambda(
				[InWeakEdMode](const FToolMenuContext&) -> ECheckBoxState
				{
					const USkinWeightsPaintToolProperties* const Properties =
						GetActiveSkinWeightsPaintToolProperties(InWeakEdMode);
					const bool bShowSelectionAxis = Properties && Properties->bShowSelectionAxis;

					return bShowSelectionAxis ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
				});

			InSection.AddEntry(FToolMenuEntry::InitMenuEntry(
				"ShowSelectionAxis",
				LOCTEXT("ShowSelectionAxisLabel", "Show Selection Axis"),
				LOCTEXT("ShowSelectionAxisTooltip",
					"Show a transform axis at the center of the current component selection."),
				FSlateIcon(),
				FToolUIActionChoice(ShowSelectionAxisAction),
				EUserInterfaceActionType::ToggleButton));

			constexpr float SkinWeightsSelectionAxisLengthMaxSliderValue = 100.0f;
			constexpr float SkinWeightsSelectionAxisThicknessMaxSliderValue = 5.0f;

			InSection.AddEntry(FToolMenuEntry::InitWidget(
				"SelectionAxisLength",
				CreateFloatSliderWidget(
					LOCTEXT("SelectionAxisLengthTooltip", "The length of the axes in world units."),
					SkinWeightsSelectionAxisLengthMaxSliderValue,
					TAttribute<TOptional<float>>::CreateLambda(
						[InWeakEdMode]() -> TOptional<float>
						{
							const USkinWeightsPaintToolProperties* const Properties =
								GetActiveSkinWeightsPaintToolProperties(InWeakEdMode);
							if (!Properties)
							{
								return TOptional<float>();
							}

							return Properties->SelectionAxisLength;
						}),
					SNumericEntryBox<float>::FOnValueChanged::CreateLambda(
						[InWeakEdMode](float InValue)
						{
							USkinWeightsPaintToolProperties* const Properties =
								GetActiveSkinWeightsPaintToolProperties(InWeakEdMode);
							if (!Properties)
							{
								return;
							}

							Properties->SelectionAxisLength = FMath::Max(0.0f, InValue);
							Properties->SaveConfig();
						})),
				LOCTEXT("SelectionAxisLengthLabel", "Selection Axis Length")));

			InSection.AddEntry(FToolMenuEntry::InitWidget(
				"SelectionAxisThickness",
				CreateFloatSliderWidget(
					LOCTEXT("SelectionAxisThicknessTooltip", "The thickness of the axes in world units."),
					SkinWeightsSelectionAxisThicknessMaxSliderValue,
					TAttribute<TOptional<float>>::CreateLambda(
						[InWeakEdMode]() -> TOptional<float>
						{
							const USkinWeightsPaintToolProperties* const Properties =
								GetActiveSkinWeightsPaintToolProperties(InWeakEdMode);
							if (!Properties)
							{
								return TOptional<float>();
							}

							return Properties->SelectionAxisThickness;
						}),
					SNumericEntryBox<float>::FOnValueChanged::CreateLambda(
						[InWeakEdMode](float InValue)
						{
							USkinWeightsPaintToolProperties* const Properties =
								GetActiveSkinWeightsPaintToolProperties(InWeakEdMode);
							if (!Properties)
							{
								return;
							}

							Properties->SelectionAxisThickness = FMath::Max(0.0f, InValue);
							Properties->SaveConfig();
						})),
				LOCTEXT("SelectionAxisThicknessLabel", "Selection Axis Thickness")));
		}

		/** Adds the skeletal mesh menu to the toolbar */
		void CreateSkeletalMeshEditorViewportToolbarMenu(UToolMenu& InOutPersonaViewportToolbar)
		{
			FToolMenuEntry Entry = FToolMenuEntry::InitSubMenu(
				"SkeletalMeshEditor",
				LOCTEXT("SkeletalMeshEditorMenuLabel", "Skeletal Mesh"),
				LOCTEXT("SkeletalMeshEditorMenuTooltip", "Skeletal Mesh editor related settings"),
				FNewToolMenuDelegate::CreateLambda(
					[](UToolMenu* SubMenu) -> void
					{
						const TWeakObjectPtr<USkeletalMeshModelingToolsEditorMode> WeakEdMode = Private::FindEditorMode(SubMenu->Context);

						if (const TSharedPtr<FUICommandList> CommandList = Private::FindEditorModeCommandList(SubMenu->Context))
						{
							// Local Rotation Axes section
							{
								FToolMenuSection& SkeletalMeshEditorSection =
									SubMenu->FindOrAddSection(
										"SkeletalMeshEditor",
										LOCTEXT("SkeletalMeshEditorLabel", "Local Rotation Axes"));

								const FSkeletalMeshModelingToolsCommands& Commands = FSkeletalMeshModelingToolsCommands::Get();

								SkeletalMeshEditorSection.AddMenuEntryWithCommandList(Commands.ToggleShowAllLocalRotationAxes, CommandList);

								SkeletalMeshEditorSection.AddEntry(FToolMenuEntry::InitWidget(
									"AxisLength",
									MakeAxisLengthWidget(),
									LOCTEXT("SkeletalMeshEditorLocalRotationAxesLength", "Axes Length")));

								SkeletalMeshEditorSection.AddEntry(FToolMenuEntry::InitWidget(
									"AxisThickness",
									MakeAxisThicknessWidget(),
									LOCTEXT("SkeletalMeshEditorLocalRotationAxesThickness", "Axes Thickness")));
							}

							// Show bones section
							{
								using namespace UE::Persona::ViewportToolbar;

								const EShowBonesMenuEntryFlags ShowFlags =
									EShowBonesMenuEntryFlags::DrawAll |
									EShowBonesMenuEntryFlags::DrawNone;

								MakeShowBonesMenuSection(SubMenu, ShowFlags);
							}

							// Skin Weights section
							{
								if (GetActiveSkinWeightsPaintTool(WeakEdMode))
								{
									FToolMenuSection& SkinWeightsSection =
										SubMenu->FindOrAddSection(
											"SkinWeights",
											LOCTEXT("SkinWeightsLabel", "Skin Weights"));

									AddSkinWeightsSelectionAxisEntries(SkinWeightsSection, WeakEdMode);
								}
							}
						}
					})
				);
			
			Entry.InsertPosition = FToolMenuInsert("Show", EToolMenuInsertType::After);
			Entry.Icon = FSlateIconFinder::FindIconForClass(USkeletalMesh::StaticClass());
			Entry.ToolBarData.LabelOverride = FText::GetEmpty();

			// Set resize prio to highest as other entries in other sections dominate otherwise
			Entry.ToolBarData.ResizeParams.ClippingPriority = std::numeric_limits<int32>::max(); 

			FToolMenuSection* const RightSection = InOutPersonaViewportToolbar.FindSection("Right");
			if (ensureMsgf(RightSection, TEXT("Cannot find the right section in the persona viewport toolbar, cannot extend menu")))
			{
				RightSection->AddDynamicEntry(
					"SkeletalMeshEditor",
					FNewToolMenuSectionDelegate::CreateLambda([Entry](FToolMenuSection& Section)
						{
							// Only extending the menu for skeletal mesh editors with the editing tools mode active
							if (Private::FindEditorMode(Section.Context))
							{
								Section.AddEntry(Entry);
							}
						})
				);
			}
		}
	} //~ namespace SkeletalMeshEditorMenu

	// Extends the transform menu
	namespace TransformMenuExtension
	{
		void ExtendTransformMenu(UToolMenu& InOutPersonaViewportToolbar)
		{
			FToolMenuEntry Entry = FToolMenuEntry::InitSubMenu(
				"Mesh Element Selection",
				LOCTEXT("MeshElementSelectionSubmenuLabel", "Mesh Element Selection"),
				LOCTEXT("MeshElementSelectionSubmenuTooltip", "Mesh Element Selection settings in the viewport"),
				FNewToolMenuDelegate::CreateLambda([](UToolMenu* Submenu) -> void
					{
						const TWeakObjectPtr<USkeletalMeshModelingToolsEditorMode> WeakEdMode = Private::FindEditorMode(Submenu->Context);

						FToolMenuSection& MeshElementSelectionOptionsSection =
							Submenu->FindOrAddSection("Element Selection", LOCTEXT("ElementSelectionLabel", "Element Selection"));
						if (const TSharedPtr<const FUICommandList>& CommandList = Private::FindEditorModeCommandList(Submenu->Context))
						{
							MeshElementSelectionOptionsSection.AddEntry( FToolMenuEntry::InitMenuEntryWithCommandList(
								FSkeletalMeshModelingToolsCommands::Get().ShowQuickAccessMenu, CommandList));
							MeshElementSelectionOptionsSection.AddSeparator(NAME_None);
							
							auto CreateToolMenuEntry = [&CommandList, &MeshElementSelectionOptionsSection](const TSharedPtr<FUICommandInfo>& Command)
							{
								FToolMenuEntry MESMode = FToolMenuEntry::InitMenuEntryWithCommandList(Command, CommandList);
								MESMode.SetShowInToolbarTopLevel(true); // add button to toolbar
								MeshElementSelectionOptionsSection.AddEntry(MESMode);
							};
							
							// add all Mesh Element Selection modes
							CreateToolMenuEntry(FModelingToolsManagerCommands::Get().MeshSelectionModeAction_NoSelection);
							MeshElementSelectionOptionsSection.AddSeparator(NAME_None);
							CreateToolMenuEntry(FModelingToolsManagerCommands::Get().MeshSelectionModeAction_MeshVertices);
							CreateToolMenuEntry(FModelingToolsManagerCommands::Get().MeshSelectionModeAction_MeshEdges);
							CreateToolMenuEntry(FModelingToolsManagerCommands::Get().MeshSelectionModeAction_MeshTriangles);
							MeshElementSelectionOptionsSection.AddSeparator(NAME_None);
							CreateToolMenuEntry(FModelingToolsManagerCommands::Get().MeshSelectionModeAction_GroupCorners);
							CreateToolMenuEntry(FModelingToolsManagerCommands::Get().MeshSelectionModeAction_GroupEdges);
							CreateToolMenuEntry(FModelingToolsManagerCommands::Get().MeshSelectionModeAction_GroupFaces);
							
							// Section for Selection Edits
							{
								FToolMenuSection& SelectionEditsSection =
								Submenu->FindOrAddSection("SelectionEdits", LOCTEXT("SelectionEditsLabel", "Selection Edits"));
								
								SelectionEditsSection.AddEntry(
									FToolMenuEntry::InitMenuEntryWithCommandList(
										FSkeletalMeshModelingToolsCommands::Get().BeginSelectionAction_SelectAll, CommandList));
								SelectionEditsSection.AddEntry(
									FToolMenuEntry::InitMenuEntryWithCommandList(
										FSkeletalMeshModelingToolsCommands::Get().BeginSelectionAction_ExpandToConnected, CommandList));
								SelectionEditsSection.AddEntry(
									FToolMenuEntry::InitMenuEntryWithCommandList(
										FSkeletalMeshModelingToolsCommands::Get().BeginSelectionAction_Invert, CommandList));
								SelectionEditsSection.AddEntry(
									FToolMenuEntry::InitMenuEntryWithCommandList(
										FSkeletalMeshModelingToolsCommands::Get().BeginSelectionAction_InvertConnected, CommandList));
								SelectionEditsSection.AddEntry(
									FToolMenuEntry::InitMenuEntryWithCommandList(
										FSkeletalMeshModelingToolsCommands::Get().BeginSelectionAction_Expand, CommandList));
								SelectionEditsSection.AddEntry(
									FToolMenuEntry::InitMenuEntryWithCommandList(
										FSkeletalMeshModelingToolsCommands::Get().BeginSelectionAction_Contract, CommandList));
							}

							{
								FToolMenuSection& DragModeSection =
								Submenu->FindOrAddSection("Drag Mode", LOCTEXT("DragModeLabel", "Drag Mode"));
								DragModeSection.AddEntry(
									FToolMenuEntry::InitMenuEntryWithCommandList(
										FModelingToolsManagerCommands::Get().SelectionDragMode_RectangleMarquee, CommandList));
								DragModeSection.AddEntry(
									FToolMenuEntry::InitMenuEntryWithCommandList(
										FModelingToolsManagerCommands::Get().SelectionDragMode_PolyLassoMarquee, CommandList));
							}
							
							// Section for Local Frame Mode setting
							{
								FToolMenuSection& LocalFrameModeSection =
								Submenu->FindOrAddSection("Local Frame Mode", LOCTEXT("LocalFrameModeLabel", "Local Frame Mode"));
								LocalFrameModeSection.AddEntry(
									FToolMenuEntry::InitMenuEntryWithCommandList(
										FModelingToolsManagerCommands::Get().SelectionLocalFrameMode_Geometry, CommandList));
								LocalFrameModeSection.AddEntry(
									FToolMenuEntry::InitMenuEntryWithCommandList(
										FModelingToolsManagerCommands::Get().SelectionLocalFrameMode_Object, CommandList));
							}
							
							// Section for Selection Filters
							{
								FToolMenuSection& SelectionFilterSection =
								Submenu->FindOrAddSection("Selection Filters", LOCTEXT("SelectionFiltersLabel", "Selection Filters"));
								SelectionFilterSection.AddEntry(
									FToolMenuEntry::InitMenuEntryWithCommandList(
										FModelingToolsManagerCommands::Get().SelectionHitBackFaces, CommandList));
								SelectionFilterSection.AddEntry(
									FToolMenuEntry::InitMenuEntryWithCommandList(
										FModelingToolsManagerCommands::Get().SelectionIncludeOccluded, CommandList));
							}
							
							// Section for Geometry Isolation
							{
								FToolMenuSection& IsolationSection =
								Submenu->FindOrAddSection("Geometry Isolation", LOCTEXT("GeometryIsolationLabel", "Geometry Isolation"));
								IsolationSection.AddEntry(
									FToolMenuEntry::InitMenuEntryWithCommandList(
										FSkeletalMeshModelingToolsCommands::Get().IsolateSelection, CommandList));
								IsolationSection.AddEntry(
									FToolMenuEntry::InitMenuEntryWithCommandList(
										FSkeletalMeshModelingToolsCommands::Get().HideSelection, CommandList));
								IsolationSection.AddEntry(
									FToolMenuEntry::InitMenuEntryWithCommandList(
										FSkeletalMeshModelingToolsCommands::Get().ShowFullMesh, CommandList));
							}

							// Section for Soft Selection
							{
								FToolMenuSection& SoftSelectionSection =
								Submenu->FindOrAddSection("Soft Selection", LOCTEXT("SoftSelectionLabel", "Soft Selection"));
								SoftSelectionSection.AddEntry(
									FToolMenuEntry::InitMenuEntryWithCommandList(
										FModelingToolsManagerCommands::Get().SelectionEnableSoftSelection, CommandList));
								const TSharedRef<SWidget> SoftSelectionRadiusWidget =
									SNew(SHorizontalBox)
									+ SHorizontalBox::Slot()
									.FillWidth(0.9f)
									[
										SNew(SSpinBox<double>)
										.MinValue(0.0f)
										.Value_Lambda(
											[WeakEdMode]() -> double 
											{
												const UGeometrySelectionManager* const SelectionManager = WeakEdMode.IsValid() ? WeakEdMode->GetSelectionManager() : nullptr;
												return SelectionManager ? SelectionManager->GetSoftSelectionRadius() : 0.0;
											})
										.OnValueChanged_Lambda(
											[WeakEdMode](double InValue)
												{
													UGeometrySelectionManager* const SelectionManager = WeakEdMode.IsValid() ? WeakEdMode->GetSelectionManager() : nullptr;
													if (SelectionManager)
													{
														SelectionManager->SetSoftSelectionRadius(InValue);
													}
												})
									]
									+ SHorizontalBox::Slot()
									.FillWidth(0.1f);
								
								SoftSelectionSection.AddEntry(
									FToolMenuEntry::InitWidget(
										"SoftSelectionRadius", 
										SoftSelectionRadiusWidget, 
										LOCTEXT("SoftSelectionRadiusLabel", "Radius")));

								PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS
								auto GetSoftSelectionDistanceModeText = [](IGeometrySelector::ESoftSelectionDistanceMode InMode) -> FText
								{
									switch (InMode)
									{
									case IGeometrySelector::ESoftSelectionDistanceMode::Volume:
										return LOCTEXT("SoftSelectionDistanceModeVolume", "Volume");
									case IGeometrySelector::ESoftSelectionDistanceMode::Surface:
									default:
										return LOCTEXT("SoftSelectionDistanceModeSurface", "Surface");
									}
								};
								PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS

								const TSharedRef<SWidget> SoftSelectionDistanceModeWidget =
									SNew(SHorizontalBox)
									+ SHorizontalBox::Slot()
									.FillWidth(0.9f)
									[
										SNew(SComboButton)
										.OnGetMenuContent_Lambda([WeakEdMode, GetSoftSelectionDistanceModeText]() -> TSharedRef<SWidget>
										{
											FMenuBuilder MenuBuilder(true, nullptr);

											PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS
											auto AddModeEntry = [&MenuBuilder, WeakEdMode, GetSoftSelectionDistanceModeText](IGeometrySelector::ESoftSelectionDistanceMode InMode)
											{
												MenuBuilder.AddMenuEntry(
													GetSoftSelectionDistanceModeText(InMode),
													FText::GetEmpty(),
													FSlateIcon(),
													FUIAction(FExecuteAction::CreateLambda([WeakEdMode, InMode]()
													{
														UGeometrySelectionManager* const SelectionManager = WeakEdMode.IsValid() ? WeakEdMode->GetSelectionManager() : nullptr;
														if (SelectionManager)
														{
															SelectionManager->SetSoftSelectionDistanceMode(InMode);
														}
													})),
													NAME_None,
													EUserInterfaceActionType::None);
											};

											AddModeEntry(IGeometrySelector::ESoftSelectionDistanceMode::Surface);
											AddModeEntry(IGeometrySelector::ESoftSelectionDistanceMode::Volume);
											PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS

											return MenuBuilder.MakeWidget();
										})
										.ButtonContent()
										[
											SNew(STextBlock)
											.Text_Lambda( [WeakEdMode, GetSoftSelectionDistanceModeText]() -> FText
											{
												PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS
												const UGeometrySelectionManager* const SelectionManager = WeakEdMode.IsValid() ? WeakEdMode->GetSelectionManager() : nullptr;
												if (!SelectionManager)
												{
													return GetSoftSelectionDistanceModeText(IGeometrySelector::ESoftSelectionDistanceMode::Surface);
												}
												return GetSoftSelectionDistanceModeText(SelectionManager->GetSoftSelectionDistanceMode());
												PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS
											})
										]
									]
									+ SHorizontalBox::Slot()
									.FillWidth(0.1f);

								SoftSelectionSection.AddEntry(
									FToolMenuEntry::InitWidget(
										"SoftSelectionDistanceMode",
										SoftSelectionDistanceModeWidget,
										LOCTEXT("SoftSelectionDistanceModeLabel", "Mode")));
							}

							// Section for selection display settings, the same controls as the element selection overlay's Display section
							{
								FToolMenuSection& DisplaySection =
								Submenu->FindOrAddSection("Selection Display", LOCTEXT("SelectionDisplayLabel", "Display"));
								const TSharedPtr<SWidget> NoColorPickerParent;
								for (const UE::ModelingUI::FDynamicMeshElementSelectionDisplayControl& Control :
									UE::ModelingUI::MakeDynamicMeshElementSelectionDisplayControls(NoColorPickerParent))
								{
									const TSharedRef<SWidget> ControlWidget =
										SNew(SHorizontalBox)
										+ SHorizontalBox::Slot()
										.FillWidth(0.9f)
										[
											Control.Widget
										]
										+ SHorizontalBox::Slot()
										.FillWidth(0.1f);

									DisplaySection.AddEntry(FToolMenuEntry::InitWidget(Control.Name, ControlWidget, Control.Label));
								}
							}

							// Section for Morph Target actions
							{
								FToolMenuSection& MorphTargetSection =
								Submenu->FindOrAddSection("Morph Target", LOCTEXT("MorphTargetLabel", "Morph Target"));
								MorphTargetSection.AddEntry(
									FToolMenuEntry::InitMenuEntryWithCommandList(
										FSkeletalMeshModelingToolsCommands::Get().MirrorEditingMorphTarget, CommandList));
								MorphTargetSection.AddEntry(
									FToolMenuEntry::InitMenuEntryWithCommandList(
										FSkeletalMeshModelingToolsCommands::Get().FlipEditingMorphTarget, CommandList));
							}
						}
					})
			);

			Entry.ToolBarData.ResizeParams.ClippingPriority = 950;
			Entry.ToolBarData.LabelOverride = FText();
			Entry.InsertPosition = FToolMenuInsert("Transform", EToolMenuInsertType::After);
			Entry.Icon = FSlateIcon(FModelingToolsEditorModeStyle::GetStyleSetName(), "ModelingToolsManagerCommands.MeshElementSelection");

			FToolMenuSection* const LeftSection = InOutPersonaViewportToolbar.FindSection("Left");
			if (ensureMsgf(LeftSection, TEXT("Cannot find the left section in the persona viewport toolbar, cannot extend menu")))
			{
				LeftSection->AddDynamicEntry(TEXT("Mesh Element Selection"),
					FNewToolMenuSectionDelegate::CreateLambda([Entry](FToolMenuSection& InSection)
						{
							// Only extending the menu for skeletal mesh editors with the editing tools mode active
							if (Private::FindEditorMode(InSection.Context))
							{
								InSection.AddEntry(Entry);
							}
						})
				);
			}
		}
	} //~ namespace TransformMenuExtension

	static constexpr const TCHAR* SkeletalMeshEditorViewportToolbarOwnerName = TEXT("SkeletalMeshModelingToolsViewportToolbarExtension");

	void ExtendSkeletalMeshEditorViewportToolbar()
	{
		const FToolMenuOwnerScoped ScopeOwner(SkeletalMeshEditorViewportToolbarOwnerName);

		UToolMenu* const PersonaViewportToolbar = UToolMenus::Get()->ExtendMenu("AnimationEditor.ViewportToolbar");
		if (ensureMsgf(PersonaViewportToolbar, TEXT("Cannot find the the persona viewport toolbar, cannot extend menus")))
		{
			SkeletalMeshEditorMenu::CreateSkeletalMeshEditorViewportToolbarMenu(*PersonaViewportToolbar);
			TransformMenuExtension::ExtendTransformMenu(*PersonaViewportToolbar);
		}
	}

	void RefreshSkeletalMeshEditorViewportToolbar()
	{
		if (UToolMenus* ToolMenus = UToolMenus::TryGet())
		{
			ToolMenus->RefreshAllWidgets();
		}
	}

	void RemoveSkeletalMeshEditorViewportToolbarExtensions()
	{
		UToolMenus::UnregisterOwner(SkeletalMeshEditorViewportToolbarOwnerName);
	}
}

#undef LOCTEXT_NAMESPACE
