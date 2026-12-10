// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

namespace ASDCore
{

//--------------------------------------------------------------------------------------------------
// Engine / application identity helpers
//
// Single source of truth for the default identity values written into D3D_SHADER_CACHE_APPLICATION_DESC
// (via ASDCore::FApplicationDesc). Shared between ASDTool's command-line entry points and the
// D3D12RHI auto-register path so a PSDB registered via either route produces the same
// (AppName, EngineName, AppVersion, EngineVersion) identity tuple at lookup time.
//--------------------------------------------------------------------------------------------------

/** Default EngineName used when the caller doesn't supply one. Returns
 *  "UnrealEngine<MAJOR>.<MINOR>" (e.g. "UnrealEngine5.9"). Patch is intentionally omitted so
 *  PSDB identity survives patch releases.
 *  TODO: confirm MAJOR.MINOR vs MAJOR.MINOR.PATCH granularity with the RHI/rendering team. */
ASDCORE_API FString GetDefaultEngineName();

/** Canonical AppVersion field for FApplicationDesc.
 *  Layout: bit 48 = sentinel, low 32 bits = engine changelist. */
ASDCORE_API uint64 GetDefaultAppVersion();

/** Canonical EngineVersion field for FApplicationDesc.
 *  Layout: (Major << 48) | (Minor << 32) | (Patch << 16). Changelist is not folded in --
 *  engine identity is M.m.p; CL belongs in AppVersion. */
ASDCORE_API uint64 GetDefaultEngineVersion();

/** Canonical PSDB directory: <ProjectPersistentDownloadDir>/ASD/. Empty if PPDD unsupported. */
ASDCORE_API FString GetDefaultPSDBDirectory();

} // namespace ASDCore
