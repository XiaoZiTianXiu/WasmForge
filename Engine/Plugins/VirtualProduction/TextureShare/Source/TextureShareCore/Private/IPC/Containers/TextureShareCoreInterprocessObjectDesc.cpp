// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IPC/Containers/TextureShareCoreInterprocessObjectDesc.h"

/////////////////////////////////////////////////////////////////////////////////////
// FTextureShareCoreInterprocessObjectDesc
/////////////////////////////////////////////////////////////////////////////////////
void FTextureShareCoreInterprocessObjectDesc::Initialize(const FTextureShareCoreObjectDesc& InCoreObjectDesc)
{
	Release();

	ObjectGuid.Initialize(InCoreObjectDesc.ObjectGuid);
	ShareName.Initialize(InCoreObjectDesc.ShareName);

	ProcessName.Initialize(InCoreObjectDesc.ProcessDesc.ProcessId);
	ProcessGuid.Initialize(InCoreObjectDesc.ProcessDesc.ProcessGuid);

	ProcessType = InCoreObjectDesc.ProcessDesc.ProcessType;
}

void FTextureShareCoreInterprocessObjectDesc::Release()
{
	ObjectGuid.Empty();
	ShareName.Empty();

	ProcessName.Empty();
	ProcessGuid.Empty();

	ProcessType = ETextureShareProcessType::Undefined;
}

bool FTextureShareCoreInterprocessObjectDesc::GetDesc(FTextureShareCoreObjectDesc& OutDesc) const
{
	if (IsEnabled())
	{
		OutDesc.ProcessDesc.ProcessId = ProcessName.ToString();
		OutDesc.ProcessDesc.ProcessGuid = ProcessGuid.ToGuid();

		OutDesc.ProcessDesc.ProcessType = ProcessType;

		OutDesc.ShareName = ShareName.ToString();
		OutDesc.ObjectGuid = ObjectGuid.ToGuid();

		return true;
	}

	return false;
}
