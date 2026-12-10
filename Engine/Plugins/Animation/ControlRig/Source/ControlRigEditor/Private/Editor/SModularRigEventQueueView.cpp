// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Editor/SModularRigEventQueueView.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Layout/SScrollBar.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Editor/ControlRigNewEditor.h"
#include "Editor/ModularRigEventQueueCommands.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Styling/AppStyle.h"
#include "DetailLayoutBuilder.h"
#include "Widgets/Input/SSearchBox.h"
#include "Dialog/SCustomDialog.h"
#include "ControlRigEditor.h"
#include "ControlRigEditorAsset.h"
#include "MVVM/ViewModels/OutlinerColumns/OutlinerColumnTypes.h"

#define LOCTEXT_NAMESPACE "SModularRigEventQueueView"

namespace
{
	// Rolling mean: a single frame's spike would otherwise make the readout unusable.
	double AggregateRollingAverage(TArray<double>& InOutFrames, double InSample)
	{
		static constexpr int32 MaxFrames = 100;
		if (InOutFrames.Num() == MaxFrames)
		{
			InOutFrames.RemoveAt(0, EAllowShrinking::No);
		}
		InOutFrames.Add(InSample);

		double Sum = 0.0;
		for (const double& Frame : InOutFrames)
		{
			Sum += Frame;
		}
		return Sum / static_cast<double>(InOutFrames.Num());
	}
}

//////////////////////////////////////////////////////////////
/// FModularRigEventEntry
///////////////////////////////////////////////////////////
FModularRigEventEntry::FModularRigEventEntry(int32 InEventIndex, const FName& InEventName, const FModuleInstanceHandle& InModule, bool InExecuted, double InDurationMicroSeconds)
	: EventIndex(InEventIndex)
	, EventName(InEventName)
	, Module(InModule)
	, bExecuted(InExecuted)
{
	UpdateDurationMicroSeconds(InDurationMicroSeconds);
}

TSharedRef<ITableRow> FModularRigEventEntry::MakeTreeRowWidget(const TSharedRef<STableViewBase>& InOwnerTable, TSharedRef<FModularRigEventEntry> InEntry, TSharedRef<FUICommandList> InCommandList, TSharedPtr<SModularRigEventQueueView> InEventQueueView)
{
	return SNew(SModularRigEventItem, InOwnerTable, InEntry, InCommandList);
}

void FModularRigEventEntry::UpdateDurationMicroSeconds(double InDurationMicroSeconds)
{
	MicroSeconds = 0;
	if (!bExecuted)
	{
		return;
	}

	MicroSeconds = AggregateRollingAverage(MicroSecondsFrames, InDurationMicroSeconds);
}

