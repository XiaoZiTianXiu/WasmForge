// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Iris/ReplicationSystem/IrisCreationFlowLogConfig.h"

#include "Iris/ReplicationSystem/IrisCreationFlowLog.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(IrisCreationFlowLogConfig)

const UIrisCreationFlowLogConfig* UIrisCreationFlowLogConfig::GetConfig()
{
	return GetDefault<UIrisCreationFlowLogConfig>();
}

TConstArrayView<FCreationFlowLogClassConfig> UIrisCreationFlowLogConfig::GetClassFilters() const
{
	return MakeArrayView(ClassFilters);
}

void UIrisCreationFlowLogConfig::PostReloadConfig(FProperty* PropertyToLoad)
{
	Super::PostReloadConfig(PropertyToLoad);
#if UE_NET_ENABLE_IRISCREATIONFLOWLOG
	UE::Net::CreationFlowLog::ClearCache();
#endif // UE_NET_ENABLE_IRISCREATIONFLOWLOG
}
