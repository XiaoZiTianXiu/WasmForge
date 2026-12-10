// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once


#include "Misc/EngineVersionComparison.h"

/** Helpers to ease portability across unreal engine versions */

#if UE_VERSION_NEWER_THAN_OR_EQUAL(5, 0, 0) && UE_VERSION_OLDER_THAN(5, 3, 0)

#define ObjectPtrWrap(X)	X
#define ObjectPtrDecay(X)	X

#endif


#if UE_VERSION_NEWER_THAN_OR_EQUAL(5, 1, 0)

#include "Engine/SkinnedAssetCommon.h"
#include "Rendering/SkinWeightVertexBuffer.h"
#include "Rendering/SkeletalMeshRenderData.h"

#define UE_MUTABLE_GET_CLASS_PATHNAME(X)		X->GetClassPathName()
#define UE_MUTABLE_GET_CLASSPATHS(X)			X.ClassPaths
#define UE_MUTABLE_OBJECTPATH(X)				FSoftObjectPath(X)
#define UE_MUTABLE_TOPLEVELASSETPATH(X,Y)		FTopLevelAssetPath(X, Y)
#define UE_MUTABLE_ASSETCLASS(X)				X.AssetClassPath
#define UE_MUTABLE_GETOBJECTPATH(X)				X.GetObjectPathString()

#define UE_MUTABLE_SETSKINNEDASSET(X,Y)			X->SetSkinnedAsset(Y)
#define UE_MUTABLE_GETSKELETALMESHASSET(X)		X->GetSkeletalMeshAsset()

#elif UE_VERSION_NEWER_THAN_OR_EQUAL(5, 0, 0) && UE_VERSION_OLDER_THAN(5, 1, 0)

#define USkinnedAsset USkeletalMesh

#define UE_MUTABLE_GET_CLASS_PATHNAME(X)		X->GetFName()
#define UE_MUTABLE_GET_CLASSPATHS(X)			X.ClassNames
#define UE_MUTABLE_OBJECTPATH(X)				*X
#define UE_MUTABLE_TOPLEVELASSETPATH(X,Y)		(Y)
#define UE_MUTABLE_ASSETCLASS(X)				X.AssetClass
#define UE_MUTABLE_GETOBJECTPATH(X)				X.ObjectPath.ToString()

#define UE_MUTABLE_SETSKINNEDASSET(X,Y)			X->SetSkeletalMesh(Y)
#define UE_MUTABLE_GETSKELETALMESHASSET(X)		X->SkeletalMesh

#endif


