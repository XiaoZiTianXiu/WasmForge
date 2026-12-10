// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SIoStoreDependencyViewer.h"
#include "CoreMinimal.h"
#include "IoStoreDependencyViewer.h"
#include "IoStoreConfigHelpers.h"
#include "IoStoreLoader.h"
#include "SDependencyGraphPanel.h"
#include "SCloudDownloadDialog.h"
#include "Containers/Ticker.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SWindow.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Text/SMultiLineEditableText.h"
#include "Widgets/Views/SListView.h"
#include "Widgets/Views/STableRow.h"
#include "DesktopPlatformModule.h"
#include "IDesktopPlatform.h"
#include "Misc/MessageDialog.h"
#include "Misc/CommandLine.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "SLogWindow.h"
#include "SSearchSummaryPanel.h"
#include "Styling/AppStyle.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Misc/Paths.h"
#include "HAL/PlatformFileManager.h"
#include "GenericPlatform/GenericPlatformFile.h"
#include "Tasks/Task.h"

#define LOCTEXT_NAMESPACE "IoStoreDependencyViewer"

// ============================================================================
// FContainerLoadingProgress — Slate-only progress dialog
// Observes the loader via the widget's active timer polling Loader->PollProgress()
// ============================================================================

enum class EContainerLoadSeverity : uint8
{
	Warning,
	Error
};

struct FContainerLoadError
{
	FString ContainerName;
	FString ErrorMessage;
	EContainerLoadSeverity Severity;

	FContainerLoadError(const FString& InName, const FString& InMessage, EContainerLoadSeverity InSeverity)
		: ContainerName(InName), ErrorMessage(InMessage), Severity(InSeverity)
	{}
};

class FContainerLoadingProgress
{
public:
	FContainerLoadingProgress(int32 TotalContainers)
		: TotalTocs(TotalContainers)
		, bLoadingFinished(false)
		, bUserRequestedClose(false)
	{
		ProgressWindow = SNew(SWindow)
			.Title(FText::FromString(TEXT("Loading Containers")))
			.ClientSize(FVector2D(600, 400))
			.SupportsMaximize(false)
			.SupportsMinimize(false)
			.IsTopmostWindow(true);

		ProgressWindow->SetOnWindowClosed(FOnWindowClosed::CreateLambda([this](const TSharedRef<SWindow>&)
		{
			bUserRequestedClose = true;
		}));

		ProgressWindow->SetContent(
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(20.0f, 20.0f, 20.0f, 10.0f)
			.VAlign(VAlign_Top)
			.HAlign(HAlign_Center)
			[
				SAssignNew(ProgressText, STextBlock)
				.Text(FText::FromString(FString::Printf(TEXT("Loading 0/%d containers (0 active)..."), TotalContainers)))
			]
			+ SVerticalBox::Slot()
			.FillHeight(1.0f)
			.Padding(20.0f, 0.0f, 20.0f, 10.0f)
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
				.Padding(5.0f)
				[
					SNew(SScrollBox)
					+ SScrollBox::Slot()
					[
						SAssignNew(ErrorText, STextBlock)
						.AutoWrapText(true)
						.Text(FText::FromString(TEXT("")))
					]
				]
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(20.0f, 0.0f, 20.0f, 20.0f)
			.HAlign(HAlign_Center)
			[
				SAssignNew(OkButton, SButton)
				.Text(LOCTEXT("OkButton", "OK"))
				.IsEnabled(false)
				.OnClicked_Lambda([this]()
				{
					bUserRequestedClose = true;
					if (ProgressWindow.IsValid())
					{
						ProgressWindow->RequestDestroyWindow();
					}
					return FReply::Handled();
				})
			]
		);

		FSlateApplication::Get().AddWindow(ProgressWindow.ToSharedRef(), true);
		ProgressWindow->BringToFront();
	}

	void SetProgressText(const FString& Text)
	{
		if (ProgressText.IsValid())
		{
			ProgressText->SetText(FText::FromString(Text));
		}
	}

	void AddError(const FString& ContainerName, const FString& ErrorMessage)
	{
		LoadErrors.Add(FContainerLoadError(ContainerName, ErrorMessage, EContainerLoadSeverity::Error));
	}

	void AddWarning(const FString& ContainerName, const FString& WarningMessage)
	{
		LoadErrors.Add(FContainerLoadError(ContainerName, WarningMessage, EContainerLoadSeverity::Warning));
	}

	void AddStatusMessage(const FString& Message)
	{
		StatusLog.Add(Message);
	}

	void SetFinished()
	{
		bLoadingFinished = true;
		UpdateErrorStatusDisplay();
		if (OkButton.IsValid())
		{
			OkButton->SetEnabled(true);
		}
	}

	void Refresh()
	{
		UpdateErrorStatusDisplay();
	}

	bool IsUserRequestedClose() const { return bUserRequestedClose; }
	TSharedPtr<SWindow> GetWindow() const { return ProgressWindow; }
	int32 GetErrorCount() const { return LoadErrors.Num(); }

private:
	void UpdateErrorStatusDisplay()
	{
		if (!ErrorText.IsValid())
		{
			return;
		}

		FString LogDisplay;

		TArray<const FContainerLoadError*> Errors;
		TArray<const FContainerLoadError*> Warnings;
		for (const FContainerLoadError& LoadError : LoadErrors)
		{
			if (LoadError.Severity == EContainerLoadSeverity::Error)
			{
				Errors.Add(&LoadError);
			}
			else
			{
				Warnings.Add(&LoadError);
			}
		}

		if (Errors.Num() > 0)
		{
			LogDisplay += TEXT("=== ERRORS ===\n\n");
			for (const FContainerLoadError* Error : Errors)
			{
				LogDisplay += FString::Printf(TEXT("[%s]: %s\n\n"), *Error->ContainerName, *Error->ErrorMessage);
			}
		}

		if (Warnings.Num() > 0)
		{
			if (Errors.Num() > 0)
			{
				LogDisplay += TEXT("\n");
			}
			LogDisplay += TEXT("=== WARNINGS ===\n\n");
			for (const FContainerLoadError* Warning : Warnings)
			{
				LogDisplay += FString::Printf(TEXT("[%s]: %s\n\n"), *Warning->ContainerName, *Warning->ErrorMessage);
			}
		}

		if (StatusLog.Num() > 0)
		{
			if (Errors.Num() > 0 || Warnings.Num() > 0)
			{
				LogDisplay += TEXT("\n");
			}
			LogDisplay += TEXT("=== STATUS ===\n\n");
			for (const FString& StatusMsg : StatusLog)
			{
				LogDisplay += StatusMsg + TEXT("\n");
			}
		}

		if (LoadErrors.Num() == 0 && StatusLog.Num() == 0)
		{
			LogDisplay = TEXT("Loading...");
		}

		ErrorText->SetText(FText::FromString(LogDisplay));
	}

	TSharedPtr<SWindow> ProgressWindow;
	TSharedPtr<STextBlock> ProgressText;
	TSharedPtr<STextBlock> ErrorText;
	TSharedPtr<SButton> OkButton;

	TArray<FContainerLoadError> LoadErrors;
	TArray<FString> StatusLog;

	int32 TotalTocs;
	bool bLoadingFinished;
	bool bUserRequestedClose;
};

// ============================================================================
// SIoStoreDependencyViewer::Construct
// ============================================================================

