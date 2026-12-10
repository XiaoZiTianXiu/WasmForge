// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/UnrealTemplate.h"

namespace UE::AssetProvenanceUI
{
/**
 * Adds "View Provenance..." to assets in the content browser and removes it again when destroyed. Unlike the test
 * entries this is for everyone: it only reads, so it is offered on read-only content too.
 */
class FProvenanceViewerMenuManager : public FNoncopyable
{
public:

	FProvenanceViewerMenuManager();
	~FProvenanceViewerMenuManager();

private:

	/** Called once UToolMenus is ready, which may be before or after this object is constructed. */
	void RegisterMenus();
};
}
