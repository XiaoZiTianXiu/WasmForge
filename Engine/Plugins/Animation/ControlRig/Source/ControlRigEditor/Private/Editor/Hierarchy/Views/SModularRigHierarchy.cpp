// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SModularRigHierarchy.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "ClassViewerFilter.h"
#include "ContentBrowserModule.h"
#include "ControlRig.h"
#include "ControlRigBlueprintLegacy.h"
#include "ControlRigModularRigCommands.h"
#include "IContentBrowserSingleton.h"
#include "RigVMHost.h"
#include "Dialog/SCustomDialog.h"
#include "DragAndDrop/AssetDragDropOp.h"
#include "Editor/ControlRigContextMenuContext.h"
#include "Editor/ControlRigEditor.h"
#include "Editor/EditorEngine.h"
#include "Editor/Hierarchy/DragDrop/ModularRigHierarchyElementDragDropOp.h"
#include "Editor/Hierarchy/RigHierarchyTreePersistentStateStore.h"
#include "Editor/Hierarchy/Models/ModularRigHierarchyViewModel.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Kismet2/SClassPickerDialog.h"
#include "RigVMFunctions/Math/RigVMMathLibrary.h"
#include "ScopedTransaction.h"
#include "Styling/AppStyle.h"
#include "ToolMenus.h"
#include "Editor/SRigModuleAssetBrowser.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/SRigVMBulkEditDialog.h"
#include "Widgets/SRigVMSwapAssetReferencesWidget.h"
#include "Widgets/Layout/SUniformGridPanel.h"

#if WITH_RIGVMLEGACYEDITOR
#include "SKismetInspector.h"
#else
#include "Editor/SRigVMDetailsInspector.h"
#endif

#define LOCTEXT_NAMESPACE "SModularRigHierarchy"

///////////////////////////////////////////////////////////

const FName SModularRigHierarchy::ContextMenuName = TEXT("ControlRigEditor.ModularRigModel.ContextMenu");

