// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "App/UnrealAssetProvenanceApp.h"
#include "ContentBrowser/GenerativeAIBadge.h"
#include "ContextMenu/ProvenanceTestContextMenuManager.h"
#include "ContextMenu/ProvenanceViewerMenuManager.h"
#include "IAssetProvenanceUIModule.h"
#include "Templates/UniquePtr.h"

namespace UE::AssetProvenanceUI
{
class FAssetProvenanceUIModule : public IAssetProvenanceUIModule
{
public:

	//~ Begin IModuleInterface Interface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	//~ End IModuleInterface Interface

private:

	TUniquePtr<FUnrealAssetProvenanceApp> App;

	/** Adds View Provenance to the content browser's asset context menu. */
	TUniquePtr<FProvenanceViewerMenuManager> ProvenanceViewerMenu;

	/** Adds the "Provenance Test" entries to the content browser's asset context menu. */
	TUniquePtr<FProvenanceTestContextMenuManager> ProvenanceTestContextMenu;

	TUniquePtr<FGenerativeAIBadge> GenerativeAIBadge;
};
}
