// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include <carbon/common/Integration.h>
#include <pma/resources/AlignedMemoryResource.h>

CARBON_NAMESPACE_BEGIN(TITAN_NAMESPACE)

Integration& GetIntegrationParams()
{
	static pma::AlignedMemoryResource mem;
	static Integration params = {Logger(), &mem};
	return params;
}

CARBON_NAMESPACE_END(TITAN_NAMESPACE)
