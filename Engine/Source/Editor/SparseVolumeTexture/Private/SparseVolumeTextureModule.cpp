// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SparseVolumeTextureModule.h"

#include "SparseVolumeTextureOpenVDB.h"

#define LOCTEXT_NAMESPACE "SparseVolumeTextureModule"

IMPLEMENT_MODULE(FSparseVolumeTextureModule, SparseVolumeTexture);

template<typename T>
static void RegisterOpenVDBGrid()
{
	if (!T::isRegistered())
	{
		T::registerGrid();
	}
}

void FSparseVolumeTextureModule::StartupModule()
{
#if OPENVDB_AVAILABLE
	// Global registration of  the vdb types.
	openvdb::initialize();

	RegisterOpenVDBGrid<FOpenVDBHalf1Grid>();
	RegisterOpenVDBGrid<FOpenVDBHalf2Grid>();
	RegisterOpenVDBGrid<FOpenVDBHalf3Grid>();
	RegisterOpenVDBGrid<FOpenVDBHalf4Grid>();
	RegisterOpenVDBGrid<FOpenVDBFloat1Grid>();
	RegisterOpenVDBGrid<FOpenVDBFloat2Grid>();
	RegisterOpenVDBGrid<FOpenVDBFloat3Grid>();
	RegisterOpenVDBGrid<FOpenVDBFloat4Grid>();
	RegisterOpenVDBGrid<FOpenVDBDouble1Grid>();
	RegisterOpenVDBGrid<FOpenVDBDouble2Grid>();
	RegisterOpenVDBGrid<FOpenVDBDouble3Grid>();
	RegisterOpenVDBGrid<FOpenVDBDouble4Grid>();
#endif
}

void FSparseVolumeTextureModule::ShutdownModule()
{
}

#undef LOCTEXT_NAMESPACE
