// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RenderCaptureInterface.h"

namespace UE::MeshPartition
{

class FRenderCaptureManager
{
	int NextCaptureCounter = 0;
	TUniquePtr<RenderCaptureInterface::FScopedCapture> CurrentCapture;
public:
	static FRenderCaptureManager& Get();

	static void CaptureNextBatch();
	static void	BeginCapture(FRDGBuilder& InGraphBuilder);
	static void EndCapture();
};

} // namespace UE::MeshPartition
