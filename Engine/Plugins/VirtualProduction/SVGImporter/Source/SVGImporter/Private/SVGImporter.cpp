// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SVGImporter.h"
#include "Modules/ModuleManager.h"

#define LOCTEXT_NAMESPACE "SVGImporterModule"

DEFINE_LOG_CATEGORY(LogSVGImporter);

USVGData* FSVGImporterModule::CreateDefaultSVGData() const
{
	if (!OnDefaultSVGDataRequested.IsBound())
	{
		return nullptr;
	}

	return OnDefaultSVGDataRequested.Execute();
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FSVGImporterModule, SVGImporter)
