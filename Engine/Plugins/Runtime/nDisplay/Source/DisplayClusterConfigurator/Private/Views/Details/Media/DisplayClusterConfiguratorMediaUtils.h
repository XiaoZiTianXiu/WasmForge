// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ClassViewerModule.h"
#include "IDisplayClusterModularFeatureMediaInitializer.h"

class SWidget;

/**
 * Media customization utilities
 */
class FDisplayClusterConfiguratorMediaUtils
{
protected:
	FDisplayClusterConfiguratorMediaUtils();

public:

	/** Singleton access */
	static FDisplayClusterConfiguratorMediaUtils& Get();

public:

	/** Returns the media initializers registered now */
	TArray<IDisplayClusterModularFeatureMediaInitializer*> GetMediaInitializers() const;

	/** Returns true if a media initializer can set up the media object. */
	bool IsMediaObjectSupported(const UObject* InMediaObject) const;

	/** Returns true if a media initializer can set up the media source and output to work with each other. */
	bool AreMediaObjectsCompatible(const UObject* InMediaSource, const UObject* InMediaOutput) const;

	/** Gets the ways a media source and output can carry a stream between nodes. Returns false if no media initializer knows them. */
	bool GetMediaPropagationTypes(const UObject* InMediaSource, const UObject* InMediaOutput, EMediaStreamPropagationType& OutPropagationTypes) const;

	/** Sets up a full-frame media object for its owner with the media initializer that supports it. Returns false if none does. */
	bool InitializeMediaObjectForFullFrame(UObject* InMediaObject, const FMediaObjectOwnerInfo& InOwnerInfo) const;

	/**
	 * Returns the owner info of a seamless bloom map's media: the ViewPoint's (Stage Settings > Bloom Settings) for an empty
	 * camera name, or an ICVFX camera's (its Bloom Map), given the camera's index among its root actor's cameras in name order.
	 */
	static FMediaObjectOwnerInfo GetBloomMapOwnerInfo(const FString& InCameraName = FString(), uint8 InCameraIndex = 0);

	/** Builds a picker of the classes derived from InBaseClass that can be instanced, with a None option. */
	static TSharedRef<SWidget> MakeMediaClassPicker(UClass* InBaseClass, const FOnClassPicked& InOnClassPicked);

	/** Builds one toggle button per cluster node of InNodes, editing InOutSelection, which must outlive the widget. */
	static TSharedRef<SWidget> MakeClusterNodePicker(const TSet<FString>& InNodes, TSet<FString>& InOutSelection);

	/** Tiled media auto-configuration event */
	DECLARE_EVENT_OneParam(FDisplayClusterConfiguratorMediaUtils, FResetToDefaultsEvent, UObject*);
	FResetToDefaultsEvent& OnMediaResetToDefaults()
	{
		return MediaResetToDefaultsEvent;
	}

private:

	/** Tiled media reset to defaults event */
	FResetToDefaultsEvent MediaResetToDefaultsEvent;
};
