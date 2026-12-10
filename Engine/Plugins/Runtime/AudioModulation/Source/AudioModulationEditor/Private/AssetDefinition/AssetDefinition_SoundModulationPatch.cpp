// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetDefinition_SoundModulationPatch.h"

#include "Editors/ModulationPatchEditor.h"

EAssetCommandResult UAssetDefinition_SoundModulationPatch::OpenAssets(const FAssetOpenArgs& OpenArgs) const
{
	const EToolkitMode::Type Mode = OpenArgs.ToolkitHost.IsValid() ? EToolkitMode::WorldCentric : EToolkitMode::Standalone;

	TArray<UObject*> Objects = OpenArgs.LoadObjects<UObject>();
	for (UObject* Object : Objects)
	{
		if (USoundModulationPatch* Patch = Cast<USoundModulationPatch>(Object))
		{
			const TSharedRef<FModulationPatchEditor> PatchEditor = MakeShared<FModulationPatchEditor>();
			PatchEditor->Init(Mode, OpenArgs.ToolkitHost, Patch);
		}
	}
	return EAssetCommandResult::Handled;
}