void SIoStoreDependencyViewer::Construct(const FArguments& InArgs)
{
	FString InitialPath = InArgs._InitialPath;

	// Create the loader — widget's thin consumer
	Loader = MakeShared<FIoStoreLoader>();

	// Initialize graph view mode options
	GraphViewModeOptions.Add(MakeShared<FString>(TEXT("Selected Asset Dependencies")));
	GraphViewModeOptions.Add(MakeShared<FString>(TEXT("All Assets")));
	GraphViewModeOptions.Add(MakeShared<FString>(TEXT("Container Dependencies")));

	// Build file menu bar
	FMenuBarBuilder MenuBarBuilder(nullptr);
	MenuBarBuilder.AddPullDownMenu(
		LOCTEXT("FileMenu", "File"),
		LOCTEXT("FileMenuTooltip", "File operations"),
		FNewMenuDelegate::CreateSP(this, &SIoStoreDependencyViewer::MakeFileMenu));
	TSharedRef<SWidget> MenuBarWidget = MenuBarBuilder.MakeWidget();

	ChildSlot
	[
		SNew(SVerticalBox)

		// File menu bar
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			MenuBarWidget
		]

		// Toolbar (Load/Refresh/Clear/Cloud actions live in the File menu now;
		// only navigation + status remain on the toolbar).
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(2.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(2.0f)
			[
				SNew(SButton)
				.Text(LOCTEXT("NavigateBack", "<"))
				.ToolTipText(LOCTEXT("NavigateBackTooltip", "Go to previous asset"))
				.OnClicked(this, &SIoStoreDependencyViewer::OnNavigateBackClicked)
				.IsEnabled(this, &SIoStoreDependencyViewer::CanNavigateBack)
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(2.0f)
			[
				SNew(SButton)
				.Text(LOCTEXT("NavigateForward", ">"))
				.ToolTipText(LOCTEXT("NavigateForwardTooltip", "Go to next asset"))
				.OnClicked(this, &SIoStoreDependencyViewer::OnNavigateForwardClicked)
				.IsEnabled(this, &SIoStoreDependencyViewer::CanNavigateForward)
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.HAlign(HAlign_Right)
			.Padding(2.0f)
			[
				SAssignNew(StatusText, STextBlock)
				.Text(LOCTEXT("ReadyStatus", "Ready - Load a directory containing .utoc/.uondemandtoc files"))
			]
		]

		// Main content area
		+ SVerticalBox::Slot()
		.FillHeight(1.0f)
		[
			SNew(SSplitter)
			.Orientation(Orient_Horizontal)

			// Left panel: Asset list with search
			+ SSplitter::Slot()
			.Value(0.25f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(4.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.FillWidth(1.0f)
					[
						SAssignNew(SearchBox, SSearchBox)
						.HintText(LOCTEXT("SearchHint", "Search by name, chunk ID, or package ID..."))
						.OnTextChanged(this, &SIoStoreDependencyViewer::OnSearchTextChanged)
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(6.0f, 0.0f, 0.0f, 0.0f)
					[
						SAssignNew(SearchIncludeTagsCheckBox, SCheckBox)
						.IsChecked(ECheckBoxState::Unchecked)
						.ToolTipText(LOCTEXT("SearchTagsTooltip",
							"When enabled, the search box also matches asset tag strings."))
						.OnCheckStateChanged_Lambda([this](ECheckBoxState NewState)
						{
							bSearchIncludeTags = (NewState == ECheckBoxState::Checked);
							UpdateAssetList();
						})
						[
							SNew(STextBlock).Text(LOCTEXT("SearchTagsLabel", "Match tags"))
						]
					]
				]
				+ SVerticalBox::Slot()
				.FillHeight(1.0f)
				[
					SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
					.Padding(4.0f)
					[
						SAssignNew(AssetListView, SListView<TSharedPtr<FIoStoreAssetInfo>>)
						.ListItemsSource(&FilteredAssets)
						.OnGenerateRow(this, &SIoStoreDependencyViewer::OnGenerateRowForAssetList)
						.OnSelectionChanged(this, &SIoStoreDependencyViewer::OnAssetListSelectionChanged)
						.SelectionMode(ESelectionMode::Single)
					]
				]

				// Search summary panel — async rollup of size + per-extension counts over
				// FilteredAssets. Collapsed by default; debounce kick-off lives at the
				// tail of UpdateAssetList().
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SAssignNew(SearchSummaryPanel, SSearchSummaryPanel)
				]
			]

			// Middle panel: Asset info and dependencies
			+ SSplitter::Slot()
			.Value(0.35f)
			[
				SNew(SVerticalBox)

				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(4.0f)
				[
					SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
					.Padding(8.0f)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot()
						.AutoHeight()
						[
							SNew(STextBlock)
							.Text(LOCTEXT("AssetInfoHeader", "Asset Information"))
							.Font(FAppStyle::GetFontStyle("BoldFont"))
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(0.0f, 4.0f, 0.0f, 0.0f)
						[
							// Read-only editable so the asset details can be selected and Ctrl+C'd.
							// STextBlock would be display-only; IsReadOnly(true) blocks edits but
							// keeps selection + clipboard.
							SAssignNew(AssetInfoText, SMultiLineEditableText)
							.Text(LOCTEXT("NoAssetSelected", "Select an asset to view details"))
							.AutoWrapText(true)
							.IsReadOnly(true)
						]
					]
				]

				+ SVerticalBox::Slot()
				.FillHeight(0.33f)
				.Padding(4.0f)
				[
					SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
					.Padding(4.0f)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(4.0f)
						[
							SNew(STextBlock)
							.Text(LOCTEXT("ReferencersHeader", "Referencers (Assets that depend on this)"))
							.Font(FAppStyle::GetFontStyle("BoldFont"))
						]
						+ SVerticalBox::Slot()
						.FillHeight(1.0f)
						[
							SAssignNew(ReferencersListView, SListView<TSharedPtr<FAssetDependency>>)
							.ListItemsSource(&CurrentReferencers)
							.OnGenerateRow(this, &SIoStoreDependencyViewer::OnGenerateRowForDependencyList)
							.OnSelectionChanged(this, &SIoStoreDependencyViewer::OnDependencyListSelectionChanged)
							.SelectionMode(ESelectionMode::Single)
							.OnContextMenuOpening(this, &SIoStoreDependencyViewer::OnReferencersContextMenuOpening)
						]
					]
				]

				+ SVerticalBox::Slot()
				.FillHeight(0.33f)
				.Padding(4.0f)
				[
					SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
					.Padding(4.0f)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(4.0f)
						[
							SNew(STextBlock)
							.Text(LOCTEXT("HardDepsHeader", "Hard Dependencies"))
							.Font(FAppStyle::GetFontStyle("BoldFont"))
						]
						+ SVerticalBox::Slot()
						.FillHeight(1.0f)
						[
							SAssignNew(HardDependenciesListView, SListView<TSharedPtr<FAssetDependency>>)
							.ListItemsSource(&CurrentHardDependencies)
							.OnGenerateRow(this, &SIoStoreDependencyViewer::OnGenerateRowForDependencyList)
							.OnSelectionChanged(this, &SIoStoreDependencyViewer::OnDependencyListSelectionChanged)
							.SelectionMode(ESelectionMode::Single)
							.OnContextMenuOpening(this, &SIoStoreDependencyViewer::OnHardDepsContextMenuOpening)
						]
					]
				]

				+ SVerticalBox::Slot()
				.FillHeight(0.33f)
				.Padding(4.0f)
				[
					SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
					.Padding(4.0f)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(4.0f)
						[
							SNew(STextBlock)
							.Text(LOCTEXT("SoftDepsHeader", "Soft Dependencies"))
							.Font(FAppStyle::GetFontStyle("BoldFont"))
						]
						+ SVerticalBox::Slot()
						.FillHeight(1.0f)
						[
							SAssignNew(SoftDependenciesListView, SListView<TSharedPtr<FAssetDependency>>)
							.ListItemsSource(&CurrentSoftDependencies)
							.OnGenerateRow(this, &SIoStoreDependencyViewer::OnGenerateRowForDependencyList)
							.OnSelectionChanged(this, &SIoStoreDependencyViewer::OnDependencyListSelectionChanged)
							.SelectionMode(ESelectionMode::Single)
							.OnContextMenuOpening(this, &SIoStoreDependencyViewer::OnSoftDepsContextMenuOpening)
						]
					]
				]
			]

			// Right panel: Dependency graph with depth control
			+ SSplitter::Slot()
			.Value(0.4f)
			[
				SNew(SVerticalBox)

				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(4.0f, 4.0f, 4.0f, 2.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(4.0f, 0.0f)
					[
						SNew(STextBlock)
						.Text(LOCTEXT("ViewModeLabel", "View:"))
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.Padding(4.0f, 0.0f)
					[
						SAssignNew(GraphViewModeComboBox, SComboBox<TSharedPtr<FString>>)
						.OptionsSource(&GraphViewModeOptions)
						.OnGenerateWidget(this, &SIoStoreDependencyViewer::OnGenerateGraphViewModeWidget)
						.OnSelectionChanged(this, &SIoStoreDependencyViewer::OnGraphViewModeChanged)
						.Content()
						[
							SNew(STextBlock)
							.Text(this, &SIoStoreDependencyViewer::GetCurrentGraphViewModeText)
						]
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(10.0f, 0.0f)
					[
						SNew(STextBlock)
						.Text(LOCTEXT("DepthLabel", "Graph Depth:"))
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.Padding(4.0f, 0.0f)
					[
						SNew(SSpinBox<int32>)
						.MinValue(1)
						.MaxValue(10)
						.Value(this, &SIoStoreDependencyViewer::GetCurrentDepth)
						.OnValueChanged(this, &SIoStoreDependencyViewer::OnDepthChanged)
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(10.0f, 0.0f)
					[
						SNew(STextBlock)
						.Text(LOCTEXT("ReferencerDepthLabel", "Referencer Depth:"))
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.Padding(4.0f, 0.0f)
					[
						SNew(SSpinBox<int32>)
						.MinValue(0)
						.MaxValue(10)
						.Value(this, &SIoStoreDependencyViewer::GetCurrentReferencerDepth)
						.OnValueChanged(this, &SIoStoreDependencyViewer::OnReferencerDepthChanged)
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.Padding(10.0f, 0.0f)
					[
						SNew(SButton)
						.Text(LOCTEXT("ZoomToFit", "Zoom to Fit"))
						.OnClicked(this, &SIoStoreDependencyViewer::OnZoomToFitClicked)
					]
				]

				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(4.0f, 2.0f, 4.0f, 4.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(4.0f, 0.0f)
					[
						SNew(STextBlock)
						.Text(LOCTEXT("GraphSearchLabel", "Search:"))
					]
					+ SHorizontalBox::Slot()
					.FillWidth(1.0f)
					.Padding(4.0f, 0.0f)
					[
						SNew(SSearchBox)
						.HintText(LOCTEXT("GraphSearchHint", "Regex pattern..."))
						.OnTextChanged(this, &SIoStoreDependencyViewer::OnGraphSearchTextChanged)
					]
				]

				+ SVerticalBox::Slot()
				.FillHeight(1.0f)
				.Padding(4.0f)
				[
					SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
					.Padding(0.0f)
					[
						SAssignNew(GraphPanel, SDependencyGraphPanel)
						.OnNodeActivated_Lambda([this](TSharedPtr<FIoStoreAssetInfo> Asset)
						{
							// Double-click in the graph navigates to that asset, matching
							// the behaviour of selecting it from the asset list.
							if (Asset.IsValid())
							{
								NavigateToAsset(Asset, /*bAddToHistory=*/true);
							}
						})
					]
				]
			]
		]
	];

	// Auto-load if path specified
	if (!InitialPath.IsEmpty())
	{
		RegisterActiveTimer(0.1f, FWidgetActiveTimerDelegate::CreateLambda(
			[this, InitialPath](double, float) -> EActiveTimerReturnType
			{
				LoadFromDirectory(InitialPath);
				return EActiveTimerReturnType::Stop;
			}));
	}
}

// ============================================================================
// Destructor
// ============================================================================

SIoStoreDependencyViewer::~SIoStoreDependencyViewer()
{
	// Wait for any in-flight background task before destroying data
	WaitForBackgroundTask();

	// Clear text widgets FIRST to prevent ICU shutdown crash
	if (StatusText.IsValid())
	{
		StatusText->SetText(FText::GetEmpty());
	}
	if (AssetInfoText.IsValid())
	{
		AssetInfoText->SetText(FText::GetEmpty());
	}

	if (AssetListView.IsValid())
	{
		AssetListView->ClearSelection();
	}
	if (HardDependenciesListView.IsValid())
	{
		HardDependenciesListView->ClearSelection();
	}
	if (SoftDependenciesListView.IsValid())
	{
		SoftDependenciesListView->ClearSelection();
	}
	if (GraphPanel.IsValid())
	{
		GraphPanel->RebuildGraph(nullptr, nullptr, 0);
	}

	// Drop the loader — its destructor waits for any in-flight task
	Loader.Reset();

	FilteredAssets.Empty();
	CurrentHardDependencies.Empty();
	CurrentSoftDependencies.Empty();
	CurrentReferencers.Empty();
	CurrentSelectedAsset.Reset();

	StatusText.Reset();
	AssetInfoText.Reset();
	AssetListView.Reset();
	HardDependenciesListView.Reset();
	SoftDependenciesListView.Reset();
	SearchBox.Reset();
	SearchIncludeTagsCheckBox.Reset();
	GraphPanel.Reset();
}

// ============================================================================
// IsOperationInProgress / WaitForBackgroundTask
// ============================================================================

bool SIoStoreDependencyViewer::IsOperationInProgress() const
{
	// Summary panel reads FIoStoreAssetInfo storage off-thread without taking the
	// loader's SharedDataLock; the export entry walks the same storage under lock.
	// Including the panel here gates BeginExport*ToJson and the script runner's
	// poll loop on the worker draining, so the two never overlap.
	return (Loader.IsValid() && Loader->IsOperationInProgress())
		|| (SearchSummaryPanel.IsValid() && SearchSummaryPanel->IsBusy());
}

void SIoStoreDependencyViewer::WaitForBackgroundTask()
{
	// Drain the panel first so its worker stops touching FIoStoreAssetInfo before
	// Loader->WaitForBackgroundTask() drops the loader's task handle (and ClearData
	// callers go on to drop AllAssets).
	if (SearchSummaryPanel.IsValid())
	{
		SearchSummaryPanel->WaitForBackgroundTask();
	}
	if (Loader.IsValid())
	{
		Loader->WaitForBackgroundTask();
	}
}

// ============================================================================
// Button handlers
// ============================================================================

FReply SIoStoreDependencyViewer::OnLoadDirectoryClicked()
{
	if (IsOperationInProgress()) return FReply::Handled();

	IDesktopPlatform* DesktopPlatform = FDesktopPlatformModule::Get();
	if (!DesktopPlatform)
	{
		return FReply::Handled();
	}

	FString SelectedDirectory;
	const bool bOpened = DesktopPlatform->OpenDirectoryDialog(
		FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr),
		TEXT("Select Cooked Build Directory (e.g., .../WindowsClient/FortniteGame/Content/Paks)"),
		TEXT(""),
		SelectedDirectory
	);

	if (bOpened)
	{
		LoadFromDirectory(SelectedDirectory);
	}

	return FReply::Handled();
}

FReply SIoStoreDependencyViewer::OnRefreshClicked()
{
	if (IsOperationInProgress()) return FReply::Handled();
	UpdateAssetList();
	StatusText->SetText(FText::FromString(FString::Printf(TEXT("Refreshed - %d assets displayed"), FilteredAssets.Num())));
	return FReply::Handled();
}

FReply SIoStoreDependencyViewer::OnClearClicked()
{
	if (IsOperationInProgress()) return FReply::Handled();
	ClearAllData();
	StatusText->SetText(LOCTEXT("Cleared", "Cleared all data"));
	return FReply::Handled();
}

FReply SIoStoreDependencyViewer::OnCloudDownloadClicked()
{
	if (IsOperationInProgress()) return FReply::Handled();

	// Don't clear current data here — if the user cancels the dialog they should keep
	// what they had loaded. ClearAllData runs inside BeginLoadCloudBuild only when
	// a download was actually initiated and we're about to load the new build.

	TSharedRef<SWindow> CloudDownloadWindow = SNew(SWindow)
		.Title(LOCTEXT("CloudDownloadTitle", "Cloud Download"))
		.ClientSize(FVector2D(800, 600))
		.SupportsMaximize(false)
		.SupportsMinimize(false);

	TSharedRef<SCloudDownloadDialog> CloudDownloadDialog = SNew(SCloudDownloadDialog, CloudDownloadWindow);
	CloudDownloadWindow->SetContent(CloudDownloadDialog);

	FSlateApplication::Get().AddModalWindow(CloudDownloadWindow, FSlateApplication::Get().GetActiveTopLevelWindow());

	// If download was initiated and completed, auto-load the downloaded files
	if (CloudDownloadDialog->WasDownloadInitiated())
	{
		FString DownloadDir = CloudDownloadDialog->GetDownloadDirectory();
		if (!DownloadDir.IsEmpty() && FPaths::DirectoryExists(DownloadDir))
		{
			// Build a config from the dialog, invoke BeginLoadCloudBuild
			IoStoreConfig::FCloudBuildConfig Config;
			Config.Namespace = CloudDownloadDialog->GetCloudNamespace();
			Config.BucketId = CloudDownloadDialog->GetCloudBucket();
			Config.BuildId = CloudDownloadDialog->GetCloudBuildId();
			Config.Host = CloudDownloadDialog->GetProxyUrl();
			Config.DownloadDirectory = DownloadDir;
			Config.bPartialDownload = CloudDownloadDialog->WasPartialDownloadUsed();

			// Give zen.exe time to finish background operations before scanning for files
			UE_LOGF(LogIoStoreDependencyViewer, Display, "Waiting for file system to stabilize...");
			FPlatformProcess::Sleep(1.0f);

			BeginLoadCloudBuild(Config);
		}
	}

	return FReply::Handled();
}

FReply SIoStoreDependencyViewer::OnLoadCloudBuildClicked()
{
	if (IsOperationInProgress()) return FReply::Handled();

	IDesktopPlatform* DesktopPlatform = FDesktopPlatformModule::Get();
	if (!DesktopPlatform)
	{
		return FReply::Handled();
	}

	TArray<FString> OutFiles;
	const bool bOpened = DesktopPlatform->OpenFileDialog(
		FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr),
		TEXT("Select download.ini from a previously downloaded cloud build"),
		TEXT(""),
		TEXT(""),
		TEXT("Configuration Files (*.ini)|*.ini"),
		EFileDialogFlags::None,
		OutFiles
	);

	if (bOpened && OutFiles.Num() > 0)
	{
		IoStoreConfig::FCloudBuildConfig Config;
		if (IoStoreConfig::ParseDownloadIni(OutFiles[0], Config))
		{
			BeginLoadCloudBuild(Config);
		}
	}

	return FReply::Handled();
}

// ============================================================================
// Async API — thin wrappers that set up the progress dialog + delegate to loader
// ============================================================================

bool SIoStoreDependencyViewer::LoadFromDirectory(const FString& DirectoryPath)
{
	return BeginLoadFromDirectory(DirectoryPath);
}

bool SIoStoreDependencyViewer::BeginLoadFromDirectory(const FString& DirectoryPath)
{
	if (IsOperationInProgress() || !Loader.IsValid())
	{
		return false;
	}

	// Pre-validate before destroying current state. The loader will run the same check
	// internally, but by then we'd have already cleared the user's loaded data — a typo or
	// stale InitialPath would silently wipe a successfully-loaded build with no recovery.
	if (!FPaths::DirectoryExists(DirectoryPath))
	{
		UE_LOGF(LogIoStoreDependencyViewer, Error, "Directory does not exist: %ls", *DirectoryPath);
		if (StatusText.IsValid())
		{
			StatusText->SetText(FText::FromString(FString::Printf(TEXT("Directory does not exist: %s"), *DirectoryPath)));
		}
		return false;
	}

	// Clear UI/data state before loading (mirrors BeginLoadCloudBuild). Caller is responsible
	// for the cancel-vs-commit decision; once we're here, the user committed to a load.
	ClearAllData();

	// Create progress dialog (kept alive as member, not stack-local)
	ActiveProgressDialog = MakeShared<FContainerLoadingProgress>(1);

	if (!Loader->BeginLoadFromDirectory(DirectoryPath))
	{
		ActiveProgressDialog.Reset();
		return false;
	}

	StartProgressPolling();
	return true;
}

bool SIoStoreDependencyViewer::BeginLoadCloudBuild(const IoStoreConfig::FCloudBuildConfig& Config)
{
	if (IsOperationInProgress() || !Loader.IsValid())
	{
		return false;
	}

	// Pre-validate before destroying current state. The loader will also re-check
	// internally (looking for .utoc files); we duplicate the directory-existence check
	// here so a bad config doesn't wipe a successfully-loaded build before failing.
	if (Config.DownloadDirectory.IsEmpty() || !FPaths::DirectoryExists(Config.DownloadDirectory))
	{
		UE_LOGF(LogIoStoreDependencyViewer, Error, "Cloud build download directory does not exist: %ls", *Config.DownloadDirectory);
		if (StatusText.IsValid())
		{
			StatusText->SetText(FText::FromString(FString::Printf(TEXT("Download directory does not exist: %s"), *Config.DownloadDirectory)));
		}
		return false;
	}

	// Clear UI/data state before loading
	ClearAllData();

	UE_LOGF(LogIoStoreDependencyViewer, Display, "Loading cloud build: %ls/%ls/%ls from %ls",
		*Config.Namespace, *Config.BucketId, *Config.BuildId, *Config.DownloadDirectory);

	// Create progress dialog
	ActiveProgressDialog = MakeShared<FContainerLoadingProgress>(1);

	if (!Loader->BeginLoadCloudBuild(Config))
	{
		ActiveProgressDialog.Reset();
		if (StatusText.IsValid())
		{
			StatusText->SetText(LOCTEXT("LoadFailed", "Failed to load IoStore containers"));
		}
		return false;
	}

	StartProgressPolling();
	return true;
}

bool SIoStoreDependencyViewer::BeginExportAssetsToJson(const FString& OutputPath)
{
	if (IsOperationInProgress() || !Loader.IsValid())
	{
		return false;
	}

	PendingExportPath = OutputPath;
	if (StatusText.IsValid())
	{
		StatusText->SetText(FText::FromString(FString::Printf(TEXT("Exporting assets to %s..."), *OutputPath)));
	}

	if (!Loader->BeginExportAssetsToJson(OutputPath))
	{
		PendingExportPath.Empty();
		return false;
	}

	StartProgressPolling();
	return true;
}

bool SIoStoreDependencyViewer::BeginExportDepsToJson(const FString& OutputPath, const FString& RootPackage, int32 Depth)
{
	if (IsOperationInProgress() || !Loader.IsValid())
	{
		return false;
	}

	PendingExportPath = OutputPath;
	if (StatusText.IsValid())
	{
		StatusText->SetText(FText::FromString(FString::Printf(TEXT("Exporting dependencies to %s..."), *OutputPath)));
	}

	if (!Loader->BeginExportDepsToJson(OutputPath, RootPackage, Depth))
	{
		PendingExportPath.Empty();
		return false;
	}

	StartProgressPolling();
	return true;
}

void SIoStoreDependencyViewer::StartProgressPolling()
{
	if (bProgressTimerActive)
	{
		return;
	}
	bProgressTimerActive = true;

	RegisterActiveTimer(0.033f, FWidgetActiveTimerDelegate::CreateLambda(
		[this](double /*InCurrentTime*/, float /*InDeltaTime*/) -> EActiveTimerReturnType
	{
		PollAsyncOperation();
		if (IsOperationInProgress())
		{
			return EActiveTimerReturnType::Continue;
		}
		bProgressTimerActive = false;
		return EActiveTimerReturnType::Stop;
	}));
}

// ============================================================================
// ClearAllData
// ============================================================================

void SIoStoreDependencyViewer::ClearAllData()
{
	// Reset UI-owned state
	FilteredAssets.Empty();
	CurrentHardDependencies.Empty();
	CurrentSoftDependencies.Empty();
	CurrentReferencers.Empty();
	CurrentSelectedAsset.Reset();
	CurrentSearchText.Empty();

	NavigationHistory.Empty();
	NavigationHistoryIndex = -1;

	// Drop loader data + release file handles
	if (Loader.IsValid())
	{
		Loader->ClearData();
	}

	// Refresh widgets
	if (AssetListView.IsValid())
	{
		AssetListView->RequestListRefresh();
	}
	if (HardDependenciesListView.IsValid())
	{
		HardDependenciesListView->RequestListRefresh();
	}
	if (SoftDependenciesListView.IsValid())
	{
		SoftDependenciesListView->RequestListRefresh();
	}
	if (ReferencersListView.IsValid())
	{
		ReferencersListView->RequestListRefresh();
	}
	if (SearchBox.IsValid())
	{
		SearchBox->SetText(FText::GetEmpty());
	}
	if (GraphPanel.IsValid())
	{
		GraphPanel->RebuildGraph(nullptr, nullptr, 0);
	}
	if (SearchSummaryPanel.IsValid())
	{
		SearchSummaryPanel->Reset();
	}
}

// ============================================================================
// UI update functions
// ============================================================================

void SIoStoreDependencyViewer::UpdateAssetList()
{
	FilteredAssets.Empty();

	if (!Loader.IsValid())
	{
		if (AssetListView.IsValid())
		{
			AssetListView->RequestListRefresh();
		}
		return;
	}

	FScopeLock Lock(&Loader->GetDataLock());
	const TArray<TSharedPtr<FIoStoreAssetInfo>>& AllAssets = Loader->GetAllAssets();

	if (CurrentSearchText.IsEmpty())
	{
		FilteredAssets = AllAssets;
	}
	else
	{
		// ChunkId / PackageId search compares against their hex stringification,
		// which would heap-allocate per asset (millions of FStrings per keystroke
		// on large builds). Skip those two branches when the query can't possibly
		// match a hex string. Decided once per call.
		const bool bSearchTextIsHex = [&]()
		{
			for (TCHAR C : CurrentSearchText)
			{
				if (!FChar::IsHexDigit(C))
				{
					return false;
				}
			}
			return true;
		}();

		for (const TSharedPtr<FIoStoreAssetInfo>& Asset : AllAssets)
		{
			bool bMatches = false;

			if (Asset->FileName.Contains(CurrentSearchText))
			{
				bMatches = true;
			}
			else if (Asset->ContainerName.Contains(CurrentSearchText))
			{
				bMatches = true;
			}
			else if (bSearchTextIsHex && LexToString(Asset->ChunkId).Contains(CurrentSearchText))
			{
				bMatches = true;
			}
			else if (bSearchTextIsHex && Asset->PackageId.IsValid() && LexToString(Asset->PackageId).Contains(CurrentSearchText))
			{
				bMatches = true;
			}
			else if (!Asset->PackageName.IsEmpty() && Asset->PackageName.Contains(CurrentSearchText))
			{
				bMatches = true;
			}
			else if (bSearchIncludeTags)
			{
				for (const FString& AssetTag : Asset->Tags)
				{
					if (AssetTag.Contains(CurrentSearchText))
					{
						bMatches = true;
						break;
					}
				}
			}

			if (bMatches)
			{
				FilteredAssets.Add(Asset);
			}
		}
	}

	if (AssetListView.IsValid())
	{
		AssetListView->RequestListRefresh();
	}

	// Kick off (or restart) the debounced size/extension rollup over the new
	// FilteredAssets. The panel owns its own scheduling; this is fire-and-forget.
	if (SearchSummaryPanel.IsValid())
	{
		SearchSummaryPanel->RequestRecompute(FilteredAssets);
	}
}

void SIoStoreDependencyViewer::UpdateAssetInfoPanel(TSharedPtr<FIoStoreAssetInfo> AssetInfo)
{
	if (!AssetInfo.IsValid())
	{
		AssetInfoText->SetText(LOCTEXT("NoAssetSelected", "Select an asset to view details"));
		CurrentHardDependencies.Empty();
		CurrentSoftDependencies.Empty();
		CurrentReferencers.Empty();

		if (HardDependenciesListView.IsValid())
		{
			HardDependenciesListView->RequestListRefresh();
		}
		if (SoftDependenciesListView.IsValid())
		{
			SoftDependenciesListView->RequestListRefresh();
		}
		if (ReferencersListView.IsValid())
		{
			ReferencersListView->RequestListRefresh();
		}
		return;
	}

	// Get referencers count
	int32 ReferencersCount = 0;
	if (AssetInfo->PackageId.IsValid() && Loader.IsValid())
	{
		FScopeLock Lock(&Loader->GetDataLock());
		if (const TArray<FAssetDependency>* Referencers = Loader->GetPackageIdToReferencers().Find(AssetInfo->PackageId))
		{
			ReferencersCount = Referencers->Num();
		}
	}

	// "Exclusive" = this asset alone; "Inclusive" = this asset + every asset
	// reachable through hard deps (unique). Pre-computed by FIoStoreLoader::
	// ComputeInclusiveSizes after load — see IoStoreLoader.h for the definition.
	FString InfoString = FString::Printf(
		TEXT("File: %s\n")
		TEXT("Container: %s\n")
		TEXT("Package ID: %s\n")
		TEXT("Chunk ID: %s\n")
		TEXT("Exclusive Size: %llu bytes (%.2f MB)\n")
		TEXT("Exclusive Compressed: %llu bytes (%.2f MB)\n")
		TEXT("Inclusive Size: %llu bytes (%.2f MB)\n")
		TEXT("Inclusive Compressed: %llu bytes (%.2f MB)\n")
		TEXT("Compression: %s\n")
		TEXT("Partition: %d\n")
		TEXT("Hard Dependencies: %d\n")
		TEXT("Soft Dependencies: %d\n")
		TEXT("Referencers: %d"),
		*AssetInfo->FileName,
		*AssetInfo->ContainerName,
		AssetInfo->PackageId.IsValid() ? *LexToString(AssetInfo->PackageId) : TEXT("N/A"),
		*LexToString(AssetInfo->ChunkId),
		AssetInfo->Size,
		AssetInfo->Size / (1024.0 * 1024.0),
		AssetInfo->CompressedSize,
		AssetInfo->CompressedSize / (1024.0 * 1024.0),
		AssetInfo->InclusiveSize,
		AssetInfo->InclusiveSize / (1024.0 * 1024.0),
		AssetInfo->InclusiveCompressedSize,
		AssetInfo->InclusiveCompressedSize / (1024.0 * 1024.0),
		AssetInfo->bIsCompressed ? TEXT("Yes") : TEXT("No"),
		AssetInfo->PartitionIndex,
		AssetInfo->HardDependencies.Num(),
		AssetInfo->SoftDependencies.Num(),
		ReferencersCount
	);

	if (AssetInfo->Tags.Num() > 0)
	{
		InfoString += FString::Printf(TEXT("\nTags (%d): %s"),
			AssetInfo->Tags.Num(),
			*FString::Join(AssetInfo->Tags, TEXT(", ")));
	}

	AssetInfoText->SetText(FText::FromString(InfoString));

	CurrentHardDependencies.Empty();
	for (const FAssetDependency& Dep : AssetInfo->HardDependencies)
	{
		CurrentHardDependencies.Add(MakeShared<FAssetDependency>(Dep));
	}

	CurrentSoftDependencies.Empty();
	for (const FAssetDependency& Dep : AssetInfo->SoftDependencies)
	{
		CurrentSoftDependencies.Add(MakeShared<FAssetDependency>(Dep));
	}

	CurrentReferencers.Empty();
	if (AssetInfo->PackageId.IsValid() && Loader.IsValid())
	{
		FScopeLock Lock(&Loader->GetDataLock());
		if (const TArray<FAssetDependency>* Referencers = Loader->GetPackageIdToReferencers().Find(AssetInfo->PackageId))
		{
			for (const FAssetDependency& Ref : *Referencers)
			{
				CurrentReferencers.Add(MakeShared<FAssetDependency>(Ref));
			}
		}
	}

	if (HardDependenciesListView.IsValid())
	{
		HardDependenciesListView->RequestListRefresh();
	}
	if (SoftDependenciesListView.IsValid())
	{
		SoftDependenciesListView->RequestListRefresh();
	}
	if (ReferencersListView.IsValid())
	{
		ReferencersListView->RequestListRefresh();
	}
}

void SIoStoreDependencyViewer::BuildDependencyGraph(TSharedPtr<FIoStoreAssetInfo> RootAsset)
{
	if (!GraphPanel.IsValid() || !Loader.IsValid())
	{
		return;
	}

	switch (CurrentGraphViewMode)
	{
	case EGraphViewMode::SelectedAssetDependencies:
		if (RootAsset.IsValid())
		{
			FScopeLock Lock(&Loader->GetDataLock());
			GraphPanel->SetReferencerMap(&Loader->GetPackageIdToReferencers());
			GraphPanel->RebuildGraph(RootAsset, &Loader->GetPackageIdToAsset(), CurrentTreeDepth, CurrentReferencerDepth);
		}
		break;

	case EGraphViewMode::AllAssets:
		{
			FScopeLock Lock(&Loader->GetDataLock());
			GraphPanel->SetPackageIdToAssetMap(&Loader->GetPackageIdToAsset());
			GraphPanel->RebuildGraphAllAssets(FilteredAssets, CurrentSelectedAsset);
		}
		break;

	case EGraphViewMode::ContainerDependencies:
		{
			FScopeLock Lock(&Loader->GetDataLock());
			GraphPanel->SetPackageIdToAssetMap(&Loader->GetPackageIdToAsset());
			GraphPanel->RebuildGraphContainers(Loader->GetAllAssets());
		}
		break;
	}
}

// ============================================================================
// File menu
// ============================================================================

void SIoStoreDependencyViewer::MakeFileMenu(FMenuBuilder& MenuBuilder)
{
	// Load section
	MenuBuilder.BeginSection("Load", LOCTEXT("LoadSection", "Load"));
	MenuBuilder.AddMenuEntry(
		LOCTEXT("LoadDirectory", "Load Directory..."),
		LOCTEXT("LoadDirectoryTooltip", "Load IoStore containers from a cooked build directory"),
		FSlateIcon(),
		FUIAction(FExecuteAction::CreateLambda([this]() { OnLoadDirectoryClicked(); })));

	MenuBuilder.AddMenuEntry(
		LOCTEXT("CloudDownload", "Cloud Download..."),
		LOCTEXT("CloudDownloadTooltip", "Download builds from cloud storage"),
		FSlateIcon(),
		FUIAction(FExecuteAction::CreateLambda([this]() { OnCloudDownloadClicked(); })));

	MenuBuilder.AddMenuEntry(
		LOCTEXT("LoadCloudBuild", "Load Cloud Build..."),
		LOCTEXT("LoadCloudBuildTooltip", "Load a previously downloaded cloud build from download.ini"),
		FSlateIcon(),
		FUIAction(FExecuteAction::CreateLambda([this]() { OnLoadCloudBuildClicked(); })));
	MenuBuilder.EndSection();

	// View section
	MenuBuilder.BeginSection("View", LOCTEXT("ViewSection", "View"));
	MenuBuilder.AddMenuEntry(
		LOCTEXT("Refresh", "Refresh"),
		LOCTEXT("RefreshTooltip", "Refresh the asset list from currently-loaded data"),
		FSlateIcon(),
		FUIAction(FExecuteAction::CreateLambda([this]() { OnRefreshClicked(); })));

	MenuBuilder.AddMenuEntry(
		LOCTEXT("Clear", "Clear All Data"),
		LOCTEXT("ClearTooltip", "Discard the currently-loaded build and free its file handles"),
		FSlateIcon(),
		FUIAction(FExecuteAction::CreateLambda([this]() { OnClearClicked(); })));

	MenuBuilder.AddMenuEntry(
		LOCTEXT("ShowLog", "Show Log..."),
		LOCTEXT("ShowLogTooltip", "Open a window showing this session's engine log (useful for diagnosing failed downloads)"),
		FSlateIcon(),
		FUIAction(FExecuteAction::CreateLambda([this]()
		{
			SLogWindow::ShowWindow(FSlateApplication::Get().FindWidgetWindow(AsShared()));
		})));
	MenuBuilder.EndSection();

	// Export section
	MenuBuilder.BeginSection("Export", LOCTEXT("ExportSection", "Export"));
	MenuBuilder.AddMenuEntry(
		LOCTEXT("ExportAssetsJson", "Export Assets to JSON..."),
		LOCTEXT("ExportAssetsJsonTooltip", "Export all loaded assets and their metadata to a JSON file"),
		FSlateIcon(),
		FUIAction(FExecuteAction::CreateSP(this, &SIoStoreDependencyViewer::OnExportAssetsJsonClicked)));

	MenuBuilder.AddMenuEntry(
		LOCTEXT("ExportDepsJson", "Export All Dependencies to JSON..."),
		LOCTEXT("ExportDepsJsonTooltip", "Export full dependency table for all loaded assets"),
		FSlateIcon(),
		FUIAction(FExecuteAction::CreateSP(this, &SIoStoreDependencyViewer::OnExportDepsJsonClicked)));

	MenuBuilder.AddMenuEntry(
		LOCTEXT("ExportDepsSubgraphJson", "Export Dependency Subgraph to JSON..."),
		LOCTEXT("ExportDepsSubgraphJsonTooltip", "Export dependency tree from selected asset at current graph depth"),
		FSlateIcon(),
		FUIAction(FExecuteAction::CreateSP(this, &SIoStoreDependencyViewer::OnExportDepsSubgraphJsonClicked)));
	MenuBuilder.EndSection();
}

void SIoStoreDependencyViewer::OnExportAssetsJsonClicked()
{
	if (IsOperationInProgress()) return;
	if (!Loader.IsValid()) return;

	int32 AssetCount = 0;
	{
		FScopeLock Lock(&Loader->GetDataLock());
		AssetCount = Loader->GetAllAssets().Num();
	}

	if (AssetCount == 0)
	{
		FMessageDialog::Open(EAppMsgType::Ok,
			LOCTEXT("NoAssetsForExport", "No assets loaded. Load a directory or cloud build first."));
		return;
	}

	IDesktopPlatform* DesktopPlatform = FDesktopPlatformModule::Get();
	if (!DesktopPlatform)
		return;

	TArray<FString> OutFiles;
	if (DesktopPlatform->SaveFileDialog(
		FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr),
		TEXT("Export Assets to JSON"),
		TEXT(""),
		TEXT("assets.json"),
		TEXT("JSON Files (*.json)|*.json"),
		EFileDialogFlags::None,
		OutFiles) && OutFiles.Num() > 0)
	{
		BeginExportAssetsToJson(OutFiles[0]);
	}
}

void SIoStoreDependencyViewer::OnExportDepsJsonClicked()
{
	if (IsOperationInProgress()) return;
	if (!Loader.IsValid()) return;

	int32 AssetCount = 0;
	{
		FScopeLock Lock(&Loader->GetDataLock());
		AssetCount = Loader->GetAllAssets().Num();
	}

	if (AssetCount == 0)
	{
		FMessageDialog::Open(EAppMsgType::Ok,
			LOCTEXT("NoAssetsForDepsExport", "No assets loaded. Load a directory or cloud build first."));
		return;
	}

	IDesktopPlatform* DesktopPlatform = FDesktopPlatformModule::Get();
	if (!DesktopPlatform)
		return;

	TArray<FString> OutFiles;
	if (DesktopPlatform->SaveFileDialog(
		FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr),
		TEXT("Export Dependencies to JSON"),
		TEXT(""),
		TEXT("dependencies.json"),
		TEXT("JSON Files (*.json)|*.json"),
		EFileDialogFlags::None,
		OutFiles) && OutFiles.Num() > 0)
	{
		BeginExportDepsToJson(OutFiles[0]);
	}
}

