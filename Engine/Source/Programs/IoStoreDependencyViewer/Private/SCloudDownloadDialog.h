// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SWindow.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "IoStoreZenQuery.h"
#include <atomic>

// Type alias for convenience (FCloudBuild now lives in IoStoreZenQuery namespace)
using FCloudBuild = IoStoreZenQuery::FCloudBuild;

/**
 * Dialog for downloading builds from cloud storage
 */
class SCloudDownloadDialog : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SCloudDownloadDialog) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, TSharedPtr<SWindow> InParentWindow);

	/** Returns the selected download directory */
	FString GetDownloadDirectory() const { return DownloadDirectory; }

	/** Returns true if download was initiated */
	bool WasDownloadInitiated() const { return bDownloadInitiated; }

	/** Returns true if partial downloads were used */
	bool WasPartialDownloadUsed() const { return bPartialDownloadUsed; }

	/** Returns zen.exe path */
	FString GetZenExePath() const { return ZenExePath; }

	/** Returns OidcToken.exe path */
	FString GetOidcExePath() const { return OidcExePath; }

	/** Returns cloud namespace */
	FString GetCloudNamespace() const { return SelectedBuild.IsValid() ? SelectedBuild->Namespace : FString(); }

	/** Returns cloud bucket */
	FString GetCloudBucket() const { return SelectedBuild.IsValid() ? SelectedBuild->BucketId : FString(); }

	/** Returns cloud build ID */
	FString GetCloudBuildId() const { return SelectedBuild.IsValid() ? SelectedBuild->BuildId : FString(); }

	/** Returns proxy URL */
	FString GetProxyUrl() const { return ProxyUrl; }

	/** Returns the user-specified crypto.json path (empty if user wants auto-search). */
	FString GetCryptoJsonPath() const { return CryptoJsonPath; }

