// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SCloudDownloadDialog.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SGridPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SCheckBox.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Parse.h"
#include "Serialization/JsonSerializer.h"
#include "DesktopPlatformModule.h"
#include "PartialDownloadPlatformFile.h"
#include "IoStoreConfigHelpers.h"
#include "IoStoreZenQuery.h"
#include "SLogWindow.h"
#include "Internationalization/Regex.h"

void SCloudDownloadDialog::Construct(const FArguments& InArgs, TSharedPtr<SWindow> InParentWindow)
{
	ParentWindow = InParentWindow;

	// Initialize build types
	BuildTypeList.Add(MakeShared<FString>(TEXT("staged-build")));
	BuildTypeList.Add(MakeShared<FString>(TEXT("packaged-build")));
	SelectedBuildType = BuildTypeList[0];

	// Set default download directory (convert to absolute path)
	DownloadDirectory = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("CookedBuild"), TEXT("IoStoreDependencyViewer")));

	ChildSlot
	[
		SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
		.Padding(16.0f)
		[
			SNew(SVerticalBox)

			// Title
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0, 0, 0, 16)
			[
				SNew(STextBlock)
				.Text(FText::FromString(TEXT("Download Build from Cloud Storage")))
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 12))
			]

			// Namespace selection
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0, 0, 0, 8)
			[
				SNew(SHorizontalBox)

				+ SHorizontalBox::Slot()
				.FillWidth(0.3f)
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(FText::FromString(TEXT("Namespace:")))
				]

				+ SHorizontalBox::Slot()
				.FillWidth(0.6f)
				[
					SAssignNew(NamespaceComboBox, SComboBox<TSharedPtr<FString>>)
					.OptionsSource(&NamespaceList)
					.OnGenerateWidget(this, &SCloudDownloadDialog::OnGenerateNamespaceWidget)
					.OnSelectionChanged(this, &SCloudDownloadDialog::OnNamespaceSelectionChanged)
					.Content()
					[
						SNew(STextBlock)
						.Text(this, &SCloudDownloadDialog::GetCurrentNamespaceText)
					]
				]

				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(8, 0, 0, 0)
				[
					SNew(SButton)
					.Text(FText::FromString(TEXT("Refresh")))
					.OnClicked(this, &SCloudDownloadDialog::OnRefreshNamespacesClicked)
				]
			]

			// Build type selection
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0, 0, 0, 8)
			[
				SNew(SHorizontalBox)

				+ SHorizontalBox::Slot()
				.FillWidth(0.3f)
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(FText::FromString(TEXT("Build Type:")))
				]

				+ SHorizontalBox::Slot()
				.FillWidth(0.7f)
				[
					SAssignNew(BuildTypeComboBox, SComboBox<TSharedPtr<FString>>)
					.OptionsSource(&BuildTypeList)
					.OnGenerateWidget(this, &SCloudDownloadDialog::OnGenerateBuildTypeWidget)
					.OnSelectionChanged(this, &SCloudDownloadDialog::OnBuildTypeSelectionChanged)
					.Content()
					[
						SNew(STextBlock)
						.Text(this, &SCloudDownloadDialog::GetCurrentBuildTypeText)
					]
				]
			]

			// Stream selection
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0, 0, 0, 8)
			[
				SNew(SHorizontalBox)

				+ SHorizontalBox::Slot()
				.FillWidth(0.3f)
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(FText::FromString(TEXT("Stream:")))
				]

				+ SHorizontalBox::Slot()
				.FillWidth(0.7f)
				[
					SAssignNew(StreamComboBox, SComboBox<TSharedPtr<FString>>)
					.OptionsSource(&StreamList)
					.OnGenerateWidget(this, &SCloudDownloadDialog::OnGenerateStreamWidget)
					.OnSelectionChanged(this, &SCloudDownloadDialog::OnStreamSelectionChanged)
					.Content()
					[
						SNew(STextBlock)
						.Text(this, &SCloudDownloadDialog::GetCurrentStreamText)
					]
				]
			]

			// Platform selection
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0, 0, 0, 8)
			[
				SNew(SHorizontalBox)

				+ SHorizontalBox::Slot()
				.FillWidth(0.3f)
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(FText::FromString(TEXT("Platform:")))
				]

				+ SHorizontalBox::Slot()
				.FillWidth(0.7f)
				[
					SAssignNew(PlatformComboBox, SComboBox<TSharedPtr<FString>>)
					.OptionsSource(&PlatformList)
					.OnGenerateWidget(this, &SCloudDownloadDialog::OnGeneratePlatformWidget)
					.OnSelectionChanged(this, &SCloudDownloadDialog::OnPlatformSelectionChanged)
					.Content()
					[
						SNew(STextBlock)
						.Text(this, &SCloudDownloadDialog::GetCurrentPlatformText)
					]
				]
			]

			// Query builds button
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0, 0, 0, 16)
			[
				SNew(SButton)
				.Text(FText::FromString(TEXT("Query Available Builds")))
				.HAlign(HAlign_Center)
				.OnClicked(this, &SCloudDownloadDialog::OnQueryBuildsClicked)
			]

			// Build selection
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0, 0, 0, 8)
			[
				SNew(SHorizontalBox)

				+ SHorizontalBox::Slot()
				.FillWidth(0.3f)
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(FText::FromString(TEXT("Build:")))
				]

				+ SHorizontalBox::Slot()
				.FillWidth(0.45f)
				[
					SAssignNew(BuildComboBox, SComboBox<TSharedPtr<FCloudBuild>>)
					.OptionsSource(&FilteredBuildList)
					.OnGenerateWidget(this, &SCloudDownloadDialog::OnGenerateBuildWidget)
					.OnSelectionChanged(this, &SCloudDownloadDialog::OnBuildSelectionChanged)
					.Content()
					[
						SNew(STextBlock)
						.Text(this, &SCloudDownloadDialog::GetCurrentBuildText)
					]
				]

				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(8, 0, 0, 0)
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(FText::FromString(TEXT("Filter:")))
				]

				+ SHorizontalBox::Slot()
				.FillWidth(0.25f)
				.Padding(4, 0, 0, 0)
				[
					SAssignNew(BuildFilterTextBox, SEditableTextBox)
					.HintText(FText::FromString(TEXT("Regex filter...")))
					.OnTextChanged(this, &SCloudDownloadDialog::OnBuildFilterTextChanged)
				]
			]

			// Download directory
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0, 0, 0, 16)
			[
				SNew(SHorizontalBox)

				+ SHorizontalBox::Slot()
				.FillWidth(0.3f)
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(FText::FromString(TEXT("Download To:")))
				]

				+ SHorizontalBox::Slot()
				.FillWidth(0.6f)
				[
					SAssignNew(DownloadDirectoryTextBox, SEditableTextBox)
					.Text(FText::FromString(DownloadDirectory))
					.OnTextChanged(this, &SCloudDownloadDialog::OnDownloadDirectoryChanged)
				]

				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(8, 0, 0, 0)
				[
					SNew(SButton)
					.Text(FText::FromString(TEXT("Browse...")))
					.OnClicked(this, &SCloudDownloadDialog::OnBrowseDirectoryClicked)
				]
			]

			// Crypto.json path (optional)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0, 0, 0, 16)
			[
				SNew(SHorizontalBox)

				+ SHorizontalBox::Slot()
				.FillWidth(0.3f)
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(FText::FromString(TEXT("Crypto.json:")))
					.ToolTipText(FText::FromString(TEXT("Optional path to a crypto.json file containing AES decryption keys. Leave blank to auto-search the configured CryptoJsonSearchPath entries from Engine.ini.")))
				]

				+ SHorizontalBox::Slot()
				.FillWidth(0.6f)
				[
					SAssignNew(CryptoJsonTextBox, SEditableTextBox)
					.Text(FText::FromString(CryptoJsonPath))
					.HintText(FText::FromString(TEXT("(optional - leave blank to auto-search)")))
					.OnTextChanged(this, &SCloudDownloadDialog::OnCryptoJsonPathChanged)
				]

				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(8, 0, 0, 0)
				[
					SNew(SButton)
					.Text(FText::FromString(TEXT("Browse...")))
					.OnClicked(this, &SCloudDownloadDialog::OnBrowseCryptoJsonClicked)
				]

				// Live status indicator: green = found, red = missing, grey = no build selected.
				// Updated by RefreshCryptoStatus() on text changes / build selection / platform changes.
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(8, 0, 0, 0)
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(this, &SCloudDownloadDialog::GetCryptoStatusText)
					.ColorAndOpacity(this, &SCloudDownloadDialog::GetCryptoStatusColor)
					.ToolTipText(this, &SCloudDownloadDialog::GetCryptoStatusTooltip)
				]
			]

			// Partial downloads checkbox
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0, 8, 0, 0)
			[
				SNew(SHorizontalBox)

				+ SHorizontalBox::Slot()
				.FillWidth(0.3f)
				[
					SNew(STextBlock)
					.Text(FText::GetEmpty())
				]

				+ SHorizontalBox::Slot()
				.FillWidth(0.7f)
				[
					SAssignNew(UsePartialDownloadsCheckBox, SCheckBox)
					.Content()
					[
						SNew(STextBlock)
						.Text(FText::FromString(TEXT("Use partial downloads (experimental)")))
					]
					.ToolTipText(FText::FromString(TEXT("Skip .ucas file download; content will be fetched on-demand from the cloud as needed, reducing bandwidth usage")))
				]
			]

			// Status text
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0, 16, 0, 16)
			[
				SAssignNew(StatusTextBlock, STextBlock)
				.Text(FText::FromString(TEXT("Ready")))
				.ColorAndOpacity(FLinearColor(0.7f, 0.7f, 0.7f))
			]

			// Buttons
			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Right)
			[
				SNew(SHorizontalBox)

				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(0, 0, 8, 0)
				[
					SNew(SButton)
					.Text(FText::FromString(TEXT("Download")))
					.OnClicked(this, &SCloudDownloadDialog::OnDownloadClicked)
				]

				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(SButton)
					.Text(FText::FromString(TEXT("Cancel")))
					.OnClicked(this, &SCloudDownloadDialog::OnCancelClicked)
				]
			]
		]
	];

	// Load cloud settings and query namespaces after UI is constructed
	if (!LoadCloudSettings())
	{
		// Error already logged and status text already set by LoadCloudSettings()
		// LoadCloudSettings() validates zen.exe and OidcToken.exe paths
		// StatusTextBlock already contains specific error (e.g., "zen.exe not found")
		// Abort initialization to prevent cascade failures
		return;
	}

	// Query namespaces (only if settings loaded successfully)
	QueryNamespaces();
}