void SIoStoreDependencyViewer::OnExportDepsSubgraphJsonClicked()
{
	if (IsOperationInProgress()) return;
	if (!Loader.IsValid()) return;

	int32 AssetCount = 0;
	{
		FScopeLock Lock(&Loader->GetDataLock());
		AssetCount = Loader->GetAllAssets().Num();
	}

	if (AssetCount == 0)
	{
		FMessageDialog::Open(EAppMsgType::Ok,
			LOCTEXT("NoAssetsForSubgraphExport", "No assets loaded. Load a directory or cloud build first."));
		return;
	}

	if (!CurrentSelectedAsset.IsValid())
	{
		FMessageDialog::Open(EAppMsgType::Ok,
			LOCTEXT("NoAssetSelected", "No asset selected. Select an asset first to use as the subgraph root."));
		return;
	}

	IDesktopPlatform* DesktopPlatform = FDesktopPlatformModule::Get();
	if (!DesktopPlatform)
		return;

	TArray<FString> OutFiles;
	if (DesktopPlatform->SaveFileDialog(
		FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr),
		TEXT("Export Dependency Subgraph to JSON"),
		TEXT(""),
		TEXT("subgraph.json"),
		TEXT("JSON Files (*.json)|*.json"),
		EFileDialogFlags::None,
		OutFiles) && OutFiles.Num() > 0)
	{
		FString RootPackage = CurrentSelectedAsset->PackageName;
		int32 Depth = CurrentTreeDepth;

		BeginExportDepsToJson(OutFiles[0], RootPackage, Depth);
	}
}

