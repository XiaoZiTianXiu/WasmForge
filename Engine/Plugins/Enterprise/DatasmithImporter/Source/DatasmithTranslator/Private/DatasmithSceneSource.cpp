// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DatasmithSceneSource.h"

#include "DatasmithTranslator.h"
#include "DatasmithTranslatorManager.h"
#include "DatasmithUtils.h"

#include "Misc/Paths.h"

#define LOCTEXT_NAMESPACE "DatasmithSceneSource"

void FDatasmithSceneSource::SetSourceFile(const FString& InFilePath)
{
	FilePath = InFilePath;
	FDatasmithUtils::GetCleanFilenameAndExtension(FilePath, SceneDeducedName, FileExtension);
}

void FDatasmithSceneSource::SetSceneName(const FString& InSceneName)
{
	SceneOverrideName = InSceneName;
}

const FString& FDatasmithSceneSource::GetSceneName() const
{
	return SceneOverrideName.IsEmpty() ? SceneDeducedName : SceneOverrideName;
}

#undef LOCTEXT_NAMESPACE
