// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "CoreMinimal.h"
#include "Containers/TextureShareCoreContainers.h"
#include "IPC/Containers/TextureShareCoreInterprocessEnums.h"

/**
 * Data wrapper for serializer
 */
struct FTextureShareCoreObjectDataRef
	: public ITextureShareSerialize
{
	// Object ID
	FTextureShareCoreObjectDesc ObjectDesc;

	// Setup frame data on game thread before rendering call
	FTextureShareCoreData& Data;

public:
	virtual ~FTextureShareCoreObjectDataRef() = default;

	virtual ITextureShareSerializeStream& Serialize(ITextureShareSerializeStream & Stream) override
	{
		return Stream << ObjectDesc << Data;
	}

public:
	FTextureShareCoreObjectDataRef(const FTextureShareCoreObjectDesc& InObjectDesc, FTextureShareCoreData& InData)
		: ObjectDesc(InObjectDesc), Data(InData)
	{ }
};

/**
 * Data wrapper for serializer
 */
struct FTextureShareCoreObjectProxyDataRef
	: public ITextureShareSerialize
{
	// Object ID
	FTextureShareCoreObjectDesc ObjectDesc;

	// Setup frame data on game thread before rendering call
	FTextureShareCoreProxyData& ProxyData;

public:
	virtual ~FTextureShareCoreObjectProxyDataRef() = default;

	virtual ITextureShareSerializeStream& Serialize(ITextureShareSerializeStream & Stream) override
	{
		return Stream << ObjectDesc << ProxyData;
	}

public:
	FTextureShareCoreObjectProxyDataRef(const FTextureShareCoreObjectDesc& InObjectDesc, FTextureShareCoreProxyData& InProxyData)
		: ObjectDesc(InObjectDesc), ProxyData(InProxyData)
	{ }
};
