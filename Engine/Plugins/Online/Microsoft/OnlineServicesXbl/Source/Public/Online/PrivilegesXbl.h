// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_GRDK

#include "CoreMinimal.h"
#include "HAL/CriticalSection.h"
#include "Online/PrivilegesCommon.h"
#include "GDKHandle.h"
#include "GDKRuntimeModule.h"
#include "GDKTaskQueueHelpers.h"

namespace UE::Online {

	class FOnlineServicesXbl;

	struct FPrivilegesXblConfig
	{
		bool bXBLGoldRequired = true;
		TArray<FString> IgnoredErrorCodes;
	};

	namespace Meta {

		BEGIN_ONLINE_STRUCT_META(FPrivilegesXblConfig)
			ONLINE_STRUCT_FIELD(FPrivilegesXblConfig, bXBLGoldRequired),
			ONLINE_STRUCT_FIELD(FPrivilegesXblConfig, IgnoredErrorCodes)
		END_ONLINE_STRUCT_META()
	/* Meta */	}



	class ONLINESERVICESXBL_API FPrivilegesXbl : public FPrivilegesCommon
	{
	public:
		using Super = FPrivilegesCommon;
		
		FPrivilegesXbl(FOnlineServicesXbl& InOwningSubsystem);
		virtual void Initialize() override;
		virtual void PreShutdown() override;

		// Begin IPrivileges

		TOnlineAsyncOpHandle<FQueryUserPrivilege> QueryUserPrivilege(FQueryUserPrivilege::Params&& Params);
		// End IPrivileges

	protected:

	};


/* UE::Online */ }

#endif // WITH_GRDK
