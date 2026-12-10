// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ProxyTableEditor.h"

#include "AssetBrowserFilter.h"
#include "AssetViewUtils.h"
#include "Chooser.h"
#include "ClassViewerFilter.h"
#include "ContentBrowserModule.h"
#include "DetailLayoutBuilder.h"
#include "DragAndDrop/AssetDragDropOp.h"
#include "DragAndDrop/DecoratedDragDropOp.h"
#include "Editor.h"
#include "Editor/AssetReferenceFilter.h"
#include "Exporters/Exporter.h"
#include "Factories.h"
#include "Framework/Commands/GenericCommands.h"
#include "Framework/Docking/TabManager.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "GraphEditorSettings.h"
#include "HAL/PlatformApplicationMisc.h"
#include "IContentBrowserSingleton.h"
#include "IDetailCustomization.h"
#include "Chooser.h"
#include "ChooserColumnHeader.h"
#include "IChooserParameterProxyTable.h"
#include "IDetailsView.h"
#include "IObjectChooser.h"
#include "IPropertyAccessEditor.h"
#include "Internationalization/Text.h"
#include "LookupProxy.h"
#include "Misc/StringOutputDevice.h"
#include "Modules/ModuleManager.h"
#include "ObjectChooser_Asset.h"
#include "ObjectChooserClassFilter.h"
#include "ObjectChooserWidgetFactories.h"
#include "PropertyCustomizationHelpers.h"
#include "PropertyEditorModule.h"
#include "ProxyTable.h"
#include "ProxyTableEditorCommands.h"
#include "SAssetDropTarget.h"
#include "SClassViewer.h"
#include "ScopedTransaction.h"
#include "SPropertyAccessChainWidget.h"
#include "SProxyGroupHeaderRow.h"
#include "SProxyRowHandle.h"
#include "SProxyTableRow.h"
#include "SourceCodeNavigation.h"
#include "Styling/AppStyle.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "ToolMenus.h"
#include "UnrealExporter.h"
#include "Widgets/Colors/SColorBlock.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SHyperlink.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/Text/SInlineEditableTextBlock.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ProxyTableEditor)

bool UProxyRowDetails::ResultAssetFilter(const FAssetData& AssetData)
{
	// Mirrors UChooserRowDetails::ResultAssetFilter — invoked by the property editor on the
	// outer object when rendering asset pickers inside FAssetChooser / FSoftAssetChooser
	// values. Filter to the type declared by the row's UProxyAsset when available so the
	// picker doesn't surface every asset in the project.
	if (ProxyTable && ProxyTable->Entries.IsValidIndex(Row))
	{
		if (const UProxyAsset* ProxyAsset = ProxyTable->Entries[Row].Proxy)
		{
			if (const UClass* RequiredClass = ProxyAsset->GetOutputObjectType())
			{
				return AssetData.IsInstanceOf(RequiredClass);
			}
		}
	}
	return true;
}

#define LOCTEXT_NAMESPACE "ProxyTableEditor"

namespace UE::ProxyTableEditor
{

const FName FProxyTableEditor::ToolkitFName( TEXT( "GenericAssetEditor" ) );
const FName FProxyTableEditor::PropertiesTabId( TEXT( "ProxyEditor_Properties" ) );
const FName FProxyTableEditor::TableTabId( TEXT( "ProxyEditor_Table" ) );
const FName FProxyTableEditor::AssetBrowserTabId( TEXT( "ProxyEditor_AssetBrowser" ) );
	

class FProxyRowDetails : public IDetailCustomization
{
public:
	FProxyRowDetails()
	{
	}

	virtual ~FProxyRowDetails() override
	{
	}


	static TSharedRef<IDetailCustomization> MakeInstance()
	{
		return MakeShareable( new FProxyRowDetails() );
	}

	// IDetailCustomization interface
	virtual void CustomizeDetails(class IDetailLayoutBuilder& DetailBuilder) override;
};

// The visible details are driven by UProxyRowDetails::Properties (the property bag, populated
// in FProxyTableEditor::RefreshRowSelectionDetails). This customization only hides the bookkeeping
// fields so they don't appear in the panel.
void FProxyRowDetails::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
{
	TSharedPtr<IPropertyHandle> ProxyTableProperty = DetailBuilder.GetProperty("ProxyTable", UProxyRowDetails::StaticClass());
	DetailBuilder.HideProperty(ProxyTableProperty);
}
	
void FProxyTableEditor::RegisterTabSpawners(const TSharedRef<class FTabManager>& InTabManager)
{
	WorkspaceMenuCategory = InTabManager->AddLocalWorkspaceMenuCategory(LOCTEXT("WorkspaceMenu_GenericAssetEditor", "Asset Editor"));

	FAssetEditorToolkit::RegisterTabSpawners(InTabManager);

	InTabManager->RegisterTabSpawner( PropertiesTabId, FOnSpawnTab::CreateSP(this, &FProxyTableEditor::SpawnPropertiesTab) )
		.SetDisplayName( LOCTEXT("PropertiesTab", "Details") )
		.SetGroup(WorkspaceMenuCategory.ToSharedRef())
		.SetIcon(FSlateIcon("EditorStyle", "LevelEditor.Tabs.Details"));
	
	InTabManager->RegisterTabSpawner( TableTabId, FOnSpawnTab::CreateSP(this, &FProxyTableEditor::SpawnTableTab) )
		.SetDisplayName( LOCTEXT("TableTab", "Proxy Table") )
		.SetGroup(WorkspaceMenuCategory.ToSharedRef())
		.SetIcon(FSlateIcon("EditorStyle", "LevelEditor.Tabs.Details"));

	InTabManager->RegisterTabSpawner( AssetBrowserTabId, FOnSpawnTab::CreateSP(this, &FProxyTableEditor::SpawnAssetBrowserTab) )
		.SetDisplayName( LOCTEXT("AssetBrowserTab", "Asset Browser") )
		.SetGroup(WorkspaceMenuCategory.ToSharedRef())
		.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "ContentBrowser.AssetTreeFolderOpen"));
}

void FProxyTableEditor::UnregisterTabSpawners(const TSharedRef<class FTabManager>& InTabManager)
{
	FAssetEditorToolkit::UnregisterTabSpawners(InTabManager);

	InTabManager->UnregisterTabSpawner( AssetBrowserTabId );
	InTabManager->UnregisterTabSpawner( TableTabId );
	InTabManager->UnregisterTabSpawner( PropertiesTabId );
}

const FName FProxyTableEditor::ProxyEditorAppIdentifier( TEXT( "ProxyEditorApp" ) );

FProxyTableEditor::~FProxyTableEditor()
{
	ClearSelectedRows();
	
	GEditor->GetEditorSubsystem<UImportSubsystem>()->OnAssetPostImport.RemoveAll(this);
	FCoreUObjectDelegates::OnObjectsReplaced.RemoveAll(this);
	FCoreUObjectDelegates::OnObjectTransacted.RemoveAll(this);
	
	DetailsView.Reset();
}

void FProxyTableEditor::RegisterToolbar()
{
	UToolMenus* ToolMenus = UToolMenus::Get();
	UToolMenu* ToolBar;
	FName ParentName;
	const FName MenuName = GetToolMenuToolbarName(ParentName);
	if (ToolMenus->IsMenuRegistered(MenuName))
	{
		ToolBar = ToolMenus->ExtendMenu(MenuName);
	}
	else
	{
		ToolBar = UToolMenus::Get()->RegisterMenu(MenuName, ParentName, EMultiBoxType::ToolBar);
	}

	const FProxyTableEditorCommands& Commands = FProxyTableEditorCommands::Get();
	FToolMenuInsert InsertAfterAssetSection("Asset", EToolMenuInsertType::After);
	{
		FToolMenuSection& Section = ToolBar->AddSection("Proxy Table", TAttribute<FText>(), InsertAfterAssetSection);
		Section.AddEntry(FToolMenuEntry::InitToolBarButton(
			Commands.EditTableSettings,
			TAttribute<FText>(),
			TAttribute<FText>(),
			FSlateIcon("EditorStyle", "FullBlueprintEditor.EditGlobalOptions")));
	}

}

void FProxyTableEditor::BindCommands()
{
	const FProxyTableEditorCommands& Commands = FProxyTableEditorCommands::Get();

	ToolkitCommands->MapAction(
		Commands.EditTableSettings,
		FExecuteAction::CreateSP(this, &FProxyTableEditor::ClearSelectedRows));

	ToolkitCommands->MapAction(
		FGenericCommands::Get().Copy,
		FExecuteAction::CreateSP(this, &FProxyTableEditor::CopySelectedRows),
		FCanExecuteAction::CreateSP(this, &FProxyTableEditor::HasSelectedRows));

	ToolkitCommands->MapAction(
		FGenericCommands::Get().Paste,
		FExecuteAction::CreateSP(this, &FProxyTableEditor::PasteRows),
		FCanExecuteAction::CreateSP(this, &FProxyTableEditor::CanPasteRows));

	ToolkitCommands->MapAction(
		FGenericCommands::Get().Delete,
		FExecuteAction::CreateSP(this, &FProxyTableEditor::DeleteSelectedRows),
		FCanExecuteAction::CreateSP(this, &FProxyTableEditor::HasSelectedRows));

	ToolkitCommands->MapAction(
		FGenericCommands::Get().Cut,
		FExecuteAction::CreateSP(this, &FProxyTableEditor::CutSelectedRows),
		FCanExecuteAction::CreateSP(this, &FProxyTableEditor::HasSelectedRows));

	ToolkitCommands->MapAction(
		FGenericCommands::Get().Duplicate,
		FExecuteAction::CreateSP(this, &FProxyTableEditor::DuplicateSelectedRows),
		FCanExecuteAction::CreateSP(this, &FProxyTableEditor::HasSelectedRows));

	ToolkitCommands->MapAction(
		Commands.OverrideRow,
		FExecuteAction::CreateSP(this, &FProxyTableEditor::OverrideSelectedRows),
		FCanExecuteAction::CreateSP(this, &FProxyTableEditor::CanOverrideSelection));

	ToolkitCommands->MapAction(
		Commands.RemoveOverride,
		FExecuteAction::CreateSP(this, &FProxyTableEditor::RemoveOverrideOnSelectedRows),
		FCanExecuteAction::CreateSP(this, &FProxyTableEditor::CanRemoveOverrideSelection));

	ToolkitCommands->MapAction(
		Commands.AddGroup,
		FExecuteAction::CreateSP(this, &FProxyTableEditor::AddGroup));
}

void FProxyTableEditor::InitEditor( const EToolkitMode::Type Mode, const TSharedPtr< class IToolkitHost >& InitToolkitHost, const TArray<UObject*>& ObjectsToEdit, FGetDetailsViewObjects GetDetailsViewObjects )
{
	EditingObjects = ObjectsToEdit;
	FCoreUObjectDelegates::OnObjectsReplaced.AddSP(this, &FProxyTableEditor::OnObjectsReplaced);
	FCoreUObjectDelegates::OnObjectTransacted.AddSP(this, &FProxyTableEditor::OnObjectTransacted);

	FPropertyEditorModule& PropertyEditorModule = FModuleManager::GetModuleChecked<FPropertyEditorModule>( "PropertyEditor" );
	FDetailsViewArgs DetailsViewArgs;
	DetailsViewArgs.NotifyHook = this;
	DetailsViewArgs.NameAreaSettings = FDetailsViewArgs::HideNameArea;
	DetailsView = PropertyEditorModule.CreateDetailView( DetailsViewArgs );

	// Disable property editing when any selected row is inherited (read-only).
	DetailsView->SetIsPropertyEditingEnabledDelegate(
		FIsPropertyEditingEnabled::CreateLambda([this]() -> bool
		{
			UProxyTable* EditingTable = EditingObjects.IsEmpty() ? nullptr : Cast<UProxyTable>(EditingObjects[0]);
			if (!EditingTable)
			{
				return false;
			}
			for (const TObjectPtr<UProxyRowDetails>& Row : SelectedRows)
			{
				if (Row && Row->ProxyTable != EditingTable)
				{
					return false;
				}
			}
			return true;
		}));

	// This is where we bumped layout version for this editor toolkit.
	const TSharedRef<FTabManager::FLayout> StandaloneDefaultLayout = FTabManager::NewLayout( "Standalone_ProxyTableEditor_Layout_v3" )
	->AddArea
	(
		FTabManager::NewPrimaryArea() ->SetOrientation(Orient_Vertical)
		->Split
		(
			FTabManager::NewSplitter()
			->Split
			(
				FTabManager::NewStack()
				->SetSizeCoefficient(0.7f)
				->AddTab( TableTabId, ETabState::OpenedTab )
			)
			->Split
			(
				// Right column: Properties on top, Asset Browser underneath.
				FTabManager::NewSplitter()
				->SetOrientation(Orient_Vertical)
				->SetSizeCoefficient(0.3f)
				->Split
				(
					FTabManager::NewStack()
					->SetSizeCoefficient(0.5f)
					->AddTab( PropertiesTabId, ETabState::OpenedTab )
				)
				->Split
				(
					FTabManager::NewStack()
					->SetSizeCoefficient(0.5f)
					->AddTab( AssetBrowserTabId, ETabState::OpenedTab )
				)
			)
		)
	);

	const bool bCreateDefaultStandaloneMenu = true;
	const bool bCreateDefaultToolbar = true;
	FAssetEditorToolkit::InitAssetEditor( Mode, InitToolkitHost, FProxyTableEditor::ProxyEditorAppIdentifier, StandaloneDefaultLayout, bCreateDefaultStandaloneMenu, bCreateDefaultToolbar, ObjectsToEdit );

	BindCommands();
	RegenerateMenusAndToolbars();
	RegisterToolbar();

	SelectRootProperties();
}