void SModularRigHierarchy::Construct(const FArguments& InArgs, TSharedRef<IControlRigBaseEditor> InControlRigEditor, const FName& InViewName)
{
	ViewName = InViewName;
	ViewModel = MakeShared<FModularRigHierarchyViewModel>(InControlRigEditor);

	ControlRigBlueprint = ViewModel->GetControlRigAssetInterface();

	// for deleting, renaming, dragging
	BindCommands();

	CreateContextMenu();

	const UControlRigEditorSettings* Settings = GetDefault<UControlRigEditorSettings>();

	HeaderRowWidget = SNew(SHeaderRow)
		.CanSelectGeneratedColumn(true)
		.HiddenColumnsList(Settings->ModularRigHierarchyHiddenColums)
		.OnHiddenColumnsListChanged(this, &SModularRigHierarchy::OnHiddenColumnsListChanged)

	+ SHeaderRow::Column(SModularRigHierarchyTreeView::Column_Warnings)
		.ShouldGenerateWidget(true)
		.DefaultLabel(LOCTEXT("WarningsColumnLabel", "Warnings"))
		.DefaultTooltip(LOCTEXT("WarningsColumnTooltip", "Warnings"))
		.HAlignCell(HAlign_Center)
		.VAlignCell(VAlign_Center)
		.HAlignHeader(HAlign_Center)
		.VAlignHeader(VAlign_Center)
		.FixedWidth(16.f)
		[
			SNew(SImage)
			.DesiredSizeOverride(FVector2D(10.0, 10.0))
			.Image(FAppStyle::GetBrush("Icons.Warning"))
			.ColorAndOpacity(FSlateColor::UseSubduedForeground())
		]

	+ SHeaderRow::Column(SModularRigHierarchyTreeView::Column_Nativized)
		.DefaultLabel(LOCTEXT("NativizedColumnLabel", "Nativized"))
		.DefaultTooltip(LOCTEXT("NativizedColumnTooltip", "Whether each module runs nativized C++ or the bytecode VM."))
		.HAlignCell(HAlign_Center)
		.VAlignCell(VAlign_Center)
		.HAlignHeader(HAlign_Center)
		.VAlignHeader(VAlign_Center)
		.FixedWidth(16.f)
		[
			SNew(SImage)
			.DesiredSizeOverride(FVector2D(10.0, 10.0))
			.Image(FAppStyle::GetBrush("Icons.Event"))
			.ColorAndOpacity(FSlateColor::UseSubduedForeground())
		]

	+ SHeaderRow::Column(SModularRigHierarchyTreeView::Column_ModuleName)
		.ShouldGenerateWidget(true)
		.DefaultLabel(LOCTEXT("ModuleNameColumnLabel", "Module"))
		.HAlignCell(HAlign_Left)
		.VAlignCell(VAlign_Center)
		.HAlignHeader(HAlign_Left)
		.VAlignHeader(VAlign_Center)
		.FillWidth(2.f)
		.MinSize(60.f)

	+ SHeaderRow::Column(SModularRigHierarchyTreeView::Column_Connector)
		.DefaultLabel(LOCTEXT("ConnectorColumnLabel", "Connector"))
		.HAlignCell(HAlign_Fill)
		.VAlignCell(VAlign_Center)
		.HAlignHeader(HAlign_Left)
		.VAlignHeader(VAlign_Center)
		.FillWidth(2.f)
		.MinSize(16.f)

	+ SHeaderRow::Column(SModularRigHierarchyTreeView::Column_ModuleClass)
		.DefaultLabel(LOCTEXT("ModuleClassColumnLabel", "Module Class"))
		.HAlignCell(HAlign_Left)
		.VAlignCell(VAlign_Center)
		.HAlignHeader(HAlign_Left)
		.VAlignHeader(VAlign_Center)
		.FillWidth(1.f)
		.MinSize(16.f)

	+ SHeaderRow::Column(SModularRigHierarchyTreeView::Column_ModuleTags)
		.DefaultLabel(LOCTEXT("ModuleTagsColumnLabel", "Module Tags"))
		.HAlignCell(HAlign_Left)
		.VAlignCell(VAlign_Center)
		.HAlignHeader(HAlign_Left)
		.VAlignHeader(VAlign_Center)
		.FillWidth(1.f)
		.MinSize(16.f);	
	
	// Still apply the visibility manually, the header row only handles it once setup here
	const bool bShowConnectorColumn = !Settings->ModularRigHierarchyHiddenColums.Contains(SModularRigHierarchyTreeView::Column_Connector);
	HeaderRowWidget->SetShowGeneratedColumn(SModularRigHierarchyTreeView::Column_Connector, bShowConnectorColumn);
	
	const bool bShowModuleClassColumn = !Settings->ModularRigHierarchyHiddenColums.Contains(SModularRigHierarchyTreeView::Column_ModuleClass);
	HeaderRowWidget->SetShowGeneratedColumn(SModularRigHierarchyTreeView::Column_ModuleClass, bShowModuleClassColumn);
	
	const bool bShowModuleTagsColumn = !Settings->ModularRigHierarchyHiddenColums.Contains(SModularRigHierarchyTreeView::Column_ModuleTags);
	HeaderRowWidget->SetShowGeneratedColumn(SModularRigHierarchyTreeView::Column_ModuleTags, bShowModuleTagsColumn);

	// With nativization off no module can ever run nativized, so the column would report a constant.
	const bool bShowNativizedColumn = URigVMHost::IsNativizationEnabled()
		&& !Settings->ModularRigHierarchyHiddenColums.Contains(SModularRigHierarchyTreeView::Column_Nativized);
	HeaderRowWidget->SetShowGeneratedColumn(SModularRigHierarchyTreeView::Column_Nativized, bShowNativizedColumn);

	ChildSlot
	[
		SNew(SVerticalBox)
		
		+SVerticalBox::Slot()
		.Padding(0.0f, 0.0f)
		.AutoHeight()
		[
			SNew(SHorizontalBox)
			
			+SHorizontalBox::Slot()
			.Padding(0.0f, 0.0f)
			.HAlign(HAlign_Left)
			.AutoWidth()
			[
				SNew(SComboButton)
			   .ComboButtonStyle(&FAppStyle::Get().GetWidgetStyle<FComboButtonStyle>("SimpleComboButtonWithIcon"))
			   .ForegroundColor(FSlateColor::UseStyle())
			   .ToolTipText(LOCTEXT("OptionsToolTip", "Open the Options Menu ."))
			   .OnGetMenuContent(this, &SModularRigHierarchy::OnGetOptionsMenu)
			   .ContentPadding(FMargin(1, 0))
			   .ButtonContent()
			   [
					SNew(SImage)
					.Image(FAppStyle::Get().GetBrush("Icons.Filter"))
					.ColorAndOpacity(FSlateColor::UseForeground())
			   ]
			]

			+SHorizontalBox::Slot()
			.Padding(4.0f, 0.0f, 0.0f, 0.0f)
			.HAlign(HAlign_Fill)
			[
				SAssignNew(FilterBox, SSearchBox)
				.OnTextChanged(this, &SModularRigHierarchy::OnFilterTextChanged)
			]
		]
		
		+SVerticalBox::Slot()
		.Padding(0.0f, 0.0f)
		[
			SNew(SBorder)
			.Padding(0.0f)
			.ShowEffectWhenDisabled(false)
			[
				SNew(SBorder)
				.Padding(2.0f)
				.BorderImage(FAppStyle::GetBrush("SCSEditor.TreePanel"))
				[
					SAssignNew(TreeView, SModularRigHierarchyTreeView, ViewModel.ToSharedRef(), ViewName)
					.HeaderRow(HeaderRowWidget)
					.OnContextMenuOpening(FOnContextMenuOpening::CreateSP(this, &SModularRigHierarchy::CreateContextMenuWidget))
					.AutoScrollEnabled(true)
					.FilterText_Lambda([this]() { return FilterText; })
				]
			]
		]
	];

	RefreshTreeView();

	InControlRigEditor->GetKeyDownDelegate().BindLambda(
		[WeakThis = AsWeak(), this](const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
		{
			if (WeakThis.IsValid())
			{
				return OnKeyDown(MyGeometry, InKeyEvent);
			}
			return FReply::Unhandled();
		});
	InControlRigEditor->OnGetViewportContextMenu().BindSP(this, &SModularRigHierarchy::GetContextMenu);
	InControlRigEditor->OnViewportContextMenuCommands().BindSP(this, &SModularRigHierarchy::GetContextMenuCommands);
	InControlRigEditor->OnEditorClosed().AddSP(this, &SModularRigHierarchy::OnEditorClose);

	const FControlRigAssetInterfacePtr ControlRigAssetInterface = InControlRigEditor->GetControlRigAssetInterface();
	if (ControlRigAssetInterface)
	{
		ControlRigAssetInterface->GetRigVMAssetInterface()->OnRefreshEditor().AddSP(this, &SModularRigHierarchy::HandleRefreshEditorFromBlueprint);
		ControlRigAssetInterface->GetRigVMAssetInterface()->OnSetObjectBeingDebugged().AddSP(this, &SModularRigHierarchy::HandleSetObjectBeingDebugged);
		ControlRigAssetInterface->OnModularRigCompiled().AddSP(this, &SModularRigHierarchy::HandlePostCompileModularRigs);
	}

	if(URigHierarchy* Hierarchy = ViewModel->GetHierarchy())
	{
		Hierarchy->OnModified().AddSP(this, &SModularRigHierarchy::OnHierarchyModified);
	}
}

void SModularRigHierarchy::OnEditorClose(IControlRigBaseEditor* InEditor, FControlRigAssetInterfacePtr InBlueprint)
{
	using namespace UE::ControlRigEditor;

	if (InEditor)
	{
		IControlRigBaseEditor* Editor = (IControlRigBaseEditor*)InEditor;  
		Editor->OnGetViewportContextMenu().Unbind();
		Editor->OnViewportContextMenuCommands().Unbind();
		Editor->OnEditorClosed().RemoveAll(this);
	}

	if (InBlueprint)
	{
		InBlueprint->GetRigVMAssetInterface()->OnRefreshEditor().RemoveAll(this);
		InBlueprint->GetRigVMAssetInterface()->OnSetObjectBeingDebugged().RemoveAll(this);

		InBlueprint->OnModularRigPreCompiled().RemoveAll(this);
		InBlueprint->OnModularRigCompiled().RemoveAll(this);

		if(UModularRigController* ModularRigController = InBlueprint->GetModularRigController())
		{
			ModularRigController->OnModified().RemoveAll(this);
		}
	}

	if (ViewModel.IsValid())
	{
		if(URigHierarchy* Hierarchy = ViewModel->GetHierarchy())
		{
			Hierarchy->OnModified().RemoveAll(this);
		}
	}
}

void SModularRigHierarchy::BindCommands()
{
	// Only once
	if (CommandList.IsValid())
	{
		return;
	}

	CommandList = MakeShared<FUICommandList>();

	const FControlRigModularRigCommands& Commands = FControlRigModularRigCommands::Get();

	CommandList->MapAction(Commands.AddModuleItem,
		FExecuteAction::CreateSP(this, &SModularRigHierarchy::HandleNewItem),
		FCanExecuteAction());

	CommandList->MapAction(Commands.RenameModuleItem,
		FExecuteAction::CreateSP(this, &SModularRigHierarchy::HandleRenameModule),
		FCanExecuteAction());

	CommandList->MapAction(Commands.DeleteModuleItem,
		FExecuteAction::CreateSP(this, &SModularRigHierarchy::HandleDeleteModules),
		FCanExecuteAction());

	CommandList->MapAction(Commands.DuplicateModuleItem,
		FExecuteAction::CreateSP(this, &SModularRigHierarchy::HandleDuplicateModules),
		FCanExecuteAction());

	CommandList->MapAction(Commands.MirrorModuleItem,
		FExecuteAction::CreateSP(this, &SModularRigHierarchy::HandleMirrorModules),
		FCanExecuteAction());

	CommandList->MapAction(Commands.ReresolveModuleItem,
		FExecuteAction::CreateSP(this, &SModularRigHierarchy::HandleReresolveModules),
		FCanExecuteAction());

	CommandList->MapAction(Commands.SwapModuleClassItem,
		FExecuteAction::CreateSP(this, &SModularRigHierarchy::HandleSwapClassForModules),
		FCanExecuteAction::CreateSP(this, &SModularRigHierarchy::CanSwapModules));

	CommandList->MapAction(Commands.CopyModuleSettings,
		FExecuteAction::CreateSP(this, &SModularRigHierarchy::HandleCopyModuleSettings),
		FCanExecuteAction::CreateSP(this, &SModularRigHierarchy::CanCopyModuleSettings));

	CommandList->MapAction(Commands.PasteModuleSettings,
		FExecuteAction::CreateSP(this, &SModularRigHierarchy::HandlePasteModuleSettings),
		FCanExecuteAction::CreateSP(this, &SModularRigHierarchy::CanPasteModuleSettings));

	CommandList->MapAction(Commands.ToggleShowSecondaryContectors,
		FExecuteAction::CreateSP(this, &SModularRigHierarchy::ToggleConnectorVisibilityFlags, EModularRigHierarchyEditorConnectorVisibilityFlags::ShowSecondaryConnectors),
		FCanExecuteAction(),
		FIsActionChecked::CreateSP(this, &SModularRigHierarchy::AreAnyConnectorVisibilityFlagsSet, EModularRigHierarchyEditorConnectorVisibilityFlags::ShowSecondaryConnectors)
	);

	CommandList->MapAction(Commands.ToggleShowOptionalContectors,
		FExecuteAction::CreateSP(this, &SModularRigHierarchy::ToggleConnectorVisibilityFlags, EModularRigHierarchyEditorConnectorVisibilityFlags::ShowOptionalConnectors),
		FCanExecuteAction(),
		FIsActionChecked::CreateSP(this, &SModularRigHierarchy::AreAnyConnectorVisibilityFlagsSet, EModularRigHierarchyEditorConnectorVisibilityFlags::ShowOptionalConnectors)
	);

	CommandList->MapAction(Commands.ToggleShowUnresolvedContectors,
		FExecuteAction::CreateSP(this, &SModularRigHierarchy::ToggleConnectorVisibilityFlags, EModularRigHierarchyEditorConnectorVisibilityFlags::ShowUnresolvedConnectors),
		FCanExecuteAction(),
		FIsActionChecked::CreateSP(this, &SModularRigHierarchy::AreAnyConnectorVisibilityFlagsSet, EModularRigHierarchyEditorConnectorVisibilityFlags::ShowUnresolvedConnectors)
	);

	CommandList->MapAction(Commands.ToggleShowNativizedColumn,
		FExecuteAction::CreateSP(this, &SModularRigHierarchy::ToggleNativizedColumnVisibility),
		FCanExecuteAction(),
		FIsActionChecked::CreateSP(this, &SModularRigHierarchy::IsNativizedColumnVisible)
	);
}

FReply SModularRigHierarchy::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	if (CommandList.IsValid() && CommandList->ProcessCommandBindings(InKeyEvent))
	{
		return FReply::Handled();
	}
	return FReply::Unhandled();
}

