// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Core/ClusterResidence.h"

#include "DisplayClusterMonitorTypes.h"


FClusterResidence::FClusterResidence(const FDCMData_ResidenceDescriptor& InResidence)
	: ClusterId(InResidence.ClusterId)
	, ClusterName(TEXT("Cluster"))
	, NodeId(InResidence.NodeId)
	, NodeName(InResidence.NodeName)
	, Hostname(InResidence.Hostname)
	, bIsPrimary(InResidence.bIsPrimary)
	, bIsOffscreen(InResidence.bIsOffscreen)
{
}
