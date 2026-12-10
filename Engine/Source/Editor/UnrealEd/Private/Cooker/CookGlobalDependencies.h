// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

struct FBlake3Hash;
class ITargetPlatform;
class UCookOnTheFlyServer;

namespace UE::Cook
{
	/** 
	 * Calculate a hash representing the dependencies applied to every package.
	 * Some dependencies are per platform so this function needs to be called per platform cooked.
	 */
	void CalculateGlobalDependenciesHash(const ITargetPlatform* Platform, const UCookOnTheFlyServer& COTFS);

	FBlake3Hash GetGlobalDependenciesHash(const ITargetPlatform* Platform);
}