FName FProxyTableEditor::GetToolkitFName() const
{
	return ToolkitFName;
}

FText FProxyTableEditor::GetBaseToolkitName() const
{
	return LOCTEXT("AppLabel", "Proxy Table Editor");
}

void FProxyTableEditor::PostUndo(bool bSuccess)
{
	// UpdateTableRows automatically snapshots and restores selection by GUID on rebuild.
	UpdateTableRows(/*bForceRebuild=*/true);
}

void FProxyTableEditor::PostRedo(bool bSuccess)
{
	UpdateTableRows(/*bForceRebuild=*/true);
}

	
void FProxyTableEditor::NotifyPreChange(FProperty* PropertyAboutToChange)
{
}

void FProxyTableEditor::NotifyPostChange(const FPropertyChangedEvent& PropertyChangedEvent, FProperty* PropertyThatChanged)
{
	// Write property bag edits back to the underlying FProxyEntry immediately.
	// FInstancedPropertyBag inner-property edits may not fire OnObjectTransacted
	// for the owning UProxyRowDetails, so this is the primary write-back path.
	for (const TObjectPtr<UProxyRowDetails>& RowDetails : SelectedRows)
	{
		WriteBackRowDetailsToEntry(RowDetails);
	}

	// Don't force-rebuild: the table shape hasn't changed.
	UpdateTableRows();

	// Rebuild the asset picker when any root property changes so filter modifications
	// (e.g. changing the Skeleton inside an AssetBrowserFilter entry) take effect immediately.
	if (AssetBrowserContainer.IsValid())
	{
		AssetBrowserContainer->SetContent(BuildAssetBrowserContent());
	}
}

	
FText FProxyTableEditor::GetToolkitName() const
{
	const auto& EditingObjs = GetEditingObjects();

	check( EditingObjs.Num() > 0 );

	FFormatNamedArguments Args;
	Args.Add( TEXT("ToolkitName"), GetBaseToolkitName() );

	if( EditingObjs.Num() == 1 )
	{
		const UObject* EditingObject = EditingObjs[ 0 ];
		return FText::FromString(EditingObject->GetName());
	}
	else
	{
		UClass* SharedBaseClass = nullptr;
		for( int32 x = 0; x < EditingObjs.Num(); ++x )
		{
			UObject* Obj = EditingObjs[ x ];
			check( Obj );

			UClass* ObjClass = Cast<UClass>(Obj);
			if (ObjClass == nullptr)
			{
				ObjClass = Obj->GetClass();
			}
			check( ObjClass );

			// Initialize with the class of the first object we encounter.
			if( SharedBaseClass == nullptr )
			{
				SharedBaseClass = ObjClass;
			}

			// If we've encountered an object that's not a subclass of the current best baseclass,
			// climb up a step in the class hierarchy.
			while( !ObjClass->IsChildOf( SharedBaseClass ) )
			{
				SharedBaseClass = SharedBaseClass->GetSuperClass();
			}
		}

		check(SharedBaseClass);

		Args.Add( TEXT("NumberOfObjects"), EditingObjs.Num() );
		Args.Add( TEXT("ClassName"), FText::FromString( SharedBaseClass->GetName() ) );
		return FText::Format( LOCTEXT("ToolkitTitle_EditingMultiple", "{NumberOfObjects} {ClassName} - {ToolkitName}"), Args );
	}
}

FText FProxyTableEditor::GetToolkitToolTipText() const
{
	const auto& EditingObjs = GetEditingObjects();

	check( EditingObjs.Num() > 0 );

	FFormatNamedArguments Args;
	Args.Add( TEXT("ToolkitName"), GetBaseToolkitName() );

	if( EditingObjs.Num() == 1 )
	{
		const UObject* EditingObject = EditingObjs[ 0 ];
		return FAssetEditorToolkit::GetToolTipTextForObject(EditingObject);
	}
	else
	{
		UClass* SharedBaseClass = nullptr;
		for( int32 x = 0; x < EditingObjs.Num(); ++x )
		{
			UObject* Obj = EditingObjs[ x ];
			check( Obj );

			UClass* ObjClass = Cast<UClass>(Obj);
			if (ObjClass == nullptr)
			{
				ObjClass = Obj->GetClass();
			}
			check( ObjClass );

			// Initialize with the class of the first object we encounter.
			if( SharedBaseClass == nullptr )
			{
				SharedBaseClass = ObjClass;
			}

			// If we've encountered an object that's not a subclass of the current best baseclass,
			// climb up a step in the class hierarchy.
			while( !ObjClass->IsChildOf( SharedBaseClass ) )
			{
				SharedBaseClass = SharedBaseClass->GetSuperClass();
			}
		}

		check(SharedBaseClass);

		Args.Add( TEXT("NumberOfObjects"), EditingObjs.Num() );
		Args.Add( TEXT("ClassName"), FText::FromString( SharedBaseClass->GetName() ) );
		return FText::Format( LOCTEXT("ToolkitTitle_EditingMultipleToolTip", "{NumberOfObjects} {ClassName} - {ToolkitName}"), Args );
	}
}

FLinearColor FProxyTableEditor::GetWorldCentricTabColorScale() const
{
	return FLinearColor( 0.5f, 0.0f, 0.0f, 0.5f );
}

void FProxyTableEditor::SetPropertyVisibilityDelegate(FIsPropertyVisible InVisibilityDelegate)
{
	DetailsView->SetIsPropertyVisibleDelegate(InVisibilityDelegate);
	DetailsView->ForceRefresh();
}

void FProxyTableEditor::SetPropertyEditingEnabledDelegate(FIsPropertyEditingEnabled InPropertyEditingDelegate)
{
	DetailsView->SetIsPropertyEditingEnabledDelegate(InPropertyEditingDelegate);
	DetailsView->ForceRefresh();
}

TSharedRef<SDockTab> FProxyTableEditor::SpawnPropertiesTab( const FSpawnTabArgs& Args )
{
	check( Args.GetTabId() == PropertiesTabId );

	return SNew(SDockTab)
		.Label( LOCTEXT("GenericDetailsTitle", "Details") )
		.TabColorScale( GetTabColorScale() )
		.OnCanCloseTab_Lambda([]() { return false; })
		[
			DetailsView.ToSharedRef()
		];
}

TSharedRef<SDockTab> FProxyTableEditor::SpawnAssetBrowserTab( const FSpawnTabArgs& Args )
{
	check( Args.GetTabId() == AssetBrowserTabId );

	// Container so NotifyPostChange can swap the asset picker out when Skeleton changes —
	// the picker itself doesn't have a stable "set filter" we can poke without recreating.
	SAssignNew(AssetBrowserContainer, SBox)
		[
			BuildAssetBrowserContent()
		];

	return SNew(SDockTab)
		.Label( LOCTEXT("AssetBrowserTitle", "Asset Browser") )
		.TabColorScale( GetTabColorScale() )
		[
			AssetBrowserContainer.ToSharedRef()
		];
}

TSharedRef<SWidget> FProxyTableEditor::BuildAssetBrowserContent()
{
	FAssetPickerConfig Config;
	Config.SelectionMode = ESelectionMode::Multi;
	Config.bAllowDragging = true;
	Config.bCanShowDevelopersFolder = true;
	Config.bAddFilterUI = true;
	Config.bAllowNullSelection = false;
	Config.bShowPathInColumnView = true;
	Config.bShowTypeInColumnView = true;
	Config.InitialAssetViewType = EAssetViewType::Column;
	Config.SaveSettingsName = TEXT("ProxyTableAssetBrowser");
	Config.Filter.bRecursiveClasses = true;

	// Populate class filters and per-asset filtering from all AssetBrowserFilters entries.
	UProxyTable* Table = GetProxyTable();
	if (Table)
	{
		for (const FInstancedStruct& FilterStruct : Table->AssetBrowserFilters)
		{
			if (const FAssetBrowserFilterBase* Filter = FilterStruct.GetPtr<FAssetBrowserFilterBase>())
			{
				Filter->GetAllowedClassPaths(Config.Filter.ClassPaths);
			}
		}
	}

	// Build asset reference filter to restrict the picker to assets referenceable
	// by the proxy table's plugin (based on the plugin dependency graph).
	TSharedPtr<IAssetReferenceFilter> AssetReferenceFilter;
	if (Table)
	{
		FAssetReferenceFilterContext Context;
		Context.AddReferencingAsset(Table);
		AssetReferenceFilter = GEditor->MakeAssetReferenceFilter(Context);
	}

	TWeakObjectPtr<UProxyTable> WeakTable(Table);
	Config.OnShouldFilterAsset = FOnShouldFilterAsset::CreateLambda(
		[WeakTable, AssetReferenceFilter](const FAssetData& AssetData) -> bool
		{
			// Plugin dependency filter — hide assets the proxy table cannot reference.
			if (AssetReferenceFilter && !AssetReferenceFilter->PassesFilter(AssetData))
			{
				return true;
			}

			const UProxyTable* InnerTable = WeakTable.Get();
			if (!InnerTable)
			{
				return false;
			}
			for (const FInstancedStruct& FilterStruct : InnerTable->AssetBrowserFilters)
			{
				if (const FAssetBrowserFilterBase* Filter = FilterStruct.GetPtr<FAssetBrowserFilterBase>())
				{
					if (Filter->ShouldFilterAsset(AssetData))
					{
						return true;
					}
				}
			}
			return false;
		});

	// Double-click opens the asset in its native editor (Persona for an anim).
	Config.OnAssetDoubleClicked = FOnAssetDoubleClicked::CreateLambda(
		[](const FAssetData& AssetData)
		{
			if (UObject* Asset = AssetData.GetAsset())
			{
				GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OpenEditorForAsset(Asset);
			}
		});

	FContentBrowserModule& ContentBrowserModule = FModuleManager::LoadModuleChecked<FContentBrowserModule>(TEXT("ContentBrowser"));
	return ContentBrowserModule.Get().CreateAssetPicker(Config);
}

