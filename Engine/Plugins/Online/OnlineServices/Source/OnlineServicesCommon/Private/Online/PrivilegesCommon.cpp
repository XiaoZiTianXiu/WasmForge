// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Online/PrivilegesCommon.h"

#include "Online/OnlineUtils.h"

namespace UE::Online {

FPrivilegesCommon::FPrivilegesCommon(FOnlineServicesCommon& InServices)
	: TOnlineComponent(TEXT("Privileges"), InServices)
{
}

void FPrivilegesCommon::RegisterCommands()
{
	RegisterCommand(&FPrivilegesCommon::QueryUserPrivilege);
}

TOnlineAsyncOpHandle<FQueryUserPrivilege> FPrivilegesCommon::QueryUserPrivilege(FQueryUserPrivilege::Params&& Params)
{
	TOnlineAsyncOpRef<FQueryUserPrivilege> Operation = GetOp<FQueryUserPrivilege>(MoveTemp(Params));
	Operation->SetError(Errors::NotImplemented());
	return Operation->GetHandle();
}

/* UE::Online */}
