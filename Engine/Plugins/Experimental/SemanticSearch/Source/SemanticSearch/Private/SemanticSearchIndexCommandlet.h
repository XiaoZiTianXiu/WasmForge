// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Commandlets/Commandlet.h"
#include "SemanticSearchIndexCommandlet.generated.h"

/**
 * Commandlet that indexes all project assets for semantic search and saves the
 * index to the shared project Config directory for Perforce distribution.
 *
 * Usage:
 *   UnrealEditor-Cmd <Project> -run=SemanticSearchIndex [-Timeout=<seconds>]
 *     [-SlowPath=<off|fallback|force>] [-AllowCommandletRendering]
 *
 * `-AllowCommandletRendering` is required when running with `-SlowPath=fallback` or
 * `-SlowPath=force`
 *
 * The generated index is written to <ProjectDir>/Config/SemanticSearch/SearchIndex.bin
 * and is intended to be submitted to source control by a BuildGraph Submit step.
 */
UCLASS()
class USemanticSearchIndexCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	USemanticSearchIndexCommandlet();
	virtual int32 Main(const FString& Params) override;
};
