// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SChooserTableRow.h"
#include "Chooser.h"
#include "ChooserEditorStyle.h"
#include "ChooserTableEditing.h"
#include "ChooserTableEditor.h"
#include "IContentBrowserSingleton.h"
#include "IObjectChooser.h"
#include "ObjectChooserWidgetFactories.h"
#include "ObjectChooser_Asset.h"
#include "SChooserRowHandle.h"
#include "ScopedTransaction.h"
#include "DragAndDrop/AssetDragDropOp.h"
#include "Widgets/Colors/SColorBlock.h"
#include "Widgets/Input/SComboButton.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Text/SInlineEditableTextBlock.h"
#include "Widgets/Views/SExpanderArrow.h"
#include "Widgets/Views/STableRow.h"
#include "Widgets/Layout/SSeparator.h"
#include "Chooser.h"

#include "SChooserCreateRowButton.h"

#define LOCTEXT_NAMESPACE "ChooserTableRow"

namespace UE::ChooserEditor
{
	static const FLinearColor DisabledColor(0.0105f, 0.0105f, 0.0105f, 0.5f);
	static const FLinearColor TestPassedColor(0.0f, 1.0f, 0.0f, 0.3f);
	static const FLinearColor TestFailedColor(1.0f, 0.0f, 0.0f, 0.2f);

	// The column names SChooserTableWidget gives its header row columns.
	static const FName ResultColumnName = "Result";
	static const FName HandlesColumnName = "Handles";
	static const FName AddColumnName = "Add";

	int32 FChooserTableRow::GetChooserRowIndex() const
	{
		switch (RowType)
		{
		case EChooserTableRowType::ResultRow:
			return Index;
		case EChooserTableRowType::FallbackRow:
			return ColumnWidget_SpecialIndex_Fallback;
		default:
			return INDEX_NONE;
		}
	}

	void SChooserTableRow::Construct(const FArguments& Args, const TSharedRef<STableViewBase>& OwnerTableView)
	{
		TableHasFocus = Args._TableHasFocus;
		RowItem = Args._Entry;
		Chooser = Args._Chooser;
		ChooserViewModel = Args._ViewModel;
		check(ChooserViewModel);

		const EChooserTableRowType RowType = RowItem->RowType;
		FSuperRowType::FArguments RowArgs;
		if (RowType == EChooserTableRowType::SpacerRow)
		{
			RowArgs.Style(&FAppStyle::Get().GetWidgetStyle<FTableRowStyle>("TableView.NoHoverTableRow")).ShowSelection(false);
		}
		else if (RowType == EChooserTableRowType::GroupRow)
		{
			// Result rows drag by their handle, but group rows have no handle, so the whole header row drags.
			RowArgs.OnDragDetected(this, &SChooserTableRow::OnGroupDragDetected);
		}
		SMultiColumnTableRow<TSharedPtr<FChooserTableRow>>::Construct(RowArgs, OwnerTableView);

		if (RowType == EChooserTableRowType::GroupRow || RowType == EChooserTableRowType::ResultRow)
		{
			SetContent(SNew(SOverlay)
					+ SOverlay::Slot()
					[
						Content.Pin().ToSharedRef()
					]
					+ SOverlay::Slot().VAlign(VAlign_Bottom)
					[
						SNew(SSeparator)
						.SeparatorImage(FAppStyle::GetBrush("PropertyEditor.HorizontalDottedLine"))
						.ColorAndOpacity_Lambda([this]() { return FSlateColor(bDropSupported ? EStyleColor::Select : EStyleColor::Error); })
						.Visibility_Lambda([this]() { return bDragActive && !bDropAbove ? EVisibility::Visible : EVisibility::Hidden; })
					]
					+ SOverlay::Slot().VAlign(VAlign_Top)
					[
						SNew(SSeparator)
						.SeparatorImage(FAppStyle::GetBrush("PropertyEditor.HorizontalDottedLine"))
						.ColorAndOpacity_Lambda([this]() { return FSlateColor(bDropSupported ? EStyleColor::Select : EStyleColor::Error); }) 
						.Visibility_Lambda([this]() { return bDragActive && bDropAbove ? EVisibility::Visible : EVisibility::Hidden; })
					]
				);
		}
		else if (RowType == EChooserTableRowType::FallbackRow || RowType == EChooserTableRowType::AddRow)
		{
			SetContent(
					SNew(SOverlay)
							+ SOverlay::Slot()
							[
								Content.Pin().ToSharedRef()
							]
							+ SOverlay::Slot().VAlign(VAlign_Top)
							[
								SNew(SSeparator)
								.SeparatorImage(FAppStyle::GetBrush("PropertyEditor.HorizontalDottedLine"))
								.ColorAndOpacity_Lambda([this]() { return FSlateColor(bDropSupported ? EStyleColor::Select : EStyleColor::Error); }) 
								.Visibility_Lambda([this]() { return bDragActive ? EVisibility::Visible : EVisibility::Hidden; })
							]
				);
		}
	}

