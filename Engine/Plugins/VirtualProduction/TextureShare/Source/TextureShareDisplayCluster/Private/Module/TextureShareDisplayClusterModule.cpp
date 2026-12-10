// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Module/TextureShareDisplayClusterModule.h"
#include "Module/TextureShareDisplayClusterLog.h"

//////////////////////////////////////////////////////////////////////////////////////////////
// FTextureShareDisplayCluster
//////////////////////////////////////////////////////////////////////////////////////////////
FTextureShareDisplayCluster::FTextureShareDisplayCluster()
{
	TextureShareDisplayClusterAPI = MakeUnique<FTextureShareDisplayClusterAPI>();
}

FTextureShareDisplayCluster::~FTextureShareDisplayCluster()
{
	TextureShareDisplayClusterAPI.Reset();
	UE_LOGF(LogTextureShareDisplayCluster, Log, "TextureShareDisplayCluster module has been destroyed");
}

//////////////////////////////////////////////////////////////////////////////////////////////
void FTextureShareDisplayCluster::StartupModule()
{
	UE_LOGF(LogTextureShareDisplayCluster, Log, "TextureShareDisplayCluster module startup");
	if (TextureShareDisplayClusterAPI->StartupModule())
	{
		UE_LOGF(LogTextureShareDisplayCluster, Log, "TextureShareDisplayCluster module has started");
	}
	else
	{
		UE_LOGF(LogTextureShareDisplayCluster, Log, "TextureShareDisplayCluster module disabled");
	}
}

void FTextureShareDisplayCluster::ShutdownModule()
{
	UE_LOGF(LogTextureShareDisplayCluster, Log, "TextureShareDisplayCluster module shutdown");
	TextureShareDisplayClusterAPI->ShutdownModule();
}

ITextureShareDisplayClusterAPI& FTextureShareDisplayCluster::GetTextureShareDisplayClusterAPI()
{
	return *TextureShareDisplayClusterAPI;
}

IMPLEMENT_MODULE(FTextureShareDisplayCluster, TextureShareDisplayCluster);