bool SCloudDownloadDialog::LoadCloudSettings()
{
	// Find zen.exe and OidcToken.exe using unified config helpers
	IoStoreConfig::FindZenExePath(ZenExePath);
	IoStoreConfig::FindOidcTokenExePath(OidcExePath, ZenExePath);

	// Validate paths
	if (!FPaths::FileExists(ZenExePath))
	{
		UE_LOGF(LogTemp, Error, "zen.exe not found at: %ls", *ZenExePath);
		UE_LOGF(LogTemp, Error, "Searched locations:");
		UE_LOGF(LogTemp, Error, "  1. Config: [IoStoreDependencyViewer] ZenExePath");
		UE_LOGF(LogTemp, Error, "  2. Executable directory: %ls", *FPaths::Combine(FPlatformProcess::BaseDir(), "zen.exe"));
		FString ProjectDir;
		if (FParse::Value(FCommandLine::Get(), TEXT("projectdir="), ProjectDir))
		{
			UE_LOGF(LogTemp, Error, "  3. Project directory: %ls", *FPaths::Combine(ProjectDir, "Engine\\Binaries\\Win64\\zen.exe"));
		}

		if (StatusTextBlock.IsValid())
		{
			StatusTextBlock->SetText(FText::FromString(TEXT("Error: zen.exe not found. Check logs for search locations.")));
			StatusTextBlock->SetColorAndOpacity(FLinearColor::Red);
		}
		return false;
	}

	if (!FPaths::FileExists(OidcExePath))
	{
		UE_LOGF(LogTemp, Error, "OidcToken.exe not found at: %ls", *OidcExePath);
		UE_LOGF(LogTemp, Error, "Note: OidcToken.exe is required for authentication. Set OidcTokenExePath in Engine.ini if using a custom location.");

		if (StatusTextBlock.IsValid())
		{
			StatusTextBlock->SetText(FText::FromString(TEXT("Error: OidcToken.exe not found. Check logs for details.")));
			StatusTextBlock->SetColorAndOpacity(FLinearColor::Red);
		}
		return false;
	}

	// Use default host for cloud builds
	// TODO: Read from Engine.ini if there's a specific config location for this
	ProxyUrl = IoStoreZenQuery::GetDefaultProxyUrl();

	UE_LOGF(LogTemp, Log, "Cloud settings loaded: ZenExe=%ls, OidcExe=%ls, Host=%ls", *ZenExePath, *OidcExePath, *ProxyUrl);

	return true;
}

