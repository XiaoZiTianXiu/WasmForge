// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/SAgentPluginDirectorySettings.h"

#include "AgentPluginToolset.h"
#include "AgentPluginToolsetAsync.h"
#include "Async/Async.h"
#include "DesktopPlatformModule.h"
#include "Framework/Application/SlateApplication.h"
#include "IDesktopPlatform.h"
#include "Misc/Paths.h"
#include "Styling/AppStyle.h"
#include "Styling/StyleColors.h"
#include "Styling/StyleDefaults.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/SListView.h"

#define LOCTEXT_NAMESPACE "AgentPluginDirectorySettings"

namespace UE::AgentPluginToolset::Private
{
	FText DescribeManifest(const FString& AgentPluginDirectory, const FAgentPluginDirectoryPreview& Preview)
	{
		if (AgentPluginDirectory.TrimStartAndEnd().IsEmpty())
		{
			return LOCTEXT("DirectoryEmpty", "Enter or browse to an agent plugin directory.");
		}
		if (!Preview.bDirectoryExists)
		{
			return LOCTEXT("DirectoryNotFound", "This directory does not exist.");
		}
		if (const FAgentPluginManifestSummary* SelectedManifest = Preview.Manifests.FindByPredicate([](const FAgentPluginManifestSummary& Manifest) { return Manifest.Status == EAgentPluginManifestStatus::Selected; }))
		{
			return FText::Format(LOCTEXT("SelectedManifest", "{0} manifest '{1}'."), FText::FromString(SelectedManifest->Source), FText::FromString(SelectedManifest->FilePath));
		}
		if (!Preview.Manifests.IsEmpty())
		{
			return LOCTEXT("UnreadableManifests", "No valid plugin manifest was found. Direct skills and agents use path-based IDs. Cached plugins use their own manifests.");
		}
		return LOCTEXT("NoManifest", "No plugin manifest in this directory. Direct skills and agents use path-based IDs. Cached plugins use their own manifests and plugin-based IDs.");
	}
}

