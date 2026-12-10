// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "common/Logging.h"

#include "AxFFileImporter.h"

class FAxFImporter
{
public:
	FAxFImporter(const FString& PluginPath);
	~FAxFImporter();

	IAxFFileImporter* Create();

	bool IsLoaded();

	void* AxFDecodingHandle = nullptr;
};