bool SCloudDownloadDialog::QueryNamespaces()
{
	if (StatusTextBlock.IsValid())
	{
		StatusTextBlock->SetText(FText::FromString(TEXT("Querying namespaces...")));
		StatusTextBlock->SetColorAndOpacity(FLinearColor::Yellow);
	}

	TArray<IoStoreZenQuery::FCloudNamespace> QueryNamespaces;
	FString ErrorMessage;

	if (!IoStoreZenQuery::QueryNamespaces(ZenExePath, OidcExePath, ProxyUrl, QueryNamespaces, ErrorMessage))
	{
		UE_LOGF(LogTemp, Error, "Failed to query namespaces: %ls", *ErrorMessage);
		if (StatusTextBlock.IsValid())
		{
			StatusTextBlock->SetText(FText::FromString(TEXT("Error: Failed to query namespaces")));
			StatusTextBlock->SetColorAndOpacity(FLinearColor::Red);
		}
		return false;
	}

	// Clear and populate our UI lists
	NamespaceList.Empty();
	NamespaceBuckets.Empty();

	for (const auto& Namespace : QueryNamespaces)
	{
		NamespaceList.Add(MakeShared<FString>(Namespace.Name));
		NamespaceBuckets.Add(Namespace.Name, Namespace.Buckets);
		UE_LOGF(LogTemp, Log, "Namespace %ls has %d buckets", *Namespace.Name, Namespace.Buckets.Num());
	}

	if (NamespaceList.Num() > 0)
	{
		SelectedNamespace = NamespaceList[0];
		if (NamespaceComboBox.IsValid())
		{
			NamespaceComboBox->RefreshOptions();
		}
		if (StatusTextBlock.IsValid())
		{
			StatusTextBlock->SetText(FText::FromString(FString::Printf(TEXT("Found %d namespaces"), NamespaceList.Num())));
			StatusTextBlock->SetColorAndOpacity(FLinearColor::Green);
		}
		return true;
	}
	else
	{
		UE_LOGF(LogTemp, Error, "No namespaces found in response");
		if (StatusTextBlock.IsValid())
		{
			StatusTextBlock->SetText(FText::FromString(TEXT("Error: No namespaces found in response")));
			StatusTextBlock->SetColorAndOpacity(FLinearColor::Red);
		}
		return false;
	}
}

bool SCloudDownloadDialog::QueryBuilds(const FString& Namespace, const FString& BuildType)
{
	if (Namespace.IsEmpty())
	{
		if (StatusTextBlock.IsValid())
		{
			StatusTextBlock->SetText(FText::FromString(TEXT("Error: No namespace selected")));
			StatusTextBlock->SetColorAndOpacity(FLinearColor::Red);
		}
		return false;
	}

	if (StatusTextBlock.IsValid())
	{
		StatusTextBlock->SetText(FText::FromString(TEXT("Querying builds...")));
		StatusTextBlock->SetColorAndOpacity(FLinearColor::Yellow);
	}

	// Get matching buckets based on selected filters
	TArray<FString> MatchingBuckets = GetMatchingBuckets();
	if (MatchingBuckets.Num() == 0)
	{
		UE_LOGF(LogTemp, Error, "No matching buckets found for selected criteria");
		if (StatusTextBlock.IsValid())
		{
			StatusTextBlock->SetText(FText::FromString(TEXT("Error: No matching buckets found")));
			StatusTextBlock->SetColorAndOpacity(FLinearColor::Red);
		}
		return false;
	}

	UE_LOGF(LogTemp, Log, "Querying %d matching buckets in namespace: %ls", MatchingBuckets.Num(), *Namespace);

	TArray<IoStoreZenQuery::FCloudBuild> QueryBuilds;
	FString ErrorMessage;

	if (!IoStoreZenQuery::QueryBuilds(ZenExePath, OidcExePath, ProxyUrl, Namespace, MatchingBuckets, /*MaxBuildsPerBucket=*/0, QueryBuilds, ErrorMessage))
	{
		UE_LOGF(LogTemp, Warning, "Failed to query builds: %ls", *ErrorMessage);
		if (StatusTextBlock.IsValid())
		{
			StatusTextBlock->SetText(FText::FromString(TEXT("No builds found - check logs")));
			StatusTextBlock->SetColorAndOpacity(FLinearColor::Yellow);
		}
		return false;
	}

	// Convert to shared pointers for UI
	BuildList.Empty();
	for (const auto& Build : QueryBuilds)
	{
		BuildList.Add(MakeShared<FCloudBuild>(Build));
		UE_LOGF(LogTemp, Log, "  Build: %ls, Platforms: %d", *Build.BuildName, Build.Platforms.Num());
	}

	// Apply filter to populate FilteredBuildList
	ApplyBuildFilter();

	if (BuildList.Num() > 0)
	{
		if (BuildComboBox.IsValid())
		{
			BuildComboBox->RefreshOptions();
		}
		if (StatusTextBlock.IsValid())
		{
			StatusTextBlock->SetText(FText::FromString(FString::Printf(TEXT("Found %d builds"), BuildList.Num())));
			StatusTextBlock->SetColorAndOpacity(FLinearColor::Green);
		}
		UE_LOGF(LogTemp, Log, "Successfully found %d build groups", BuildList.Num());
	}
	else
	{
		if (StatusTextBlock.IsValid())
		{
			StatusTextBlock->SetText(FText::FromString(TEXT("No builds found - check logs")));
			StatusTextBlock->SetColorAndOpacity(FLinearColor::Yellow);
		}
		UE_LOGF(LogTemp, Warning, "No build groups created from results");
	}

	return true;
}

