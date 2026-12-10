// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma  once

#include "NiagaraSimCache.h"

class FJsonObject;

/** Experimental Json interop for Niagara Sim Caches. */
struct FNiagaraSimCacheJson
{
	enum class EExportType
	{
		SingleJsonFile,
		SeparateEachFrame
	};
	
	NIAGARA_API static bool DumpToFile(const UNiagaraSimCache& SimCache, const FString& FullPath, EExportType ExportType = EExportType::SingleJsonFile);

	NIAGARA_API static TSharedPtr<FJsonObject> ToJson(const UNiagaraSimCache& SimCache);
	NIAGARA_API static TSharedPtr<FJsonObject> SystemDataToJson(const UNiagaraSimCache& SimCache);
	NIAGARA_API static TSharedPtr<FJsonObject> EmitterFrameToJson(const UNiagaraSimCache& SimCache, int EmitterIndex, int FrameIndex);

private:
	static bool DumpFramesToFolder(const UNiagaraSimCache& SimCache, const FString& TargetFolder);
};
