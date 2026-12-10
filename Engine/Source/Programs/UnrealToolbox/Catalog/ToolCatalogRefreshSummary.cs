// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealToolbox
{
	sealed record class ToolCatalogRefreshSummary(ToolboxTelemetryStartupCatalogState StartupCatalogState, ToolboxTelemetryErrorKind ErrorKind, int ToolCount)
	{
		public static ToolCatalogRefreshSummary Skipped { get; } = new ToolCatalogRefreshSummary(ToolboxTelemetryStartupCatalogState.Skipped, ToolboxTelemetryErrorKind.None, 0);

		public static ToolCatalogRefreshSummary Failed(ToolboxTelemetryErrorKind errorKind)
			=> new ToolCatalogRefreshSummary(ToolboxTelemetryStartupCatalogState.Failed, errorKind, 0);

		public static ToolCatalogRefreshSummary Create(int marketplaceCount, int successCount, int failureCount, int toolCount, ToolboxTelemetryErrorKind firstErrorKind)
		{
			if (marketplaceCount == 0)
			{
				return Skipped;
			}
			if (failureCount == 0)
			{
				return new ToolCatalogRefreshSummary(ToolboxTelemetryStartupCatalogState.Success, ToolboxTelemetryErrorKind.None, toolCount);
			}
			if (successCount == 0 && !System.Net.NetworkInformation.NetworkInterface.GetIsNetworkAvailable())
			{
				return new ToolCatalogRefreshSummary(ToolboxTelemetryStartupCatalogState.Offline, ToolboxTelemetryErrorKind.Network, toolCount);
			}

			return new ToolCatalogRefreshSummary(ToolboxTelemetryStartupCatalogState.Failed, firstErrorKind == ToolboxTelemetryErrorKind.None ? ToolboxTelemetryErrorKind.Unknown : firstErrorKind, toolCount);
		}
	}
}