FReply SModularRigHierarchy::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	const FReply Reply = SCompoundWidget::OnMouseButtonDown(MyGeometry, MouseEvent);
	if(Reply.IsEventHandled())
	{
		return Reply;
	}

	if(MouseEvent.GetEffectingButton() == EKeys::MiddleMouseButton)
	{
		const TSharedPtr<FModularRigHierarchyTreeElement>* ItemPtr = TreeView->FindItemAtPosition(MouseEvent.GetScreenSpacePosition());
		const TSharedPtr<FModularRigHierarchyTreeElement>& Item = ItemPtr ? *ItemPtr : nullptr;

		if (ViewModel.IsValid() &&
			Item.IsValid())
		{
			ViewModel->SelectModuleAndChildren(Item->GetModuleName());
		}
	}

	return FReply::Unhandled();
}

void SModularRigHierarchy::RefreshTreeView(bool bRebuildContent)
{
	if (TreeView.IsValid())
	{
		TreeView->RefreshTreeView(bRebuildContent);
	}
}

void SModularRigHierarchy::OnHiddenColumnsListChanged()
{
	const TSharedPtr<SHeaderRow> HeaderRow = TreeView.IsValid() ? TreeView->GetHeaderRow() : nullptr;
	if (TreeView.IsValid() && HeaderRow.IsValid())
	{
		UControlRigEditorSettings* Settings = GetMutableDefault<UControlRigEditorSettings>();
		Settings->ModularRigHierarchyHiddenColums = HeaderRow->GetHiddenColumnIds();

		Settings->SaveConfig();

		TreeView->RequestTreeRefresh();
	}
}

void SModularRigHierarchy::ToggleNativizedColumnVisibility()
{
	if (HeaderRowWidget.IsValid())
	{
		// Persisting is left to OnHiddenColumnsListChanged, which the header row fires from here
		HeaderRowWidget->SetShowGeneratedColumn(SModularRigHierarchyTreeView::Column_Nativized, !IsNativizedColumnVisible());
	}
}

bool SModularRigHierarchy::IsNativizedColumnVisible() const
{
	return HeaderRowWidget.IsValid() && HeaderRowWidget->IsColumnGenerated(SModularRigHierarchyTreeView::Column_Nativized);
}

TArray<TSharedPtr<FModularRigHierarchyTreeElement>> SModularRigHierarchy::GetSelectedItems() const
{
	TArray<TSharedPtr<FModularRigHierarchyTreeElement>> SelectedItems = TreeView->GetSelectedItems();
	SelectedItems.Remove(TSharedPtr<FModularRigHierarchyTreeElement>(nullptr));
	return SelectedItems;
}

TArray<FModularRigHierarchyTreeElementKey> SModularRigHierarchy::GetSelectedKeys() const
{
	const TArray<TSharedPtr<FModularRigHierarchyTreeElement>> SelectedItems = GetSelectedItems();

	TArray<FModularRigHierarchyTreeElementKey> SelectedKeys;
	for (const TSharedPtr<FModularRigHierarchyTreeElement>& SelectedItem : SelectedItems)
	{
		if (SelectedItem.IsValid())
		{
			if(!SelectedItem->GetKey().IsEmpty())
			{
				SelectedKeys.AddUnique(SelectedItem->GetKey());
			}
		}
	}

	return SelectedKeys;
}

