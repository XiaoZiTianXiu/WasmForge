// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Views/Details/Media/SMediaBloomConfigurationDialog.h"
#include "Views/Details/Media/DisplayClusterConfiguratorBloomMediaUtils.h"
#include "Views/Details/Media/DisplayClusterConfiguratorMediaUtils.h"

#include "DisplayClusterConfigurationTypes.h"
#include "DisplayClusterConfigurationTypes_Bloom.h"
#include "IDisplayClusterModularFeatureMediaInitializer.h"

#include "MediaOutput.h"
#include "MediaSource.h"

#include "Framework/Application/SlateApplication.h"
#include "ScopedTransaction.h"
#include "Styling/AppStyle.h"
#include "Styling/StyleColors.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SMediaBloomConfigurationDialog"


namespace UE::DisplayClusterConfigurator::MediaBloomConfigurationDialog::Private
{
	const FText TextNone = LOCTEXT("None", "None");
}

void SMediaBloomConfigurationDialog::Construct(const FArguments& InArgs, UDisplayClusterConfigurationData* InConfigData)
{
	ConfigData = InConfigData;
	check(ConfigData && ConfigData->Cluster);

	TArray<FString> NodeIds;
	ConfigData->Cluster->Nodes.GetKeys(NodeIds);
	NodeIds.Sort();
	for (const FString& NodeId : NodeIds)
	{
		if (ConfigData->Cluster->Nodes[NodeId])
		{
			ClusterNodeIds.Add(NodeId);
		}
	}

	// Start from the current setup, or, without one, make the headless nodes map nodes and the others render nodes.
	UE::DisplayClusterConfigurator::BloomMedia::GetDefaultNodes(*ConfigData, MapNodeSelection, RenderNodeSelection);

	const FDisplayClusterConfiguration_BloomSettings& BloomSettings = ConfigData->StageSettings.BloomSettings;
	for (const FDisplayClusterConfigurationMediaOutputGroup& Group : BloomSettings.MediaOutputGroups)
	{
		if (!MediaOutput && Group.MediaOutput)
		{
			MediaOutput.Reset(NewObject<UMediaOutput>(GetTransientPackage(), Group.MediaOutput->GetClass()));
		}
	}
	for (const FDisplayClusterConfigurationMediaInputGroup& Group : BloomSettings.MediaInputGroups)
	{
		if (!MediaSource && Group.MediaSource)
		{
			MediaSource.Reset(NewObject<UMediaSource>(GetTransientPackage(), Group.MediaSource->GetClass()));
		}
	}

	if (MediaSource && MediaOutput)
	{
		FDisplayClusterConfiguratorMediaUtils::Get().GetMediaPropagationTypes(MediaSource.Get(), MediaOutput.Get(), MediaPropagationTypes);
	}

	SWindow::Construct(SWindow::FArguments()
		.Title(LOCTEXT("DialogTitle", "Bloom Media Configuration"))
		.SizingRule(ESizingRule::Autosized)
		.SupportsMaximize(false)
		.SupportsMinimize(false)
		[
			SNew(SVerticalBox)

			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(10, 10, 10, 5)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("Intro", "Map nodes render the bloom map and send it; render nodes receive it and use it one frame late.\nApply replaces Map Node Media Outputs and Render Node Media Inputs."))
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(10, 5)
			[
				BuildMediaSection()
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(10, 5)
			[
				BuildNodesSection()
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(10, 5)
			[
				SNew(STextBlock)
				.AutoWrapText(true)
				.Text(this, &SMediaBloomConfigurationDialog::GetStatusText)
				.ColorAndOpacity_Lambda([this]()
					{
						return GetConfigurationErrors().IsEmpty() ? FStyleColors::Foreground : FStyleColors::Warning;
					})
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Right)
			.Padding(10, 5, 10, 10)
			[
				SNew(SHorizontalBox)

				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(0, 0, 5, 0)
				[
					SNew(SButton)
					.Text(LOCTEXT("Apply", "Apply"))
					.IsEnabled_Lambda([this]()
						{
							return GetConfigurationErrors().IsEmpty();
						})
					.OnClicked(this, &SMediaBloomConfigurationDialog::OnApplyClicked)
				]

				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(SButton)
					.Text(LOCTEXT("Cancel", "Cancel"))
					.OnClicked(this, &SMediaBloomConfigurationDialog::OnCancelClicked)
				]
			]
		]);
}