TSharedRef<ITableRow> FProxyTableEditor::GenerateTableRow(TSharedPtr<FProxyTableRow> InItem, const TSharedRef<STableViewBase>& OwnerTable)
{
	if (InItem->RowIndex == SProxyTableRow::SpecialIndex_InheritedFrom)
	{
		return SNew(STableRow<TSharedRef<FProxyTableRow>>, OwnerTable)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(STextBlock)
					.Text(InItem->Children.Num() > 0 ?  LOCTEXT("Inherited from ", "Inherited from ") : LOCTEXT("No rows inherited from ", "No rows inherited from ") )
			]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(SHyperlink)
					.Text_Lambda([InItem]()
					{
						UProxyTable* PT = InItem->ProxyTable.Get();
						return PT ? FText::FromString(PT->GetName()) : FText::GetEmpty();
					})
					.OnNavigate_Lambda([InItem]()
					{
						if (UProxyTable* PT = InItem->ProxyTable.Get())
						{
							AssetViewUtils::OpenEditorForAsset(PT);
						}
					})
			]
		];
	}
	else if (InItem->Kind == FProxyTableEditor::ERowKind::GroupHeader)
	{
		return SNew(SProxyGroupHeaderRow, OwnerTable)
			.Entry(InItem).Editor(this);
	}
	else if (InItem->Kind == FProxyTableEditor::ERowKind::InheritedGroupHeader)
	{
		return SNew(STableRow<TSharedRef<FProxyTableRow>>, OwnerTable)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(4, 0)
			[
				SNew(STextBlock)
				.Text(FText::FromString(InItem->GroupName))
				.Font(FAppStyle::Get().GetFontStyle("NormalFontBold"))
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8, 0)
			[
				SNew(STextBlock)
				.Text(FText::Format(LOCTEXT("InheritedGroupCount", "({0})"), FText::AsNumber(InItem->Children.Num())))
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			]
		];
	}
	else
	{
		return SNew(SProxyTableRow, OwnerTable)

			.Entry(InItem).Editor(this);
	}
}

void FProxyTableEditor::SelectRootProperties()
{
	if( DetailsView.IsValid() )
	{
		// Make sure details window is pointing to our object
		DetailsView->SetObjects( EditingObjects );
	}
}

class FProxyTableClipboardFactory : public FCustomizableTextObjectFactory
{
public:
	FProxyTableClipboardFactory()
		: FCustomizableTextObjectFactory(GWarn)
		, ClipboardContent(nullptr)
	{
	}

	UProxyTable* ClipboardContent;

protected:
	virtual bool CanCreateClass(UClass* InObjectClass, bool& bOmitSubObjs) const override
	{
		return InObjectClass->IsChildOf(UProxyTable::StaticClass());
	}

	virtual void ProcessConstructedObject(UObject* CreatedObject) override
	{
		if (CreatedObject->IsA<UProxyTable>())
		{
			ClipboardContent = CastChecked<UProxyTable>(CreatedObject);
		}
	}
};

bool FProxyTableEditor::HasSelectedRows() const
{
	// Hand-rolled early-out; called from Slate menu enable-state polling, so we avoid the
	// TArray allocation that GetSelectedRowIndicesInCurrentTable would incur per frame.
	if (EditingObjects.IsEmpty())
	{
		return false;
	}

	for (const TObjectPtr<UProxyRowDetails>& Selection : SelectedRows)
	{
		if (Selection && Selection->ProxyTable == EditingObjects[0]
			&& Selection->ProxyTable->Entries.IsValidIndex(Selection->Row))
		{
			return true;
		}
	}
	return false;
}

TArray<int32> FProxyTableEditor::GetSelectedRowIndicesInCurrentTable() const
{
	TArray<int32> RowIndices;
	if (EditingObjects.IsEmpty())
	{
		return RowIndices;
	}

	UProxyTable* Table = Cast<UProxyTable>(EditingObjects[0]);
	if (!Table)
	{
		return RowIndices;
	}

	RowIndices.Reserve(SelectedRows.Num());
	for (const TObjectPtr<UProxyRowDetails>& Selection : SelectedRows)
	{
		if (Selection && Selection->ProxyTable == Table
			&& Table->Entries.IsValidIndex(Selection->Row))
		{
			RowIndices.AddUnique(Selection->Row);
		}
	}
	RowIndices.Sort();
	return RowIndices;
}

void FProxyTableEditor::CopySelectedRows()
{
	UProxyTable* SourceTable = Cast<UProxyTable>(EditingObjects[0]);
	if (!SourceTable)
	{
		return;
	}

	const TArray<int32> RowIndices = GetSelectedRowIndicesInCurrentTable();
	if (RowIndices.IsEmpty())
	{
		return;
	}

	UProxyTable* CopyData = NewObject<UProxyTable>(GetTransientPackage());
	CopyData->Entries.Reserve(RowIndices.Num());
	for (int32 RowIndex : RowIndices)
	{
		CopyData->Entries.Add(SourceTable->Entries[RowIndex]);
	}

	UnMarkAllObjects(EObjectMark(OBJECTMARK_TagExp | OBJECTMARK_TagImp));

	FStringOutputDevice Archive;
	const FExportObjectInnerContext Context;
	UExporter::ExportToOutputDevice(&Context, CopyData, nullptr, Archive,
		TEXT("copy"), 0,
		PPF_ExportsNotFullyQualified | PPF_Copy | PPF_Delimited,
		false, CopyData->GetOuter());
	FPlatformApplicationMisc::ClipboardCopy(*Archive);
}

bool FProxyTableEditor::CanPasteRows() const
{
	FString ClipboardText;
	FPlatformApplicationMisc::ClipboardPaste(ClipboardText);

	// Avoid re-parsing the clipboard on every Slate tick — only update when the content changes.
	const uint32 NewHash = GetTypeHash(ClipboardText);
	if (NewHash == CachedClipboardHash)
	{
		return bCachedCanPaste;
	}
	CachedClipboardHash = NewHash;

	FProxyTableClipboardFactory Factory;
	bCachedCanPaste = Factory.CanCreateObjectsFromText(ClipboardText);
	return bCachedCanPaste;
}

void FProxyTableEditor::PasteRows()
{
	FString ClipboardText;
	FPlatformApplicationMisc::ClipboardPaste(ClipboardText);

	FProxyTableClipboardFactory Factory;
	if (!Factory.CanCreateObjectsFromText(ClipboardText))
	{
		return;
	}

	Factory.ProcessBuffer(GetTransientPackage(), RF_Transactional, ClipboardText);
	UProxyTable* PastedContent = Factory.ClipboardContent;
	if (!PastedContent || PastedContent->Entries.IsEmpty())
	{
		return;
	}

	UProxyTable* TargetTable = Cast<UProxyTable>(EditingObjects[0]);
	if (!TargetTable)
	{
		return;
	}

	// Insert after the last selected row, or at the end if nothing is selected.
	// Pasted entries carry the original UProxyAsset references (and thus GUIDs) from the
	// source. This is by design — the GUID is the Proxy asset's identity, not the entry's.
	const TArray<int32> SelectedIndices = GetSelectedRowIndicesInCurrentTable();
	const int32 InsertIndex = SelectedIndices.IsEmpty()
		? TargetTable->Entries.Num()
		: SelectedIndices.Last() + 1;

	const FScopedTransaction Transaction(LOCTEXT("Paste Proxy Rows", "Paste Proxy Rows"));
	TargetTable->Modify(true);
	const int32 PastedCount = PastedContent->Entries.Num();
	TargetTable->Entries.Insert(PastedContent->Entries, InsertIndex);
	TargetTable->PostEditChange();

	UpdateTableRows();
	SelectInsertedRange(InsertIndex, PastedCount);
}

void FProxyTableEditor::CutSelectedRows()
{
	const FScopedTransaction Transaction(LOCTEXT("Cut Proxy Rows", "Cut Proxy Rows"));
	CopySelectedRows();
	DeleteSelectedRowsInternal();
}

void FProxyTableEditor::DuplicateSelectedRows()
{
	UProxyTable* Table = Cast<UProxyTable>(EditingObjects[0]);
	if (!Table)
	{
		return;
	}

	const TArray<int32> RowIndices = GetSelectedRowIndicesInCurrentTable();
	if (RowIndices.IsEmpty())
	{
		return;
	}

	// Snapshot entries before insertion (insertion would shift later indices).
	// Note: duplicated entries share the same UProxyAsset reference (and therefore GUID)
	// as the originals. The GUID is the Proxy asset's identity — the user is expected to
	// reassign the Proxy on the duplicate. Two entries with the same GUID in one table
	// is harmless in the editor but means the second is unreachable at runtime.
	TArray<FProxyEntry> EntriesToInsert;
	EntriesToInsert.Reserve(RowIndices.Num());
	for (int32 RowIndex : RowIndices)
	{
		EntriesToInsert.Add(Table->Entries[RowIndex]);
	}

	const int32 InsertIndex = RowIndices.Last() + 1;

	const FScopedTransaction Transaction(LOCTEXT("Duplicate Proxy Rows", "Duplicate Proxy Rows"));
	Table->Modify(true);
	const int32 DuplicatedCount = EntriesToInsert.Num();
	Table->Entries.Insert(EntriesToInsert, InsertIndex);
	Table->PostEditChange();

	UpdateTableRows();
	SelectInsertedRange(InsertIndex, DuplicatedCount);
}

void FProxyTableEditor::OverrideSelectedRows()
{
	if (!TableView.IsValid())
	{
		return;
	}

	UProxyTable* EditingTable = Cast<UProxyTable>(EditingObjects[0]);
	if (!EditingTable)
	{
		return;
	}

	TArray<TSharedPtr<FProxyTableRow>> Selected;
	TableView->GetSelectedItems(Selected);

	// Snapshot the inherited FProxyEntry values to copy before any mutation, so RowIndex
	// references stay valid throughout the loop.
	TArray<FProxyEntry> EntriesToAppend;
	TArray<FGuid> NewlyOverriddenGuids;
	for (const TSharedPtr<FProxyTableRow>& SelectedRow : Selected)
	{
		if (!SelectedRow.IsValid() || SelectedRow->Kind != ERowKind::InheritedReadOnly)
		{
			continue;
		}
		UProxyTable* InheritedTable = SelectedRow->ProxyTable.Get();
		if (!InheritedTable || !InheritedTable->Entries.IsValidIndex(SelectedRow->RowIndex))
		{
			continue;
		}
		EntriesToAppend.Add(InheritedTable->Entries[SelectedRow->RowIndex]);
		NewlyOverriddenGuids.AddUnique(InheritedTable->Entries[SelectedRow->RowIndex].GetGuid());
	}

	if (EntriesToAppend.IsEmpty())
	{
		return;
	}

	{
		const FScopedTransaction Transaction(LOCTEXT("Override Proxy Rows", "Override Proxy Rows"));
		EditingTable->Modify(true);
		EditingTable->Entries.Append(MoveTemp(EntriesToAppend));
		EditingTable->PostEditChange();
	}

	UpdateTableRows();
	SelectByGuids(NewlyOverriddenGuids);
}

void FProxyTableEditor::RemoveOverrideOnSelectedRows()
{
	if (!TableView.IsValid())
	{
		return;
	}

	UProxyTable* EditingTable = Cast<UProxyTable>(EditingObjects[0]);
	if (!EditingTable)
	{
		return;
	}

	TArray<TSharedPtr<FProxyTableRow>> Selected;
	TableView->GetSelectedItems(Selected);

	// Collect the GUIDs to revert. For InheritedOverridden rows, the row points at the Own override
	// entry; its GUID matches the inherited slot we'll fall back to after removal.
	TArray<FGuid> GuidsToRemove;
	for (const TSharedPtr<FProxyTableRow>& SelectedRow : Selected)
	{
		if (!SelectedRow.IsValid() || SelectedRow->Kind != ERowKind::InheritedOverridden)
		{
			continue;
		}
		UProxyTable* SelectedTable = SelectedRow->ProxyTable.Get();
		if (!SelectedTable || !SelectedTable->Entries.IsValidIndex(SelectedRow->RowIndex))
		{
			continue;
		}
		GuidsToRemove.AddUnique(SelectedTable->Entries[SelectedRow->RowIndex].GetGuid());
	}

	if (GuidsToRemove.IsEmpty())
	{
		return;
	}

	{
		const FScopedTransaction Transaction(LOCTEXT("Remove Proxy Row Overrides", "Remove Proxy Row Overrides"));
		EditingTable->Modify(true);
		EditingTable->Entries.RemoveAll([&GuidsToRemove](const FProxyEntry& Entry)
		{
			return GuidsToRemove.Contains(Entry.GetGuid());
		});
		EditingTable->PostEditChange();
	}

	UpdateTableRows();
	// After removal these GUIDs render as InheritedReadOnly rows in the same slots — reselect them.
	SelectByGuids(GuidsToRemove);
}

