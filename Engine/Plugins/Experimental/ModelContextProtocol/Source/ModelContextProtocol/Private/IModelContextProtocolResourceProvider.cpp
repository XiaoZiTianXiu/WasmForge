// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IModelContextProtocolResourceProvider.h"
#include "ModelContextProtocolResources.h"

IModelContextProtocolResourceProvider::~IModelContextProtocolResourceProvider()
{}

bool IModelContextProtocolResourceProvider::CanReadResource(const FString& Uri) const
{
	FModelContextProtocolResourceDescriptorList Descriptors;
	ListResources(Descriptors);
	return Descriptors.FindResourceProvider(Uri).IsValid();
}
