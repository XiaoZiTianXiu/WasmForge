// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SWindow.h"

class STextBlock;
class UDisplayClusterConfigurationData;
class UMediaOutput;
class UMediaSource;

enum class EMediaStreamPropagationType : uint8;


/**
 * Sets up the seamless bloom map's media (Stage Settings > Bloom Settings): the media type, the map nodes that render and
 * send the map, and the render nodes that receive it. It fills Map Node Media Outputs and Render Node Media Inputs with one
 * group each, and initializes the media objects like the other nDisplay media.
 *
 * Network media (multicast, such as Rivermax) needs one map node for all render nodes. Local media (such as Shared Memory
 * Media) needs one map node on every host that has render nodes, since it does not leave the host.
 */
class SMediaBloomConfigurationDialog
	: public SWindow
{
public:
	SLATE_BEGIN_ARGS(SMediaBloomConfigurationDialog)
	{}
	SLATE_END_ARGS()

	/** InConfigData is the configuration being edited; it must outlive the dialog. */
	void Construct(const FArguments& InArgs, UDisplayClusterConfigurationData* InConfigData);

	/** Returns true if the media was set up. */
	bool WasConfigurationCompleted() const;

private:

	/** Builds the media type section. */
	TSharedRef<SWidget> BuildMediaSection();

	/** Builds the map node and render node lists. */
	TSharedRef<SWidget> BuildNodesSection();

	/** Builds one titled node list. */
	TSharedRef<SWidget> BuildNodeList(const FText& InHeader, const FText& InToolTip, TSet<FString>& InOutSelection);

	/** Media source class picked. */
	void OnMediaSourceClassPicked(UClass* InClass);

	/** Media output class picked. */
	void OnMediaOutputClassPicked(UClass* InClass);

	/** Returns the media type's description, or why the media cannot be used. */
	FText GetMediaStatusText() const;

	/** Returns what keeps the configuration from being applied, empty when it can be. */
	TArray<FText> GetConfigurationErrors() const;

	/** Returns the errors as one text, or what Apply will do. */
	FText GetStatusText() const;

	/** Writes the media groups and initializes the media objects. */
	void ApplyConfiguration();

	FReply OnApplyClicked();
	FReply OnCancelClicked();

private:

	/** The configuration being edited */
	UDisplayClusterConfigurationData* ConfigData = nullptr;

	/** Every cluster node, in name order */
	TSet<FString> ClusterNodeIds;

	/** Nodes picked to render and send the map */
	TSet<FString> MapNodeSelection;

	/** Nodes picked to receive the map */
	TSet<FString> RenderNodeSelection;

	/** Media source picked, a template of its class */
	TStrongObjectPtr<UMediaSource> MediaSource;

	/** Media output picked, a template of its class */
	TStrongObjectPtr<UMediaOutput> MediaOutput;

	/** How the picked media carries a stream between nodes */
	EMediaStreamPropagationType MediaPropagationTypes = static_cast<EMediaStreamPropagationType>(0);

	/** Name of the picked media source class, on its combo button */
	TSharedPtr<STextBlock> MediaSourceName;

	/** Name of the picked media output class, on its combo button */
	TSharedPtr<STextBlock> MediaOutputName;

	/** Whether the media was set up */
	bool bConfigurationCompleted = false;
};