bool FProxyTableEditor::CanOverrideSelection() const
{
	if (!TableView.IsValid())
	{
		return false;
	}
	TArray<TSharedPtr<FProxyTableRow>> Selected;
	TableView->GetSelectedItems(Selected);
	for (const TSharedPtr<FProxyTableRow>& SelectedRow : Selected)
	{
		if (SelectedRow.IsValid() && SelectedRow->Kind == ERowKind::InheritedReadOnly)
		{
			return true;
		}
	}
	return false;
}

bool FProxyTableEditor::CanRemoveOverrideSelection() const
{
	if (!TableView.IsValid())
	{
		return false;
	}
	TArray<TSharedPtr<FProxyTableRow>> Selected;
	TableView->GetSelectedItems(Selected);
	for (const TSharedPtr<FProxyTableRow>& SelectedRow : Selected)
	{
		if (SelectedRow.IsValid() && SelectedRow->Kind == ERowKind::InheritedOverridden)
		{
			return true;
		}
	}
	return false;
}

void FProxyTableEditor::AddGroup()
{
	UProxyTable* Table = GetProxyTable();
	if (!Table)
	{
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("AddGroup", "Add Group"));
	Table->Modify(true);
	FProxyTableGroup& NewGroup = Table->Groups.AddDefaulted_GetRef();
	NewGroup.GroupId = FGuid::NewGuid();

	// Capture the GroupId before any call that could reallocate the Groups array.
	const FGuid NewGroupId = NewGroup.GroupId;

	// Generate a unique group name.
	FString CandidateName = TEXT("New Group");
	int32 Suffix = 2;
	auto NameExists = [&Table](const FString& Name)
	{
		for (const FProxyTableGroup& Group : Table->Groups)
		{
			if (&Group != &Table->Groups.Last() && Group.GroupName == Name)
			{
				return true;
			}
		}
		return false;
	};
	while (NameExists(CandidateName))
	{
		CandidateName = FString::Printf(TEXT("New Group %d"), Suffix++);
	}
	NewGroup.GroupName = CandidateName;
	Table->PostEditChange();
	UpdateTableRows(/*bForceRebuild=*/true);

	// Select the newly created group header.
	for (const TSharedPtr<FProxyTableRow>& TableRow : TableRows)
	{
		if (TableRow->Kind == ERowKind::GroupHeader && TableRow->GroupId == NewGroupId)
		{
			if (TableView.IsValid())
			{
				TableView->SetItemSelection(TableRow, true, ESelectInfo::Direct);
			}
			break;
		}
	}
}

void FProxyTableEditor::DeleteSelectedGroup()
{
	const int32 GroupIdx = GetSelectedGroupIndex();
	if (GroupIdx == INDEX_NONE)
	{
		return;
	}

	UProxyTable* Table = GetProxyTable();
	if (!Table || !Table->Groups.IsValidIndex(GroupIdx))
	{
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("DeleteGroup", "Delete Group"));
	Table->Modify(true);
	Table->Groups.RemoveAt(GroupIdx);
	Table->PostEditChange();
	UpdateTableRows(/*bForceRebuild=*/true);
}

void FProxyTableEditor::RenameGroup(int32 GroupIndex, const FString& NewName)
{
	UProxyTable* Table = GetProxyTable();
	if (!Table || !Table->Groups.IsValidIndex(GroupIndex))
	{
		return;
	}
	if (Table->Groups[GroupIndex].GroupName == NewName)
	{
		return;
	}

	// Ensure uniqueness to avoid aliasing expansion/selection state keyed by name.
	FString UniqueName = NewName;
	int32 Suffix = 2;
	auto NameExistsElsewhere = [&Table, GroupIndex](const FString& Name)
	{
		for (int32 OtherIndex = 0; OtherIndex < Table->Groups.Num(); ++OtherIndex)
		{
			if (OtherIndex != GroupIndex && Table->Groups[OtherIndex].GroupName == Name)
			{
				return true;
			}
		}
		return false;
	};
	while (NameExistsElsewhere(UniqueName))
	{
		UniqueName = FString::Printf(TEXT("%s %d"), *NewName, Suffix++);
	}

	const FScopedTransaction Transaction(LOCTEXT("RenameGroup", "Rename Group"));
	Table->Modify(true);
	Table->Groups[GroupIndex].GroupName = UniqueName;
	Table->PostEditChange();
	UpdateTableRows(/*bForceRebuild=*/true);
}

void FProxyTableEditor::MoveRowsToGroup(TConstArrayView<FGuid> RowGuids, int32 TargetGroupIndex, int32 InsertPosition)
{
	UProxyTable* Table = GetProxyTable();
	if (!Table || !Table->Groups.IsValidIndex(TargetGroupIndex))
	{
		return;
	}

	// Count how many of the moved GUIDs sit before InsertPosition in the target group
	// so we can adjust after removal (same logic as array-move index adjustment).
	int32 AdjustedInsertPosition = InsertPosition;
	if (AdjustedInsertPosition != INDEX_NONE)
	{
		TSet<FGuid> MovedSet;
		MovedSet.Reserve(RowGuids.Num());
		for (const FGuid& Guid : RowGuids)
		{
			MovedSet.Add(Guid);
		}

		const TArray<FGuid>& TargetGuids = Table->Groups[TargetGroupIndex].RowGuids;
		for (int32 i = 0; i < FMath::Min(AdjustedInsertPosition, TargetGuids.Num()); ++i)
		{
			if (MovedSet.Contains(TargetGuids[i]))
			{
				AdjustedInsertPosition--;
			}
		}
	}

	// Remove from any existing group first.
	RemoveRowsFromGroups(RowGuids);

	// Insert into target group.
	FProxyTableGroup& TargetGroup = Table->Groups[TargetGroupIndex];
	if (AdjustedInsertPosition == INDEX_NONE || AdjustedInsertPosition >= TargetGroup.RowGuids.Num())
	{
		for (const FGuid& Guid : RowGuids)
		{
			TargetGroup.RowGuids.Add(Guid);
		}
	}
	else
	{
		const int32 ClampedPos = FMath::Max(0, AdjustedInsertPosition);
		for (int32 i = 0; i < RowGuids.Num(); ++i)
		{
			TargetGroup.RowGuids.Insert(RowGuids[i], ClampedPos + i);
		}
	}
}

void FProxyTableEditor::RemoveRowsFromGroups(TConstArrayView<FGuid> RowGuids)
{
	UProxyTable* Table = GetProxyTable();
	if (!Table)
	{
		return;
	}

	TSet<FGuid> GuidsToRemove;
	GuidsToRemove.Reserve(RowGuids.Num());
	for (const FGuid& Guid : RowGuids)
	{
		GuidsToRemove.Add(Guid);
	}

	for (FProxyTableGroup& Group : Table->Groups)
	{
		Group.RowGuids.RemoveAll([&GuidsToRemove](const FGuid& Guid) { return GuidsToRemove.Contains(Guid); });
	}
}

int32 FProxyTableEditor::GetSelectedGroupIndex() const
{
	if (!TableView.IsValid())
	{
		return INDEX_NONE;
	}

	TArray<TSharedPtr<FProxyTableRow>> Selected;
	TableView->GetSelectedItems(Selected);
	for (const TSharedPtr<FProxyTableRow>& SelectedRow : Selected)
	{
		if (SelectedRow.IsValid() && SelectedRow->Kind == ERowKind::GroupHeader)
		{
			return SelectedRow->GroupIndex;
		}
	}
	return INDEX_NONE;
}

void FProxyTableEditor::DeleteSelectedRows()
{
	const FScopedTransaction Transaction(LOCTEXT("Delete Row Transaction", "Delete Row"));
	DeleteSelectedRowsInternal();
}

void FProxyTableEditor::DeleteSelectedRowsInternal()
{
	UProxyTable* ProxyTable = Cast<UProxyTable>(EditingObjects[0]);

	// GetSelectedRowIndicesInCurrentTable already filters inherited rows (read-only here)
	// and returns indices sorted ascending — iterate in reverse so earlier indices stay valid.
	const TArray<int32> RowsToDelete = GetSelectedRowIndicesInCurrentTable();
	if (RowsToDelete.IsEmpty())
	{
		return;
	}

	ProxyTable->Modify(true);

	// Collect GUIDs of deleted rows to clean up group membership.
	TSet<FGuid> DeletedGuids;
	DeletedGuids.Reserve(RowsToDelete.Num());
	for (int32 RowIndex : RowsToDelete)
	{
		DeletedGuids.Add(ProxyTable->Entries[RowIndex].GetGuid());
	}

	for (int32 i = RowsToDelete.Num() - 1; i >= 0; --i)
	{
		ProxyTable->Entries.RemoveAt(RowsToDelete[i]);
	}

	// Remove deleted GUIDs from all groups.
	for (FProxyTableGroup& Group : ProxyTable->Groups)
	{
		Group.RowGuids.RemoveAll([&DeletedGuids](const FGuid& Guid) { return DeletedGuids.Contains(Guid); });
	}

	ProxyTable->PostEditChange();

	ClearSelectedRows();
	UpdateTableRows();
}
	
	
void FProxyTableEditor::ClearSelectedRows() 
{
	for(UObject* SelectedRow : SelectedRows)
	{
		SelectedRow->RemoveFromRoot();
	}
	SelectedRows.SetNum(0);
	if (TableView.IsValid())
	{
		TableView->ClearSelection();
	}
	SelectRootProperties();
}
	
void FProxyTableEditor::SelectRow(TSharedPtr<FProxyTableRow> Row)
{
	if (!TableView.IsValid())
	{
		return;
	}

	if (!TableView->IsItemSelected(Row))
	{
		TableView->ClearSelection();
		TableView->SetItemSelection(Row, true, ESelectInfo::OnMouseClick);
	}
}

bool FProxyTableEditor::IsRowSelected(TSharedPtr<FProxyTableRow> Row) const
{
	return TableView.IsValid() && Row.IsValid() && TableView->IsItemSelected(Row);
}

void FProxyTableEditor::RefreshRowSelectionDetails()
{
	// Flat bag schema mirroring SChooserTableViewModel::RefreshRowSelectionDetails — one
	// top-level property per FProxyEntry field. Each property has the same name on every
	// UProxyRowDetails, which is what gives the details view native multi-edit support.
	FPropertyBagPropertyDesc ProxyDescription(FName("Proxy"), EPropertyBagPropertyType::Object, UProxyAsset::StaticClass());

	FPropertyBagPropertyDesc KeyDescription(FName("Key"), EPropertyBagPropertyType::Name);

	// Mirrors FProxyEntry::ValueStruct's UPROPERTY meta so the FInstancedStruct picker
	// only offers FObjectChooserBase descendants.
	FPropertyBagPropertyDesc ValueDescription(FName("Value"), EPropertyBagPropertyType::Struct, FInstancedStruct::StaticStruct());
	ValueDescription.MetaData.Emplace(FPropertyBagPropertyDescMetaData(FName("ExcludeBaseStruct"), FString()));
	ValueDescription.MetaData.Emplace(FPropertyBagPropertyDescMetaData(FName("BaseStruct"), TEXT("/Script/Chooser.ObjectChooserBase")));

	FPropertyBagPropertyDesc OutputDescription(FName("OutputStructData"),
		EPropertyBagContainerType::Array, EPropertyBagPropertyType::Struct, FProxyStructOutput::StaticStruct());

	FPropertyBagPropertyDesc CommentDescription(FName("Comment"), EPropertyBagPropertyType::String);

	const TArray<FPropertyBagPropertyDesc> Descriptors = {ProxyDescription, KeyDescription, ValueDescription, OutputDescription, CommentDescription};

	TArray<UObject*> DetailsObjects;
	DetailsObjects.Reserve(SelectedRows.Num());

	for (TObjectPtr<UProxyRowDetails>& Selection : SelectedRows)
	{
		if (!Selection)
		{
			continue;
		}

		UProxyTable* SourceTable = Selection->ProxyTable;
		Selection->Properties.Reset();
		if (SourceTable && SourceTable->Entries.IsValidIndex(Selection->Row))
		{
			Selection->Properties.AddProperties(Descriptors);
			FProxyEntry& Entry = SourceTable->Entries[Selection->Row];

			Selection->Properties.SetValueObject(FName("Proxy"), Entry.Proxy);
			Selection->Properties.SetValueName(FName("Key"), Entry.Key);
			Selection->Properties.SetValueStruct(
				FName("Value"),
				FConstStructView(FInstancedStruct::StaticStruct(), reinterpret_cast<const uint8*>(&Entry.ValueStruct)));

			// Populate the OutputStructData array element-by-element.
			TValueOrError<FPropertyBagArrayRef, EPropertyBagResult> ArrayResult =
				Selection->Properties.GetMutableArrayRef(FName("OutputStructData"));
			if (ArrayResult.IsValid())
			{
				FPropertyBagArrayRef ArrayRef = ArrayResult.GetValue();
				for (const FProxyStructOutput& Output : Entry.OutputStructData)
				{
					const int32 NewIndex = ArrayRef.AddValue();
					ArrayRef.SetValueStruct(NewIndex,
						FConstStructView(FProxyStructOutput::StaticStruct(), reinterpret_cast<const uint8*>(&Output)));
				}
			}

			Selection->Properties.SetValueString(FName("Comment"), Entry.Comment);

			DetailsObjects.Add(Selection.Get());
		}
	}

	if (DetailsView.IsValid())
	{
		if (DetailsObjects.IsEmpty())
		{
			DetailsView->SetObjects(EditingObjects);
		}
		else
		{
			DetailsView->SetObjects(DetailsObjects);
		}
	}
}