bool SCloudDownloadDialog::DownloadBuild(const FCloudBuild& Build)
{
	// Reset cancel flag at start of download
	bCancelRequested = false;

	if (StatusTextBlock.IsValid())
	{
		StatusTextBlock->SetText(FText::FromString(TEXT("Starting download...")));
		StatusTextBlock->SetColorAndOpacity(FLinearColor::Yellow);
	}

	// Check if partial downloads are enabled
	bool bUsePartialDownloads = UsePartialDownloadsCheckBox.IsValid() && UsePartialDownloadsCheckBox->IsChecked();

	// Create the cloud build struct for zen query
	IoStoreZenQuery::FCloudBuild ZenBuild(Build.BuildName, Build.BuildId, Build.Changelist, Build.BucketId, Build.Namespace, Build.CreatedAt);
	ZenBuild.Platforms = Build.Platforms;

	// Create weak pointer to detect if dialog is destroyed during Slate pumping
	TWeakPtr<SCloudDownloadDialog> WeakThis = SharedThis(this);

	// Output callback for Slate pumping
	auto OnOutput = [WeakThis](const FString& Output, double ElapsedSeconds)
	{
		if (!WeakThis.IsValid()) return;
		FSlateApplication::Get().PumpMessages();
		FSlateApplication::Get().Tick();
	};

	// Cancellation check callback - also checks if dialog was destroyed
	auto IsCancelled = [WeakThis, this]() -> bool
	{
		if (!WeakThis.IsValid()) return true;
		return bCancelRequested.load();
	};

	// Call IoStoreZenQuery to download
	FString ErrorMessage;
	if (!IoStoreZenQuery::DownloadBuild(ZenExePath, OidcExePath, ProxyUrl, ZenBuild, DownloadDirectory, bUsePartialDownloads, ErrorMessage, OnOutput, IsCancelled))
	{
		UE_LOGF(LogTemp, Error, "Download failed: %ls", *ErrorMessage);
		if (!bCancelRequested && StatusTextBlock.IsValid())
		{
			// Show the real reason inline instead of a generic "Download failed" stub —
			// ErrorMessage now carries zen.exe's summary line and any error/FAIL lines
			// it emitted (see IoStoreZenQuery::DownloadBuild).
			StatusTextBlock->SetText(FText::FromString(FString::Printf(TEXT("Error: %s"), *ErrorMessage)));
			StatusTextBlock->SetColorAndOpacity(FLinearColor::Red);

			// Pop the log window so the user has the full zen.exe transcript at hand
			// without going hunting in the Saved/Logs folder. Filtered to errors and
			// warnings by default — they can clear that filter to see everything.
			SLogWindow::ShowWindow(ParentWindow.Pin(), /*bErrorsOnly*/ true);
		}
		return false;
	}

	// Update status
	if (StatusTextBlock.IsValid())
	{
		if (bUsePartialDownloads)
		{
			StatusTextBlock->SetText(FText::FromString(TEXT("Metadata download complete! On-demand fetching will be used.")));
		}
		else
		{
			StatusTextBlock->SetText(FText::FromString(TEXT("Download completed!")));
		}
		StatusTextBlock->SetColorAndOpacity(FLinearColor::Green);
	}

	bDownloadInitiated = true;
	bPartialDownloadUsed = bUsePartialDownloads;

	// Save download.ini file with build information for future reference
	FString DownloadIniPath = FPaths::Combine(DownloadDirectory, TEXT("download.ini"));
	FConfigFile DownloadConfig;

	DownloadConfig.SetString(TEXT("CloudBuild"), TEXT("BuildName"), *Build.BuildName);
	DownloadConfig.SetString(TEXT("CloudBuild"), TEXT("BuildId"), *Build.BuildId);
	DownloadConfig.SetString(TEXT("CloudBuild"), TEXT("Changelist"), *Build.Changelist);
	DownloadConfig.SetString(TEXT("CloudBuild"), TEXT("Namespace"), *Build.Namespace);
	DownloadConfig.SetString(TEXT("CloudBuild"), TEXT("BucketId"), *Build.BucketId);
	DownloadConfig.SetString(TEXT("CloudBuild"), TEXT("Host"), *ProxyUrl);
	DownloadConfig.SetString(TEXT("CloudBuild"), TEXT("CreatedAt"), *Build.CreatedAt.ToString());
	DownloadConfig.SetString(TEXT("CloudBuild"), TEXT("PartialDownloadsEnabled"), bUsePartialDownloads ? TEXT("true") : TEXT("false"));

	if (Build.Platforms.Num() > 0)
	{
		DownloadConfig.SetString(TEXT("CloudBuild"), TEXT("Platforms"), *FString::Join(Build.Platforms, TEXT(", ")));
	}

	if (!DownloadConfig.Write(DownloadIniPath))
	{
		UE_LOGF(LogTemp, Warning, "Failed to write download.ini to: %ls", *DownloadIniPath);
	}
	else
	{
		UE_LOGF(LogTemp, Display, "Saved download information to: %ls", *DownloadIniPath);
	}

	// Locate crypto.json: a user-specified path (from the dialog) takes precedence;
	// otherwise fall back to configured CryptoJsonSearchPath entries from Engine.ini.
	const bool bUserCryptoValid = !CryptoJsonPath.IsEmpty() && FPaths::FileExists(CryptoJsonPath);
	if (!CryptoJsonPath.IsEmpty() && !bUserCryptoValid)
	{
		UE_LOGF(LogTemp, Warning, "User-specified crypto.json not found at: %ls — falling back to search paths",
			*CryptoJsonPath);
	}

	const FString ChangelistNumber = IoStoreConfig::ParseChangelistFromBuildName(Build.BuildName);
	for (const FString& Platform : Build.Platforms)
	{
		if (bUserCryptoValid)
		{
			// Copy the user-specified crypto.json into <DownloadDirectory>/<Platform>/Metadata/crypto.json,
			// matching the destination used by TryLoadCryptoJsonFromSearchPaths so downstream code
			// finds it the same way.
			const FString LocalPlatformMetadataDir = FPaths::Combine(DownloadDirectory, Platform, TEXT("Metadata"));
			IFileManager::Get().MakeDirectory(*LocalPlatformMetadataDir, true);
			const FString LocalCryptoPath = FPaths::Combine(LocalPlatformMetadataDir, TEXT("crypto.json"));

			if (IFileManager::Get().Copy(*LocalCryptoPath, *CryptoJsonPath, /*bReplace=*/true, /*bEvenIfReadOnly=*/true) == COPY_OK)
			{
				UE_LOGF(LogTemp, Display, "Copied user-specified crypto.json to: %ls", *LocalCryptoPath);
			}
			else
			{
				UE_LOGF(LogTemp, Warning, "Failed to copy user-specified crypto.json from %ls to %ls",
					*CryptoJsonPath, *LocalCryptoPath);
			}
		}
		else
		{
			TMap<FString, FString> TemplateVars;
			TemplateVars.Add(TEXT("buildname"), Build.BuildName);
			TemplateVars.Add(TEXT("branchname"), IoStoreConfig::ParseBranchFromBuildName(Build.BuildName));
			TemplateVars.Add(TEXT("cl"), ChangelistNumber.IsEmpty() ? Build.Changelist : ChangelistNumber);
			TemplateVars.Add(TEXT("platform"), Platform);
			IoStoreConfig::TryLoadCryptoJsonFromSearchPaths(TemplateVars, DownloadDirectory);
		}
	}

	return true;
}

