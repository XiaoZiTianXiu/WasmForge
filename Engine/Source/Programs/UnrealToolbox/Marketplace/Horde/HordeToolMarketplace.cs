// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Security.Authentication;
using EpicGames.Horde.Storage.Nodes;
using EpicGames.Horde.Tools;
using Microsoft.Extensions.Logging;

#nullable enable

namespace UnrealToolbox
{
	/// <summary>
	/// <see cref="IToolMarketplace"/> implementation that discovers tools from a Horde server.
	/// </summary>
	class HordeToolMarketplace : IToolMarketplace
	{
		readonly IHordeClientProvider _hordeClientProvider;
		readonly ILogger _logger;

		Uri? _serverUri;

		/// <inheritdoc/>
		public event Action? OnStateChanged;

		/// <inheritdoc/>
		public bool IsConfigured => true;

		public HordeToolMarketplace(IHordeClientProvider hordeClientProvider, ILogger<HordeToolMarketplace> logger)
		{
			_hordeClientProvider = hordeClientProvider;
			_logger = logger;

			_hordeClientProvider.OnStateChanged += OnHordeStateChanged;
		}

		void OnHordeStateChanged()
		{
			OnStateChanged?.Invoke();
		}

		/// <inheritdoc/>
		public async Task<IReadOnlyList<MarketplaceTool>> GetToolsAsync(CancellationToken cancellationToken)
		{
			using IHordeClientRef? hordeClientRef = _hordeClientProvider.GetClientRef();
			if (hordeClientRef == null)
			{
				return Array.Empty<MarketplaceTool>();
			}

			if (_serverUri != hordeClientRef.Client.ServerUrl)
			{
				_serverUri = hordeClientRef.Client.ServerUrl;
				return Array.Empty<MarketplaceTool>();
			}

			if (!hordeClientRef.Client.HasValidAccessToken())
			{
				throw new InvalidCredentialException("No access token available. Auth via Toolbox UI is required.");
			}

			IEnumerable<ITool> tools = await hordeClientRef.Client.Tools.GetAllAsync(cancellationToken);

			List<MarketplaceTool> result = new List<MarketplaceTool>();
			foreach (ITool tool in tools)
			{
				if (ShouldIncludeTool(tool))
				{
					if (!tool.Metadata.TryGetValue("msi-product-id", out string? msiProductId))
					{
						msiProductId = null;
					}

					MarketplaceToolDeployment? latestDeployment = null;
					if (tool.Deployments.Count > 0)
					{
						IToolDeployment deployment = tool.Deployments[^1];
						latestDeployment = new MarketplaceToolDeployment(deployment.Id, deployment.Version)
						{
							ExtractAsync = (dir, ct) => deployment.Content.ExtractAsync(dir, new ExtractOptions(), _logger, ct)
						};
					}

					ToolSourceInfo source = new ToolSourceInfo(ToolSourceKind.Horde, hordeClientRef.Client.ServerUrl?.Host ?? "Horde");
				result.Add(new MarketplaceTool(tool.Id, tool.Name, tool.Description, msiProductId, latestDeployment, source));
				}
			}

			return result;
		}

		static bool ShouldIncludeTool(ITool tool)
		{
			if (!tool.ShowInToolbox)
			{
				return false;
			}
			if (tool.Platforms != null && !tool.Platforms.Any(x => PlatformRidHelper.HostPlatformRids.Contains(x)))
			{
				return false;
			}
			return true;
		}
	}
}
