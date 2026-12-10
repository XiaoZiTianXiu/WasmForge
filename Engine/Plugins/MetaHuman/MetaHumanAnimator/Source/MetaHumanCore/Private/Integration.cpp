// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include <Integration.h>
#include <pma/resources/DefaultMemoryResource.h>

namespace epic
{
namespace core
{
	Integration& GetIntegrationParams()
	{
		static pma::DefaultMemoryResource dmr;
		static Integration params = { Logger(), &dmr };
		return params;
	}

}//namespace core
}//namespace epic

//Singletone instances
#define GLOGGER epic::core::GetIntegrationParams().logger
#define GMEM_RESOURCE epic::core::GetIntegrationParams().memoryResource
