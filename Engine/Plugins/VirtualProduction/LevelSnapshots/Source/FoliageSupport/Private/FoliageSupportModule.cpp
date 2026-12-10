// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FoliageSupportModule.h"

#include "FoliageSupport/FoliageSupport.h"

#define LOCTEXT_NAMESPACE "FFoliageSupportModule"

void UE::LevelSnapshots::Foliage::Private::FFoliageSupportModule::StartupModule()
{
	ILevelSnapshotsModule& Module = ILevelSnapshotsModule::Get();
	UE::LevelSnapshots::Foliage::Private::FFoliageSupport::Register(Module);
}

void UE::LevelSnapshots::Foliage::Private::FFoliageSupportModule::ShutdownModule()
{}

#undef LOCTEXT_NAMESPACE
	
IMPLEMENT_MODULE(UE::LevelSnapshots::Foliage::Private::FFoliageSupportModule, FoliageSupport)