void FProxyTableEditor::SelectInsertedRange(int32 StartIndex, int32 Count)
{
	// StartIndex/Count refer to Entries indices (not TableRows indices), so delegate
	// to SelectByOwnRowIndices which walks the tree to find the matching visual rows.
	TArray<int32, TInlineAllocator<8>> OwnIndices;
	OwnIndices.Reserve(Count);
	for (int32 i = 0; i < Count; ++i)
	{
		OwnIndices.Add(StartIndex + i);
	}
	SelectByOwnRowIndices(OwnIndices);
}

void FProxyTableEditor::SelectByOwnRowIndices(TConstArrayView<int32> InOwnIndices)
{
	ClearSelectedRows();
	if (!TableView.IsValid() || InOwnIndices.IsEmpty() || EditingObjects.IsEmpty())
	{
		return;
	}
	UProxyTable* EditingTable = Cast<UProxyTable>(EditingObjects[0]);
	if (!EditingTable)
	{
		return;
	}

	TSet<int32> Wanted;
	Wanted.Reserve(InOwnIndices.Num());
	for (int32 OwnIndex : InOwnIndices)
	{
		Wanted.Add(OwnIndex);
	}

	auto TryMatchRow = [&](const TSharedPtr<FProxyTableRow>& InRow)
	{
		if (!InRow.IsValid() || InRow->RowIndex < 0) return;
		if (InRow->ProxyTable != EditingTable) return;
		if (Wanted.Contains(InRow->RowIndex))
		{
			TableView->SetItemSelection(InRow, true, ESelectInfo::Direct);
		}
	};

	for (const TSharedPtr<FProxyTableRow>& Row : TableRows)
	{
		TryMatchRow(Row);
		for (const TSharedPtr<FProxyTableRow>& Child : Row->Children)
		{
			TryMatchRow(Child);
		}
	}
}

void FProxyTableEditor::SelectByGuids(TConstArrayView<FGuid> InGuids)
{
	ClearSelectedRows();
	if (!TableView.IsValid() || InGuids.IsEmpty())
	{
		return;
	}

	TSet<FGuid> WantedGuids;
	WantedGuids.Reserve(InGuids.Num());
	for (const FGuid& Guid : InGuids)
	{
		WantedGuids.Add(Guid);
	}

	// Walk both top-level rows (Local Additions, AddRow button, inherited headers) and the headers'
	// children. Match by the underlying FProxyEntry's GUID rather than (Table, RowIndex) so that
	// InheritedOverridden rows — which point at OwnTable — also match correctly when the user
	// asked to reselect by the inherited slot's GUID.
	auto TryMatchRow = [&](const TSharedPtr<FProxyTableRow>& InRow)
	{
		if (!InRow.IsValid() || InRow->RowIndex < 0 || !InRow->ProxyTable.IsValid())
		{
			return;
		}
		UProxyTable* InRowTable = InRow->ProxyTable.Get();
		if (!InRowTable->Entries.IsValidIndex(InRow->RowIndex))
		{
			return;
		}
		const FGuid RowGuid = InRowTable->Entries[InRow->RowIndex].GetGuid();
		if (WantedGuids.Contains(RowGuid))
		{
			TableView->SetItemSelection(InRow, true, ESelectInfo::Direct);
		}
	};

	for (const TSharedPtr<FProxyTableRow>& Row : TableRows)
	{
		TryMatchRow(Row);
		for (const TSharedPtr<FProxyTableRow>& Child : Row->Children)
		{
			TryMatchRow(Child);
		}
	}
}

void FProxyTableEditor::TreeViewExpansionChanged(TSharedPtr<FProxyTableEditor::FProxyTableRow> InItem, bool bShouldBeExpanded)
{
	if (InItem->RowIndex == SProxyTableRow::SpecialIndex_InheritedFrom)
	{
		ImportedTablesExpansionState.Add(InItem->ProxyTable.Get(), bShouldBeExpanded);
	}
	else if (InItem->Kind == ERowKind::GroupHeader || InItem->Kind == ERowKind::InheritedGroupHeader)
	{
		GroupExpansionState.Add(InItem->GroupId, bShouldBeExpanded);
	}
}


void FProxyTableEditor::UpdateTableColumns()
{
	HeaderRow->ClearColumns();
	HeaderRow->AddColumn(SHeaderRow::Column("Handles")
					.DefaultLabel(FText())
					.ManualWidth(30));

	HeaderRow->AddColumn(SHeaderRow::Column("Key")
					.DefaultLabel(LOCTEXT("KeyColumnName", "Proxy"))
					.ManualWidth(500));



	HeaderRow->AddColumn(SHeaderRow::Column("Value")
					.DefaultLabel(LOCTEXT("ValueColumnName", "Value"))
					.ManualWidth(500));

	HeaderRow->AddColumn(SHeaderRow::Column("Comment")
					.DefaultLabel(LOCTEXT("CommentColumnName", "Comment"))
					.ManualWidth(300));

	HeaderRow->AddColumn(SHeaderRow::Column("Override")
					.DefaultLabel(FText())
					.ManualWidth(32));
}

TSharedRef<SDockTab> FProxyTableEditor::SpawnTableTab( const FSpawnTabArgs& Args )
{
	check( Args.GetTabId() == TableTabId );

	UProxyTable* ProxyTable = Cast<UProxyTable>(EditingObjects[0]);
	
	CreateRowComboButton = SNew(SComboButton)
		.ComboButtonStyle(FAppStyle::Get(), "SimpleComboButton")
		.ButtonContent()
		[
			SNew(STextBlock).Text(LOCTEXT("AddRow", "+ Add Row"))
		]
		.OnGetMenuContent_Lambda([this]()
		{
			FStructViewerInitializationOptions Options;
			Options.StructFilter = MakeShared<ChooserEditor::FStructFilter>(FObjectChooserBase::StaticStruct());
			Options.NameTypeToDisplay = EStructViewerNameTypeToDisplay::DisplayName;
			
			TSharedRef<SWidget> Widget = FModuleManager::LoadModuleChecked<FStructViewerModule>("StructViewer").CreateStructViewer(Options, FOnStructPicked::CreateLambda([this](const UScriptStruct* ChosenStruct)
			{
				CreateRowComboButton->SetIsOpen(false);
				UProxyTable* ProxyTable = Cast<UProxyTable>(EditingObjects[0]);
				const FScopedTransaction Transaction(LOCTEXT("Add Row Transaction", "Add Row"));
				ProxyTable->Modify(true);

				ProxyTable->Entries.SetNum(ProxyTable->Entries.Num() + 1);
				ProxyTable->Entries.Last().ValueStruct.InitializeAs(ChosenStruct);
				ProxyTable->PostEditChange();
				UpdateTableRows();
			}));
			
			return Widget;
		});

	HeaderRow = SNew(SHeaderRow);
	
	TableView = SNew(STreeView<TSharedPtr<FProxyTableRow>>)
    			.TreeItemsSource(&TableRows)
			.OnExpansionChanged(this, &FProxyTableEditor::TreeViewExpansionChanged)
				.OnGetChildren_Lambda( [] (TSharedPtr<FProxyTableRow> Row, TArray<TSharedPtr<FProxyTableRow>>& OutChildren)
				{
					OutChildren = Row->Children;
				})
				.OnKeyDownHandler_Lambda([this](const FGeometry&, const FKeyEvent& Event)
				{
					// F2 triggers inline rename on the selected group header
					if (Event.GetKey() == EKeys::F2)
					{
						for (const TSharedPtr<FProxyTableRow>& SelectedItem : TableView->GetSelectedItems())
						{
							if (SelectedItem.IsValid() && SelectedItem->Kind == ERowKind::GroupHeader)
							{
								TSharedPtr<SInlineEditableTextBlock> TextBlock = GroupNameWidgets.FindRef(SelectedItem->GroupId).Pin();
								if (TextBlock.IsValid())
								{
									TextBlock->EnterEditingMode();
									return FReply::Handled();
								}
								break;
							}
						}
					}
					if (ToolkitCommands->ProcessCommandBindings(Event))
					{
						return FReply::Handled();
					}
					return FReply::Unhandled();
				})
				.OnContextMenuOpening_Lambda([this]() -> TSharedPtr<SWidget>
				{
					const bool bShouldCloseWindowAfterMenuSelection = true;
					FMenuBuilder MenuBuilder(bShouldCloseWindowAfterMenuSelection, ToolkitCommands);
					MenuBuilder.BeginSection("ProxyTableRowActions", LOCTEXT("ProxyTableRowActions", "Proxy Table"));
					{
						MenuBuilder.AddMenuEntry(FGenericCommands::Get().Cut);
						MenuBuilder.AddMenuEntry(FGenericCommands::Get().Copy);
						MenuBuilder.AddMenuEntry(FGenericCommands::Get().Paste);
						MenuBuilder.AddMenuEntry(FGenericCommands::Get().Duplicate);
						MenuBuilder.AddMenuEntry(FGenericCommands::Get().Delete);
					}
					MenuBuilder.EndSection();
					MenuBuilder.BeginSection("ProxyTableInheritance", LOCTEXT("ProxyTableInheritance", "Inheritance"));
					{
						MenuBuilder.AddMenuEntry(FProxyTableEditorCommands::Get().OverrideRow);
						MenuBuilder.AddMenuEntry(FProxyTableEditorCommands::Get().RemoveOverride);
					}
					MenuBuilder.EndSection();
					MenuBuilder.BeginSection("ProxyTableGroups", LOCTEXT("ProxyTableGroups", "Groups"));
					{
						MenuBuilder.AddMenuEntry(FProxyTableEditorCommands::Get().AddGroup);

						const bool bHasGroupSelection = GetSelectedGroupIndex() != INDEX_NONE;
						const bool bHasDataRowSelection = HasSelectedRows();

						UProxyTable* ContextTable = Cast<UProxyTable>(EditingObjects[0]);
						if (ContextTable && ContextTable->Groups.Num() > 0 && bHasDataRowSelection && !bHasGroupSelection)
						{
							MenuBuilder.AddSubMenu(
								LOCTEXT("MoveToGroup", "Move to Group"),
								LOCTEXT("MoveToGroupTooltip", "Move selected rows into a group"),
								FNewMenuDelegate::CreateLambda([this, ContextTable](FMenuBuilder& SubMenu)
								{
									// "Remove from Group" option
									SubMenu.AddMenuEntry(
										LOCTEXT("RemoveFromGroup", "Remove from Group"),
										LOCTEXT("RemoveFromGroupTooltip", "Move selected rows out of their group"),
										FSlateIcon(),
										FUIAction(FExecuteAction::CreateLambda([this]()
										{
											TArray<FGuid> SelectedGuids;
											for (const TObjectPtr<UProxyRowDetails>& Row : SelectedRows)
											{
												if (Row && Row->ProxyTable && Row->ProxyTable->Entries.IsValidIndex(Row->Row))
												{
													SelectedGuids.Add(Row->ProxyTable->Entries[Row->Row].GetGuid());
												}
											}
											if (!SelectedGuids.IsEmpty())
											{
												UProxyTable* Table = GetProxyTable();
												const FScopedTransaction Transaction(LOCTEXT("RemoveFromGroup", "Remove from Group"));
												Table->Modify(true);
												RemoveRowsFromGroups(SelectedGuids);
												Table->PostEditChange();
												UpdateTableRows(/*bForceRebuild=*/true);
											}
										})));

									SubMenu.AddSeparator();

									for (int32 GroupIdx = 0; GroupIdx < ContextTable->Groups.Num(); ++GroupIdx)
									{
										const FString& GroupName = ContextTable->Groups[GroupIdx].GroupName;
										SubMenu.AddMenuEntry(
											FText::FromString(GroupName),
											FText::Format(LOCTEXT("MoveToGroupFmt", "Move selected rows to group '{0}'"), FText::FromString(GroupName)),
											FSlateIcon(),
											FUIAction(FExecuteAction::CreateLambda([this, GroupIdx]()
											{
												TArray<FGuid> SelectedGuids;
												for (const TObjectPtr<UProxyRowDetails>& Row : SelectedRows)
												{
													if (Row && Row->ProxyTable && Row->ProxyTable->Entries.IsValidIndex(Row->Row))
													{
														SelectedGuids.Add(Row->ProxyTable->Entries[Row->Row].GetGuid());
													}
												}
												if (!SelectedGuids.IsEmpty())
												{
													UProxyTable* Table = GetProxyTable();
													const FScopedTransaction Transaction(LOCTEXT("MoveToGroup", "Move to Group"));
													Table->Modify(true);
													MoveRowsToGroup(SelectedGuids, GroupIdx);
													Table->PostEditChange();
													UpdateTableRows(/*bForceRebuild=*/true);
													SelectByGuids(SelectedGuids);
												}
											})));
									}
								}));
						}

						if (bHasGroupSelection)
						{
							FGuid SelectedGroupId;
							for (const TSharedPtr<FProxyTableRow>& SelectedItem : TableView->GetSelectedItems())
							{
								if (SelectedItem.IsValid() && SelectedItem->Kind == ERowKind::GroupHeader)
								{
									SelectedGroupId = SelectedItem->GroupId;
									break;
								}
							}
							MenuBuilder.AddMenuEntry(
								LOCTEXT("RenameGroup", "Rename Group"),
								LOCTEXT("RenameGroupTooltip", "Rename this group (F2)."),
								FSlateIcon(),
								FUIAction(FExecuteAction::CreateLambda([this, SelectedGroupId]()
								{
									TSharedPtr<SInlineEditableTextBlock> TextBlock = GroupNameWidgets.FindRef(SelectedGroupId).Pin();
									if (TextBlock.IsValid())
									{
										TextBlock->EnterEditingMode();
									}
								})));

							MenuBuilder.AddMenuEntry(
								LOCTEXT("DeleteGroup", "Delete Group"),
								LOCTEXT("DeleteGroupTooltip", "Delete this group. Rows become ungrouped."),
								FSlateIcon(),
								FUIAction(FExecuteAction::CreateSP(this, &FProxyTableEditor::DeleteSelectedGroup)));
						}
					}
					MenuBuilder.EndSection();
					return MenuBuilder.MakeWidget();
				})
				.OnSelectionChanged_Lambda([this](TSharedPtr<FProxyTableRow>, ESelectInfo::Type)
				{
					// Rebuild SelectedRows from the tree's full current selection so Shift/Ctrl+Click
					// produce a multi-row selection instead of collapsing to the last clicked row.
					for (UObject* SelectedRow : SelectedRows)
					{
						SelectedRow->RemoveFromRoot();
					}
					SelectedRows.SetNum(0);

					if (TableView.IsValid())
					{
						TArray<TSharedPtr<FProxyTableRow>> CurrentSelection;
						TableView->GetSelectedItems(CurrentSelection);

						for (const TSharedPtr<FProxyTableRow>& Item : CurrentSelection)
						{
							if (!Item.IsValid() || Item->RowIndex < 0)
							{
								continue;
							}
							TObjectPtr<UProxyRowDetails> Selection = NewObject<UProxyRowDetails>();
							Selection->ProxyTable = Item->ProxyTable.Get();
							Selection->Row = Item->RowIndex;
							Selection->AddToRoot();
							SelectedRows.Add(Selection);
						}
					}

					RefreshRowSelectionDetails();
				})
    			.OnGenerateRow_Raw(this, &FProxyTableEditor::GenerateTableRow)
				.HeaderRow(HeaderRow);
				

	UpdateTableColumns();
	UpdateTableRows();
	
	return SNew(SDockTab)
		.Label( LOCTEXT("ProxtTableTitle", "Proxy Table") )
		.TabColorScale( GetTabColorScale() )
		.OnCanCloseTab_Lambda([]() { return false; })
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(4.0f)
			[
				SNew(SSearchBox)
				.HintText(LOCTEXT("SearchHint", "Search..."))
				.OnTextChanged_Lambda([this](const FText& InText)
				{
					SearchText = InText.ToString();
					UpdateTableRows(/*bForceRebuild=*/true);
				})
			]
			+ SVerticalBox::Slot().FillHeight(1.0f)
			[
				SNew(SScrollBox).Orientation(Orient_Horizontal)
				+ SScrollBox::Slot()
				[
					TableView.ToSharedRef()
				]
			]
		];
}