	/** Overridden from SMultiColumnTableRow.  Generates a widget for this column of the list view. */
	TSharedRef<SWidget> SChooserTableRow::GenerateWidgetForColumn(const FName& ColumnName)
	{
		const EChooserTableRowType RowType = RowItem->RowType;
		if (RowType == EChooserTableRowType::GroupRow)
		{
			return GenerateGroupWidgetForColumn(ColumnName);
		}
		else if (RowType == EChooserTableRowType::SpacerRow)
		{
			return ColumnName == HandlesColumnName ? SNew(SBox).HeightOverride(12.0f) : SNullWidget::NullWidget;
		}
		else if (RowType == EChooserTableRowType::ResultRow && Chooser->ResultsStructs.IsValidIndex(RowItem->Index))
		{
			if (ColumnName == AddColumnName || ColumnName == HandlesColumnName)
			{
				bool bShowHandleImage = ColumnName == HandlesColumnName;
				
				// row drag handle
				return SNew(SOverlay)
						+ SOverlay::Slot()
						[
							SNew(SChooserRowHandle, bShowHandleImage).ViewModel(ChooserViewModel).RowIndex(RowItem->Index)
						]
						+ SOverlay::Slot()
						[
							SNew(SColorBlock).Color(DisabledColor)
									.Visibility_Lambda(
									[this]()
									{
										if (Chooser->IsRowDisabled(RowItem->Index))
										{
											return EVisibility::HitTestInvisible;
										}
										return EVisibility::Hidden;
									})
									
						];
			}
			else if (ColumnName == ResultColumnName) 
			{
				FChooserWidgetValueChanged ChooserWidgetValueChanged = FChooserWidgetValueChanged::CreateLambda([this]()
					{
						check(ChooserViewModel);
						ChooserViewModel->AutoPopulateRow(RowItem->Index);
					});

				UChooserTable* ContextOwner = Chooser->GetRootChooser();
				TSharedPtr<SWidget> ResultWidget = FObjectChooserWidgetFactories::CreateWidget(
					false, 
					Chooser,
					FObjectChooserBase::StaticStruct(),
					Chooser->ResultsStructs[RowItem->Index].GetMutableMemory(),
					Chooser->ResultsStructs[RowItem->Index].GetScriptStruct(),
					ContextOwner->GetOutputObjectType(),

					FOnStructPicked::CreateLambda([this, InRowIndex = RowItem->Index, ChooserWidgetValueChanged](const UScriptStruct* ChosenStruct)
				{
					UChooserTable* ContextOwner = Chooser->GetRootChooser();
					const FScopedTransaction Transaction(LOCTEXT("Change Row Result Type", "Change Row Result Type"));
					Chooser->Modify(true);
					Chooser->ResultsStructs[InRowIndex].InitializeAs(ChosenStruct);
					Chooser->PostEditChange();
							FObjectChooserWidgetFactories::CreateWidget(
								false,
								Chooser,
								FObjectChooserBase::StaticStruct(),
								Chooser->ResultsStructs[InRowIndex].GetMutableMemory(),
								ChosenStruct,
								ContextOwner->GetOutputObjectType(),
								FOnStructPicked(),
								&CacheBorder,
								ChooserWidgetValueChanged);
				}),
					&CacheBorder,
					ChooserWidgetValueChanged,
					ChooserViewModel.Get()
				);

				return SNew(SOverlay)
						+ SOverlay::Slot()
						[
							ResultWidget.ToSharedRef()
						]
						+ SOverlay::Slot()
						[
							SNew(SColorBlock).Color(DisabledColor)
									.Visibility_Lambda(
									[this]()
									{
										if (Chooser->IsRowDisabled(RowItem->Index))
										{
											return EVisibility::HitTestInvisible;
										}
										return EVisibility::Hidden;
									})
									
						];
			}
			else
			{
				const int ColumnIndex = ColumnName.GetNumber() - 1;
				if (ColumnIndex < Chooser->ColumnsStructs.Num() && ColumnIndex >=0)
				{
					FChooserColumnBase* Column = &Chooser->ColumnsStructs[ColumnIndex].GetMutable<FChooserColumnBase>();
					const UStruct * ColumnStruct = Chooser->ColumnsStructs[ColumnIndex].GetScriptStruct();

					TSharedPtr<SWidget> ColumnWidget = FObjectChooserWidgetFactories::CreateColumnWidget(Column, ColumnStruct, Chooser, RowItem->Index);
				
					if (ColumnWidget.IsValid())
					{
						return SNew(SOverlay)
						+ SOverlay::Slot()
						[
							SNew(SBorder)
							.BorderBackgroundColor(FLinearColor(0,0,0,0))
							.Padding(FMargin(4,0))
							.Content()
							[
								SNew(SOverlay)
								+ SOverlay::Slot()
								[
									SNew(SColorBlock).Color_Lambda([this, ColumnIndex](){ return TableHasFocus.Get() ? FStyleColors::Select.GetSpecifiedColor() : FStyleColors::SelectInactive.GetSpecifiedColor(); } )
										.Visibility_Lambda(
										[this, ColumnIndex]()
										{
											if (ChooserViewModel->IsColumnSelected(ColumnIndex))
											{
												return EVisibility::Visible;
											}
											return EVisibility::Hidden;
										})
								]
								+ SOverlay::Slot()
								[
									ColumnWidget.ToSharedRef()
								]
							]
						]
						+ SOverlay::Slot()
						[
							SNew(SColorBlock).Visibility(EVisibility::HitTestInvisible).Color_Lambda(
									[this,Column]()
									{
										if (Chooser->GetDebugTestValuesValid())
										{
											if (Column->HasCosts())
											{
												if (!Column->HasFilters() || Column->EditorTestFilter(RowItem->Index))
												{
													const double Cost = Column->EditorTestCost(RowItem->Index);

													const FLinearColor Low(0.0f, 1.0f, 0.0f, 0.30f);
													const FLinearColor Mid(0.8f, 0.8f, 0.0f, 0.30f);
													const FLinearColor High(1.0f, 0.0f, 0.0f, 0.20f);

													if (Cost < 0.5)
													{
														return FLinearColor::LerpUsingHSV(Low, Mid, FMath::Clamp(Cost * 2.0, 0.0f, 1.0f));
													}
													else
													{
														return FLinearColor::LerpUsingHSV(Mid, High, FMath::Clamp((Cost - 0.5) * 2.0, 0.0f, 1.0f));
													}
												}
											}
											else if (Column->HasFilters())
											{
												if (Column->EditorTestFilter(RowItem->Index))
												{
													return TestPassedColor;
												}
												else
												{
													return TestFailedColor;
												}
											}
										}
										return FLinearColor::Transparent;
									})
									
						]
						+ SOverlay::Slot()
						[
							SNew(SColorBlock).Color(DisabledColor)
									.Visibility_Lambda(
									[this,Column]()
									{
										if (Chooser->IsRowDisabled(RowItem->Index) || Column->bDisabled)
										{
											return EVisibility::HitTestInvisible;
										}
										return EVisibility::Hidden;
									})
									
						]
						;
					}
				}
			}
		}
		else if (RowType == EChooserTableRowType::FallbackRow)
		{
			if (ColumnName == HandlesColumnName)
			{
				return SNew(SOverlay)
				+ SOverlay::Slot()
				[
					SNew(SBox).Padding(0.0f) .HAlign(HAlign_Center) .VAlign(VAlign_Center) .WidthOverride(16.0f)
                    					[
                    						SNew(SImage)
                    						.Image(FChooserEditorStyle::Get().GetBrush("ChooserEditor.FallbackIcon"))
                    						.ToolTipText(LOCTEXT("FallbackTooltip","Fallback result:  Returned if all rows failed."))
                    					]
				]
				+ SOverlay::Slot()
				[
					SNew(SBox).Padding(0.0f) .HAlign(HAlign_Center) .VAlign(VAlign_Center) .WidthOverride(16.0f)
					[
						SNew(SImage)
						.Visibility_Lambda([this]()
						{
							return Chooser->GetDebugTestValuesValid() && Chooser->GetDebugSelectedRows().Contains(ColumnWidget_SpecialIndex_Fallback) ? EVisibility::HitTestInvisible : EVisibility::Hidden;
						})
						.Image(FAppStyle::Get().GetBrush("Icons.ArrowRight"))
					]
				];
			}
			else if (ColumnName == ResultColumnName) 
			{
				FChooserWidgetValueChanged ChooserWidgetValueChanged = FChooserWidgetValueChanged::CreateLambda([this]()
					{
						check(ChooserViewModel);
						ChooserViewModel->AutoPopulateRow(ColumnWidget_SpecialIndex_Fallback);
					});

				UChooserTable* ContextOwner = Chooser->GetRootChooser();
				TSharedPtr<SWidget> ResultWidget = FObjectChooserWidgetFactories::CreateWidget(
					false,
					Chooser,
					FObjectChooserBase::StaticStruct(),
					Chooser->FallbackResult.GetMutableMemory(),
					Chooser->FallbackResult.GetScriptStruct(), ContextOwner->GetOutputObjectType(),
					FOnStructPicked::CreateLambda([this, ChooserWidgetValueChanged](const UScriptStruct* ChosenStruct)
						{
							UChooserTable* ContextOwner = Chooser->GetRootChooser();
							const FScopedTransaction Transaction(LOCTEXT("Change Row Result Type", "Change Row Result Type"));
							Chooser->Modify(true);
							Chooser->FallbackResult.InitializeAs(ChosenStruct);
							Chooser->PostEditChange();
							FObjectChooserWidgetFactories::CreateWidget(
								false,
								Chooser,
								FObjectChooserBase::StaticStruct(),
								Chooser->FallbackResult.GetMutableMemory(),
								ChosenStruct,
								ContextOwner->GetOutputObjectType(),
								FOnStructPicked(),
								&CacheBorder,
								ChooserWidgetValueChanged,
								ChooserViewModel.Get(),
								LOCTEXT("Fallback Result", "Fallback Result: (None)")
							);
						}),
					&CacheBorder,
					ChooserWidgetValueChanged,
					ChooserViewModel.Get(),
					LOCTEXT("Fallback Result", "Fallback Result: (None)")
				);
				
				return ResultWidget.ToSharedRef();
			}
			else
			{
				const int ColumnIndex = ColumnName.GetNumber() - 1;
				if (ColumnIndex < Chooser->ColumnsStructs.Num() && ColumnIndex >=0)
				{
					FChooserColumnBase* Column = &Chooser->ColumnsStructs[ColumnIndex].GetMutable<FChooserColumnBase>();
					const UStruct * ColumnStruct = Chooser->ColumnsStructs[ColumnIndex].GetScriptStruct();

					TSharedPtr<SWidget> ColumnWidget = FObjectChooserWidgetFactories::CreateColumnWidget(Column, ColumnStruct, Chooser->GetRootChooser(), -2);
				
					if (ColumnWidget.IsValid())
					{
						return SNew(SOverlay)
							+ SOverlay::Slot()
							[
								SNew(SBorder)
								.BorderBackgroundColor(FLinearColor(0,0,0,0))
								.Padding(FMargin(4,0))
								.Content()
								[
									SNew(SOverlay)
									+SOverlay::Slot()
									[
										SNew(SColorBlock).Color_Lambda([this, ColumnIndex](){ return TableHasFocus.Get() ? FStyleColors::Select.GetSpecifiedColor() : FStyleColors::SelectInactive.GetSpecifiedColor(); } )
											.Visibility_Lambda(
											[this, ColumnIndex]()
											{
												if (ChooserViewModel->IsColumnSelected(ColumnIndex))
												{
													return EVisibility::Visible;
												}
												return EVisibility::Hidden;
											})
									]
									+ SOverlay::Slot()
									[
										ColumnWidget.ToSharedRef()
									]
								]
							];
					}
				}
			}
		}
		else if (RowType == EChooserTableRowType::AddRow)
		{
			// on the row past the end, show an Add button in the first column available
			if (IsLeftmostColumn(ColumnName))
			{
				return SNew(SHorizontalBox)
								+SHorizontalBox::Slot().AutoWidth()
								[
									SNew(SChooserCreateRowButton).ViewModel(ChooserViewModel)
								];
			}
		}

		return SNullWidget::NullWidget;
	}