void SModularRigHierarchy::HandlePostCompileModularRigs(FRigVMEditorAssetInterfacePtr InBlueprint)
{
	if (ViewModel.IsValid())
	{
		ViewModel->ResetConnectorsBeingEdited();
	}
}

void SModularRigHierarchy::HandleRefreshEditorFromBlueprint(FRigVMEditorAssetInterfacePtr InBlueprint)
{
	RefreshTreeView();
}

void SModularRigHierarchy::HandleSetObjectBeingDebugged(UObject* InObject)
{
	if (ControlRigBeingDebuggedPtr.Get() == InObject)
	{
		return;
	}

	if (ControlRigBeingDebuggedPtr.IsValid())
	{
		if (URigHierarchy* Hierarchy = ControlRigBeingDebuggedPtr->GetHierarchy())
		{
			Hierarchy->OnModified().RemoveAll(this);
		}
	}

	ControlRigBeingDebuggedPtr.Reset();

	if (UModularRig* ControlRig = Cast<UModularRig>(InObject))
	{
		ControlRigBeingDebuggedPtr = ControlRig;

		if (URigHierarchy* Hierarchy = ControlRig->GetHierarchy())
		{
			Hierarchy->OnModified().AddSP(this, &SModularRigHierarchy::OnHierarchyModified);
		}
	}

	RefreshTreeView();
}

TSharedRef<SWidget> SModularRigHierarchy::OnGetOptionsMenu()
{
	constexpr bool bShouldCloseMenuAfterSelection = true;
	FMenuBuilder MenuBuilder(bShouldCloseMenuAfterSelection, CommandList);

	const FCanExecuteAction CanExecuteAction = FCanExecuteAction::CreateLambda([]() { return true; });

	MenuBuilder.BeginSection("FilterOptions", LOCTEXT("FilterOptions", "Filter Options"));
	{
		const FControlRigModularRigCommands& Commands = FControlRigModularRigCommands::Get();

		const FName NoExtensionHook = NAME_None;
		const TAttribute<FText> NoLabelOverride;
		const TAttribute<FText> NoTooltipOverride;

		MenuBuilder.AddMenuEntry(
			Commands.ToggleShowSecondaryContectors,
			NoExtensionHook,
			NoLabelOverride,
			NoTooltipOverride,
			FSlateIcon(FControlRigEditorStyle::Get().GetStyleSetName(), TEXT("ControlRig.ConnectorSecondary"))
		);

		MenuBuilder.AddMenuEntry(
			Commands.ToggleShowOptionalContectors,
			NoExtensionHook,
			NoLabelOverride,
			NoTooltipOverride,
			FSlateIcon(FControlRigEditorStyle::Get().GetStyleSetName(), TEXT("ControlRig.ConnectorOptional"))
		);

		MenuBuilder.AddMenuEntry(
			Commands.ToggleShowUnresolvedContectors,
			NoExtensionHook,
			NoLabelOverride,
			NoTooltipOverride,
			FSlateIcon(FControlRigEditorStyle::Get().GetStyleSetName(), TEXT("ControlRig.ConnectorWarning"))
		);
	}
	MenuBuilder.EndSection();

	// The nativized column is the only entry in this section, so the section goes with it.
	if (URigVMHost::IsNativizationEnabled())
	{
		MenuBuilder.BeginSection("ColumnOptions", LOCTEXT("ColumnOptions", "Columns"));
		{
			MenuBuilder.AddMenuEntry(
				FControlRigModularRigCommands::Get().ToggleShowNativizedColumn,
				NAME_None,
				TAttribute<FText>(),
				TAttribute<FText>(),
				FSlateIcon(FAppStyle::Get().GetStyleSetName(), TEXT("Icons.Event"))
			);
		}
		MenuBuilder.EndSection();
	}

	return MenuBuilder.MakeWidget();
}

void SModularRigHierarchy::OnFilterTextChanged(const FText& SearchText)
{
	FilterText = SearchText;
	RefreshTreeView(true);
}

TSharedPtr<SWidget> SModularRigHierarchy::CreateContextMenuWidget()
{
	UToolMenus* ToolMenus = UToolMenus::Get();

	if (UToolMenu* Menu = GetContextMenu())
	{
		return ToolMenus->GenerateWidget(Menu);
	}
	
	return SNullWidget::NullWidget;
}

void SModularRigHierarchy::CreateContextMenu()
{
	static bool bCreatedMenu = false;
	if(bCreatedMenu)
	{
		return;
	}
	bCreatedMenu = true;
	
	const FName MenuName = ContextMenuName;

	UToolMenus* ToolMenus = UToolMenus::Get();
	
	if (!ensure(ToolMenus))
	{
		return;
	}

	if (UToolMenu* Menu = ToolMenus->ExtendMenu(MenuName))
	{
		Menu->AddDynamicSection(NAME_None, FNewToolMenuDelegate::CreateLambda([](UToolMenu* InMenu)
			{
				UControlRigContextMenuContext* MainContext = InMenu->FindContext<UControlRigContextMenuContext>();
				
				if (SModularRigHierarchy* ModelPanel = MainContext->GetModularRigModelPanel())
				{
					const FControlRigModularRigCommands& Commands = FControlRigModularRigCommands::Get(); 
				
					FToolMenuSection& ModulesSection = InMenu->AddSection(TEXT("Modules"), LOCTEXT("ModulesHeader", "Modules"));
					ModulesSection.AddSubMenu(TEXT("New"), LOCTEXT("New", "New"), LOCTEXT("New_ToolTip", "Create New Modules"),
						FNewToolMenuDelegate::CreateLambda([Commands, ModelPanel](UToolMenu* InSubMenu)
						{
							FToolMenuSection& DefaultSection = InSubMenu->AddSection(NAME_None);
							DefaultSection.AddMenuEntry(Commands.AddModuleItem);
						})
					);
					ModulesSection.AddMenuEntry(Commands.RenameModuleItem);
					ModulesSection.AddMenuEntry(Commands.DeleteModuleItem);
					ModulesSection.AddMenuEntry(Commands.DuplicateModuleItem);
					ModulesSection.AddMenuEntry(Commands.MirrorModuleItem);
					ModulesSection.AddMenuEntry(Commands.ReresolveModuleItem);
					ModulesSection.AddMenuEntry(Commands.SwapModuleClassItem);
					ModulesSection.AddMenuEntry(Commands.CopyModuleSettings);
					ModulesSection.AddMenuEntry(Commands.PasteModuleSettings);
				}
			})
		);
	}
}