namespace UE::Private
{
	// Walks the inheritance closure of a table and collects every entry GUID that
	// would be visible by inheritance. Cycle-safe via VisitedTables guard.
	void CollectInheritedGuids(const UProxyTable* Table, TSet<const UProxyTable*>& VisitedTables, TSet<FGuid>& OutGuids)
	{
		if (Table == nullptr || VisitedTables.Contains(Table))
		{
			return;
		}
		VisitedTables.Add(Table);

		for (const FProxyEntry& Entry : Table->Entries)
		{
			OutGuids.Add(Entry.GetGuid());
		}
		for (UProxyTable* Inherited : Table->InheritEntriesFrom)
		{
			CollectInheritedGuids(Inherited, VisitedTables, OutGuids);
		}
	}
}

void FProxyTableEditor::AddInheritedRows(UProxyTable* InheritedTable, UProxyTable* EditingTable, const TMap<FGuid, int32>& OwnEntryByGuid, TFunctionRef<bool(const FProxyEntry&)> InPassesFilter)
{
	if (InheritedTable == nullptr || ReferencedProxyTables.Find(InheritedTable))
	{
		return;
	}

	// Prevent infinite inheritance loops.
	ReferencedProxyTables.Add(InheritedTable);

	// Helper: creates a row for an inherited entry (read-only or overridden).
	// Returns nullptr if the entry was already seen (diamond dedup) or filtered out.
	auto MakeInheritedRow = [&](int32 EntryIndex) -> TSharedPtr<FProxyTableRow>
	{
		const FProxyEntry& InheritedEntry = InheritedTable->Entries[EntryIndex];

		// Dedupe across multiple inherited tables (diamond inheritance) — first occurrence wins,
		// matching runtime resolution at UProxyTable::FindProxyObject.
		if (ReferencedProxyEntries.Find(InheritedEntry))
		{
			return nullptr;
		}
		ReferencedProxyEntries.Add(InheritedEntry);

		// For overridden entries, test the override (own) entry; for read-only, test the inherited entry.
		if (const int32* OwnOverrideIndex = OwnEntryByGuid.Find(InheritedEntry.GetGuid()))
		{
			if (!InPassesFilter(EditingTable->Entries[*OwnOverrideIndex]))
			{
				return nullptr;
			}
			TSharedPtr<FProxyTableRow> OverrideRow =
				MakeShared<FProxyTableRow>(*OwnOverrideIndex, EditingTable, ERowKind::InheritedOverridden);
			OverrideRow->InheritedSourceTable = InheritedTable;
			OverrideRow->InheritedSourceIndex = EntryIndex;
			return OverrideRow;
		}

		if (!InPassesFilter(InheritedEntry))
		{
			return nullptr;
		}
		return MakeShared<FProxyTableRow>(EntryIndex, InheritedTable, ERowKind::InheritedReadOnly);
	};

	// "Inherited from <TableName>" header.
	TSharedPtr<FProxyTableRow> ParentTableRow =
		MakeShared<FProxyTableRow>(SProxyTableRow::SpecialIndex_InheritedFrom, InheritedTable, ERowKind::InheritedHeader);

	// Build a set of GUIDs that belong to any group in the inherited table, and a map from
	// GUID to entry index for quick lookup.
	TSet<FGuid> InheritedGroupedGuids;
	TMap<FGuid, int32> InheritedEntryByGuid;
	InheritedEntryByGuid.Reserve(InheritedTable->Entries.Num());
	for (int32 EntryIndex = 0; EntryIndex < InheritedTable->Entries.Num(); ++EntryIndex)
	{
		InheritedEntryByGuid.Add(InheritedTable->Entries[EntryIndex].GetGuid(), EntryIndex);
	}
	for (const FProxyTableGroup& Group : InheritedTable->Groups)
	{
		for (const FGuid& Guid : Group.RowGuids)
		{
			if (InheritedEntryByGuid.Contains(Guid))
			{
				InheritedGroupedGuids.Add(Guid);
			}
		}
	}

	// Emit ungrouped inherited rows first.
	for (int32 EntryIndex = 0; EntryIndex < InheritedTable->Entries.Num(); ++EntryIndex)
	{
		if (InheritedGroupedGuids.Contains(InheritedTable->Entries[EntryIndex].GetGuid()))
		{
			continue;
		}
		if (TSharedPtr<FProxyTableRow> Row = MakeInheritedRow(EntryIndex))
		{
			ParentTableRow->Children.Add(Row);
		}
	}

	// Emit inherited group headers with their children.
	for (int32 GroupIdx = 0; GroupIdx < InheritedTable->Groups.Num(); ++GroupIdx)
	{
		const FProxyTableGroup& Group = InheritedTable->Groups[GroupIdx];

		TSharedPtr<FProxyTableRow> GroupHeaderRow =
			MakeShared<FProxyTableRow>(SProxyTableRow::SpecialIndex_GroupHeader, InheritedTable, ERowKind::InheritedGroupHeader);
		GroupHeaderRow->GroupIndex = GroupIdx;
		GroupHeaderRow->GroupId = Group.GroupId;
		GroupHeaderRow->GroupName = Group.GroupName;

		for (const FGuid& Guid : Group.RowGuids)
		{
			const int32* EntryIndex = InheritedEntryByGuid.Find(Guid);
			if (!EntryIndex)
			{
				continue;
			}
			if (TSharedPtr<FProxyTableRow> Row = MakeInheritedRow(*EntryIndex))
			{
				GroupHeaderRow->Children.Add(Row);
			}
		}

		if (GroupHeaderRow->Children.Num() > 0)
		{
			ParentTableRow->Children.Add(GroupHeaderRow);

			const bool* CachedExpansion = GroupExpansionState.Find(Group.GroupId);
			const bool bExpanded = CachedExpansion ? *CachedExpansion : true;
			if (TableView.IsValid())
			{
				TableView->SetItemExpansion(GroupHeaderRow, bExpanded);
			}
		}
	}

	// Only add the header row if it has visible children.
	if (ParentTableRow->Children.Num() > 0)
	{
		TableRows.Add(ParentTableRow);

		bool* CachedExpansionState = ImportedTablesExpansionState.Find(InheritedTable);
		bool Expansion = CachedExpansionState ? *CachedExpansionState : true;
		TableView->SetItemExpansion(ParentTableRow, Expansion);
	}

	// Recursively descend into deeper inheritance.
	for (UProxyTable* DeeperInherited : InheritedTable->InheritEntriesFrom)
	{
		AddInheritedRows(DeeperInherited, EditingTable, OwnEntryByGuid, InPassesFilter);
	}
}