namespace UE::AgentPluginToolset
{
	void SAgentPluginDirectorySettings::Construct(const FArguments& InArgs)
	{
		BrowseStartDirectory = InArgs._BrowseStartDirectory;
		OnAgentPluginDirectoriesChanged = InArgs._OnAgentPluginDirectoriesChanged;
		SetAgentPluginDirectories(InArgs._AgentPluginDirectories);

		ChildSlot
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().FillHeight(1.0f)
			[
				SNew(SSplitter)
				.PhysicalSplitterHandleSize(1.0f)
				+ SSplitter::Slot().Value(0.34f).MinSize(240.0f)
				[
					SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush("Brushes.Panel"))
					.Padding(0.0f)
					.Clipping(EWidgetClipping::ClipToBounds)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight()
						[
							SNew(SBorder)
							.BorderImage(FStyleDefaults::GetNoBrush())
							.Padding(8.0f, 6.0f)
							[
								SNew(SHorizontalBox)
								+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)[SNew(STextBlock).Text(LOCTEXT("DirectoryListTitle", "Directories")).Font(FAppStyle::GetFontStyle("NormalFontBold")).OverflowPolicy(ETextOverflowPolicy::Ellipsis)]
								+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8.0f, 0.0f, 0.0f, 0.0f)[SNew(SButton).ButtonStyle(FAppStyle::Get(), "SimpleButton").ContentPadding(0.0f).ToolTipText(LOCTEXT("AddDirectory", "Add an agent plugin directory.")).OnClicked(this, &SAgentPluginDirectorySettings::AddDirectory)[SNew(SImage).Image(FAppStyle::GetBrush("Icons.Plus")).ColorAndOpacity(FSlateColor::UseForeground())]]
								+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(6.0f, 0.0f, 0.0f, 0.0f)[SNew(SButton).ButtonStyle(FAppStyle::Get(), "SimpleButton").ContentPadding(0.0f).ToolTipText(LOCTEXT("RemoveDirectory", "Remove the selected directory.")).IsEnabled_Lambda([this]() { return SelectedDirectory.IsValid(); }).OnClicked(this, &SAgentPluginDirectorySettings::RemoveDirectory)[SNew(SImage).Image(FAppStyle::GetBrush("Icons.Delete")).ColorAndOpacity(FSlateColor::UseForeground())]]
								+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(6.0f, 0.0f, 0.0f, 0.0f)[SNew(SButton).ButtonStyle(FAppStyle::Get(), "SimpleButton").ContentPadding(0.0f).ToolTipText(LOCTEXT("MoveDirectoryUp", "Move the selected directory up.")).IsEnabled_Lambda([this]() { return CanMoveSelectedDirectory(-1); }).OnClicked_Lambda([this]() { return MoveSelectedDirectory(-1); })[SNew(SImage).Image(FAppStyle::GetBrush("Icons.ChevronUp")).ColorAndOpacity(FSlateColor::UseForeground())]]
								+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(6.0f, 0.0f, 0.0f, 0.0f)[SNew(SButton).ButtonStyle(FAppStyle::Get(), "SimpleButton").ContentPadding(0.0f).ToolTipText(LOCTEXT("MoveDirectoryDown", "Move the selected directory down.")).IsEnabled_Lambda([this]() { return CanMoveSelectedDirectory(1); }).OnClicked_Lambda([this]() { return MoveSelectedDirectory(1); })[SNew(SImage).Image(FAppStyle::GetBrush("Icons.ChevronDown")).ColorAndOpacity(FSlateColor::UseForeground())]]
							]
						]
						+ SVerticalBox::Slot().FillHeight(1.0f)
						[
							SNew(SBorder)
							.BorderImage(FAppStyle::GetBrush("Brushes.Recessed"))
							.Padding(0.0f)
							[
								SAssignNew(DirectoryList, SListView<TSharedPtr<FEditableAgentPluginDirectory>>)
								.ListViewStyle(&FAppStyle::Get().GetWidgetStyle<FTableViewStyle>("SimpleListView"))
								.ListItemsSource(&EditableDirectories)
								.SelectionMode(ESelectionMode::Single)
								.ClearSelectionOnClick(false)
								.OnGenerateRow_Lambda([this](const TSharedPtr<FEditableAgentPluginDirectory>& Directory, const TSharedRef<STableViewBase>& OwnerTable) { return SNew(STableRow<TSharedPtr<FEditableAgentPluginDirectory>>, OwnerTable).Style(&FAppStyle::Get().GetWidgetStyle<FTableRowStyle>("SimpleTableView.Row")).Padding(FMargin(8.0f, 6.0f))[SNew(STextBlock).Text_Lambda([this, Directory]() { return GetDirectoryLabel(Directory); }).ToolTipText_Lambda([Directory]() { return FText::FromString(Directory->Path); })]; })
								.OnSelectionChanged_Lambda([this](const TSharedPtr<FEditableAgentPluginDirectory>& Directory, ESelectInfo::Type)
								{
									if (Directory.IsValid() && !bIgnoreSelectionChanges)
									{
										SelectedDirectory = Directory;
										RebuildDirectoryDetails();
									}
								})
							]
						]
					]
				]
				+ SSplitter::Slot().Value(0.66f).MinSize(320.0f)
				[
					SNew(SBorder)
					.BorderImage(FStyleDefaults::GetNoBrush())
					.Padding(12.0f, 0.0f, 0.0f, 0.0f)
					.Clipping(EWidgetClipping::ClipToBounds)
					[
						SAssignNew(DirectoryDetails, SVerticalBox)
					]
				]
			]

		];

		RebuildDirectoryList();
		RebuildDirectoryDetails();
	}

	SAgentPluginDirectorySettings::~SAgentPluginDirectorySettings()
	{
		CancelDirectoryPreview();
	}

	void SAgentPluginDirectorySettings::SetAgentPluginDirectories(const TArray<FString>& AgentPluginDirectories)
	{
		EditableDirectories.Reset();
		for (const FString& AgentPluginDirectory : UAgentPluginToolset::NormalizeAgentPluginDirectories(AgentPluginDirectories))
		{
			EditableDirectories.Add(MakeShared<FEditableAgentPluginDirectory>(FEditableAgentPluginDirectory{ AgentPluginDirectory }));
		}
		SelectedDirectory = EditableDirectories.IsEmpty() ? nullptr : EditableDirectories[0];
		if (DirectoryList.IsValid())
		{
			RebuildDirectoryList();
			RebuildDirectoryDetails();
		}
	}

	TArray<FString> SAgentPluginDirectorySettings::GetAgentPluginDirectories() const
	{
		TArray<FString> Directories;
		Directories.Reserve(EditableDirectories.Num());
		for (const TSharedPtr<FEditableAgentPluginDirectory>& Directory : EditableDirectories)
		{
			Directories.Add(Directory->Path);
		}
		return UAgentPluginToolset::NormalizeAgentPluginDirectories(Directories);
	}

	FText SAgentPluginDirectorySettings::GetDirectoryLabel(const TSharedPtr<FEditableAgentPluginDirectory>& Directory) const
	{
		FString Trimmed = Directory->Path.TrimStartAndEnd();
		if (Trimmed.IsEmpty())
		{
			return LOCTEXT("UnnamedDirectory", "New directory");
		}
		FPaths::NormalizeDirectoryName(Trimmed);
		const FString LeafName = FPaths::GetCleanFilename(Trimmed);
		if (!LeafName.IsEmpty() && EditableDirectories.ContainsByPredicate([&Directory, &LeafName](const TSharedPtr<FEditableAgentPluginDirectory>& OtherDirectory)
		{
			if (OtherDirectory == Directory)
			{
				return false;
			}
			FString OtherPath = OtherDirectory->Path.TrimStartAndEnd();
			FPaths::NormalizeDirectoryName(OtherPath);
			return FPaths::GetCleanFilename(OtherPath).Equals(LeafName, ESearchCase::IgnoreCase);
		}))
		{
			return FText::FromString(Trimmed);
		}
		return FText::FromString(LeafName.IsEmpty() ? Trimmed : LeafName);
	}

	void SAgentPluginDirectorySettings::RebuildDirectoryList()
	{
		DirectoryList->RequestListRefresh();
		bIgnoreSelectionChanges = true;
		if (SelectedDirectory.IsValid())
		{
			DirectoryList->SetSelection(SelectedDirectory, ESelectInfo::Direct);
		}
		else
		{
			DirectoryList->ClearSelection();
		}
		bIgnoreSelectionChanges = false;
	}

	void SAgentPluginDirectorySettings::RebuildDirectoryDetails()
	{
		CancelDirectoryPreview();
		++DirectoryPreviewGeneration;
		DirectoryPreview.Reset();
		DirectoryPreviewDetails.Reset();
		DirectoryDetails->ClearChildren();
		if (!SelectedDirectory.IsValid())
		{
			DirectoryDetails->AddSlot().AutoHeight()[SNew(STextBlock).Text(LOCTEXT("NoDirectorySelected", "Select or add an agent plugin directory."))];
			return;
		}
		const TSharedPtr<FEditableAgentPluginDirectory> Directory = SelectedDirectory;
		DirectoryDetails->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 4.0f)[SNew(STextBlock).Text(LOCTEXT("DirectorySection", "Directory")).Font(FAppStyle::GetFontStyle("DetailsView.CategoryFontStyle"))];
		DirectoryDetails->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)[SNew(SSeparator)];
		DirectoryDetails->AddSlot().AutoHeight()[SNew(SHorizontalBox) + SHorizontalBox::Slot().FillWidth(1.0f)[SNew(SEditableTextBox).Text_Lambda([Directory]() { return FText::FromString(Directory->Path); }).OnTextCommitted_Lambda([this, Directory](const FText& Text, ETextCommit::Type)
		{
			Directory->Path = Text.ToString();
			CommitDirectories();
		})] + SHorizontalBox::Slot().AutoWidth().Padding(6.0f, 0.0f, 0.0f, 0.0f)[SNew(SButton).Text(LOCTEXT("BrowseDirectory", "Browse...")).OnClicked_Lambda([this, Directory]() { return BrowseDirectory(Directory); })]];
		DirectoryDetails->AddSlot().FillHeight(1.0f)[SNew(SScrollBox) + SScrollBox::Slot()[SAssignNew(DirectoryPreviewDetails, SVerticalBox)]];
		RebuildDirectoryPreview();
		RequestDirectoryPreview(Directory);
	}

	void SAgentPluginDirectorySettings::RebuildDirectoryPreview()
	{
		DirectoryPreviewDetails->ClearChildren();
		if (!DirectoryPreview.IsSet())
		{
			DirectoryPreviewDetails->AddSlot().AutoHeight().Padding(0.0f, 18.0f, 0.0f, 0.0f)[SNew(STextBlock).Text(LOCTEXT("LoadingDirectoryPreview", "Loading directory preview..."))];
			return;
		}
		auto AddSection = [this](const FText& Heading)
		{
			DirectoryPreviewDetails->AddSlot().AutoHeight().Padding(0.0f, 18.0f, 0.0f, 4.0f)[SNew(STextBlock).Text(Heading).Font(FAppStyle::GetFontStyle("NormalFontBold"))];
			DirectoryPreviewDetails->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)[SNew(SSeparator)];
		};
		auto AddField = [this](const FText& Label, const FText& Value)
		{
			DirectoryPreviewDetails->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 6.0f)[SNew(SHorizontalBox) + SHorizontalBox::Slot().FillWidth(0.26f).Padding(0.0f, 0.0f, 10.0f, 0.0f)[SNew(STextBlock).Text(Label).ColorAndOpacity(FSlateColor::UseSubduedForeground())] + SHorizontalBox::Slot().FillWidth(0.74f)[SNew(STextBlock).AutoWrapText(true).Text(Value)]];
		};
		auto AddCapabilities = [this](const TArray<FAgentPluginCapabilitySummary>& Capabilities, const FText& EmptyMessage)
		{
			if (Capabilities.IsEmpty())
			{
				DirectoryPreviewDetails->AddSlot().AutoHeight()[SNew(STextBlock).Text(EmptyMessage).ColorAndOpacity(FSlateColor::UseSubduedForeground())];
				return;
			}
			for (const FAgentPluginCapabilitySummary& Capability : Capabilities)
			{
				DirectoryPreviewDetails->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 4.0f)
				[
					SNew(SExpandableArea)
					.InitiallyCollapsed(true)
					.AllowAnimatedTransition(false)
					.BorderImage(FStyleDefaults::GetNoBrush())
					.HeaderPadding(FMargin(0.0f, 3.0f))
					.Padding(FMargin(16.0f, 4.0f, 0.0f, 8.0f))
					.HeaderContent()
					[
						SNew(STextBlock).Text(FText::FromString(Capability.Reference)).ToolTipText(FText::FromString(Capability.Reference)).OverflowPolicy(ETextOverflowPolicy::Ellipsis)
					]
					.BodyContent()
					[
						SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(FSlateColor::UseSubduedForeground()).Text(FText::FromString(Capability.Description))
					]
				];
			}
		};

		const FAgentPluginDirectoryPreview& Preview = DirectoryPreview.GetValue();
		DirectoryPreviewDetails->AddSlot().AutoHeight().Padding(0.0f, 12.0f, 0.0f, 0.0f)[SNew(STextBlock).Text(FText::Format(LOCTEXT("CapabilityCounts", "Skills: {0} | Agents: {1} | Skipped: {2}"), FText::AsNumber(Preview.Skills.Num()), FText::AsNumber(Preview.Agents.Num()), FText::AsNumber(Preview.Warnings.Num()))).Font(FAppStyle::GetFontStyle("NormalFontBold")).AutoWrapText(true)];
		AddSection(LOCTEXT("PluginSection", "Plugin"));
		AddField(LOCTEXT("ManifestLabel", "Manifest"), UE::AgentPluginToolset::Private::DescribeManifest(SelectedDirectory->Path, Preview));
		if (!Preview.PluginName.IsEmpty())
		{
			AddField(LOCTEXT("PluginNameLabel", "Name"), FText::FromString(Preview.PluginName));
		}
		if (!Preview.PluginDescription.IsEmpty())
		{
			AddField(LOCTEXT("PluginDescriptionLabel", "Description"), FText::FromString(Preview.PluginDescription));
		}
		for (const FAgentPluginManifestSummary& Manifest : Preview.Manifests)
		{
			if (Manifest.Status == EAgentPluginManifestStatus::Unselected)
			{
				const FText Description = FText::Format(LOCTEXT("UnselectedManifest", "{0} manifest '{1}' declares '{2}'. The selected manifest takes precedence."), FText::FromString(Manifest.Source), FText::FromString(Manifest.FilePath), FText::FromString(Manifest.PluginName));
				DirectoryPreviewDetails->AddSlot().AutoHeight().Padding(0.0f, 2.0f, 0.0f, 0.0f)[SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(FSlateColor::UseSubduedForeground()).Text(Description)];
			}
		}

		AddSection(FText::Format(LOCTEXT("SkillsSection", "Skills ({0})"), FText::AsNumber(Preview.Skills.Num())));
		if (!Preview.SkillsDirectory.IsEmpty())
		{
			AddField(LOCTEXT("SkillsDirectoryLabel", "Direct directory"), FText::FromString(Preview.SkillsDirectory));
		}
		AddCapabilities(Preview.Skills, LOCTEXT("NoSkills", "No skills found."));

		AddSection(FText::Format(LOCTEXT("AgentsSection", "Agents ({0})"), FText::AsNumber(Preview.Agents.Num())));
		if (!Preview.AgentsDirectory.IsEmpty())
		{
			AddField(LOCTEXT("AgentsDirectoryLabel", "Direct directory"), FText::FromString(Preview.AgentsDirectory));
		}
		AddCapabilities(Preview.Agents, LOCTEXT("NoAgents", "No agents found."));

		if (!Preview.Warnings.IsEmpty())
		{
			AddSection(FText::Format(LOCTEXT("SkippedSection", "Skipped ({0})"), FText::AsNumber(Preview.Warnings.Num())));
			for (const FString& Warning : Preview.Warnings)
			{
				DirectoryPreviewDetails->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 6.0f)[SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(FStyleColors::Warning).Text(FText::FromString(Warning))];
			}
		}
	}

	void SAgentPluginDirectorySettings::RequestDirectoryPreview(const TSharedPtr<FEditableAgentPluginDirectory>& Directory)
	{
		DirectoryPreviewCancellation = MakeShared<std::atomic<bool>, ESPMode::ThreadSafe>(false);
		const TSharedRef<std::atomic<bool>, ESPMode::ThreadSafe> PreviewCancellation = DirectoryPreviewCancellation.ToSharedRef();
		const uint64 PreviewGeneration = DirectoryPreviewGeneration;
		const FString DirectoryPath = Directory->Path;
		const TWeakPtr<SAgentPluginDirectorySettings> WeakThis = SharedThis(this);
		TSharedPtr<UE::AgentPluginToolset::Private::FTrackedAsyncWork, ESPMode::ThreadSafe> TrackedWork = UE::AgentPluginToolset::Private::BeginTrackedAsyncWork();
		if (!TrackedWork.IsValid())
		{
			return;
		}
		Async(EAsyncExecution::ThreadPool, [WeakThis, Directory, DirectoryPath, PreviewGeneration, PreviewCancellation, TrackedWork = MoveTemp(TrackedWork)]() mutable
		{
			FAgentPluginDirectoryPreview Preview = UAgentPluginToolset::PreviewAgentPluginDirectory(DirectoryPath, [PreviewCancellation, TrackedWork]() { return PreviewCancellation->load() || TrackedWork->IsCancellationRequested(); });
			AsyncTask(ENamedThreads::GameThread, [WeakThis, Directory, DirectoryPath, PreviewGeneration, Preview = MoveTemp(Preview), TrackedWork = MoveTemp(TrackedWork)]() mutable
			{
				const TSharedPtr<SAgentPluginDirectorySettings> PinnedThis = WeakThis.Pin();
				if (!PinnedThis.IsValid() || PinnedThis->DirectoryPreviewGeneration != PreviewGeneration || PinnedThis->SelectedDirectory != Directory || Directory->Path != DirectoryPath)
				{
					return;
				}
				PinnedThis->DirectoryPreview = MoveTemp(Preview);
				PinnedThis->RebuildDirectoryPreview();
			});
		});
	}

	void SAgentPluginDirectorySettings::CancelDirectoryPreview()
	{
		if (DirectoryPreviewCancellation.IsValid())
		{
			DirectoryPreviewCancellation->store(true);
			DirectoryPreviewCancellation.Reset();
		}
	}

	void SAgentPluginDirectorySettings::CommitDirectories()
	{
		const TArray<FString> Directories = GetAgentPluginDirectories();
		const TArray<FString> SelectedPaths = SelectedDirectory.IsValid() ? UAgentPluginToolset::NormalizeAgentPluginDirectories({ SelectedDirectory->Path }) : TArray<FString>();
		const FString SelectedPath = SelectedPaths.IsEmpty() ? FString() : SelectedPaths[0];
		TArray<TSharedPtr<FEditableAgentPluginDirectory>> NormalizedDirectories;
		NormalizedDirectories.Reserve(Directories.Num());
		TSharedPtr<FEditableAgentPluginDirectory> NormalizedSelection;
		for (const FString& Directory : Directories)
		{
			const TSharedPtr<FEditableAgentPluginDirectory>* ExistingDirectory = EditableDirectories.FindByPredicate([&Directory](const TSharedPtr<FEditableAgentPluginDirectory>& Candidate)
			{
				const TArray<FString> CandidateDirectories = UAgentPluginToolset::NormalizeAgentPluginDirectories({ Candidate->Path });
				return CandidateDirectories.Num() == 1 && FPaths::IsSamePath(CandidateDirectories[0], Directory);
			});
			TSharedPtr<FEditableAgentPluginDirectory> EditableDirectory = ExistingDirectory ? *ExistingDirectory : MakeShared<FEditableAgentPluginDirectory>();
			EditableDirectory->Path = Directory;
			NormalizedDirectories.Add(EditableDirectory);
			if (FPaths::IsSamePath(SelectedPath, Directory))
			{
				NormalizedSelection = EditableDirectory;
			}
		}
		EditableDirectories = MoveTemp(NormalizedDirectories);
		SelectedDirectory = NormalizedSelection.IsValid() ? NormalizedSelection : (EditableDirectories.IsEmpty() ? nullptr : EditableDirectories[0]);

		OnAgentPluginDirectoriesChanged.ExecuteIfBound(Directories);
		RebuildDirectoryList();
		RebuildDirectoryDetails();
	}

	FReply SAgentPluginDirectorySettings::AddDirectory()
	{
		SelectedDirectory = MakeShared<FEditableAgentPluginDirectory>();
		EditableDirectories.Add(SelectedDirectory);
		RebuildDirectoryList();
		RebuildDirectoryDetails();
		return FReply::Handled();
	}

	FReply SAgentPluginDirectorySettings::RemoveDirectory()
	{
		EditableDirectories.Remove(SelectedDirectory);
		SelectedDirectory = EditableDirectories.IsEmpty() ? nullptr : EditableDirectories[0];
		CommitDirectories();
		return FReply::Handled();
	}

	bool SAgentPluginDirectorySettings::CanMoveSelectedDirectory(int32 Offset) const
	{
		const int32 SelectedIndex = EditableDirectories.IndexOfByKey(SelectedDirectory);
		return SelectedIndex != INDEX_NONE && EditableDirectories.IsValidIndex(SelectedIndex + Offset);
	}

	FReply SAgentPluginDirectorySettings::MoveSelectedDirectory(int32 Offset)
	{
		const int32 SelectedIndex = EditableDirectories.IndexOfByKey(SelectedDirectory);
		if (EditableDirectories.IsValidIndex(SelectedIndex + Offset))
		{
			EditableDirectories.Swap(SelectedIndex, SelectedIndex + Offset);
			CommitDirectories();
		}
		return FReply::Handled();
	}

	FReply SAgentPluginDirectorySettings::BrowseDirectory(const TSharedPtr<FEditableAgentPluginDirectory>& Directory)
	{
		IDesktopPlatform* DesktopPlatform = FDesktopPlatformModule::Get();
		if (!DesktopPlatform)
		{
			return FReply::Handled();
		}
		FString SelectedPath;
		const FString StartDirectory = Directory->Path.IsEmpty() ? BrowseStartDirectory : Directory->Path;
		if (DesktopPlatform->OpenDirectoryDialog(FSlateApplication::Get().FindBestParentWindowHandleForDialogs(AsShared()), LOCTEXT("ChooseDirectoryTitle", "Select an agent plugin directory").ToString(), StartDirectory, SelectedPath))
		{
			Directory->Path = FPaths::ConvertRelativePathToFull(SelectedPath);
			FPaths::NormalizeDirectoryName(Directory->Path);
			CommitDirectories();
		}
		return FReply::Handled();
	}
}

#undef LOCTEXT_NAMESPACE