UToolMenu* SModularRigHierarchy::GetContextMenu()
{
	const TSharedPtr<IControlRigBaseEditor> ControlRigEditor = ViewModel.IsValid() ? ViewModel->GetControlRigEditor() : nullptr;

	const FName MenuName = ContextMenuName;
	UToolMenus* ToolMenus = UToolMenus::Get();

	if (!ControlRigEditor.IsValid() ||
		!ensure(ToolMenus))
	{
		return nullptr;
	}

	// individual entries in this menu can access members of this context, particularly useful for editor scripting
	UControlRigContextMenuContext* ContextMenuContext = NewObject<UControlRigContextMenuContext>();
	FControlRigMenuSpecificContext MenuSpecificContext;
	MenuSpecificContext.ModularRigModelPanel = SharedThis(this);
	ContextMenuContext->Init(ControlRigEditor, MenuSpecificContext);

	FToolMenuContext MenuContext(CommandList);
	MenuContext.AddObject(ContextMenuContext);

	UToolMenu* Menu = ToolMenus->GenerateMenu(MenuName, MenuContext);

	return Menu;
}

TSharedPtr<FUICommandList> SModularRigHierarchy::GetContextMenuCommands() const
{
	return CommandList;
}

/** Filter class to show only RigModules. */
class FClassViewerRigModulesFilter : public IClassViewerFilter
{
public:
	FClassViewerRigModulesFilter()
		: AssetRegistry(FModuleManager::GetModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get())
	{}
	
	virtual bool IsClassAllowed(const FClassViewerInitializationOptions& InInitOptions, const UClass* InClass, TSharedRef< FClassViewerFilterFuncs > InFilterFuncs) override
	{
		if(InClass)
		{
			const bool bChildOfObjectClass = InClass->IsChildOf(UControlRig::StaticClass());
			const bool bMatchesFlags = !InClass->HasAnyClassFlags(CLASS_Hidden | CLASS_HideDropDown | CLASS_Deprecated | CLASS_Abstract);
			const bool bNotNative = !InClass->IsNative();

			// Allow any class contained in the extra picker common classes array
			if (InInitOptions.ExtraPickerCommonClasses.Contains(InClass))
			{
				return true;
			}
			
			if (bChildOfObjectClass && bMatchesFlags && bNotNative)
			{
				const FAssetData AssetData(InClass);
				return MatchesFilter(AssetData);
			}
		}
		return false;
	}

	virtual bool IsUnloadedClassAllowed(const FClassViewerInitializationOptions& InInitOptions, const TSharedRef< const IUnloadedBlueprintData > InUnloadedClassData, TSharedRef< FClassViewerFilterFuncs > InFilterFuncs) override
	{
		const bool bChildOfObjectClass = InUnloadedClassData->IsChildOf(UControlRig::StaticClass());
		const bool bMatchesFlags = !InUnloadedClassData->HasAnyClassFlags(CLASS_Hidden | CLASS_HideDropDown | CLASS_Deprecated | CLASS_Abstract);
		if (bChildOfObjectClass && bMatchesFlags)
		{
			const FString GeneratedClassPathString = InUnloadedClassData->GetClassPathName().ToString();
			const FString BlueprintPath = GeneratedClassPathString.LeftChop(2); // Chop off _C
			const FAssetData AssetData = AssetRegistry.GetAssetByObjectPath(FSoftObjectPath(BlueprintPath));
			return MatchesFilter(AssetData);

		}
		return false;
	}

private:
	bool MatchesFilter(const FAssetData& AssetData)
	{
		static const UEnum* ControlTypeEnum = StaticEnum<EControlRigType>();
		const FString ControlRigTypeStr = AssetData.GetTagValueRef<FString>(TEXT("ControlRigType"));
		if (ControlRigTypeStr.IsEmpty())
		{
			return false;
		}

		const EControlRigType ControlRigType = (EControlRigType)(ControlTypeEnum->GetValueByName(*ControlRigTypeStr));
		return ControlRigType == EControlRigType::RigModule;
	}

	const IAssetRegistry& AssetRegistry;
};