private:
	// Configuration reading
	bool LoadCloudSettings();

	// Zen.exe interaction
	bool QueryNamespaces();
	bool QueryBuilds(const FString& Namespace, const FString& BuildType);
	bool DownloadBuild(const FCloudBuild& Build);
	int32 RunZenCommand(const FString& Command, FString& OutResult);

	// UI callbacks
	FReply OnRefreshNamespacesClicked();
	FReply OnQueryBuildsClicked();
	FReply OnDownloadClicked();
	FReply OnCancelClicked();
	FReply OnBrowseDirectoryClicked();
	FReply OnBrowseCryptoJsonClicked();

	// Dropdown callbacks
	TSharedRef<SWidget> OnGenerateNamespaceWidget(TSharedPtr<FString> InItem);
	void OnNamespaceSelectionChanged(TSharedPtr<FString> NewSelection, ESelectInfo::Type SelectInfo);
	FText GetCurrentNamespaceText() const;

	TSharedRef<SWidget> OnGenerateBuildTypeWidget(TSharedPtr<FString> InItem);
	void OnBuildTypeSelectionChanged(TSharedPtr<FString> NewSelection, ESelectInfo::Type SelectInfo);
	FText GetCurrentBuildTypeText() const;

	TSharedRef<SWidget> OnGenerateStreamWidget(TSharedPtr<FString> InItem);
	void OnStreamSelectionChanged(TSharedPtr<FString> NewSelection, ESelectInfo::Type SelectInfo);
	FText GetCurrentStreamText() const;

	TSharedRef<SWidget> OnGeneratePlatformWidget(TSharedPtr<FString> InItem);
	void OnPlatformSelectionChanged(TSharedPtr<FString> NewSelection, ESelectInfo::Type SelectInfo);
	FText GetCurrentPlatformText() const;

	TSharedRef<SWidget> OnGenerateBuildWidget(TSharedPtr<FCloudBuild> InItem);
	void OnBuildSelectionChanged(TSharedPtr<FCloudBuild> NewSelection, ESelectInfo::Type SelectInfo);
	FText GetCurrentBuildText() const;

	void OnDownloadDirectoryChanged(const FText& NewText);
	void OnCryptoJsonPathChanged(const FText& NewText);
	void OnBuildFilterTextChanged(const FText& NewText);

	// Crypto.json status — drives the indicator next to the Crypto.json field.
	enum class ECryptoStatus : uint8
	{
		NoBuildSelected,    // Can't search yet (no build picked) and user hasn't typed a path
		FoundUserPath,      // User-specified path exists on disk
		FoundSearchPath,    // No user path; search-paths preview found a match for the selected build
		MissingUserPath,    // User typed a path but the file doesn't exist
		NotFound,           // No user path and search-paths preview didn't find anything
	};
	void RefreshCryptoStatus();
	FSlateColor GetCryptoStatusColor() const;
	FText GetCryptoStatusText() const;
	FText GetCryptoStatusTooltip() const;

	// Helper functions for cascading dropdowns
	void UpdateAvailableStreams();
	void UpdateAvailablePlatforms(const FString& PreviousPlatform = FString());
	TArray<FString> GetMatchingBuckets() const;
	void ApplyBuildFilter();

	// Parent window
	TWeakPtr<SWindow> ParentWindow;

	// Cloud settings
	FString ZenExePath;
	FString OidcExePath;
	FString ProxyUrl;

	// UI state
	TArray<TSharedPtr<FString>> NamespaceList;
	TSharedPtr<FString> SelectedNamespace;
	TMap<FString, TArray<FString>> NamespaceBuckets; // Map of namespace -> buckets

	TArray<TSharedPtr<FString>> BuildTypeList;
	TSharedPtr<FString> SelectedBuildType;

	TArray<TSharedPtr<FString>> StreamList;
	TSharedPtr<FString> SelectedStream;

	TArray<TSharedPtr<FString>> PlatformList;
	TSharedPtr<FString> SelectedPlatform;

	TArray<TSharedPtr<FCloudBuild>> BuildList;
	TArray<TSharedPtr<FCloudBuild>> FilteredBuildList;  // Filtered list based on BuildFilterText
	TSharedPtr<FCloudBuild> SelectedBuild;
	FString BuildFilterText;  // Regex filter for build names

	FString DownloadDirectory;
	// Optional user-specified crypto.json path. When set, this file is copied into each
	// downloaded platform's Metadata dir. When empty, falls back to configured search paths.
	FString CryptoJsonPath;
	bool bDownloadInitiated = false;
	bool bPartialDownloadUsed = false;
	std::atomic<bool> bCancelRequested{false};  // Set when user clicks Cancel during download

	// UI widgets
	TSharedPtr<SComboBox<TSharedPtr<FString>>> NamespaceComboBox;
	TSharedPtr<SComboBox<TSharedPtr<FString>>> BuildTypeComboBox;
	TSharedPtr<SComboBox<TSharedPtr<FString>>> StreamComboBox;
	TSharedPtr<SComboBox<TSharedPtr<FString>>> PlatformComboBox;
	TSharedPtr<SComboBox<TSharedPtr<FCloudBuild>>> BuildComboBox;
	TSharedPtr<SEditableTextBox> BuildFilterTextBox;
	TSharedPtr<SEditableTextBox> DownloadDirectoryTextBox;
	TSharedPtr<SEditableTextBox> CryptoJsonTextBox;
	TSharedPtr<SCheckBox> UsePartialDownloadsCheckBox;
	TSharedPtr<STextBlock> StatusTextBlock;

	// Cached crypto status (refreshed when path/build/platform changes).
	ECryptoStatus CryptoStatus = ECryptoStatus::NoBuildSelected;
	FString CryptoStatusResolvedPath;  // The path that was matched (for tooltip), if any

	// Set when a deferred RefreshCryptoStatus is scheduled (debounced text changes).
	// FPaths::FileExists on a UNC crypto path can be slow per keystroke; debouncing
	// 250ms after the last keystroke keeps typing responsive.
	bool bCryptoStatusRefreshPending = false;
};
