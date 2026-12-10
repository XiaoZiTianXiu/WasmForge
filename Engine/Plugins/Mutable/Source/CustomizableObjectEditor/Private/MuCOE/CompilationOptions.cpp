// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCOE/CompilationOptions.h"

#include "GraphTraversal.h"
#include "Interfaces/ITargetPlatformManagerModule.h"
#include "MuCO/CustomizableObjectPrivate.h"
#include "MuCO/ICustomizableObjectModule.h"
#include "MuCO/CustomizableObjectCompilerTypes.h"


FCompilationOptions GetCompilationOptions(const UCustomizableObject& Object)
{
	// A chain of parents that loops (e.g. made with the base Object node's parent picker, which only refuses the object itself)
	// has no root. Compiling it fails, reporting the cycle (FCustomizableObjectCompiler).
	const UCustomizableObject* RootObject = GraphTraversal::GetRootObject(&Object);
	if (!RootObject)
	{
		return {};
	}

	const UCustomizableObjectPrivate* RootObjectPrivate = RootObject->GetPrivate();

	FCompilationOptions Options;
	Options.TextureCompression = RootObjectPrivate->TextureCompression;
	Options.OptimizationLevel = RootObjectPrivate->OptimizationLevel;
	Options.TargetPlatform = GetTargetPlatformManagerRef().GetRunningTargetPlatform();
	Options.EmbeddedDataBytesLimit = RootObjectPrivate->EmbeddedDataBytesLimit;
	Options.CustomizableObjectNumBoneInfluences = ICustomizableObjectModule::Get().GetNumBoneInfluences();
	Options.bRealTimeMorphTargetsEnabled = RootObjectPrivate->IsRealTimeMorphTargetsEnabled();
	Options.b16BitBoneWeightsEnabled = RootObjectPrivate->Is16BitBoneWeightsEnabled();
	Options.bSkinWeightProfilesEnabled = RootObjectPrivate->IsAltSkinWeightProfilesEnabled();
	Options.bPhysicsAssetMergeEnabled = RootObjectPrivate->IsPhysicsAssetMergeEnabled();
	Options.bUseLegacyLayouts = RootObjectPrivate->ShouldUseLegacyLayouts();

	return Options;
}