bool SMediaBloomConfigurationDialog::WasConfigurationCompleted() const
{
	return bConfigurationCompleted;
}

TSharedRef<SWidget> SMediaBloomConfigurationDialog::BuildMediaSection()
{
	using namespace UE::DisplayClusterConfigurator::MediaBloomConfigurationDialog::Private;

	auto MakeRow = [this](const FText& InLabel, UClass* InBaseClass, TSharedPtr<STextBlock>& OutName, UObject* InCurrent, void (SMediaBloomConfigurationDialog::*InOnPicked)(UClass*))
		{
			return SNew(SHorizontalBox)

				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(0, 0, 10, 0)
				[
					SNew(STextBlock)
					.Font(FAppStyle::Get().GetFontStyle("NormalFontBold"))
					.Text(InLabel)
				]

				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SNew(SComboButton)
					.ComboButtonStyle(FAppStyle::Get(), "SimpleComboButton")
					.HasDownArrow(true)
					.OnGetMenuContent_Lambda([this, InBaseClass, InOnPicked]()
						{
							return FDisplayClusterConfiguratorMediaUtils::MakeMediaClassPicker(InBaseClass, FOnClassPicked::CreateSP(this, InOnPicked));
						})
					.ButtonContent()
					[
						SAssignNew(OutName, STextBlock)
						.Text(InCurrent ? InCurrent->GetClass()->GetDisplayNameText() : TextNone)
						.ColorAndOpacity(FStyleColors::Foreground)
					]
				];
		};

	return SNew(SBorder)
		.Padding(5)
		[
			SNew(SVerticalBox)

			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0, 2)
			[
				MakeRow(LOCTEXT("MediaOutput", "Media Output (map nodes):"), UMediaOutput::StaticClass(), MediaOutputName, MediaOutput.Get(), &SMediaBloomConfigurationDialog::OnMediaOutputClassPicked)
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0, 2)
			[
				MakeRow(LOCTEXT("MediaSource", "Media Source (render nodes):"), UMediaSource::StaticClass(), MediaSourceName, MediaSource.Get(), &SMediaBloomConfigurationDialog::OnMediaSourceClassPicked)
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0, 4, 0, 0)
			[
				SNew(STextBlock)
				.AutoWrapText(true)
				.Text(this, &SMediaBloomConfigurationDialog::GetMediaStatusText)
			]
		];
}

TSharedRef<SWidget> SMediaBloomConfigurationDialog::BuildNodesSection()
{
	return SNew(SHorizontalBox)

		+ SHorizontalBox::Slot()
		.Padding(0, 0, 2, 0)
		[
			BuildNodeList(
				LOCTEXT("MapNodes", "Map Nodes"),
				LOCTEXT("MapNodesToolTip", "Nodes that render the map and send it. A headless node, such as a second node on a spare GPU, works best: a map node with viewports of its own renders the map again for them."),
				MapNodeSelection)
		]

		+ SHorizontalBox::Slot()
		.Padding(2, 0, 0, 0)
		[
			BuildNodeList(
				LOCTEXT("RenderNodes", "Render Nodes"),
				LOCTEXT("RenderNodesToolTip", "Nodes whose outer viewports read the map. Nodes in neither list render their own map."),
				RenderNodeSelection)
		];
}

TSharedRef<SWidget> SMediaBloomConfigurationDialog::BuildNodeList(const FText& InHeader, const FText& InToolTip, TSet<FString>& InOutSelection)
{
	return SNew(SBorder)
		.Padding(5)
		.ToolTipText(InToolTip)
		[
			SNew(SVerticalBox)

			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Center)
			.Padding(0, 0, 0, 5)
			[
				SNew(STextBlock)
				.Font(FAppStyle::Get().GetFontStyle("NormalFontBold"))
				.Text(InHeader)
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			.MaxHeight(400)
			[
				SNew(SScrollBox)
				+ SScrollBox::Slot()
				[
					FDisplayClusterConfiguratorMediaUtils::MakeClusterNodePicker(ClusterNodeIds, InOutSelection)
				]
			]
		];
}