int32 SCloudDownloadDialog::RunZenCommand(const FString& Command, FString& OutResult)
{
	// Create weak pointer to detect if this dialog is destroyed during Slate pumping
	TWeakPtr<SCloudDownloadDialog> WeakThis = SharedThis(this);

	// Track progress
	int32 LastKnownPercentage = 0;
	double LastStatusUpdateTime = FPlatformTime::Seconds();
	int32 ProgressCounter = 0;
	double StartTime = FPlatformTime::Seconds();

	// Output callback: parse progress and pump Slate (called every iteration, even with empty output)
	auto OnOutput = [this, &LastKnownPercentage, &LastStatusUpdateTime, &ProgressCounter, StartTime, WeakThis](const FString& NewOutput, double ElapsedSeconds)
	{
		if (!WeakThis.IsValid()) return;

		if (!NewOutput.IsEmpty())
		{
			// Try to parse percentage from zen.exe output
			int32 PercentIndex = NewOutput.Find(TEXT("%"));
			if (PercentIndex != INDEX_NONE && PercentIndex > 0)
			{
				int32 StartIndex = PercentIndex - 1;
				while (StartIndex > 0 && (FChar::IsDigit(NewOutput[StartIndex]) || FChar::IsWhitespace(NewOutput[StartIndex])))
				{
					StartIndex--;
				}
				StartIndex++;

				FString PercentStr = NewOutput.Mid(StartIndex, PercentIndex - StartIndex).TrimStartAndEnd();
				if (!PercentStr.IsEmpty() && PercentStr.IsNumeric())
				{
					LastKnownPercentage = FCString::Atoi(*PercentStr);
				}
			}

			LastStatusUpdateTime = FPlatformTime::Seconds();
			ProgressCounter = 0;
		}

		// Update status text with progress or animated indicator
		int32 TotalElapsed = (int32)ElapsedSeconds;
		int32 Minutes = TotalElapsed / 60;
		int32 Seconds = TotalElapsed % 60;

		const TCHAR* AnimChars[] = { TEXT("|"), TEXT("/"), TEXT("-"), TEXT("\\") };
		FString StatusMessage;
		if (LastKnownPercentage > 0)
		{
			StatusMessage = FString::Printf(TEXT("Downloading... %d%% %s %02d:%02d"),
				LastKnownPercentage, AnimChars[ProgressCounter % 4], Minutes, Seconds);
		}
		else
		{
			StatusMessage = FString::Printf(TEXT("Downloading... %s %02d:%02d"),
				AnimChars[ProgressCounter % 4], Minutes, Seconds);
		}
		ProgressCounter++;

		if (StatusTextBlock.IsValid())
		{
			StatusTextBlock->SetText(FText::FromString(StatusMessage));
			StatusTextBlock->SetColorAndOpacity(FLinearColor::Yellow);
		}

		// Keep UI responsive
		FSlateApplication::Get().PumpMessages();
		FSlateApplication::Get().Tick();
	};

	// Cancellation callback: check both bCancelRequested and dialog validity
	auto IsCancelled = [this, WeakThis]()
	{
		// Check if dialog was destroyed
		if (!WeakThis.IsValid())
		{
			UE_LOGF(LogTemp, Warning, "Cloud download dialog was closed - cancelling zen.exe operation");
			return true;
		}

		// Check if user requested cancellation
		if (bCancelRequested)
		{
			UE_LOGF(LogTemp, Warning, "User cancelled download");
			return true;
		}

		return false;
	};

	// Call IoStoreZenQuery with callbacks
	int32 ReturnCode = IoStoreZenQuery::RunZenCommand(ZenExePath, Command, OutResult, 2.0 * 60.0 * 60.0, OnOutput, IsCancelled);

	if (ReturnCode == -1 && bCancelRequested)
	{
		if (StatusTextBlock.IsValid())
		{
			StatusTextBlock->SetText(FText::FromString(TEXT("Download cancelled by user")));
			StatusTextBlock->SetColorAndOpacity(FLinearColor::Red);
		}
	}

	return ReturnCode;
}

// UI Callbacks

FReply SCloudDownloadDialog::OnRefreshNamespacesClicked()
{
	QueryNamespaces();
	return FReply::Handled();
}

FReply SCloudDownloadDialog::OnQueryBuildsClicked()
{
	if (SelectedNamespace.IsValid() && SelectedBuildType.IsValid())
	{
		QueryBuilds(*SelectedNamespace, *SelectedBuildType);
	}
	return FReply::Handled();
}

FReply SCloudDownloadDialog::OnDownloadClicked()
{
	if (SelectedBuild.IsValid())
	{
		bool bDownloadSucceeded = DownloadBuild(*SelectedBuild);

		// Close dialog after successful download OR after user cancellation
		if (bDownloadSucceeded || bCancelRequested)
		{
			if (TSharedPtr<SWindow> ParentWindowPtr = ParentWindow.Pin())
			{
				FSlateApplication::Get().RequestDestroyWindow(ParentWindowPtr.ToSharedRef());
			}
		}
	}
	else
	{
		if (StatusTextBlock.IsValid())
		{
			StatusTextBlock->SetText(FText::FromString(TEXT("Error: No build selected")));
			StatusTextBlock->SetColorAndOpacity(FLinearColor::Red);
		}
	}
	return FReply::Handled();
}

FReply SCloudDownloadDialog::OnCancelClicked()
{
	// Set cancel flag - RunZenCommand will detect this and terminate the process if a download is active
	bCancelRequested = true;

	// Close the dialog window
	if (TSharedPtr<SWindow> ParentWindowPtr = ParentWindow.Pin())
	{
		FSlateApplication::Get().RequestDestroyWindow(ParentWindowPtr.ToSharedRef());
	}

	return FReply::Handled();
}