void FProxyTableEditor::UpdateTableRows(bool bForceRebuild)
{
	UProxyTable* ProxyTable = Cast<UProxyTable>(EditingObjects[0]);

	// Snapshot current row pointers so we can detect a no-op rebuild. The TableView's selection
	// set holds the previous TSharedPtrs by identity — replacing them invalidates that set and
	// wipes the user's selection (along with the in-flight UProxyRowDetails the Details panel
	// is editing) on every property-change refresh. We restore the previous pointers below if
	// the structural shape is unchanged.
	TArray<TSharedPtr<FProxyTableRow>> PrevRows = TableRows;

	TableRows.SetNum(0);
	ReferencedProxyEntries.Empty(ReferencedProxyEntries.Num());
	ReferencedProxyTables.Empty(ReferencedProxyTables.Num());

	// Build search tokens from the search text (space-separated, all must match).
	TArray<FString> SearchTokens;
	if (!SearchText.IsEmpty())
	{
		SearchText.ParseIntoArray(SearchTokens, TEXT(" "), /*bCullEmpty=*/true);
	}

	// Returns true if the given entry matches all search tokens (case-insensitive).
	// Each token must appear somewhere in the concatenated Proxy name + Key + Value text.
	auto PassesFilter = [&SearchTokens](const FProxyEntry& Entry) -> bool
	{
		if (SearchTokens.IsEmpty())
		{
			return true;
		}

		// Build searchable text from Proxy name, legacy Key, and Value.
		FString Searchable = GetNameSafe(Entry.Proxy);
		Searchable += TEXT(" ");
		Searchable += Entry.Key.ToString();
		Searchable += TEXT(" ");

		if (const FObjectChooserBase* Chooser = Entry.ValueStruct.GetPtr<FObjectChooserBase>())
		{
			FString DebugName;
			Chooser->GetDebugName(DebugName);
			if (DebugName.IsEmpty())
			{
#if WITH_EDITOR
				Searchable += GetNameSafe(Chooser->GetReferencedObject());
#endif
			}
			else
			{
				Searchable += DebugName;
			}
		}

		for (const FString& Token : SearchTokens)
		{
			if (Searchable.Find(Token, ESearchCase::IgnoreCase) == INDEX_NONE)
			{
				return false;
			}
		}
		return true;
	};

	// Pre-pass A: map every Own entry's GUID to its index so AddInheritedRows can detect overrides
	// without an O(N*M) lookup. First occurrence wins to match runtime resolution.
	// Note: duplicate GUIDs within a single table can occur after Duplicate/Paste (the GUID is
	// the UProxyAsset's identity, not the FProxyEntry's). FindOrAdd silently keeps the first,
	// which matches runtime FindProxyObject semantics.
	TMap<FGuid, int32> OwnEntryByGuid;
	OwnEntryByGuid.Reserve(ProxyTable->Entries.Num());
	for (int32 i = 0; i < ProxyTable->Entries.Num(); ++i)
	{
		OwnEntryByGuid.FindOrAdd(ProxyTable->Entries[i].GetGuid(), i);
	}

	// Pre-pass B: walk the inheritance closure to learn which GUIDs come from inheritance.
	// Own entries whose GUID appears here are overrides; entries whose GUID does NOT appear
	// are Local Additions (displayed in their own top section).
	TSet<FGuid> InheritedGuids;
	{
		TSet<const UProxyTable*> Visited;
		for (const UProxyTable* Inherited : ProxyTable->InheritEntriesFrom)
		{
			UE::Private::CollectInheritedGuids(Inherited, Visited, InheritedGuids);
		}
	}

	// Pre-pass C: collect all GUIDs that belong to any group (first-group-wins for dedup).
	// Skip GUIDs not in OwnEntryByGuid (deleted rows) or those that are inherited-only
	// (override removed — row moved back to inherited section).
	TSet<FGuid> GroupedGuids;
	{
		TSet<FGuid> Seen;
		for (FProxyTableGroup& Group : ProxyTable->Groups)
		{
			for (const FGuid& Guid : Group.RowGuids)
			{
				if (Seen.Contains(Guid))
				{
					continue;
				}
				Seen.Add(Guid);
				const int32* OwnIndex = OwnEntryByGuid.Find(Guid);
				if (OwnIndex && !InheritedGuids.Contains(Guid))
				{
					GroupedGuids.Add(Guid);
				}
			}
		}
	}

	// Emit ungrouped Local Additions: Own entries whose GUID is NOT inherited and NOT grouped.
	for (int32 i = 0; i < ProxyTable->Entries.Num(); ++i)
	{
		const FGuid EntryGuid = ProxyTable->Entries[i].GetGuid();
		if (!InheritedGuids.Contains(EntryGuid) && !GroupedGuids.Contains(EntryGuid) && PassesFilter(ProxyTable->Entries[i]))
		{
			TableRows.Add(MakeShared<FProxyTableRow>(i, ProxyTable, ERowKind::LocalAddition));
			ReferencedProxyEntries.Add(ProxyTable->Entries[i]);
		}
	}

	// Emit group headers with their children.
	const bool bIsFiltering = !SearchTokens.IsEmpty();
	for (int32 GroupIdx = 0; GroupIdx < ProxyTable->Groups.Num(); ++GroupIdx)
	{
		const FProxyTableGroup& Group = ProxyTable->Groups[GroupIdx];

		TSharedPtr<FProxyTableRow> GroupHeaderRow =
			MakeShared<FProxyTableRow>(SProxyTableRow::SpecialIndex_GroupHeader, ProxyTable, ERowKind::GroupHeader);
		GroupHeaderRow->GroupIndex = GroupIdx;
		GroupHeaderRow->GroupId = Group.GroupId;
		GroupHeaderRow->GroupName = Group.GroupName;

		for (const FGuid& Guid : Group.RowGuids)
		{
			if (!GroupedGuids.Contains(Guid))
			{
				continue; // Stale GUID or inherited-only — skip.
			}
			const int32* OwnIndex = OwnEntryByGuid.Find(Guid);
			if (!OwnIndex || !PassesFilter(ProxyTable->Entries[*OwnIndex]))
			{
				continue;
			}
			GroupHeaderRow->Children.Add(MakeShared<FProxyTableRow>(*OwnIndex, ProxyTable, ERowKind::LocalAddition));
			ReferencedProxyEntries.Add(ProxyTable->Entries[*OwnIndex]);
		}

		// Show group header if it has visible children, or if we're not filtering (show empty groups).
		if (GroupHeaderRow->Children.Num() > 0 || !bIsFiltering)
		{
			TableRows.Add(GroupHeaderRow);

			const bool* CachedExpansion = GroupExpansionState.Find(Group.GroupId);
			const bool bExpanded = CachedExpansion ? *CachedExpansion : true;
			if (TableView.IsValid())
			{
				TableView->SetItemExpansion(GroupHeaderRow, bExpanded);
			}
		}
	}

	// Trailing "+ Add Row" pseudo-row.
	TableRows.Add(MakeShared<FProxyTableRow>(SProxyTableRow::SpecialIndex_AddRow, ProxyTable, ERowKind::AddRowButton));

	// Emit inherited sections, substituting overrides in place.
	for (UProxyTable* InheritedTable : ProxyTable->InheritEntriesFrom)
	{
		AddInheritedRows(InheritedTable, ProxyTable, OwnEntryByGuid, PassesFilter);
	}

	// Cell widgets read every displayed value via _Lambda getters from the underlying entries,
	// so a refresh that leaves (RowIndex, ProxyTable, Kind) — including children — unchanged
	// needs no list rebuild, just a repaint. In that case we revert to the previous shared
	// pointers so the TableView's selection set stays valid and the Details panel doesn't get
	// torn down mid-edit.
	auto SameShape = [](const TSharedPtr<FProxyTableRow>& A, const TSharedPtr<FProxyTableRow>& B)
	{
		if (!A.IsValid() || !B.IsValid())
		{
			return A.IsValid() == B.IsValid();
		}
		if (A->RowIndex != B->RowIndex || A->ProxyTable != B->ProxyTable || A->Kind != B->Kind)
		{
			return false;
		}
		// Also compare override source so a change in the inherited backing slot
		// (e.g. via multi-table undo) invalidates the cached row correctly.
		if (A->Kind == ERowKind::InheritedOverridden)
		{
			if (A->InheritedSourceTable != B->InheritedSourceTable || A->InheritedSourceIndex != B->InheritedSourceIndex)
			{
				return false;
			}
		}
		if (A->Kind == ERowKind::GroupHeader || A->Kind == ERowKind::InheritedGroupHeader)
		{
			if (A->GroupIndex != B->GroupIndex || A->GroupId != B->GroupId || A->GroupName != B->GroupName)
			{
				return false;
			}
		}
		return true;
	};

	// Recursively compares two row trees (children and grandchildren).
	TFunction<bool(const TSharedPtr<FProxyTableRow>&, const TSharedPtr<FProxyTableRow>&)> SameShapeRecursive;
	SameShapeRecursive = [&SameShape, &SameShapeRecursive](const TSharedPtr<FProxyTableRow>& RowA, const TSharedPtr<FProxyTableRow>& RowB) -> bool
	{
		if (!SameShape(RowA, RowB))
		{
			return false;
		}
		if (!RowA.IsValid() || !RowB.IsValid())
		{
			return true;
		}
		if (RowA->Children.Num() != RowB->Children.Num())
		{
			return false;
		}
		for (int32 ChildIndex = 0; ChildIndex < RowA->Children.Num(); ++ChildIndex)
		{
			if (!SameShapeRecursive(RowA->Children[ChildIndex], RowB->Children[ChildIndex]))
			{
				return false;
			}
		}
		return true;
	};

	bool bShapeMatches = (TableRows.Num() == PrevRows.Num());
	for (int32 RowIndex = 0; bShapeMatches && RowIndex < TableRows.Num(); ++RowIndex)
	{
		if (!SameShapeRecursive(TableRows[RowIndex], PrevRows[RowIndex]))
		{
			bShapeMatches = false;
			break;
		}
	}

	if (bShapeMatches && !bForceRebuild)
	{
		TableRows = MoveTemp(PrevRows);
		if (TableView.IsValid())
		{
			TableView->RequestListRefresh();
		}
	}
	else if (TableView.IsValid())
	{
		// Snapshot selected row GUIDs before the rebuild wipes the shared pointers,
		// so we can restore the selection afterward. For brand-new rows whose
		// FProxyEntry has no valid GUID (Proxy == nullptr, Key == NAME_None),
		// fall back to (ProxyTable, RowIndex) so they survive the rebuild too.
		TArray<FGuid> PreviousSelectionGuids;
		TArray<TPair<TWeakObjectPtr<UProxyTable>, int32>> PreviousSelectionIndices;
		for (const TObjectPtr<UProxyRowDetails>& Row : SelectedRows)
		{
			if (Row && Row->ProxyTable && Row->ProxyTable->Entries.IsValidIndex(Row->Row))
			{
				const FGuid Guid = Row->ProxyTable->Entries[Row->Row].GetGuid();
				if (Guid.IsValid())
				{
					PreviousSelectionGuids.AddUnique(Guid);
				}
				else
				{
					PreviousSelectionIndices.Emplace(Row->ProxyTable, Row->Row);
				}
			}
		}

		// Also snapshot selected group header GUIDs — group headers have no entry GUID
		// so they need separate restoration logic via their stable GroupId.
		TArray<FGuid> PreviousSelectedGroupIds;
		for (const TSharedPtr<FProxyTableRow>& SelectedItem : TableView->GetSelectedItems())
		{
			if (SelectedItem.IsValid() && SelectedItem->Kind == ERowKind::GroupHeader)
			{
				PreviousSelectedGroupIds.Add(SelectedItem->GroupId);
			}
		}

		// Clear stale widget references — SProxyGroupHeaderRow::Construct re-registers
		// them under the correct GroupId after rebuild.
		GroupNameWidgets.Empty();

		TableView->RebuildList();

		if (PreviousSelectionGuids.Num() > 0)
		{
			SelectByGuids(PreviousSelectionGuids);
		}

		// Restore selection for brand-new rows that had no valid GUID.
		if (PreviousSelectionIndices.Num() > 0)
		{
			auto TryMatchByIndex = [&](const TSharedPtr<FProxyTableRow>& InRow)
			{
				if (!InRow.IsValid() || InRow->RowIndex < 0)
				{
					return;
				}
				for (const auto& [WeakTable, RowIdx] : PreviousSelectionIndices)
				{
					if (InRow->ProxyTable == WeakTable && InRow->RowIndex == RowIdx)
					{
						TableView->SetItemSelection(InRow, true, ESelectInfo::Direct);
						break;
					}
				}
			};
			for (const TSharedPtr<FProxyTableRow>& Row : TableRows)
			{
				TryMatchByIndex(Row);
				for (const TSharedPtr<FProxyTableRow>& Child : Row->Children)
				{
					TryMatchByIndex(Child);
				}
			}
		}

		// Restore group header selection by matching stable GroupId.
		for (const TSharedPtr<FProxyTableRow>& TableRow : TableRows)
		{
			if (TableRow->Kind == ERowKind::GroupHeader
				&& PreviousSelectedGroupIds.Contains(TableRow->GroupId))
			{
				TableView->SetItemSelection(TableRow, true, ESelectInfo::Direct);
			}
		}
	}
}

