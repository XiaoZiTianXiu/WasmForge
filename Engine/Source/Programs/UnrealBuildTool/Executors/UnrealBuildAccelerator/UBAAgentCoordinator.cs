// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Threading;
using System.Threading.Tasks;
using EpicGames.Core;
using EpicGames.UBA;

namespace UnrealBuildTool
{
	// statusRow, statusColumn, statusText, statusType, statusLink
	using StatusUpdateAction = Action<uint, uint, string, LogEntryType, string?>;

	interface IUbaAgentCoordinatorScheduler
	{
		bool IsEmpty { get; }
		void GetProcessWeightThatCanRunRemotelyNow(out double totalWeight, out double crossArchitecture, out double crossPlatform);
		bool AddClient(string ip, int port, string crypto = "");
		bool DisableRemoteExecutionOnAgent(string agentName);
	}

	interface IUBAAgentCoordinator
	{
		DirectoryReference? GetUBARootDir();

		Task InitAsync(UBAExecutor executor, StatusUpdateAction updateStatus, CancellationToken cancellationToken);

		UnrealBuildAcceleratorCacheConfig? RequestCacheServer(CancellationToken cancellationToken);

		void Start(IUbaAgentCoordinatorScheduler scheduler, Func<LinkedAction, bool> canRunRemotely);

		void Stop();

		Task CloseAsync();

		void Done();
	}
}