// ============================================================================
// Context menus
// ============================================================================

TSharedPtr<SWidget> SIoStoreDependencyViewer::OnReferencersContextMenuOpening()
{
	FMenuBuilder MenuBuilder(true, nullptr);

	MenuBuilder.AddMenuEntry(
		LOCTEXT("CopyReferencers", "Copy"),
		LOCTEXT("CopyReferencersTooltip", "Copy referencers to clipboard"),
		FSlateIcon(),
		FUIAction(FExecuteAction::CreateSP(this, &SIoStoreDependencyViewer::CopyReferencersToClipboard))
	);

	return MenuBuilder.MakeWidget();
}

TSharedPtr<SWidget> SIoStoreDependencyViewer::OnHardDepsContextMenuOpening()
{
	FMenuBuilder MenuBuilder(true, nullptr);

	MenuBuilder.AddMenuEntry(
		LOCTEXT("CopyHardDeps", "Copy"),
		LOCTEXT("CopyHardDepsTooltip", "Copy hard dependencies to clipboard"),
		FSlateIcon(),
		FUIAction(FExecuteAction::CreateSP(this, &SIoStoreDependencyViewer::CopyHardDepsToClipboard))
	);

	return MenuBuilder.MakeWidget();
}

TSharedPtr<SWidget> SIoStoreDependencyViewer::OnSoftDepsContextMenuOpening()
{
	FMenuBuilder MenuBuilder(true, nullptr);

	MenuBuilder.AddMenuEntry(
		LOCTEXT("CopySoftDeps", "Copy"),
		LOCTEXT("CopySoftDepsTooltip", "Copy soft dependencies to clipboard"),
		FSlateIcon(),
		FUIAction(FExecuteAction::CreateSP(this, &SIoStoreDependencyViewer::CopySoftDepsToClipboard))
	);

	return MenuBuilder.MakeWidget();
}