void FProxyTableEditor::WriteBackRowDetailsToEntry(UProxyRowDetails* RowDetails)
{
	UProxyTable* EditingTable = EditingObjects.IsEmpty() ? nullptr : Cast<UProxyTable>(EditingObjects[0]);
	if (!EditingTable || !RowDetails || RowDetails->ProxyTable != EditingTable)
	{
		return;
	}
	if (!EditingTable->Entries.IsValidIndex(RowDetails->Row))
	{
		return;
	}

	EditingTable->Modify();

	FProxyEntry& Entry = EditingTable->Entries[RowDetails->Row];

	if (TValueOrError<UObject*, EPropertyBagResult> ProxyResult =
			RowDetails->Properties.GetValueObject(FName("Proxy"), UProxyAsset::StaticClass());
		ProxyResult.IsValid())
	{
		Entry.Proxy = Cast<UProxyAsset>(ProxyResult.GetValue());
	}

	if (TValueOrError<FName, EPropertyBagResult> KeyResult =
			RowDetails->Properties.GetValueName(FName("Key"));
		KeyResult.IsValid())
	{
		Entry.Key = KeyResult.GetValue();
	}

	if (TValueOrError<FStructView, EPropertyBagResult> ValueResult =
			RowDetails->Properties.GetValueStruct(FName("Value"), FInstancedStruct::StaticStruct());
		ValueResult.IsValid())
	{
		Entry.ValueStruct = ValueResult.GetValue().Get<FInstancedStruct>();
	}

	if (TValueOrError<const FPropertyBagArrayRef, EPropertyBagResult> ArrayResult =
			RowDetails->Properties.GetArrayRef(FName("OutputStructData"));
		ArrayResult.IsValid())
	{
		const FPropertyBagArrayRef& ArrayRef = ArrayResult.GetValue();
		Entry.OutputStructData.Reset();
		Entry.OutputStructData.Reserve(ArrayRef.Num());
		for (int32 i = 0; i < ArrayRef.Num(); ++i)
		{
			if (TValueOrError<FStructView, EPropertyBagResult> ElemResult =
					ArrayRef.GetValueStruct(i, FProxyStructOutput::StaticStruct());
				ElemResult.IsValid())
			{
				Entry.OutputStructData.Add(ElemResult.GetValue().Get<FProxyStructOutput>());
			}
		}
	}

	if (TValueOrError<FString, EPropertyBagResult> CommentResult =
			RowDetails->Properties.GetValueString(FName("Comment"));
		CommentResult.IsValid())
	{
		Entry.Comment = CommentResult.GetValue();
	}

	EditingTable->MarkPackageDirty();
}

void FProxyTableEditor::OnObjectTransacted(UObject* InObject, const FTransactionObjectEvent& InTransactionObjectEvent)
{
	if (UProxyTable* ModifiedProxyTable = Cast<UProxyTable>(InObject))
	{
		if (ReferencedProxyTables.Contains(ModifiedProxyTable))
		{
			// Force rebuild: undo/redo of a row move restores the old Entries array which
			// shuffles data while keeping the same row count and sequential indices, making
			// the SameShape optimisation incorrectly reuse stale cell widgets.
			UpdateTableRows(/*bForceRebuild=*/true);

			// If the modified table is the one being edited, refresh the property bags
			// so external edits (or undo/redo of bag writes) propagate back into the details panel.
			if (!EditingObjects.IsEmpty() && ModifiedProxyTable == EditingObjects[0])
			{
				RefreshRowSelectionDetails();
			}
		}
		return;
	}

	// User edited the property bag in the details panel — copy each top-level bag value
	// back onto the underlying FProxyEntry. Undo/redo of that bag write retransacts the
	// same UProxyRowDetails, so this path also covers the inverse direction.
	if (UProxyRowDetails* RowDetails = Cast<UProxyRowDetails>(InObject))
	{
		WriteBackRowDetailsToEntry(RowDetails);
		UpdateTableRows();
	}
}

void FProxyTableEditor::OnObjectsReplaced(const TMap<UObject*, UObject*>& ReplacementMap)
{
	bool bChangedAny = false;

	// Refresh our details view if one of the objects replaced was in the map. This gets called before the reinstance GC fixup, so we might as well fixup EditingObjects now too
	for (int32 i = 0; i < EditingObjects.Num(); i++)
	{
		UObject* SourceObject = EditingObjects[i];
		UObject* ReplacedObject = ReplacementMap.FindRef(SourceObject);

		if (ReplacedObject && ReplacedObject != SourceObject)
		{
			EditingObjects[i] = ReplacedObject;
			bChangedAny = true;
		}
	}

	if (bChangedAny)
	{
		DetailsView->SetObjects(EditingObjects);
	}
}

FString FProxyTableEditor::GetWorldCentricTabPrefix() const
{
	return LOCTEXT("WorldCentricTabPrefix", "Generic Asset ").ToString();
}
	
TSharedRef<FProxyTableEditor> FProxyTableEditor::CreateEditor( const EToolkitMode::Type Mode, const TSharedPtr< IToolkitHost >& InitToolkitHost, UObject* ObjectToEdit, FGetDetailsViewObjects GetDetailsViewObjects )
{
	TSharedRef< FProxyTableEditor > NewEditor( new FProxyTableEditor() );

	TArray<UObject*> ObjectsToEdit;
	ObjectsToEdit.Add( ObjectToEdit );
	NewEditor->InitEditor( Mode, InitToolkitHost, ObjectsToEdit, GetDetailsViewObjects );

	return NewEditor;
}

TSharedRef<FProxyTableEditor> FProxyTableEditor::CreateEditor( const EToolkitMode::Type Mode, const TSharedPtr< IToolkitHost >& InitToolkitHost, const TArray<UObject*>& ObjectsToEdit, FGetDetailsViewObjects GetDetailsViewObjects )
{
	TSharedRef< FProxyTableEditor > NewEditor( new FProxyTableEditor() );
	NewEditor->InitEditor( Mode, InitToolkitHost, ObjectsToEdit, GetDetailsViewObjects );
	return NewEditor;
}

/// Result widgets
///
	
TSharedRef<SWidget> CreateProxyTablePropertyWidget(bool bReadOnly, UObject* TransactionObject, void* Value, UClass* ResultBaseClass, ::UE::ChooserEditor::FChooserWidgetValueChanged ValueChanged)
{
	IHasContextClass* HasContextClass = Cast<IHasContextClass>(TransactionObject);

	FProxyTableContextProperty* ContextProperty = reinterpret_cast<FProxyTableContextProperty*>(Value);

	return SNew(::UE::ChooserEditor::SPropertyAccessChainWidget).ContextClassOwner(HasContextClass).AllowFunctions(false).BindingColor("ClassPinTypeColor").TypeFilter("UProxyTable*")
	.PropertyBindingValue(&ContextProperty->Binding)
	.OnValueChanged(ValueChanged);
}

void CreateProxyTablePropertyMenus(UObject* TransactionObject, const IHasContextClass* ContextClassOwner, FInstancedStruct* Parameter, FMenuBuilder& MenuBuilder, TFunction<void()> BindingChanged)
{
	CreatePropertyAccessMenus<FProxyTableContextProperty>("UProxyTable*", TransactionObject, ContextClassOwner, Parameter, MenuBuilder, BindingChanged);
}

TSharedRef<SWidget> CreateLookupProxyWidget(bool bReadOnly, UObject* TransactionObject, void* Value, UClass* ResultBaseClass, ChooserEditor::FChooserWidgetValueChanged ValueChanged)
{
	FLookupProxy* LookupProxy = static_cast<FLookupProxy*>(Value);

	::UE::ChooserEditor::FParameterBindingWidgetArgs BindingArgs;
	BindingArgs.TransactionObject = TransactionObject;
	BindingArgs.ParameterBaseType = FChooserParameterProxyTableBase::StaticStruct();
	BindingArgs.Parameter = &LookupProxy->ProxyTable;
	BindingArgs.BindingChanged = [ValueChanged]() { ValueChanged.ExecuteIfBound(); };

	// Resolved when the menu is opened: a Lookup Proxy in a chooser table takes its context from the owning chooser,
	// while in the proxy table editor the transaction object is the proxy table, which has no context of its own
	//   - the proxy asset the user picks does they may not have picked it yet when this widget is built.
	BindingArgs.GetContextOwner = [TransactionObject, LookupProxy]() -> const IHasContextClass*
		{
			if (const UChooserTable* Chooser = Cast<UChooserTable>(TransactionObject))
			{
				return Chooser->GetContextOwner();
			}
			if (const IHasContextClass* HasContextClass = Cast<IHasContextClass>(TransactionObject))
			{
				return HasContextClass;
			}
			return LookupProxy->Proxy.Get();
		};

	TSharedRef<SWidget> ProxyTableWidget = ::UE::ChooserEditor::MakeParameterBindingWidget(BindingArgs);

	// Rows inherited from a parent table are shown but must not be edited from here.
	ProxyTableWidget->SetEnabled(!bReadOnly);


	TSharedRef<SWidget> ProxyAssetWidget =SNew(SObjectPropertyEntryBox)
    		.IsEnabled(!bReadOnly)
    		.AllowedClass(UProxyAsset::StaticClass())
			.DisplayBrowse(false)
			.DisplayUseSelected(false)
    		.ObjectPath_Lambda([LookupProxy](){ return LookupProxy->Proxy.GetPath();})
    		.OnShouldFilterAsset_Lambda([ResultBaseClass](const FAssetData& AssetData)
    		{
    			if (ResultBaseClass == nullptr)
    			{
    				return false;
    			}
    			if (AssetData.IsInstanceOf(UProxyAsset::StaticClass()))
    			{
    				if (UProxyAsset* Proxy = Cast<UProxyAsset>(AssetData.GetAsset()))
    				{
    					return !(Proxy->GetOutputObjectType() && Proxy->GetOutputObjectType()->IsChildOf(ResultBaseClass));
    				}
    			}
    			return true;
    		})
    		.OnObjectChanged_Lambda([TransactionObject, LookupProxy, ValueChanged](const FAssetData& AssetData)
    		{
    			const FScopedTransaction Transaction(LOCTEXT("Edit Chooser", "Edit Chooser"));
    			TransactionObject->Modify(true);
    			LookupProxy->Proxy = Cast<UProxyAsset>(AssetData.GetAsset());
    			TransactionObject->PostEditChange();
    			ValueChanged.ExecuteIfBound();
    		});

	return SNew(SHorizontalBox)
		+SHorizontalBox::Slot()
		[
			ProxyTableWidget
		]
		+SHorizontalBox::Slot()
		[
			ProxyAssetWidget
		];
}

void FProxyTableEditor::RegisterWidgets()
{
	::UE::ChooserEditor::FObjectChooserWidgetFactories::RegisterWidgetCreator(FLookupProxy::StaticStruct(), CreateLookupProxyWidget);
	::UE::ChooserEditor::FObjectChooserWidgetFactories::RegisterWidgetCreator(FProxyTableContextProperty::StaticStruct(), CreateProxyTablePropertyWidget);
	::UE::ChooserEditor::FObjectChooserWidgetFactories::RegisterParameterMenuCreator(FChooserParameterProxyTableBase::StaticStruct(), CreateProxyTablePropertyMenus);
	
	FPropertyEditorModule& PropertyModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
	PropertyModule.RegisterCustomClassLayout("ProxyRowDetails", FOnGetDetailCustomizationInstance::CreateStatic(&FProxyRowDetails::MakeInstance));	
}
	
}

#undef LOCTEXT_NAMESPACE
