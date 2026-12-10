// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DatasmithDirectLinkTranslator.h"
#include "IDatasmithSceneElements.h"

namespace UE::DatasmithImporter
{
	void FDatasmithDirectLinkTranslator::Initialize(FDatasmithTranslatorCapabilities& OutCapabilities)
	{
		OutCapabilities.SupportedFileFormats.Emplace(TEXT("directlink"), TEXT("DirectLink stream"));
		OutCapabilities.bParallelLoadStaticMeshSupported = true;
	}


	bool FDatasmithDirectLinkTranslator::LoadScene(TSharedRef<IDatasmithScene> OutScene)
	{
		// With DirectLink the scene is already translated by the SceneReceiver, don't override the scene.
		FString ResourcePath = OutScene->GetResourcePath();
		TArray<FString> ResourcePaths;
		ResourcePath.ParseIntoArray(ResourcePaths, TEXT(";"));
		ResolveSceneFilePaths(OutScene, ResourcePaths);
		return true;
	}
}