void SIoStoreDependencyViewer::CopyReferencersToClipboard()
{
	FString TextToCopy;
	for (const TSharedPtr<FAssetDependency>& Dep : CurrentReferencers)
	{
		if (Dep.IsValid())
		{
			TextToCopy += FString::Printf(TEXT("%s (%s)%s\n"),
				*Dep->PackageName,
				Dep->bIsSoftReference ? TEXT("Soft") : TEXT("Hard"),
				TEXT(""));
		}
	}

	if (!TextToCopy.IsEmpty())
	{
		FPlatformApplicationMisc::ClipboardCopy(*TextToCopy);
	}
}

void SIoStoreDependencyViewer::CopyHardDepsToClipboard()
{
	FString TextToCopy;
	for (const TSharedPtr<FAssetDependency>& Dep : CurrentHardDependencies)
	{
		if (Dep.IsValid())
		{
			TextToCopy += FString::Printf(TEXT("%s\n"), *Dep->PackageName);
		}
	}

	if (!TextToCopy.IsEmpty())
	{
		FPlatformApplicationMisc::ClipboardCopy(*TextToCopy);
	}
}

void SIoStoreDependencyViewer::CopySoftDepsToClipboard()
{
	FString TextToCopy;
	for (const TSharedPtr<FAssetDependency>& Dep : CurrentSoftDependencies)
	{
		if (Dep.IsValid())
		{
			TextToCopy += FString::Printf(TEXT("%s\n"), *Dep->PackageName);
		}
	}

	if (!TextToCopy.IsEmpty())
	{
		FPlatformApplicationMisc::ClipboardCopy(*TextToCopy);
	}
}

