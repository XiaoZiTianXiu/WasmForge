// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Provenance/Data/Sensitive/SensitiveDataHandle.h"

namespace UE::AssetProvenance
{
struct FPrompt;
struct FRawInstancedStruct;

/** Receives every sensitive value of a working manifest from IDataProvenance::CollectSensitiveInfo. */
class ISensitiveDataCollector
{
public:

	/** @param InHandle Pass back through ISensitiveProvenanceRecords when signing. */
	virtual void CollectPrompt(const FPrompt& InPrompt, FSensitiveDataHandle InHandle) = 0;

	/** @param InHandle Pass back through ISensitiveProvenanceRecords when signing. */
	virtual void CollectCustomData(const FRawInstancedStruct& InData, FSensitiveDataHandle InHandle) = 0;

	virtual ~ISensitiveDataCollector() = default;
};
}
