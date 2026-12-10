// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once


#include "ILiveLinkOverNDisplayModule.h"


class FNDisplayLiveLinkSubjectReplicator;


/**
 * Entry point for LiveLinkOverNDisplay functionality. 
 */
class FLiveLinkOverNDisplayModule : public ILiveLinkOverNDisplayModule, public TSharedFromThis<FLiveLinkOverNDisplayModule>
{
public:

	FLiveLinkOverNDisplayModule();

	//~ Begin IModuleInterface interface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	//~ End IModuleInterface interface

	virtual FNDisplayLiveLinkSubjectReplicator& GetSubjectReplicator() override;


private:

	void OnEngineLoopInitComplete();
	void OnDisplayClusterStartSceneCallback() const;
	void OnDisplayClusterEndSceneCallback() const;

private:

	/** Replicator SyncObject used to transfer data across all cluster machines */
	TUniquePtr<FNDisplayLiveLinkSubjectReplicator> LiveLinkReplicator;
};
