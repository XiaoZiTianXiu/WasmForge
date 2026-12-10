// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Interfaces/IBuildStatistics.h"
#include "BuildPatchInstaller.h"

namespace BuildPatchServices
{
	/**
	 * A factory for creating an IBuildStatistics instance.
	 */
	class FBuildStatisticsFactory
	{
	public:
		static IBuildStatistics* Create(FBuildPatchInstallerRef Installer);
	};
}