//////////////////////////////////////////////////////////////
/// SModularRigEventItem
///////////////////////////////////////////////////////////
void SModularRigEventItem::Construct(const FArguments& InArgs, const TSharedRef<STableViewBase>& OwnerTable, TSharedRef<FModularRigEventEntry> InEventEntry, TSharedRef<FUICommandList> InCommandList)
{
	WeakEventEntry = InEventEntry;
	WeakCommandList = InCommandList;

	TSharedPtr< STextBlock > NumberWidget;
	TSharedPtr< STextBlock > TextWidget;

	const FSlateBrush* Icon = FSlateIcon(TEXT("RigVMEditor"), "RigVM.Unit").GetIcon();

	STableRow<TSharedPtr<FModularRigEventEntry>>::Construct(
		STableRow<TSharedPtr<FModularRigEventEntry>>::FArguments()
		.Content()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.HAlign(HAlign_Left)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.MaxWidth(35.f)
				.AutoWidth()
				.VAlign(VAlign_Center)
				.HAlign(HAlign_Right)
				[
					SAssignNew(NumberWidget, STextBlock)
					.Text(this, &SModularRigEventItem::GetIndexText)
					.Font(IDetailLayoutBuilder::GetDetailFont())
				]
				+ SHorizontalBox::Slot()
				.MaxWidth(22.f)
				.VAlign(VAlign_Center)
				.HAlign(HAlign_Center)
				[
					SNew(SImage)
					.Image(Icon)
				]
				
				+ SHorizontalBox::Slot()
				.Padding(4.f, 1, 1, 1)
				.FillWidth(1.f)
				.AutoWidth()
				.VAlign(VAlign_Center)
				.HAlign(HAlign_Fill)
				[
					SAssignNew(TextWidget, STextBlock)
					.Text(this, &SModularRigEventItem::GetEventLabelText)
					.Font(this, &SModularRigEventItem::GetEventLabelFont)
					.ToolTipText(this, &SModularRigEventItem::GetTooltip)
					.Justification(ETextJustify::Left)
				]

				+ SHorizontalBox::Slot()
				.Padding(8.f, 1, 1, 1)
				.FillWidth(1.f)
				.AutoWidth()
				.VAlign(VAlign_Center)
				.HAlign(HAlign_Fill)
				[
					SAssignNew(TextWidget, STextBlock)
					.Text(this, &SModularRigEventItem::GetModuleLabelText)
					.Font(this, &SModularRigEventItem::GetModuleLabelFont)
					.ToolTipText(this, &SModularRigEventItem::GetTooltip)
					.Justification(ETextJustify::Left)
				]
			]

			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			[
				SNew(SSpacer)
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.HAlign(HAlign_Right)
			[
				SNew(SHorizontalBox)
	            
	            + SHorizontalBox::Slot()
	            .Padding(20, 0, 0, 0)
				.AutoWidth()
	            .VAlign(VAlign_Center)
	            .HAlign(HAlign_Left)
	            [
	                SNew(STextBlock)
	                .Text(this, &SModularRigEventItem::GetDurationText)
	                .Font(IDetailLayoutBuilder::GetDetailFont())
	            ]
	        ]
        ], OwnerTable);
}

FText SModularRigEventItem::GetIndexText() const
{
	const FString IndexStr = FString::FromInt(WeakEventEntry.Pin()->EventIndex) + TEXT(".");
	return FText::FromString(IndexStr);
}

FText SModularRigEventItem::GetModuleLabelText() const
{
	return (FText::FromName(WeakEventEntry.Pin()->Module.GetModuleName()));
}

FSlateFontInfo SModularRigEventItem::GetModuleLabelFont() const
{
	return IDetailLayoutBuilder::GetDetailFontBold();
}

FText SModularRigEventItem::GetEventLabelText() const
{
	return (FText::FromName(WeakEventEntry.Pin()->EventName));
}

FSlateFontInfo SModularRigEventItem::GetEventLabelFont() const
{
	return IDetailLayoutBuilder::GetDetailFont();
}

FText SModularRigEventItem::GetTooltip() const
{
	// empty for now
	return FText(); 
}

FText SModularRigEventItem::GetDurationText() const
{
	if(WeakEventEntry.IsValid())
	{
		if (TSharedPtr<FModularRigEventEntry> Entry = WeakEventEntry.Pin())
		{
			if (!Entry->MicroSecondsFrames.IsEmpty())
			{
				return FText::FromString(FString::Printf(TEXT("%.02f µs"), (float)Entry->MicroSeconds));
			}
		}
	}
	return FText();
}

//////////////////////////////////////////////////////////////
/// SModularRigEventQueueView
///////////////////////////////////////////////////////////

SModularRigEventQueueView::~SModularRigEventQueueView()
{
	if (TSharedPtr<IControlRigBaseEditor> Editor = WeakEditor.Pin())
	{
		if (OnControlRigExecutedHandle.IsValid())
		{
			if(URigVMHost* ModularRig = Editor->GetRigVMHost())
			{
				ModularRig->OnExecuted_AnyThread().Remove(OnControlRigExecutedHandle);
			}
		}
		if (OnPreviewHostUpdatedHandle.IsValid())
		{
			Editor->SharedRigVMEditorRef()->OnPreviewHostUpdated().Remove(OnPreviewHostUpdatedHandle);
		}
	}
}

