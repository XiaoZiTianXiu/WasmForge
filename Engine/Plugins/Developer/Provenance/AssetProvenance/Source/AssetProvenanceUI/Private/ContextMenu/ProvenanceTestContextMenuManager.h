// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/UnrealTemplate.h"

namespace UE::AssetProvenanceUI
{
/**
 * Adds the "Provenance Test" submenu to assets in the content browser and removes it again when destroyed.
 *
 * The entries drive the provenance API by hand so it can be tested without an importer or any other production
 * code path in place. As more entries appear, each gets its own helper object composed into this one.
 */
class FProvenanceTestContextMenuManager : public FNoncopyable
{
public:

	FProvenanceTestContextMenuManager();
	~FProvenanceTestContextMenuManager();

private:

	/** Called once UToolMenus is ready, which may be before or after this object is constructed. */
	void RegisterMenus();
};
}