FReply SCloudDownloadDialog::OnBrowseDirectoryClicked()
{
	IDesktopPlatform* DesktopPlatform = FDesktopPlatformModule::Get();
	if (DesktopPlatform)
	{
		FString SelectedDirectory;
		if (DesktopPlatform->OpenDirectoryDialog(
			FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr),
			TEXT("Select Download Directory"),
			DownloadDirectory,
			SelectedDirectory))
		{
			DownloadDirectory = SelectedDirectory;
			DownloadDirectoryTextBox->SetText(FText::FromString(DownloadDirectory));
		}
	}
	return FReply::Handled();
}

FReply SCloudDownloadDialog::OnBrowseCryptoJsonClicked()
{
	IDesktopPlatform* DesktopPlatform = FDesktopPlatformModule::Get();
	if (DesktopPlatform)
	{
		TArray<FString> SelectedFiles;
		const FString DefaultDir = CryptoJsonPath.IsEmpty()
			? FPaths::ProjectDir()
			: FPaths::GetPath(CryptoJsonPath);
		if (DesktopPlatform->OpenFileDialog(
			FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr),
			TEXT("Select crypto.json"),
			DefaultDir,
			TEXT("crypto.json"),
			TEXT("Crypto JSON files (*.json)|*.json|All files (*.*)|*.*"),
			EFileDialogFlags::None,
			SelectedFiles))
		{
			if (SelectedFiles.Num() > 0)
			{
				CryptoJsonPath = SelectedFiles[0];
				if (CryptoJsonTextBox.IsValid())
				{
					CryptoJsonTextBox->SetText(FText::FromString(CryptoJsonPath));
				}
				RefreshCryptoStatus();
			}
		}
	}
	return FReply::Handled();
}

// Dropdown callbacks

TSharedRef<SWidget> SCloudDownloadDialog::OnGenerateNamespaceWidget(TSharedPtr<FString> InItem)
{
	return SNew(STextBlock).Text(FText::FromString(*InItem));
}

void SCloudDownloadDialog::OnNamespaceSelectionChanged(TSharedPtr<FString> NewSelection, ESelectInfo::Type SelectInfo)
{
	SelectedNamespace = NewSelection;
	UpdateAvailableStreams();
}

FText SCloudDownloadDialog::GetCurrentNamespaceText() const
{
	return SelectedNamespace.IsValid() ? FText::FromString(*SelectedNamespace) : FText::FromString(TEXT("Select Namespace"));
}

TSharedRef<SWidget> SCloudDownloadDialog::OnGenerateBuildTypeWidget(TSharedPtr<FString> InItem)
{
	return SNew(STextBlock).Text(FText::FromString(*InItem));
}

void SCloudDownloadDialog::OnBuildTypeSelectionChanged(TSharedPtr<FString> NewSelection, ESelectInfo::Type SelectInfo)
{
	SelectedBuildType = NewSelection;
	UpdateAvailableStreams();
}

FText SCloudDownloadDialog::GetCurrentBuildTypeText() const
{
	return SelectedBuildType.IsValid() ? FText::FromString(*SelectedBuildType) : FText::FromString(TEXT("Select Build Type"));
}

TSharedRef<SWidget> SCloudDownloadDialog::OnGenerateBuildWidget(TSharedPtr<FCloudBuild> InItem)
{
	FString DisplayText = FString::Printf(
		TEXT("%s (CL %s) - %d platforms - %s"),
		*InItem->BuildName,
		*InItem->Changelist,
		InItem->Platforms.Num(),
		*InItem->CreatedAt.ToString()
	);
	return SNew(STextBlock).Text(FText::FromString(DisplayText));
}

void SCloudDownloadDialog::OnBuildSelectionChanged(TSharedPtr<FCloudBuild> NewSelection, ESelectInfo::Type SelectInfo)
{
	SelectedBuild = NewSelection;
	RefreshCryptoStatus();
}

FText SCloudDownloadDialog::GetCurrentBuildText() const
{
	if (SelectedBuild.IsValid())
	{
		return FText::FromString(FString::Printf(TEXT("%s (CL %s)"), *SelectedBuild->BuildName, *SelectedBuild->Changelist));
	}
	return FText::FromString(TEXT("Select Build"));
}

void SCloudDownloadDialog::OnDownloadDirectoryChanged(const FText& NewText)
{
	DownloadDirectory = NewText.ToString();
}

void SCloudDownloadDialog::OnCryptoJsonPathChanged(const FText& NewText)
{
	CryptoJsonPath = NewText.ToString();

	// Debounce — FPaths::FileExists on a UNC path can take hundreds of ms, and we don't
	// want to stutter while the user is typing. Coalesce keystrokes into a single refresh
	// 250ms after the last change.
	if (!bCryptoStatusRefreshPending)
	{
		bCryptoStatusRefreshPending = true;
		RegisterActiveTimer(0.25f, FWidgetActiveTimerDelegate::CreateLambda(
			[this](double, float) -> EActiveTimerReturnType
		{
			bCryptoStatusRefreshPending = false;
			RefreshCryptoStatus();
			return EActiveTimerReturnType::Stop;
		}));
	}
}

void SCloudDownloadDialog::OnBuildFilterTextChanged(const FText& NewText)
{
	BuildFilterText = NewText.ToString();
	ApplyBuildFilter();
}

TSharedRef<SWidget> SCloudDownloadDialog::OnGenerateStreamWidget(TSharedPtr<FString> InItem)
{
	return SNew(STextBlock).Text(FText::FromString(*InItem));
}

void SCloudDownloadDialog::OnStreamSelectionChanged(TSharedPtr<FString> NewSelection, ESelectInfo::Type SelectInfo)
{
	// Save current platform selection to preserve it if still valid
	FString PreviousPlatform = SelectedPlatform.IsValid() ? *SelectedPlatform : FString();

	SelectedStream = NewSelection;
	UpdateAvailablePlatforms(PreviousPlatform);
}

FText SCloudDownloadDialog::GetCurrentStreamText() const
{
	return SelectedStream.IsValid() ? FText::FromString(*SelectedStream) : FText::FromString(TEXT("Select Stream"));
}

TSharedRef<SWidget> SCloudDownloadDialog::OnGeneratePlatformWidget(TSharedPtr<FString> InItem)
{
	return SNew(STextBlock).Text(FText::FromString(*InItem));
}

void SCloudDownloadDialog::OnPlatformSelectionChanged(TSharedPtr<FString> NewSelection, ESelectInfo::Type SelectInfo)
{
	SelectedPlatform = NewSelection;
	RefreshCryptoStatus();
}

FText SCloudDownloadDialog::GetCurrentPlatformText() const
{
	return SelectedPlatform.IsValid() ? FText::FromString(*SelectedPlatform) : FText::FromString(TEXT("Select Platform"));
}

