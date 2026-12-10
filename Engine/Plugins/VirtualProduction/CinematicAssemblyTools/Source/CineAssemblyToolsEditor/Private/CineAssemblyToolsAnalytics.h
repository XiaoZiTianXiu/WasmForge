// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class UCineAssembly;

namespace UE::CineAssemblyToolsAnalytics
{
	void RecordEvent_CreateAssembly(const UCineAssembly* const Assembly);
	void RecordEvent_CreateAssemblySchema();
	void RecordEvent_CreateProduction();
	void RecordEvent_ProductionAddAssetNaming();
	void RecordEvent_ProductionCreateTemplateFolders();
	void RecordEvent_RecordAssembly();
};