// ============================================================================
// Asset list row / selection
// ============================================================================

TSharedRef<ITableRow> SIoStoreDependencyViewer::OnGenerateRowForAssetList(TSharedPtr<FIoStoreAssetInfo> AssetInfo, const TSharedRef<STableViewBase>& OwnerTable)
{
	FString Subtitle = FString::Printf(
		TEXT("%s | %.2f MB excl | %.2f MB incl"),
		*AssetInfo->ContainerName,
		AssetInfo->Size / (1024.0 * 1024.0),
		AssetInfo->InclusiveSize / (1024.0 * 1024.0));
	if (AssetInfo->Tags.Num() > 0)
	{
		Subtitle += FString::Printf(TEXT(" | %d tag%s"),
			AssetInfo->Tags.Num(),
			AssetInfo->Tags.Num() == 1 ? TEXT("") : TEXT("s"));
	}

	return SNew(STableRow<TSharedPtr<FIoStoreAssetInfo>>, OwnerTable)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(STextBlock)
				.Text(FText::FromString(AssetInfo->FileName))
				.Font(FAppStyle::GetFontStyle("NormalFont"))
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(STextBlock)
				.Text(FText::FromString(Subtitle))
				.Font(FAppStyle::GetFontStyle("SmallFont"))
				.ColorAndOpacity(FLinearColor(0.7f, 0.7f, 0.7f))
			]
		];
}