void SMediaBloomConfigurationDialog::OnMediaSourceClassPicked(UClass* InClass)
{
	using namespace UE::DisplayClusterConfigurator::MediaBloomConfigurationDialog::Private;

	const bool bValidClass = InClass && InClass->IsChildOf<UMediaSource>();
	MediaSource.Reset(bValidClass ? NewObject<UMediaSource>(GetTransientPackage(), InClass) : nullptr);
	MediaSourceName->SetText(bValidClass ? InClass->GetDisplayNameText() : TextNone);

	MediaPropagationTypes = EMediaStreamPropagationType::None;
	if (MediaSource && MediaOutput)
	{
		FDisplayClusterConfiguratorMediaUtils::Get().GetMediaPropagationTypes(MediaSource.Get(), MediaOutput.Get(), MediaPropagationTypes);
	}

	FSlateApplication::Get().DismissAllMenus();
}

void SMediaBloomConfigurationDialog::OnMediaOutputClassPicked(UClass* InClass)
{
	using namespace UE::DisplayClusterConfigurator::MediaBloomConfigurationDialog::Private;

	const bool bValidClass = InClass && InClass->IsChildOf<UMediaOutput>();
	MediaOutput.Reset(bValidClass ? NewObject<UMediaOutput>(GetTransientPackage(), InClass) : nullptr);
	MediaOutputName->SetText(bValidClass ? InClass->GetDisplayNameText() : TextNone);

	MediaPropagationTypes = EMediaStreamPropagationType::None;
	if (MediaSource && MediaOutput)
	{
		FDisplayClusterConfiguratorMediaUtils::Get().GetMediaPropagationTypes(MediaSource.Get(), MediaOutput.Get(), MediaPropagationTypes);
	}

	FSlateApplication::Get().DismissAllMenus();
}

FText SMediaBloomConfigurationDialog::GetMediaStatusText() const
{
	if (!MediaSource || !MediaOutput)
	{
		return LOCTEXT("MediaStatusPick", "Pick the media output the map nodes send through and the media source the render nodes receive from.");
	}

	if (!FDisplayClusterConfiguratorMediaUtils::Get().AreMediaObjectsCompatible(MediaSource.Get(), MediaOutput.Get()))
	{
		return LOCTEXT("MediaStatusNotCompatible", "This media source and output do not work together, or cannot be set up automatically.");
	}

	if (EnumHasAnyFlags(MediaPropagationTypes, EMediaStreamPropagationType::Multicast))
	{
		return LOCTEXT("MediaStatusMulticast", "Network media: one map node sends the map to every render node.");
	}

	if (EnumHasAnyFlags(MediaPropagationTypes, EMediaStreamPropagationType::LocalMulticast))
	{
		return LOCTEXT("MediaStatusLocalMulticast", "Local media: the map stays on its machine, so every host with render nodes needs one map node of its own.");
	}

	return LOCTEXT("MediaStatusNoPropagation", "This media cannot send one map to several render nodes.");
}

TArray<FText> SMediaBloomConfigurationDialog::GetConfigurationErrors() const
{
	return UE::DisplayClusterConfigurator::BloomMedia::Validate(*ConfigData, MediaSource.Get(), MediaOutput.Get(), MapNodeSelection, RenderNodeSelection);
}

FText SMediaBloomConfigurationDialog::GetStatusText() const
{
	const TArray<FText> Errors = GetConfigurationErrors();
	if (Errors.IsEmpty())
	{
		return FText::Format(LOCTEXT("StatusReady", "Ready: {0} map node(s) send the map to {1} render node(s)."), MapNodeSelection.Num(), RenderNodeSelection.Num());
	}

	return FText::Join(FText::FromString(TEXT("\n")), Errors);
}

void SMediaBloomConfigurationDialog::ApplyConfiguration()
{
	const FScopedTransaction Transaction(LOCTEXT("ConfigureBloomMedia", "Configure Bloom Media"));
	ConfigData->Modify();

	UE::DisplayClusterConfigurator::BloomMedia::Apply(*ConfigData, MediaSource->GetClass(), MediaOutput->GetClass(), MapNodeSelection, RenderNodeSelection);
}

FReply SMediaBloomConfigurationDialog::OnApplyClicked()
{
	if (GetConfigurationErrors().IsEmpty())
	{
		ApplyConfiguration();
		bConfigurationCompleted = true;
		RequestDestroyWindow();
	}

	return FReply::Handled();
}

FReply SMediaBloomConfigurationDialog::OnCancelClicked()
{
	bConfigurationCompleted = false;
	RequestDestroyWindow();
	return FReply::Handled();
}

#undef LOCTEXT_NAMESPACE
