// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealToolbox
{
	class HordeMarketplaceDeploySettings
	{
		public bool Enabled { get; set; } = false;
	}

	class GitHubMarketplaceDeploySettings
	{
		public bool Enabled { get; set; } = false;
		public string DefaultServerUrl { get; set; } = String.Empty;
	}

	class UnrealGameSyncMarketplaceDeploySettings
	{
		public bool Enabled { get; set; } = false;
	}

	class HordeAgentDeploySettings
	{
		public bool Enabled { get; set; } = false;
	}

	class HordeProxyDeploySettings
	{
		public bool Enabled { get; set; } = false;
	}

	class SelfUpdateDeploySettings
	{
		public string ToolId { get; set; } = "unreal-toolbox";
	}

	class TelemetryDeploySettings
	{
		public bool Enabled { get; set; } = false;
		public string Audience { get; set; } = String.Empty;
		public string EndpointUrl { get; set; } = String.Empty;
		public string BuildChannel { get; set; } = String.Empty;
		public bool DryRun { get; set; } = false;
		public int MaxQueueLength { get; set; } = ToolboxTelemetryBuffer.DefaultMaxQueueLength;
	}

	class DeploySettings
	{
		public HordeAgentDeploySettings HordeAgent { get; set; } = new HordeAgentDeploySettings();
		public HordeProxyDeploySettings HordeProxy { get; set; } = new HordeProxyDeploySettings();
		public HordeMarketplaceDeploySettings HordeMarketplace { get; set; } = new HordeMarketplaceDeploySettings();
		public GitHubMarketplaceDeploySettings GitHubMarketplace { get; set; } = new GitHubMarketplaceDeploySettings();
		public UnrealGameSyncMarketplaceDeploySettings UnrealGameSyncMarketplace { get; set; } = new UnrealGameSyncMarketplaceDeploySettings();
		public SelfUpdateDeploySettings SelfUpdate { get; set; } = new SelfUpdateDeploySettings();
		public TelemetryDeploySettings Telemetry { get; set; } = new TelemetryDeploySettings();
	}
}