void SModularRigHierarchy::HandleNewItem()
{
	if (!ViewModel.IsValid() ||
		!TreeView.IsValid())
	{
		return;
	}

	FName ParentModuleName = NAME_None;

	const TArray<FModularRigHierarchyTreeElementKey> SelectedKeys = GetSelectedKeys();
	if (SelectedKeys.Num() == 1)
	{
		const TSharedPtr<FModularRigHierarchyTreeElement> ParentElement = TreeView->FindElement(SelectedKeys[0]);
		if (ParentElement.IsValid())
		{
			ParentModuleName = ParentElement->GetModuleName();
		}
	}
	
	FAssetPickerConfig AssetPickerConfig;
	
	{
		// setup filtering
		AssetPickerConfig.Filter.ClassPaths.Add(UControlRigEditorAssetInterface::StaticClass()->GetClassPathName());
		AssetPickerConfig.Filter.ClassPaths.Add(UControlRigRuntimeAssetInterface::StaticClass()->GetClassPathName());
		AssetPickerConfig.Filter.bRecursiveClasses = true;
		AssetPickerConfig.InitialAssetViewType = EAssetViewType::Tile;
		AssetPickerConfig.bAddFilterUI = true;
		AssetPickerConfig.bShowPathInColumnView = true;
		AssetPickerConfig.bShowTypeInColumnView = true;
		AssetPickerConfig.DefaultFilterMenuExpansion = EAssetTypeCategories::Blueprint;
		AssetPickerConfig.bAllowNullSelection = false;
		AssetPickerConfig.bFocusSearchBoxWhenOpened = false;
		AssetPickerConfig.bAllowDragging = true;
		AssetPickerConfig.bAllowRename = false;
		AssetPickerConfig.bForceShowPluginContent = true;
		AssetPickerConfig.bForceShowEngineContent = true;
		AssetPickerConfig.InitialThumbnailSize = EThumbnailSize::Small;

		// hide all asset registry columns by default (we only really want the name and path)
		UObject* DefaultControlRigBlueprint = UControlRigBlueprint::StaticClass()->GetDefaultObject();
		FAssetRegistryTagsContextData Context(DefaultControlRigBlueprint, EAssetRegistryTagsCaller::Uncategorized);
		DefaultControlRigBlueprint->GetAssetRegistryTags(Context);
		for (TPair<FName, UObject::FAssetRegistryTag>& AssetRegistryTagPair : Context.Tags)
		{
			AssetPickerConfig.HiddenColumnNames.Add(AssetRegistryTagPair.Value.Name.ToString());
		}

		// Also hide the type column by default (but allow users to enable it, so don't use bShowTypeInColumnView)
		AssetPickerConfig.HiddenColumnNames.Add(TEXT("Class"));
		AssetPickerConfig.HiddenColumnNames.Add(TEXT("Has Virtualized Data"));
	}
	const FContentBrowserModule& ContentBrowserModule = FModuleManager::Get().LoadModuleChecked<FContentBrowserModule>(TEXT("ContentBrowser"));
	
	const FText TitleText = NSLOCTEXT("ControlRig", "PickRigModule", "Pick Rig Module Asset");

	// Create the window to choose our options
	TSharedRef<SWindow> Window = SNew(SWindow)
		.Title(TitleText)
		.HasCloseButton(true)
		.SizingRule(ESizingRule::UserSized)
		.ClientSize(FVector2D(600.0f, 600.0f))
		.AutoCenter(EAutoCenter::PreferredWorkArea)
		.SupportsMinimize(false);

	TSharedPtr<SRigModuleAssetBrowser> AssetBrowser;
	bool bPressedOk = false;
	TArray<FAssetData> SelectedAssets;
	Window->SetContent(
		SNew(SVerticalBox)
		
		+SVerticalBox::Slot()
		[
			SAssignNew(AssetBrowser, SRigModuleAssetBrowser)
			.bAllowDragging(false)
			.AssetViewType(EAssetViewType::Column)
		]
		
		+SVerticalBox::Slot()
		.AutoHeight()
		.HAlign(HAlign_Right)
		.Padding(5)
		[
			SNew(SUniformGridPanel)
			.SlotPadding(FAppStyle::GetMargin("StandardDialog.SlotPadding"))
			.MinDesiredSlotWidth(FAppStyle::GetFloat("StandardDialog.MinDesiredSlotWidth"))
			.MinDesiredSlotHeight(FAppStyle::GetFloat("StandardDialog.MinDesiredSlotHeight"))
			+SUniformGridPanel::Slot(0, 0)
			[
				SNew(SButton)
				.HAlign(HAlign_Center)
				.ContentPadding(FAppStyle::GetMargin("StandardDialog.ContentPadding"))
				.Text(LOCTEXT("OK", "OK"))
				.OnClicked_Lambda([&bPressedOk, &SelectedAssets, AssetBrowser, Window]
					{
						bPressedOk = true;
						SelectedAssets = AssetBrowser->GetSelectedAssets();
						Window->RequestDestroyWindow();
						return FReply::Handled();
					})
			]
			+SUniformGridPanel::Slot(1, 0)
			[
				SNew(SButton)
				.HAlign(HAlign_Center)
				.ContentPadding(FAppStyle::GetMargin("StandardDialog.ContentPadding"))
				.Text(LOCTEXT("Cancel", "Cancel"))
				.OnClicked_Lambda([&bPressedOk, Window] { bPressedOk = false; Window->RequestDestroyWindow(); return FReply::Handled(); })
			]
		]
	);
	
	FSlateApplication::Get().AddModalWindow(Window, FSlateApplication::Get().GetActiveTopLevelWindow());
	
	
	if (bPressedOk)
	{
		TArray<FControlRigAssetStrongReference> SelectedModules;
		Algo::Transform(SelectedAssets, SelectedModules, [](FAssetData AssetData)
			{
				FControlRigAssetStrongReference Reference;
				if (FControlRigAssetInterfacePtr Blueprint = AssetData.GetAsset())
				{
					Reference = Blueprint->GetControlRigAssetReference();
				}
				else if (TScriptInterface<IControlRigRuntimeAssetInterface> RuntimeAsset = AssetData.GetAsset())
				{
					Reference = RuntimeAsset->GetControlRigAssetReference();
				}
				return Reference;
			});
		
		const FScopedTransaction AddModuleTransaction(LOCTEXT("AddModuleTransaction", "Add Module"));
	
		for (FControlRigAssetStrongReference& Asset : SelectedModules)
		{
			const FName NewModuleName = ViewModel->AddModule(Asset, ParentModuleName);
	
			const TSharedPtr<FModularRigHierarchyTreeElement> Element = TreeView->FindElement(FModularRigHierarchyTreeElementKey(NewModuleName));
			if (Element.IsValid())
			{
				TreeView->SetSelection({ Element }, ESelectInfo::OnNavigation);

				const TArray<TSharedPtr<FModularRigHierarchyTreeElement>> SelectedItems = TreeView->GetSelectedItems();
				if (!SelectedItems.IsEmpty() &&
					SelectedItems[0].IsValid())
				{
					TreeView->RequestScrollIntoView(SelectedItems[0]);
				}

				TreeView->bRequestRenameSelected = true;
			}
		}
	}
}

void SModularRigHierarchy::HandleRenameModule()
{
	const TArray<TSharedPtr<FModularRigHierarchyTreeElement>> SelectedItems = GetSelectedItems();
	if (SelectedItems.Num() == 1 &&
		SelectedItems[0].IsValid())
	{
		SelectedItems[0]->RequestRename();
	}
}

void SModularRigHierarchy::HandleDeleteModules()
{
	if (ViewModel.IsValid())
	{
		const TArray<FName> SelectedModuleNames = GetSelectedModuleNames();

		const FText TransactionText = FText::Format(LOCTEXT("DeleteModulesTransaction", "Delete selected {0}|plural(one=Module,other=Modules)"), SelectedModuleNames.Num());
		const FScopedTransaction DeleteModulesTransaction(TransactionText);

		ViewModel->DeleteModules(SelectedModuleNames);
	}
}

void SModularRigHierarchy::HandleDuplicateModules()
{
	if (ViewModel.IsValid())
	{
		const TArray<FName> SelectedModuleNames = GetSelectedModuleNames();

		const FScopedTransaction DuplicateModulesTransaction(LOCTEXT("DuplicateModulesTransaction", "Duplicate Modules"));
		ViewModel->DuplicateModules(SelectedModuleNames);
	}
}

void SModularRigHierarchy::HandleMirrorModules()
{
	UControlRigEditorSettings* Settings = GetMutableDefault<UControlRigEditorSettings>();
	const TSharedPtr<FStructOnScope> SettingsStructToDisplay = MakeShareable(new FStructOnScope(FRigVMMirrorSettings::StaticStruct(), (uint8*)&Settings->MirrorSettings));

#if WITH_RIGVMLEGACYEDITOR
	TSharedRef<SKismetInspector> DetailsInspector = SNew(SKismetInspector);
#else
	TSharedRef<SRigVMDetailsInspector> DetailsInspector = SNew(SRigVMDetailsInspector);
#endif
	DetailsInspector->ShowSingleStruct(SettingsStructToDisplay);

	const TSharedRef<SCustomDialog> MirrorDialog = SNew(SCustomDialog)
		.Title(FText(LOCTEXT("ControlModularModelMirror", "Mirror Selected Modules")))
		.Content()
		[
			DetailsInspector
		]
		.Buttons({
			SCustomDialog::FButton(LOCTEXT("OK", "OK")),
			SCustomDialog::FButton(LOCTEXT("Cancel", "Cancel"))
			});

	if (ViewModel.IsValid() &&
		MirrorDialog->ShowModal() == 0)
	{
		// Save the settings
		Settings->SaveConfig();

		const TArray<FName> SelectedModuleNames = GetSelectedModuleNames();

		const FScopedTransaction MirrorModulesTransaction(LOCTEXT("MirrorModulesTransaction", "Mirror Modules"));
		ViewModel->MirrorModules(SelectedModuleNames, Settings->MirrorSettings);
	}
}

