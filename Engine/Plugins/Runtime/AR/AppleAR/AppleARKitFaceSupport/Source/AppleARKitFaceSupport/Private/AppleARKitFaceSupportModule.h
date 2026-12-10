// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Stats/Stats.h"
#include "Modules/ModuleManager.h"

class APPLEARKITFACESUPPORT_API FAppleARKitFaceSupportModule :
	public IModuleInterface
{
public:
	//~ Begin IModuleInterface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	//~ End IModuleInterface

private:
	/** Handler called when a modular feature is made available. Used to start a remote listener after the livelink client is registered. */
	void OnModularFeatureAvailable(const FName& Type, class IModularFeature* ModularFeature);
private:
	// Interface / helper for sending AR Face data to LiveLink from an IOS device.
	TSharedPtr<class FAppleARKitFaceSupport, ESPMode::ThreadSafe> FaceSupportInstance;

	// LiveLinkSource responsible for receiving remote LiveLink data and publishing it to the LiveLink client.
	TSharedPtr<class ILiveLinkSourceARKit> LiveLinkSource;
};

DECLARE_LOG_CATEGORY_EXTERN(LogAppleARKitFace, Log, All);

DECLARE_STATS_GROUP(TEXT("Face AR"), STATGROUP_FaceAR, STATCAT_Advanced);