void SIoStoreDependencyViewer::OnAssetListSelectionChanged(TSharedPtr<FIoStoreAssetInfo> AssetInfo, ESelectInfo::Type SelectInfo)
{
	CurrentSelectedAsset = AssetInfo;

	if (AssetInfo.IsValid() && SelectInfo != ESelectInfo::Direct && !bIsNavigating)
	{
		if (NavigationHistoryIndex >= 0 && NavigationHistoryIndex < NavigationHistory.Num() - 1)
		{
			NavigationHistory.RemoveAt(NavigationHistoryIndex + 1, NavigationHistory.Num() - NavigationHistoryIndex - 1);
		}

		NavigationHistory.Add(AssetInfo);
		NavigationHistoryIndex = NavigationHistory.Num() - 1;

		if (NavigationHistory.Num() > 50)
		{
			NavigationHistory.RemoveAt(0);
			NavigationHistoryIndex--;
		}
	}

	if (AssetInfo.IsValid())
	{
		UpdateAssetInfoPanel(AssetInfo);
		BuildDependencyGraph(AssetInfo);
		StatusText->SetText(FText::FromString(FString::Printf(TEXT("Selected: %s"), *AssetInfo->FileName)));
	}
	else
	{
		UpdateAssetInfoPanel(nullptr);
		if (GraphPanel.IsValid())
		{
			GraphPanel->RebuildGraph(nullptr, nullptr, 0);
		}
	}
}

TSharedRef<ITableRow> SIoStoreDependencyViewer::OnGenerateRowForDependencyList(TSharedPtr<FAssetDependency> Dependency, const TSharedRef<STableViewBase>& OwnerTable)
{
	if (!Dependency.IsValid())
	{
		return SNew(STableRow<TSharedPtr<FAssetDependency>>, OwnerTable)
			[
				SNew(STextBlock).Text(LOCTEXT("InvalidDep", "Invalid Dependency"))
			];
	}

	TSharedPtr<FIoStoreAssetInfo> DepAsset = Loader.IsValid() ? Loader->FindAssetByPackageId(Dependency->PackageId) : nullptr;
	FString DisplayName = DepAsset.IsValid() ? DepAsset->FileName : Dependency->PackageName;

	// Append "  [excl MB | incl MB]" so users can compare dep weights inline
	// without selecting each one. Skipped when the dep is unresolved (no entry
	// in PackageIdToAsset — e.g. dep points outside the loaded build).
	if (DepAsset.IsValid())
	{
		DisplayName += FString::Printf(
			TEXT("  [%.2f MB | %.2f MB incl]"),
			DepAsset->Size / (1024.0 * 1024.0),
			DepAsset->InclusiveSize / (1024.0 * 1024.0));
	}

	FString TooltipText = DepAsset.IsValid()
		? FString::Printf(
			TEXT("Package ID: %s\nExclusive: %llu bytes\nInclusive: %llu bytes (hard-dep rollup)"),
			*Dependency->PackageName, DepAsset->Size, DepAsset->InclusiveSize)
		: FString::Printf(TEXT("Package ID: %s"), *Dependency->PackageName);

	return SNew(STableRow<TSharedPtr<FAssetDependency>>, OwnerTable)
		[
			SNew(STextBlock)
			.Text(FText::FromString(DisplayName))
			.ToolTipText(FText::FromString(TooltipText))
		];
}

void SIoStoreDependencyViewer::OnDependencyListSelectionChanged(TSharedPtr<FAssetDependency> Dependency, ESelectInfo::Type SelectInfo)
{
	if (!Dependency.IsValid())
	{
		return;
	}

	TSharedPtr<FIoStoreAssetInfo> DepAsset = Loader.IsValid() ? Loader->FindAssetByPackageId(Dependency->PackageId) : nullptr;
	if (DepAsset.IsValid() && AssetListView.IsValid())
	{
		if (!CurrentSearchText.IsEmpty() && SearchBox.IsValid())
		{
			CurrentSearchText.Empty();
			SearchBox->SetText(FText::GetEmpty());
			UpdateAssetList();
		}

		AssetListView->SetSelection(DepAsset);
		AssetListView->RequestScrollIntoView(DepAsset);
	}
}

// ============================================================================
// Depth / graph controls
// ============================================================================

void SIoStoreDependencyViewer::OnDepthChanged(int32 NewDepth)
{
	CurrentTreeDepth = NewDepth;
	if (CurrentSelectedAsset.IsValid())
	{
		BuildDependencyGraph(CurrentSelectedAsset);
	}
}

void SIoStoreDependencyViewer::OnReferencerDepthChanged(int32 NewDepth)
{
	CurrentReferencerDepth = NewDepth;
	if (CurrentSelectedAsset.IsValid())
	{
		BuildDependencyGraph(CurrentSelectedAsset);
	}
}

FReply SIoStoreDependencyViewer::OnZoomToFitClicked()
{
	if (GraphPanel.IsValid())
	{
		GraphPanel->ZoomToFit();
	}
	return FReply::Handled();
}

void SIoStoreDependencyViewer::OnGraphSearchTextChanged(const FText& InText)
{
	if (GraphPanel.IsValid())
	{
		GraphPanel->OnGraphSearchTextChanged(InText);
	}
}

