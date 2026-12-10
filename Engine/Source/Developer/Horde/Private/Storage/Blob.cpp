// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Storage/Blob.h"
#include "Storage/BlobHandle.h"

FBlob::FBlob(const FBlobType& InType, FSharedBufferView InData, TArray<FBlobHandle> InReferences)
	: Type(InType)
	, Data(MoveTemp(InData))
	, References(MoveTemp(InReferences))
{ }

FBlob::~FBlob()
{ }