	TSharedRef<SWidget> SChooserTableRow::GenerateGroupWidgetForColumn(const FName& ColumnName)
	{
		// 1.5x the height of a typical result row.
		static constexpr float GroupRowHeight = 36.0f;
		static const FSlateRoundedBoxBrush RowCountPillBrush(FLinearColor::FromSRGBColor(FColor(48, 48, 48)), 9.0f);

		const bool bIsLeftmostColumn = IsLeftmostColumn(ColumnName);
		// The Add column fills the rest of the row, so its right edge is the right side of the row.
		const bool bIsRightmostColumn = ColumnName == AddColumnName;

		TSharedRef<SWidget> CellContent = SNullWidget::NullWidget;
		if (ColumnName == HandlesColumnName)
		{
			CellContent = SNew(SExpanderArrow, SharedThis(this));
		}
		else if (bIsLeftmostColumn || bIsRightmostColumn)
		{
			TSharedRef<SHorizontalBox> CellBox = SNew(SHorizontalBox);
			if (bIsLeftmostColumn)
			{
				AddGroupNameSlots(CellBox);
			}
			if (bIsRightmostColumn)
			{
				CellBox->AddSlot().FillWidth(1.0f).HAlign(HAlign_Right).VAlign(VAlign_Center).Padding(FMargin(4, 0))
				[
					SNew(SBorder)
						.BorderImage(&RowCountPillBrush)
						.Padding(FMargin(8, 1))
					[
						SNew(STextBlock)
							.Text(FText::Format(LOCTEXT("GroupRowCount", "{0} {0}|plural(one=row,other=rows)"), RowItem->Children.Num()))
							.ColorAndOpacity(FLinearColor::White)
					]
				];
			}
			CellContent = CellBox;
		}

		return SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("Brushes.Header"))
			.Padding(0.0f)
			[
				SNew(SBox)
					.MinDesiredHeight(GroupRowHeight)
					.VAlign(VAlign_Center)
					.HAlign(ColumnName == HandlesColumnName ? HAlign_Center : HAlign_Fill)
				[
					CellContent
				]
			];
	}

	void SChooserTableRow::AddGroupNameSlots(const TSharedRef<SHorizontalBox>& CellBox)
	{
		CellBox->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(4, 0))
		[
			SAssignNew(GroupNameText, SInlineEditableTextBlock)
				.Font(FAppStyle::GetFontStyle("BoldFont"))
				.Text_Lambda([this]()
				{
					return Chooser->Groups.IsValidIndex(RowItem->Index) ? FText::FromString(Chooser->Groups[RowItem->Index].GroupName) : FText();
				})
				.IsSelected(this, &SChooserTableRow::IsSelectedExclusively)
				.OnTextCommitted(this, &SChooserTableRow::CommitGroupName)
		];
		CellBox->AddSlot().AutoWidth().VAlign(VAlign_Center)
		[
			SNew(SChooserCreateRowButton).ViewModel(ChooserViewModel).GroupIndex(RowItem->Index)
		];
	}

	void SChooserTableRow::CommitGroupName(const FText& NewName, ETextCommit::Type CommitType)
	{
		if (!Chooser->Groups.IsValidIndex(RowItem->Index))
		{
			return;
		}

		const FString NewNameString = NewName.ToString();
		if (Chooser->Groups[RowItem->Index].GroupName != NewNameString)
		{
			const FScopedTransaction Transaction(LOCTEXT("Rename Group", "Rename Group"));
			Chooser->Modify(true);
			Chooser->Groups[RowItem->Index].GroupName = NewNameString;
			Chooser->PostEditChange();
		}
	}

	void SChooserTableRow::RequestRename()
	{
		if (GroupNameText)
		{
			GroupNameText->EnterEditingMode();
		}
	}

	bool SChooserTableRow::IsLeftmostColumn(const FName& ColumnName) const
	{
		if (Chooser->GetResultType() != EObjectChooserResultType::NoPrimaryResult)
		{
			return ColumnName == ResultColumnName;
		}
		else if (Chooser->ColumnsStructs.IsEmpty())
		{
			return ColumnName == AddColumnName;
		}
		return ColumnName.GetNumber() == 1;
	}

	void SChooserTableRow::GetDropInsertIndex(int32& OutInsertIndex, bool& bOutJoinPreviousGroup, int32& OutTargetGroupIndex) const
	{
		const int32 NumRows = Chooser->ResultsStructs.Num();
		bOutJoinPreviousGroup = false;
		OutTargetGroupIndex = INDEX_NONE;

		if (RowItem->IsGroup())
		{
			if (Chooser->Groups.IsValidIndex(RowItem->Index))
			{
				int32 EndRow;
				TableEditing::GetGroupRowRange(Chooser, RowItem->Index, OutInsertIndex, EndRow);
				if (bDropAbove)
				{
					// Above the header, the rows join the end of the previous group.
					// With no previous group, bJoinPreviousGroup pushes this header past the rows, which leaves them ungrouped.
					OutTargetGroupIndex = RowItem->Index - 1;
					bOutJoinPreviousGroup = true;
				}
				else
				{
					// Below the header, the rows go at the start of this group.
					// Targeting the group explicitly matters for an empty group, which shares its row index with the next group.
					OutTargetGroupIndex = RowItem->Index;
				}
			}
			else
			{
				OutInsertIndex = NumRows;
			}
		}
		else if (RowItem->RowType != EChooserTableRowType::ResultRow || !Chooser->ResultsStructs.IsValidIndex(RowItem->Index))
		{
			// Rows dropped on the fallback, spacer or "Add Row" rows go at the end.
			OutInsertIndex = NumRows;
		}
		else if (bDropAbove)
		{
			OutInsertIndex = RowItem->Index;
		}
		else
		{
			// Rows dropped below the last row of a group join that group, not the next one.
			OutInsertIndex = RowItem->Index + 1;
			bOutJoinPreviousGroup = true;
		}
	}

	void SChooserTableRow::OnDragEnter(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent)
	{
		bDropSupported = false;
		if (TSharedPtr<FChooserRowDragDropOp> Operation = DragDropEvent.GetOperationAs<FChooserRowDragDropOp>())
		{
			bDropSupported = true;
		}
		else if (TSharedPtr<FAssetDragDropOp> ContentDragDropOp = DragDropEvent.GetOperationAs<FAssetDragDropOp>())
		{
			if (Chooser->GetResultType() == EObjectChooserResultType::ObjectResult)
			{
				bDropSupported = true;
				FAssetReferenceFilterContext AssetReferenceFilterContext;
				UObject* Object = static_cast<UObject*>(Chooser);
				AssetReferenceFilterContext.AddReferencingAssets(TArrayView(&Object, 1));
				TSharedPtr<IAssetReferenceFilter> AssetReferenceFilter = GEditor ? GEditor->MakeAssetReferenceFilter(AssetReferenceFilterContext) : nullptr;	
			
				UChooserTable* ContextOwner = Chooser->GetRootChooser();
				for (const FAssetData& Asset : ContentDragDropOp->GetAssets())
				{
					if (AssetReferenceFilter.IsValid())
					{
						if (!AssetReferenceFilter->PassesFilter(Asset))
						{
							bDropSupported = false;
							break;
						}
					}
					
					if (ContextOwner->GetOutputObjectType()) // if OutputObjectType is null, then any kind of object is supported, don't need to check all of them
					{
						const UClass* AssetClass = Asset.GetClass();

						if(AssetClass->IsChildOf(UChooserTable::StaticClass()))
						{
							const UChooserTable* DraggedChooserTable = Cast<UChooserTable>(Asset.GetAsset());

							// verify dragged chooser result type matches this chooser result type
							if (DraggedChooserTable->GetResultType() == EObjectChooserResultType::ClassResult
							    || DraggedChooserTable->GetOutputObjectType() == nullptr
							    || !DraggedChooserTable->GetOutputObjectType()->IsChildOf(ContextOwner->GetOutputObjectType()))
							{
								bDropSupported = false;
								break;
							}
						}
						else if(!AssetClass->IsChildOf(ContextOwner->GetOutputObjectType()))
                        {
							bDropSupported = false;
							break;
                        }
					}
				}
			}
		}
		
		float Center = MyGeometry.Position.Y + MyGeometry.Size.Y;
		bDropAbove = DragDropEvent.GetScreenSpacePosition().Y < Center;
		bDragActive = true;
	}
	void SChooserTableRow::OnDragLeave(const FDragDropEvent& DragDropEvent)
	{
		bDragActive = false;
	}

	FReply SChooserTableRow::OnDragOver(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent)
	{
		DragActiveCounter = 2;
		bDragActive = true;
		float Center = MyGeometry.AbsolutePosition.Y + MyGeometry.Size.Y/2;
		bDropAbove = DragDropEvent.GetScreenSpacePosition().Y < Center;
		return FReply::Handled();
	}

	FReply SChooserTableRow::OnDrop(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent)
	{
		bDragActive = false;
		
		if (!bDropSupported)
		{
			return FReply::Unhandled();
		}
		
		int32 InsertRowIndex;
		bool bJoinPreviousGroup;
		int32 TargetGroupIndex;
		GetDropInsertIndex(InsertRowIndex, bJoinPreviousGroup, TargetGroupIndex);

		if (TSharedPtr<FChooserRowDragDropOp> Operation = DragDropEvent.GetOperationAs<FChooserRowDragDropOp>())
		{
			ChooserViewModel->PasteInternal(Operation->RowData, InsertRowIndex, bJoinPreviousGroup, TargetGroupIndex);
			GEditor->EndTransaction();
		}
		else if (TSharedPtr<FAssetDragDropOp> ContentDragDropOp = DragDropEvent.GetOperationAs<FAssetDragDropOp>())
		{
			FScopedTransaction ScopedTransaction(LOCTEXT("DragDropAssets","Drag and Drop Assets into Chooser"));
			Chooser->Modify(true);
			
			if (Chooser->GetResultType() == EObjectChooserResultType::ObjectResult)
			{
				if (bDropSupported)
				{
					TArray<FInstancedStruct> NewResults;
					const TArray<FAssetData>& AssetList = ContentDragDropOp->GetAssets();
					NewResults.Reserve(AssetList.Num());
					
					for (const FAssetData& Asset : AssetList)
					{
						const UClass* AssetClass = Asset.GetClass();
						
						NewResults.SetNum(NewResults.Num()+1);
						FInstancedStruct& NewResult = NewResults.Last();

						if(AssetClass->IsChildOf(UChooserTable::StaticClass()))
						{
							NewResult.InitializeAs(FEvaluateChooser::StaticStruct());
							NewResult.GetMutable<FEvaluateChooser>().Chooser = Cast<UChooserTable>(Asset.GetAsset());
						}
						else
						{
							UChooserTable* ContextOwner = Chooser->GetRootChooser();
							if (ContextOwner->GetOutputObjectType() == nullptr || ensure(AssetClass->IsChildOf(ContextOwner->GetOutputObjectType())))
							{
								NewResult.InitializeAs(FAssetChooser::StaticStruct());
								NewResult.GetMutable<FAssetChooser>().Asset = Asset.GetAsset();
							}
						}
					}

					Chooser->ResultsStructs.Insert(NewResults, InsertRowIndex);
					Chooser->DisabledRows.InsertZeroed(InsertRowIndex, NewResults.Num());

					// Make sure each column has the same number of row datas as there are results
					for(FInstancedStruct& ColumnData : Chooser->ColumnsStructs)
					{
						FChooserColumnBase& Column = ColumnData.GetMutable<FChooserColumnBase>();
						Column.InsertRows(InsertRowIndex, NewResults.Num());
					}
					TableEditing::ShiftGroupsForInsertedRows(Chooser, InsertRowIndex, NewResults.Num(), bJoinPreviousGroup, TargetGroupIndex);

					Chooser->PostEditChange();

					ChooserViewModel->ClearSelectedRows();
					ChooserViewModel->RefreshAll();
					
					TArray<int32, TInlineAllocator<256>> RowsToSelect;
					RowsToSelect.Reserve(NewResults.Num());
					for(int Index = InsertRowIndex; Index < InsertRowIndex + NewResults.Num(); Index++)
					{
						ChooserViewModel->AutoPopulateRow(Index);
						RowsToSelect.Add(Index);
					}
					ChooserViewModel->SelectRows(RowsToSelect);
				}
			}
		}
				
		return FReply::Handled();		
	}

	
	FReply SChooserTableRow::OnGroupDragDetected(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
	{
		// Pressing the header has already selected it, so the drag takes the selection: with only groups selected, it moves just their headers.
		TSharedRef<FChooserRowDragDropOp> DragDropOp = FChooserRowDragDropOp::New(ChooserViewModel, 0);
		return FReply::Handled().BeginDragDrop(DragDropOp);
	}

	void SChooserTableRow::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
	{
		DragActiveCounter --;
		if (DragActiveCounter < 0)
		{
			DragActiveCounter = 0;
			bDragActive = false;
		}
		
		SMultiColumnTableRow<TSharedPtr<FChooserTableRow, ESPMode::ThreadSafe>>::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);
	}
}

#undef LOCTEXT_NAMESPACE
