// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Types/ISlateMetaData.h"

class FDriverIdMetaData
	: public ISlateMetaData
{
public:
	SLATE_METADATA_TYPE(FDriverIdMetaData, ISlateMetaData)

	FDriverIdMetaData(FName InId)
		: Id(MoveTemp(InId))
	{ }

	FName Id;
};
