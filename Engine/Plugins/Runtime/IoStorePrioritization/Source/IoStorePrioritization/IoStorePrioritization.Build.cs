// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class IoStorePrioritization : ModuleRules
{
	public IoStorePrioritization(ReadOnlyTargetRules Target) : base(Target)
	{
		// ExpressionParser, IoDispatcher, ConfigCacheIni, Ticker, CoreDelegates are all in Core.
		PublicDependencyModuleNames.Add("Core");

		// Needed to call FHttpIoDispatcher::SetPrioritizer at startup so the HTTP
		// backend uses this system's GetPriority for chunk-priority decisions.
		PrivateDependencyModuleNames.Add("IoStoreOnDemandCore");
	}
}
