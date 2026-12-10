// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/WeakObjectPtr.h"

class UDisplayClusterConfigurationViewport;
class ISinglePropertyView;
class IPropertyHandle;

class FDisplayClusterConfiguratorProjectionPolicyViewModel
{
public:
	FDisplayClusterConfiguratorProjectionPolicyViewModel(UDisplayClusterConfigurationViewport* InViewport);

	void SetPolicyType(const FString& PolicyType);
	void SetIsCustom(bool bIsCustom);
	void SetParameterValue(const FString& ParameterKey, const FString& ParameterValue);
	void ClearParameters();

private:
	TSharedPtr<ISinglePropertyView> ProjectionPolicyView;
	TSharedPtr<IPropertyHandle> ProjectionPolicyHandle;
	TWeakObjectPtr<UDisplayClusterConfigurationViewport> ViewportPtr;
};