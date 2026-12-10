// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Delegates/Delegate.h"
#include "Misc/Optional.h"
#include "Templates/SharedPointer.h"
#include "Widgets/SCompoundWidget.h"

#include <atomic>

#include "AgentPluginToolset.h"

class SVerticalBox;
template<typename ItemType> class SListView;

namespace UE::AgentPluginToolset
{
	namespace Tests
	{
		class FAgentPluginDirectorySettingsSpec;
	}

	DECLARE_DELEGATE_OneParam(FOnAgentPluginDirectoriesChanged, const TArray<FString>&);

	class SAgentPluginDirectorySettings : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SAgentPluginDirectorySettings) {}
			SLATE_ARGUMENT(TArray<FString>, AgentPluginDirectories)
			SLATE_ARGUMENT(FString, BrowseStartDirectory)
			SLATE_EVENT(FOnAgentPluginDirectoriesChanged, OnAgentPluginDirectoriesChanged)
		SLATE_END_ARGS()

		AGENTPLUGINTOOLSET_API void Construct(const FArguments& InArgs);
		AGENTPLUGINTOOLSET_API virtual ~SAgentPluginDirectorySettings() override;
		AGENTPLUGINTOOLSET_API void SetAgentPluginDirectories(const TArray<FString>& AgentPluginDirectories);
		AGENTPLUGINTOOLSET_API TArray<FString> GetAgentPluginDirectories() const;

	private:
		friend class UE::AgentPluginToolset::Tests::FAgentPluginDirectorySettingsSpec;

		struct FEditableAgentPluginDirectory
		{
			FString Path;
		};

		FText GetDirectoryLabel(const TSharedPtr<FEditableAgentPluginDirectory>& Directory) const;
		void RebuildDirectoryList();
		void RebuildDirectoryDetails();
		void RebuildDirectoryPreview();
		void RequestDirectoryPreview(const TSharedPtr<FEditableAgentPluginDirectory>& Directory);
		void CancelDirectoryPreview();
		void CommitDirectories();
		FReply AddDirectory();
		FReply RemoveDirectory();
		bool CanMoveSelectedDirectory(int32 Offset) const;
		FReply MoveSelectedDirectory(int32 Offset);
		FReply BrowseDirectory(const TSharedPtr<FEditableAgentPluginDirectory>& Directory);

		TArray<TSharedPtr<FEditableAgentPluginDirectory>> EditableDirectories;
		TSharedPtr<FEditableAgentPluginDirectory> SelectedDirectory;
		TSharedPtr<SListView<TSharedPtr<FEditableAgentPluginDirectory>>> DirectoryList;
		TSharedPtr<SVerticalBox> DirectoryDetails;
		TSharedPtr<SVerticalBox> DirectoryPreviewDetails;
		TOptional<FAgentPluginDirectoryPreview> DirectoryPreview;
		uint64 DirectoryPreviewGeneration = 0;
		TSharedPtr<std::atomic<bool>, ESPMode::ThreadSafe> DirectoryPreviewCancellation;
		bool bIgnoreSelectionChanges = false;
		FString BrowseStartDirectory;
		FOnAgentPluginDirectoriesChanged OnAgentPluginDirectoriesChanged;
	};
}