void SModularRigHierarchy::HandleReresolveModules()
{
	if (ViewModel.IsValid())
	{
		const TArray<TSharedPtr<FModularRigHierarchyTreeElement>> SelectedItems = GetSelectedItems();
		TArray<FName> SelectedModuleAndConnectorNames;
		Algo::Transform(SelectedItems, SelectedModuleAndConnectorNames, [](const TSharedPtr<FModularRigHierarchyTreeElement>& Element)
			{
				if (Element.IsValid())
				{
					if (Element->GetConnectorName().IsEmpty())
					{
						return Element->GetModuleName();
					}
					return FRigHierarchyModulePath(Element->GetModuleName().ToString(), Element->GetConnectorName()).GetPathFName();
				}
				return FName(NAME_None);
			});

		ViewModel->ReresolveModules(SelectedModuleAndConnectorNames);
	}
}

bool SModularRigHierarchy::CanSwapModules() const
{
	// Only if all modules selected have the same module class
	UModularRig* Rig = ViewModel->GetModularRig();
	if (Rig)
	{
		// By path rather than by asset, so a module whose asset is unavailable can still be swapped for one that is.
		FSoftObjectPath CommonAssetPath;
		const TArray<TSharedPtr<FModularRigHierarchyTreeElement>> SelectedItems = GetSelectedItems();
		for (const TSharedPtr<FModularRigHierarchyTreeElement>& SelectedItem : SelectedItems)
		{
			if(!SelectedItem.IsValid())
			{
				continue;
			}
			FSoftObjectPath ModuleAssetPath;
			if (const FRigModuleReference* Module = ControlRigBlueprint->GetModularRigModel().FindModule(SelectedItem->GetModuleName()))
			{
				ModuleAssetPath = Module->GetModuleAssetPath();
			}
			if(ModuleAssetPath.IsNull())
			{
				return false;
			}
			if(CommonAssetPath.IsNull())
			{
				CommonAssetPath = ModuleAssetPath;
			}
			if(ModuleAssetPath != CommonAssetPath)
			{
				return false;
			}
		}
		return true;
	}
	return false;
}

void SModularRigHierarchy::HandleSwapClassForModules()
{
	const TArray<TSharedPtr<FModularRigHierarchyTreeElement>> SelectedItems = GetSelectedItems();
	const TArray<FName> SelectedModuleNames = GetSelectedModuleNames();

	if (SelectedModuleNames.IsEmpty())
	{
		return;
	}
		
	HandleSwapClassForModules(SelectedModuleNames);
}

void SModularRigHierarchy::HandleSwapClassForModules(const TArray<FName>& InModuleNames)
{
	TArray<FSoftObjectPath> ModulePaths;
	Algo::Transform(InModuleNames, ModulePaths, [this](const FName& InModuleName)
	{
		FSoftObjectPath ModulePath(ControlRigBlueprint.GetObject()->GetPathName());
		ModulePath.SetSubPathString(InModuleName.ToString());
		return ModulePath;
	});

	FSoftObjectPath SourcePath;
	if (FRigModuleReference* Module = ControlRigBlueprint->GetModularRigModel().FindModule(InModuleNames[0]))
	{
		SourcePath = Module->GetModuleAssetPath();
	}

	if (SourcePath.IsNull())
	{
		return;
	}

	// Empty when the asset is unavailable: the picker then offers a replacement for a module it cannot show.
	const UObject* SourceObject = SourcePath.ResolveObject();
	const FAssetData SourceAsset = SourceObject ? FAssetData(SourceObject) : FAssetData();
	
	SRigVMSwapAssetReferencesWidget::FArguments WidgetArgs;
	FRigVMAssetDataFilter FilterModules = FRigVMAssetDataFilter::CreateLambda([](const FAssetData& AssetData)
		{
			return UControlRigBlueprint::GetRigType(AssetData) == EControlRigType::RigModule;
		});
	TArray<FRigVMAssetDataFilter> SourceFilters = {FilterModules};
	TArray<FRigVMAssetDataFilter> TargetFilters = {FilterModules};
	
	WidgetArgs
		.EnableUndo(true)
		.CloseOnSuccess(true)
		.Source(SourceAsset)
		.ReferencePaths(ModulePaths)
		.SkipPickingRefs(true)
		.OnSwapReference_Lambda([](const FSoftObjectPath& ModulePath, const FAssetData& NewModuleAsset) -> bool
		{
			FControlRigAssetStrongReference NewModuleClass;
			if (const FControlRigAssetInterfacePtr ModuleBlueprint = NewModuleAsset.GetAsset())
			{
				NewModuleClass = ModuleBlueprint->GetControlRigAssetReference();
			}
			else if (TScriptInterface<IControlRigRuntimeAssetInterface> GeneratedClass = NewModuleAsset.GetAsset())
			{
				NewModuleClass = GeneratedClass->GetControlRigAssetReference();
			}
			if (NewModuleClass.IsValid())
			{
				FControlRigAssetInterfacePtr RigBlueprint = ModulePath.GetWithoutSubPath().ResolveObject();
				if (!RigBlueprint)
				{
					if (TScriptInterface<IRigVMRuntimeAssetInterface> RuntimeAsset = ModulePath.GetWithoutSubPath().ResolveObject())
					{
						RigBlueprint = RuntimeAsset->GetEditorOnlyData();
					}
				}
				if (RigBlueprint)
				{
					return RigBlueprint->GetModularRigController()->SwapModuleSource(*ModulePath.GetSubPathString(), NewModuleClass);
				}
				
			}
			return false;
		})
		.SourceAssetFilters(SourceFilters)
		.TargetAssetFilters(TargetFilters);

	const TSharedRef<SRigVMBulkEditDialog<SRigVMSwapAssetReferencesWidget>> SwapModulesDialog =
		SNew(SRigVMBulkEditDialog<SRigVMSwapAssetReferencesWidget>)
		.WindowSize(FVector2D(800.0f, 640.0f))
		.WidgetArgs(WidgetArgs);
	
	SwapModulesDialog->ShowNormal();
}

bool SModularRigHierarchy::CanCopyModuleSettings() const
{
	return !GetSelectedItems().IsEmpty();
}

void SModularRigHierarchy::HandleCopyModuleSettings()
{
	if (ViewModel.IsValid())
	{
		TArray<FName> SelectedModuleNames;
		const TArray<TSharedPtr<FModularRigHierarchyTreeElement>> SelectedItems = GetSelectedItems();
		for (const TSharedPtr<FModularRigHierarchyTreeElement>& SelectedItem : SelectedItems)
		{
			if (SelectedItem.IsValid())
			{
				SelectedModuleNames.AddUnique(SelectedItem->GetModuleName());
			}
		}

		ViewModel->ClipboardCopyModuleSettings(SelectedModuleNames);
	}
}