void SCloudDownloadDialog::UpdateAvailableStreams()
{
	// Save current selections to preserve them if still valid
	FString PreviousStream = SelectedStream.IsValid() ? *SelectedStream : FString();
	FString PreviousPlatform = SelectedPlatform.IsValid() ? *SelectedPlatform : FString();

	StreamList.Empty();
	PlatformList.Empty();
	SelectedStream.Reset();
	SelectedPlatform.Reset();

	if (!SelectedNamespace.IsValid() || !SelectedBuildType.IsValid())
	{
		if (StreamComboBox.IsValid())
		{
			StreamComboBox->RefreshOptions();
		}
		if (PlatformComboBox.IsValid())
		{
			PlatformComboBox->RefreshOptions();
		}
		return;
	}

	TArray<FString>* Buckets = NamespaceBuckets.Find(*SelectedNamespace);
	if (!Buckets)
	{
		if (StreamComboBox.IsValid())
		{
			StreamComboBox->RefreshOptions();
		}
		if (PlatformComboBox.IsValid())
		{
			PlatformComboBox->RefreshOptions();
		}
		return;
	}

	// Parse bucket format: {project}.{buildtype}.{stream}.{platform}
	TSet<FString> UniqueStreams;
	for (const FString& Bucket : *Buckets)
	{
		TArray<FString> Parts;
		Bucket.ParseIntoArray(Parts, TEXT("."));
		if (Parts.Num() >= 3 && Parts[1].Equals(*SelectedBuildType, ESearchCase::IgnoreCase))
		{
			UniqueStreams.Add(Parts[2]);
		}
	}

	// Sort and add to list
	TArray<FString> SortedStreams = UniqueStreams.Array();
	SortedStreams.Sort();
	for (const FString& Stream : SortedStreams)
	{
		StreamList.Add(MakeShared<FString>(Stream));
	}

	// Try to preserve previous selection if it's still valid
	if (!PreviousStream.IsEmpty())
	{
		for (const TSharedPtr<FString>& Stream : StreamList)
		{
			if (Stream.IsValid() && Stream->Equals(PreviousStream, ESearchCase::IgnoreCase))
			{
				SelectedStream = Stream;
				break;
			}
		}
	}

	// If previous selection wasn't found or was empty, pick the first one
	if (!SelectedStream.IsValid() && StreamList.Num() > 0)
	{
		SelectedStream = StreamList[0];
	}

	if (StreamComboBox.IsValid())
	{
		StreamComboBox->RefreshOptions();
	}

	UE_LOGF(LogTemp, Log, "Found %d streams for buildtype %ls", StreamList.Num(), **SelectedBuildType);
	UpdateAvailablePlatforms(PreviousPlatform);
}

void SCloudDownloadDialog::UpdateAvailablePlatforms(const FString& PreviousPlatform)
{
	PlatformList.Empty();
	SelectedPlatform.Reset();

	if (!SelectedNamespace.IsValid() || !SelectedBuildType.IsValid() || !SelectedStream.IsValid())
	{
		if (PlatformComboBox.IsValid())
		{
			PlatformComboBox->RefreshOptions();
		}
		return;
	}

	TArray<FString>* Buckets = NamespaceBuckets.Find(*SelectedNamespace);
	if (!Buckets)
	{
		if (PlatformComboBox.IsValid())
		{
			PlatformComboBox->RefreshOptions();
		}
		return;
	}

	// Parse bucket format: {project}.{buildtype}.{stream}.{platform}
	TSet<FString> UniquePlatforms;
	for (const FString& Bucket : *Buckets)
	{
		TArray<FString> Parts;
		Bucket.ParseIntoArray(Parts, TEXT("."));
		if (Parts.Num() >= 4 &&
			Parts[1].Equals(*SelectedBuildType, ESearchCase::IgnoreCase) &&
			Parts[2].Equals(*SelectedStream, ESearchCase::IgnoreCase))
		{
			UniquePlatforms.Add(Parts[3]);
		}
	}

	// Sort and add to list
	TArray<FString> SortedPlatforms = UniquePlatforms.Array();
	SortedPlatforms.Sort();
	for (const FString& Platform : SortedPlatforms)
	{
		PlatformList.Add(MakeShared<FString>(Platform));
	}

	// Try to preserve previous selection if it's still valid
	if (!PreviousPlatform.IsEmpty())
	{
		for (const TSharedPtr<FString>& Platform : PlatformList)
		{
			if (Platform.IsValid() && Platform->Equals(PreviousPlatform, ESearchCase::IgnoreCase))
			{
				SelectedPlatform = Platform;
				break;
			}
		}
	}

	// If previous selection wasn't found or was empty, pick the first one
	if (!SelectedPlatform.IsValid() && PlatformList.Num() > 0)
	{
		SelectedPlatform = PlatformList[0];
	}

	if (PlatformComboBox.IsValid())
	{
		PlatformComboBox->RefreshOptions();
	}

	UE_LOGF(LogTemp, Log, "Found %d platforms for buildtype %ls, stream %ls", PlatformList.Num(), **SelectedBuildType, **SelectedStream);
}

TArray<FString> SCloudDownloadDialog::GetMatchingBuckets() const
{
	TArray<FString> MatchingBuckets;

	if (!SelectedNamespace.IsValid() || !SelectedBuildType.IsValid())
	{
		return MatchingBuckets;
	}

	const TArray<FString>* Buckets = NamespaceBuckets.Find(*SelectedNamespace);
	if (!Buckets)
	{
		return MatchingBuckets;
	}

	// Filter buckets by selected criteria
	for (const FString& Bucket : *Buckets)
	{
		TArray<FString> Parts;
		Bucket.ParseIntoArray(Parts, TEXT("."));

		if (Parts.Num() < 3)
		{
			continue;
		}

		// Check buildtype
		if (!Parts[1].Equals(*SelectedBuildType, ESearchCase::IgnoreCase))
		{
			continue;
		}

		// Check stream if selected
		if (SelectedStream.IsValid() && !Parts[2].Equals(*SelectedStream, ESearchCase::IgnoreCase))
		{
			continue;
		}

		// Check platform if selected
		if (SelectedPlatform.IsValid())
		{
			// If platform filter is active, only include buckets with platform segment (Parts[3])
			if (Parts.Num() < 4)
			{
				// Bucket doesn't have platform segment - exclude when platform filter active
				continue;
			}

			if (!Parts[3].Equals(*SelectedPlatform, ESearchCase::IgnoreCase))
			{
				// Platform mismatch - exclude
				continue;
			}
		}

		MatchingBuckets.Add(Bucket);
	}

	return MatchingBuckets;
}