void SIoStoreDependencyViewer::OnGraphViewModeChanged(TSharedPtr<FString> NewMode, ESelectInfo::Type SelectInfo)
{
	if (!NewMode.IsValid())
	{
		return;
	}

	if (*NewMode == TEXT("Selected Asset Dependencies"))
	{
		CurrentGraphViewMode = EGraphViewMode::SelectedAssetDependencies;
	}
	else if (*NewMode == TEXT("All Assets"))
	{
		CurrentGraphViewMode = EGraphViewMode::AllAssets;
	}
	else if (*NewMode == TEXT("Container Dependencies"))
	{
		CurrentGraphViewMode = EGraphViewMode::ContainerDependencies;
	}

	if (CurrentGraphViewMode == EGraphViewMode::SelectedAssetDependencies && CurrentSelectedAsset.IsValid())
	{
		BuildDependencyGraph(CurrentSelectedAsset);
	}
	else if (CurrentGraphViewMode == EGraphViewMode::AllAssets)
	{
		BuildDependencyGraph(nullptr);
	}
	else if (CurrentGraphViewMode == EGraphViewMode::ContainerDependencies)
	{
		BuildDependencyGraph(nullptr);
	}
}

TSharedRef<SWidget> SIoStoreDependencyViewer::OnGenerateGraphViewModeWidget(TSharedPtr<FString> InItem)
{
	return SNew(STextBlock).Text(FText::FromString(*InItem));
}

FText SIoStoreDependencyViewer::GetCurrentGraphViewModeText() const
{
	switch (CurrentGraphViewMode)
	{
	case EGraphViewMode::SelectedAssetDependencies:
		return FText::FromString(TEXT("Selected Asset Dependencies"));
	case EGraphViewMode::AllAssets:
		return FText::FromString(TEXT("All Assets"));
	case EGraphViewMode::ContainerDependencies:
		return FText::FromString(TEXT("Container Dependencies"));
	default:
		return FText::FromString(TEXT("Selected Asset Dependencies"));
	}
}

// ============================================================================
// Search
// ============================================================================

void SIoStoreDependencyViewer::OnSearchTextChanged(const FText& InText)
{
	CurrentSearchText = InText.ToString();
	UpdateAssetList();

	int32 TotalAssets = 0;
	if (Loader.IsValid())
	{
		FScopeLock Lock(&Loader->GetDataLock());
		TotalAssets = Loader->GetAllAssets().Num();
	}

	if (FilteredAssets.Num() < TotalAssets)
	{
		StatusText->SetText(FText::FromString(FString::Printf(TEXT("Filtered: %d / %d assets"), FilteredAssets.Num(), TotalAssets)));
	}
	else
	{
		StatusText->SetText(FText::FromString(FString::Printf(TEXT("%d assets loaded"), TotalAssets)));
	}
}

void SIoStoreDependencyViewer::OnSearchModeChanged(int32 NewMode)
{
	SearchMode = NewMode;
	UpdateAssetList();
}

// ============================================================================
// Navigation
// ============================================================================

FReply SIoStoreDependencyViewer::OnNavigateBackClicked()
{
	if (CanNavigateBack())
	{
		NavigationHistoryIndex--;
		TSharedPtr<FIoStoreAssetInfo> Asset = NavigationHistory[NavigationHistoryIndex];
		NavigateToAsset(Asset, false);
	}
	return FReply::Handled();
}

FReply SIoStoreDependencyViewer::OnNavigateForwardClicked()
{
	if (CanNavigateForward())
	{
		NavigationHistoryIndex++;
		TSharedPtr<FIoStoreAssetInfo> Asset = NavigationHistory[NavigationHistoryIndex];
		NavigateToAsset(Asset, false);
	}
	return FReply::Handled();
}

bool SIoStoreDependencyViewer::CanNavigateBack() const
{
	return NavigationHistoryIndex > 0;
}

bool SIoStoreDependencyViewer::CanNavigateForward() const
{
	return NavigationHistoryIndex >= 0 && NavigationHistoryIndex < NavigationHistory.Num() - 1;
}

void SIoStoreDependencyViewer::NavigateToAsset(TSharedPtr<FIoStoreAssetInfo> Asset, bool bAddToHistory)
{
	if (!Asset.IsValid())
	{
		return;
	}

	if (bAddToHistory && !bIsNavigating)
	{
		if (NavigationHistoryIndex >= 0 && NavigationHistoryIndex < NavigationHistory.Num() - 1)
		{
			NavigationHistory.RemoveAt(NavigationHistoryIndex + 1, NavigationHistory.Num() - NavigationHistoryIndex - 1);
		}

		NavigationHistory.Add(Asset);
		NavigationHistoryIndex = NavigationHistory.Num() - 1;

		if (NavigationHistory.Num() > 50)
		{
			NavigationHistory.RemoveAt(0);
			NavigationHistoryIndex--;
		}
	}

	bIsNavigating = !bAddToHistory;
	AssetListView->SetSelection(Asset, ESelectInfo::Direct);
	AssetListView->RequestScrollIntoView(Asset);
	bIsNavigating = false;
}

// ============================================================================
// Async progress polling
// ============================================================================

void SIoStoreDependencyViewer::PollAsyncOperation()
{
	if (!Loader.IsValid())
		return;

	const ELoaderState StateBefore = Loader->GetState();
	FIoStoreLoader::FProgressSnapshot Snapshot = Loader->PollProgress();

	// Push the snapshot into the progress dialog (if shown)
	if (ActiveProgressDialog.IsValid())
	{
		if (!Snapshot.ProgressText.IsEmpty())
		{
			ActiveProgressDialog->SetProgressText(Snapshot.ProgressText);
		}
		for (const auto& E : Snapshot.NewErrors)
		{
			ActiveProgressDialog->AddError(E.Key, E.Value);
		}
		for (const auto& W : Snapshot.NewWarnings)
		{
			ActiveProgressDialog->AddWarning(W.Key, W.Value);
		}
		for (const auto& S : Snapshot.NewStatusMessages)
		{
			ActiveProgressDialog->AddStatusMessage(S);
		}
		ActiveProgressDialog->Refresh();
	}

	if (Snapshot.bComplete)
	{
		// Loader has transitioned to Idle inside PollProgress(). Finalize based on what it was doing.
		if (StateBefore == ELoaderState::Loading)
		{
			FinalizeAsyncLoad();
		}
		else if (StateBefore == ELoaderState::Exporting)
		{
			FinalizeAsyncExport();
		}
	}
}

void SIoStoreDependencyViewer::FinalizeAsyncLoad()
{
	if (!Loader.IsValid())
	{
		return;
	}

	int32 AssetCount = 0;
	{
		FScopeLock Lock(&Loader->GetDataLock());
		AssetCount = Loader->GetAllAssets().Num();
	}
	FString BuildSource = Loader->GetLoadedBuildSource();

	// Update asset list on main thread (safe — Slate widget access)
	UpdateAssetList();

	if (ActiveProgressDialog.IsValid())
	{
		ActiveProgressDialog->SetProgressText(
			FString::Printf(TEXT("Complete! Loaded %d total assets."), AssetCount));
		ActiveProgressDialog->SetFinished();

		// In automation/script mode, auto-close the dialog so the next step can proceed.
		// Otherwise the dialog stays visible for the user to review errors/warnings and click OK.
		if (bAutoCloseProgressDialogs)
		{
			if (TSharedPtr<SWindow> Window = ActiveProgressDialog->GetWindow())
			{
				Window->RequestDestroyWindow();
			}
			ActiveProgressDialog.Reset();
		}
	}

	UE_LOGF(LogIoStoreDependencyViewer, Display, "Async loading complete: %d total assets/chunks", AssetCount);

	if (StatusText.IsValid())
	{
		if (AssetCount > 0)
		{
			StatusText->SetText(FText::FromString(FString::Printf(TEXT("Loaded: %s (%d assets)"),
				*BuildSource, AssetCount)));
		}
		else
		{
			StatusText->SetText(LOCTEXT("LoadFailed", "Failed to load IoStore containers"));
		}
	}
}

void SIoStoreDependencyViewer::FinalizeAsyncExport()
{
	UE_LOGF(LogIoStoreDependencyViewer, Display, "Export complete: %ls", *PendingExportPath);
	if (StatusText.IsValid())
	{
		StatusText->SetText(FText::FromString(
			FString::Printf(TEXT("Export complete: %s"), *PendingExportPath)));
	}
	PendingExportPath.Empty();
}

// ============================================================================
// SelectAsset (script helper)
// ============================================================================

void SIoStoreDependencyViewer::SelectAsset(const FString& AssetName)
{
	if (!SearchBox.IsValid())
		return;

	SearchBox->SetText(FText::FromString(AssetName));
	OnSearchTextChanged(FText::FromString(AssetName));

	if (FilteredAssets.Num() > 0)
	{
		AssetListView->SetSelection(FilteredAssets[0], ESelectInfo::Direct);
		AssetListView->RequestScrollIntoView(FilteredAssets[0]);
	}
}

#undef LOCTEXT_NAMESPACE