void SModularRigEventQueueView::Construct( const FArguments& InArgs, TSharedRef<IControlRigBaseEditor> InControlRigEditor)
{
	WeakEditor = InControlRigEditor;
	CommandList = MakeShared<FUICommandList>();

	BindCommands();

	ChildSlot
	[
		SNew(SVerticalBox)
		+SVerticalBox::Slot()
		.AutoHeight()
		.VAlign(VAlign_Top)
		.Padding(0.0f)
		[
			SNew(SBorder)
			.Padding(0.0f)
			.BorderImage(FAppStyle::GetBrush("DetailsView.CategoryTop"))
			.BorderBackgroundColor(FLinearColor(0.6f, 0.6f, 0.6f, 1.0f))
			[
				SNew(SVerticalBox)
				+SVerticalBox::Slot()
				.AutoHeight()
				.VAlign(VAlign_Top)
				[
					SNew(SHorizontalBox)
					//.Visibility(this, &SRigHierarchy::IsSearchbarVisible)
					+SHorizontalBox::Slot()
					.AutoWidth()
					+SHorizontalBox::Slot()
					.VAlign(VAlign_Center)
					.Padding(3.0f, 1.0f)
					[
						SAssignNew(FilterBox, SSearchBox)
						.OnTextChanged(this, &SModularRigEventQueueView::OnFilterTextChanged)
					]
				]
			]
		]
		+SVerticalBox::Slot()
		.Padding(0.0f, 0.0f)
		[
			SNew(SBorder)
			.Padding(2.0f)
			.BorderImage(FAppStyle::GetBrush("SCSEditor.TreePanel"))
			[
				SAssignNew(TreeView, STreeView<TSharedPtr<FModularRigEventEntry>>)
				.TreeItemsSource(&Events)
				.SelectionMode(ESelectionMode::Multi)
				.OnGenerateRow(this, &SModularRigEventQueueView::MakeTableRowWidget)
				.OnGetChildren(this, &SModularRigEventQueueView::HandleGetChildrenForTree)
				.OnSelectionChanged(this, &SModularRigEventQueueView::OnSelectionChanged)
			]
		]
		+SVerticalBox::Slot()
		.AutoHeight()
		.VAlign(VAlign_Bottom)
		.Padding(0.0f)
		[
			SNew(SBorder)
			.Padding(2.0f)
			.BorderImage(FAppStyle::GetBrush("DetailsView.CategoryTop"))
			.BorderBackgroundColor(FLinearColor(0.6f, 0.6f, 0.6f, 1.0f))
			[
				SNew(SHorizontalBox)
				+SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(6.0f, 1.0f)
				.VAlign(VAlign_Center)
				.HAlign(HAlign_Left)
				[
					SNew(STextBlock)
					.Text(LOCTEXT("ModularRigEventQueueTotalLabel", "Total"))
					.Font(IDetailLayoutBuilder::GetDetailFontBold())
				]
				+SHorizontalBox::Slot()
				.FillWidth(1.f)
				[
					SNew(SSpacer)
				]
				+SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(20.0f, 1.0f, 6.0f, 1.0f)
				.VAlign(VAlign_Center)
				.HAlign(HAlign_Right)
				[
					SNew(STextBlock)
					.Text(this, &SModularRigEventQueueView::GetTotalDurationText)
					.Font(IDetailLayoutBuilder::GetDetailFontBold())
				]
			]
		]
	];

	if (TSharedPtr<IControlRigBaseEditor> Editor = WeakEditor.Pin())
	{
		OnPreviewHostUpdatedHandle = Editor->SharedRigVMEditorRef()->OnPreviewHostUpdated().AddSP(this, &SModularRigEventQueueView::HandlePreviewHostUpdated);
		HandlePreviewHostUpdated(&Editor->SharedRigVMEditorRef().Get());
	}
}