void SCloudDownloadDialog::ApplyBuildFilter()
{
	FilteredBuildList.Empty();

	if (BuildFilterText.IsEmpty())
	{
		// No filter - show all builds
		FilteredBuildList = BuildList;
	}
	else
	{
		// Apply regex filter
		FRegexPattern Pattern(BuildFilterText);

		for (const TSharedPtr<FCloudBuild>& Build : BuildList)
		{
			if (!Build.IsValid())
			{
				continue;
			}

			// Test against BuildName (which contains the CL number)
			FRegexMatcher Matcher(Pattern, Build->BuildName);
			if (Matcher.FindNext())
			{
				FilteredBuildList.Add(Build);
			}
		}
	}

	// Preserve selection if it's still in the filtered list
	bool bSelectionStillValid = false;
	if (SelectedBuild.IsValid())
	{
		for (const TSharedPtr<FCloudBuild>& Build : FilteredBuildList)
		{
			if (Build == SelectedBuild)
			{
				bSelectionStillValid = true;
				break;
			}
		}
	}

	// Select first build if current selection is not in filtered list
	if (!bSelectionStillValid && FilteredBuildList.Num() > 0)
	{
		SelectedBuild = FilteredBuildList[0];
	}
	else if (!bSelectionStillValid)
	{
		SelectedBuild.Reset();
	}

	// Refresh the combo box
	if (BuildComboBox.IsValid())
	{
		BuildComboBox->RefreshOptions();
	}
}

// Crypto.json status indicator — recompute when the user types a path, picks via Browse,
// changes the selected build, or changes the selected platform.
void SCloudDownloadDialog::RefreshCryptoStatus()
{
	CryptoStatusResolvedPath.Reset();

	// User-specified path takes precedence: if non-empty, just check existence.
	if (!CryptoJsonPath.IsEmpty())
	{
		if (FPaths::FileExists(CryptoJsonPath))
		{
			CryptoStatus = ECryptoStatus::FoundUserPath;
			CryptoStatusResolvedPath = CryptoJsonPath;
		}
		else
		{
			CryptoStatus = ECryptoStatus::MissingUserPath;
		}
		return;
	}

	// No user path — preview the configured search paths against the selected build.
	// Need a build (for buildname/branchname/cl) and a platform to expand the templates.
	if (!SelectedBuild.IsValid())
	{
		CryptoStatus = ECryptoStatus::NoBuildSelected;
		return;
	}

	// Pick a platform for the template: the user's selected one if any, otherwise try
	// each platform on the build until one resolves to an existing file.
	TArray<FString> PlatformsToTry;
	if (SelectedPlatform.IsValid() && !SelectedPlatform->IsEmpty())
	{
		PlatformsToTry.Add(*SelectedPlatform);
	}
	else
	{
		PlatformsToTry = SelectedBuild->Platforms;
	}

	const FString ChangelistNumber = IoStoreConfig::ParseChangelistFromBuildName(SelectedBuild->BuildName);
	for (const FString& Platform : PlatformsToTry)
	{
		TMap<FString, FString> TemplateVars;
		TemplateVars.Add(TEXT("buildname"), SelectedBuild->BuildName);
		TemplateVars.Add(TEXT("branchname"), IoStoreConfig::ParseBranchFromBuildName(SelectedBuild->BuildName));
		TemplateVars.Add(TEXT("cl"), ChangelistNumber.IsEmpty() ? SelectedBuild->Changelist : ChangelistNumber);
		TemplateVars.Add(TEXT("platform"), Platform);

		const FString Resolved = IoStoreConfig::FindCryptoJsonInSearchPaths(TemplateVars);
		if (!Resolved.IsEmpty())
		{
			CryptoStatus = ECryptoStatus::FoundSearchPath;
			CryptoStatusResolvedPath = Resolved;
			return;
		}
	}

	CryptoStatus = ECryptoStatus::NotFound;
}

FSlateColor SCloudDownloadDialog::GetCryptoStatusColor() const
{
	switch (CryptoStatus)
	{
		case ECryptoStatus::FoundUserPath:
		case ECryptoStatus::FoundSearchPath:
			return FSlateColor(FLinearColor(0.2f, 0.85f, 0.2f));   // green
		case ECryptoStatus::MissingUserPath:
		case ECryptoStatus::NotFound:
			return FSlateColor(FLinearColor(0.95f, 0.25f, 0.25f)); // red
		default:
			return FSlateColor(FLinearColor(0.6f, 0.6f, 0.6f));    // grey
	}
}

FText SCloudDownloadDialog::GetCryptoStatusText() const
{
	switch (CryptoStatus)
	{
		case ECryptoStatus::FoundUserPath:    return FText::FromString(TEXT("● Found"));
		case ECryptoStatus::FoundSearchPath:  return FText::FromString(TEXT("● Auto-found"));
		case ECryptoStatus::MissingUserPath:  return FText::FromString(TEXT("● Missing"));
		case ECryptoStatus::NotFound:         return FText::FromString(TEXT("● Not found"));
		default:                              return FText::FromString(TEXT("●"));
	}
}

FText SCloudDownloadDialog::GetCryptoStatusTooltip() const
{
	switch (CryptoStatus)
	{
		case ECryptoStatus::FoundUserPath:
			return FText::FromString(FString::Printf(
				TEXT("crypto.json exists at: %s"), *CryptoStatusResolvedPath));
		case ECryptoStatus::FoundSearchPath:
			return FText::FromString(FString::Printf(
				TEXT("Auto-search resolved a crypto.json for the selected build at: %s"),
				*CryptoStatusResolvedPath));
		case ECryptoStatus::MissingUserPath:
			return FText::FromString(FString::Printf(
				TEXT("The path you specified does not exist: %s"), *CryptoJsonPath));
		case ECryptoStatus::NotFound:
			return FText::FromString(TEXT(
				"No crypto.json was located via the configured CryptoJsonSearchPath entries "
				"in Engine.ini. If this build is encrypted, pick a crypto.json with Browse..."));
		case ECryptoStatus::NoBuildSelected:
		default:
			return FText::FromString(TEXT(
				"Select a build to preview whether the configured CryptoJsonSearchPath entries "
				"resolve to a real crypto.json. (You can also pick one explicitly with Browse...)"));
	}
}
