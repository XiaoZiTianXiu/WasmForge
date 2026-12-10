// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ContentBrowserDataSubsystem.h"
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "IContentBrowserDataModule.h"
#include "Modules/ModuleManager.h"

class FContentBrowserDataModule : public IContentBrowserDataModule
{
public:
	virtual UContentBrowserDataSubsystem* GetSubsystem() const override
	{
		return GEditor ? GEditor->GetEditorSubsystem<UContentBrowserDataSubsystem>() : nullptr;
	}
};

IMPLEMENT_MODULE(FContentBrowserDataModule, ContentBrowserData);