void SModularRigEventQueueView::OnSelectionChanged(TSharedPtr<FModularRigEventEntry> Selection, ESelectInfo::Type SelectInfo)
{
	if (bIsSelecting)
	{
		return;
	}
	TGuardValue<bool> SelectionGuard(bIsSelecting, true);

	if (!WeakModularRigController.IsValid())
	{
		return;
	}

	UModularRigController* ModularRigController = WeakModularRigController.Get();
	if (ModularRigController == nullptr)
	{
		return;
	}
	
	TArray<TSharedPtr<FModularRigEventEntry>> SelectedItems = TreeView->GetSelectedItems();
	if (SelectedItems.Num() > 0)
	{
		if (TSharedPtr<IControlRigBaseEditor> Editor = WeakEditor.Pin())
		{
			TArray<FName> SelectedModules;
			for (const TSharedPtr<FModularRigEventEntry>& Item : SelectedItems)
			{
				SelectedModules.AddUnique(Item->Module.GetModuleName());
			}
			
			const TArray<FName> PreviouslySelectedModules = Editor->GetSelectedModules();

			if (SelectedModules.Num() == PreviouslySelectedModules.Num())
			{
				bool bFoundDifference = false;
				for (const FName& SelectedModule : SelectedModules)
				{
					if (!PreviouslySelectedModules.Contains(SelectedModule))
					{
						bFoundDifference = true;
						break;
					}
				}

				if (!bFoundDifference)
				{
					return;
				}
			}

			ModularRigController->SetModuleSelection(SelectedModules);
		}
	}
}

void SModularRigEventQueueView::BindCommands()
{
	// create new command
	const FModularRigEventQueueCommands& Commands = FModularRigEventQueueCommands::Get();
	CommandList->MapAction(Commands.FocusOnSelection, FExecuteAction::CreateSP(this, &SModularRigEventQueueView::HandleFocusOnSelectedModule));
}

TSharedRef<ITableRow> SModularRigEventQueueView::MakeTableRowWidget(TSharedPtr<FModularRigEventEntry> InItem, const TSharedRef<STableViewBase>& OwnerTable)
{
	return InItem->MakeTreeRowWidget(OwnerTable, InItem.ToSharedRef(), CommandList.ToSharedRef(), SharedThis(this));
}

void SModularRigEventQueueView::HandleGetChildrenForTree(TSharedPtr<FModularRigEventEntry> InItem,
	TArray<TSharedPtr<FModularRigEventEntry>>& OutChildren)
{
	// nothing to do here
}

bool SModularRigEventQueueView::PopulateEventQueueView(const UModularRig* InModularRig)
{
	if (InModularRig)
	{
		const FString FilterString = FilterText.ToString();
		
		// copy the queue
		const FRigModuleExecutionQueue Queue = InModularRig->GetLastExecutionQueue();
		const uint32 Hash = HashCombine(GetTypeHash(Queue), GetTypeHash(FilterString));
		if (Hash != LastHash)
		{
			Events.Reset();
			TotalMicroSecondsFrames.Reset();

			for (int32 Index = 0; Index < Queue.Elements.Num(); Index++)
			{
				const FRigModuleExecutionElement& Element = Queue.Elements[Index];
				if (!FilterString.IsEmpty())
				{
					if (!Element.EventName.ToString().Contains(FilterString, ESearchCase::IgnoreCase) &&
						!Element.ModuleName.ToString().Contains(FilterString, ESearchCase::IgnoreCase))
					{
						continue;
					}
				}
				TSharedPtr<FModularRigEventEntry> NewEntry = MakeShared<FModularRigEventEntry>(Index, Element.EventName, FModuleInstanceHandle(InModularRig, Element.ModuleInstance), Element.bExecuted, Element.DurationInMicroSeconds);
				Events.Add(NewEntry);
			}

			LastHash = Hash;
			TotalMicroSeconds = AggregateRollingAverage(TotalMicroSecondsFrames, Queue.TotalDurationInMicroSeconds);
			return true;
		}
		else
		{
			for (int32 Index = 0; Index < Events.Num(); Index++)
			{
				const int32 QueueIndex = Events[Index]->EventIndex;
				Events[Index]->UpdateDurationMicroSeconds(Queue.Elements[QueueIndex].DurationInMicroSeconds);
			}
			TotalMicroSeconds = AggregateRollingAverage(TotalMicroSecondsFrames, Queue.TotalDurationInMicroSeconds);
		}
	}

	return false;
}

