// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

/** Flags to copy during reinstantiation of UObjects */
#define RF_Reinst			((EObjectFlags)(RF_Public | RF_ArchetypeObject | RF_Transactional | RF_MigratingAsset | \
	RF_Transient | RF_TextExportTransient | RF_InheritableComponentTemplate | RF_Standalone | RF_HasDynamicImports)) 