bool SModularRigHierarchy::CanPasteModuleSettings() const
{
	if (ViewModel.IsValid())
	{
		const int32 ExpectedNumElements = GetSelectedItems().Num();

		return ViewModel->CanClipboardPasteModuleSettings(ExpectedNumElements);
	}

	return false;
}

void SModularRigHierarchy::HandlePasteModuleSettings()
{
	if (ViewModel.IsValid())
	{
		TArray<FName> SelectedModuleNames;
		const TArray<TSharedPtr<FModularRigHierarchyTreeElement>> SelectedItems = GetSelectedItems();
		for (const TSharedPtr<FModularRigHierarchyTreeElement>& SelectedItem : SelectedItems)
		{
			if (SelectedItem.IsValid())
			{
				SelectedModuleNames.AddUnique(SelectedItem->GetModuleName());
			}
		}

		ViewModel->ClipboardPasteModuleSettings(SelectedModuleNames);
	}
}

void SModularRigHierarchy::ToggleConnectorVisibilityFlags(const EModularRigHierarchyEditorConnectorVisibilityFlags ConnectorVisibilityFlags)
{
	UControlRigEditorSettings* Settings = GetMutableDefault<UControlRigEditorSettings>();
	if (Settings->HasAnyModularRigHierarchyConnectorVisibilityFlags(ConnectorVisibilityFlags))
	{
		EModularRigHierarchyEditorConnectorVisibilityFlags Flags = Settings->GetModularRigHierarchyConnectorVisibilityFlags();
		EnumRemoveFlags(Flags, ConnectorVisibilityFlags);

		Settings->SetModularRigHierarchyConnectorVisibilityFlags(Flags);
	}
	else
	{
		EModularRigHierarchyEditorConnectorVisibilityFlags Flags = Settings->GetModularRigHierarchyConnectorVisibilityFlags();
		EnumAddFlags(Flags, ConnectorVisibilityFlags);

		Settings->SetModularRigHierarchyConnectorVisibilityFlags(Flags);
	}

	Settings->SaveConfig();

	if (TreeView.IsValid())
	{
		TreeView->RefreshTreeView();
	}
}

bool SModularRigHierarchy::AreAnyConnectorVisibilityFlagsSet(const EModularRigHierarchyEditorConnectorVisibilityFlags ConnectorVisibilityFlags) const
{
	const UControlRigEditorSettings* Settings = GetDefault<UControlRigEditorSettings>();
	return EnumHasAnyFlags(Settings->GetModularRigHierarchyConnectorVisibilityFlags(), ConnectorVisibilityFlags);
}

void SModularRigHierarchy::OnHierarchyModified(ERigHierarchyNotification InNotif, URigHierarchy* InHierarchy, const FRigNotificationSubject& InSubject)
{
	using namespace UE::ControlRigEditor;

	switch(InNotif)
	{
		case ERigHierarchyNotification::ElementSelected:
		case ERigHierarchyNotification::ElementDeselected:
		{
			FString ModuleOrConnectorName = InHierarchy->GetModuleName(InSubject.ElementKey);

			if(const FRigConnectorElement* Connector = InHierarchy->Find<FRigConnectorElement>(InSubject.ElementKey))
			{
				if(Connector->IsPrimary())
            	{
					ModuleOrConnectorName = Connector->GetName();
            	}
			}

			if (ModuleOrConnectorName.IsEmpty())
			{
				TreeView->ClearSelection();
			}
			else
			{
				if(TSharedPtr<FModularRigHierarchyTreeElement> Item = TreeView->FindElement(FModularRigHierarchyTreeElementKey(FRigHierarchyModulePath(ModuleOrConnectorName))))
				{
					const bool bSelected = InNotif == ERigHierarchyNotification::ElementSelected;
					TreeView->SetItemHighlighted(Item, bSelected);
					
					if (!FRigHierarchyTreePersistentStateStore::IsFeatureEnabled())
					{
						TreeView->RequestScrollIntoView(Item);
					}
				}
			}
		}
		default:
		{
			break;
		}
	}
}

class SModularRigModelPasteTransformsErrorPipe : public FOutputDevice
{
public:

	int32 NumErrors;

	SModularRigModelPasteTransformsErrorPipe()
		: FOutputDevice()
		, NumErrors(0)
	{
	}

	virtual void Serialize(const TCHAR* V, ELogVerbosity::Type Verbosity, const class FName& Category) override
	{
		UE_LOGF(LogControlRig, Error, "Error importing transforms to Model: %ls", V);
		NumErrors++;
	}
};

void SModularRigHierarchy::PostRedo(bool bSuccess)
{
	if (bSuccess)
	{
		RefreshTreeView();
	}
}

void SModularRigHierarchy::PostUndo(bool bSuccess)
{
	if (bSuccess)
	{
		RefreshTreeView();
	}
}

FReply SModularRigHierarchy::OnDrop(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent)
{
	// only allow drops onto empty space of the widget (when there's no target item under the mouse)
	// when dropped onto an item SModularRigHierarchyTreeView::OnAcceptDrop will deal with the event
	const TSharedPtr<FModularRigHierarchyTreeElement>* ItemAtMouse = TreeView->FindItemAtPosition(DragDropEvent.GetScreenSpacePosition());
	FString ParentPath;
	if (ItemAtMouse && ItemAtMouse->IsValid())
	{
		return SCompoundWidget::OnDrop(MyGeometry, DragDropEvent);
	}
	
	if (TreeView->OnCanAcceptDrop(DragDropEvent, EItemDropZone::BelowItem, nullptr))
	{
		if (TreeView->OnAcceptDrop(DragDropEvent, EItemDropZone::BelowItem, nullptr).IsEventHandled())
		{
			return FReply::Handled();
		}
	}
	return SCompoundWidget::OnDrop(MyGeometry, DragDropEvent);
}

TArray<FName> SModularRigHierarchy::GetSelectedModuleNames() const
{
	const TArray<TSharedPtr<FModularRigHierarchyTreeElement>> SelectedItems = GetSelectedItems();
	TArray<FName> SelectedModuleNames;
	Algo::TransformIf(SelectedItems, SelectedModuleNames, 
		[](const TSharedPtr<FModularRigHierarchyTreeElement>& Element)
		{
			return 
				Element.IsValid() &&
				!Element->GetModuleName().IsNone();
		},
		[](const TSharedPtr<FModularRigHierarchyTreeElement>& Element)
		{
			return Element->GetModuleName();
		});

	return SelectedModuleNames;
}

#undef LOCTEXT_NAMESPACE