FText SModularRigEventQueueView::GetTotalDurationText() const
{
	if (TotalMicroSecondsFrames.IsEmpty())
	{
		return FText::GetEmpty();
	}
	return FText::FromString(FString::Printf(TEXT("%.02f µs"), TotalMicroSeconds));
}

void SModularRigEventQueueView::RefreshTreeView(const UModularRig* InModularRig)
{
	if (PopulateEventQueueView(InModularRig))
	{
		TreeView->RequestTreeRefresh();
	}
}

void SModularRigEventQueueView::HandleFocusOnSelectedModule()
{
	OnSelectionChanged(TSharedPtr<FModularRigEventEntry>(), ESelectInfo::Direct);
}

void SModularRigEventQueueView::OnFilterTextChanged(const FText& SearchText)
{
	FilterText = SearchText;
	if (const UModularRig* ModularRig = WeakModularRig.Get())
	{
		RefreshTreeView(ModularRig);
	}
}

void SModularRigEventQueueView::HandleModularRigExecuted(class URigVMHost* InModularRig, const FName& InEventName)
{
	if (!WeakModularRig.IsValid())
	{
		return;
	}

	if (WeakModularRig.Get() != InModularRig)
	{
		return;
	}

	RefreshTreeView(Cast<UModularRig>(InModularRig));
}

void SModularRigEventQueueView::HandleModularRigModelModified(EModularRigNotification InNotification, const FRigModuleReference* InModuleReference)
{
	if (bIsSelecting)
	{
		return;
	}
	TGuardValue<bool> SelectionGuard(bIsSelecting, true);
	
	if (InNotification == EModularRigNotification::ModuleSelected)
	{
		for (const TSharedPtr<FModularRigEventEntry>& Entry : Events)
		{
			if (Entry->Module.GetModuleName() == InModuleReference->GetName())
			{
				TreeView->SetItemSelection(Entry, true, ESelectInfo::Type::Direct);
				TreeView->RequestScrollIntoView(Entry);
			}
		}
	}
	else if (InNotification == EModularRigNotification::ModuleDeselected)
	{
		for (const TSharedPtr<FModularRigEventEntry>& Entry : Events)
		{
			if (Entry->Module.GetModuleName() == InModuleReference->GetName())
			{
				TreeView->SetItemSelection(Entry, false, ESelectInfo::Type::Direct);
				TreeView->RequestScrollIntoView(Entry);
			}
		}
	}
}

void SModularRigEventQueueView::HandlePreviewHostUpdated(IRigVMEditor* InEditor)
{
	if (WeakModularRig.IsValid() && OnControlRigExecutedHandle.IsValid())
	{
		if (UModularRig* ModularRig = WeakModularRig.Get())
		{
			ModularRig->OnExecuted_AnyThread().Remove(OnControlRigExecutedHandle);
		}
	}

	if (WeakModularRigController.IsValid())
	{
		if (UModularRigController* Controller = WeakModularRigController.Get())
		{
			Controller->OnModified().Remove(OnModularRigModelModifiedHandle);
		}
	}

	WeakModularRig.Reset();
	WeakModularRigController.Reset();
	
	if(UModularRig* ModularRig = Cast<UModularRig>(InEditor->GetRigVMHost()))
	{
		WeakModularRig = ModularRig;
		
		OnControlRigExecutedHandle = ModularRig->OnExecuted_AnyThread().AddSP(this, &SModularRigEventQueueView::HandleModularRigExecuted);
		RefreshTreeView(ModularRig);

		if (FControlRigAssetInterfacePtr ControlRigAsset = FControlRigAssetInterfacePtr(InEditor->GetRigVMAssetInterface().GetObject()))
		{
			if (UModularRigController* Controller = ControlRigAsset->GetModularRigController())
			{
				WeakModularRigController = Controller;
				OnModularRigModelModifiedHandle = Controller->OnModified().AddSP(this, &SModularRigEventQueueView::HandleModularRigModelModified);
			}
		}
	}
}

#undef LOCTEXT_NAMESPACE
