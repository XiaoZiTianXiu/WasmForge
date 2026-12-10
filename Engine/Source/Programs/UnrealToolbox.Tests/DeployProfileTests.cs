// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.IO;
using System.Text.Json;
using Xunit;

namespace UnrealToolbox.Tests
{
	public class DeployProfileTests
	{
		static readonly JsonSerializerOptions s_jsonSerializerOptions = new JsonSerializerOptions
		{
			PropertyNamingPolicy = JsonNamingPolicy.CamelCase,
			PropertyNameCaseInsensitive = true,
			AllowTrailingCommas = true,
		};

		[Fact]
		public void PublicDeployProfileDoesNotContainEpicInternalConfig()
		{
			FileInfo deployProfile = FindRepositoryFile("Engine", "Source", "Programs", "UnrealToolbox", "Deploy.json");
			string content = File.ReadAllText(deployProfile.FullName);
			DeploySettings settings = JsonSerializer.Deserialize<DeploySettings>(content, s_jsonSerializerOptions)!;

			Assert.True(settings.HordeAgent.Enabled);
			Assert.True(settings.HordeProxy.Enabled);
			Assert.True(settings.HordeMarketplace.Enabled);
			Assert.True(settings.GitHubMarketplace.Enabled);
			Assert.Equal(String.Empty, settings.GitHubMarketplace.DefaultServerUrl);
			Assert.True(settings.UnrealGameSyncMarketplace.Enabled);
			Assert.Equal("unreal-toolbox", settings.SelfUpdate.ToolId);
			Assert.False(settings.Telemetry.Enabled);
			Assert.Equal(String.Empty, settings.Telemetry.EndpointUrl);
		}

		[Fact]
		public void InternalDeployProfileParsesWhenAvailable()
		{
			FileInfo? deployProfile = TryFindRepositoryFile("Engine", "Restricted", "NotForLicensees", "Source", "Programs", "UnrealToolbox", "Deploy.json");
			if (deployProfile == null)
			{
				return;
			}

			string content = File.ReadAllText(deployProfile.FullName);
			DeploySettings settings = JsonSerializer.Deserialize<DeploySettings>(content, s_jsonSerializerOptions)!;

			Assert.True(settings.HordeAgent.Enabled);
			Assert.True(settings.HordeProxy.Enabled);
			Assert.True(settings.HordeMarketplace.Enabled);
			Assert.True(settings.GitHubMarketplace.Enabled);
			Assert.StartsWith("https://", settings.GitHubMarketplace.DefaultServerUrl, StringComparison.OrdinalIgnoreCase);
			Assert.True(settings.UnrealGameSyncMarketplace.Enabled);
			Assert.Equal("unreal-toolbox", settings.SelfUpdate.ToolId);
			Assert.False(settings.Telemetry.Enabled);
		}

		static FileInfo FindRepositoryFile(params string[] pathParts)
		{
			FileInfo? file = TryFindRepositoryFile(pathParts);
			Assert.NotNull(file);
			return file;
		}

		static FileInfo? TryFindRepositoryFile(params string[] pathParts)
		{
			DirectoryInfo? directory = new DirectoryInfo(AppContext.BaseDirectory);
			while (directory != null)
			{
				string[] candidateParts = new string[pathParts.Length + 1];
				candidateParts[0] = directory.FullName;
				Array.Copy(pathParts, 0, candidateParts, 1, pathParts.Length);

				string candidate = Path.Combine(candidateParts);
				if (File.Exists(candidate))
				{
					return new FileInfo(candidate);
				}
				directory = directory.Parent;
			}
			return null;
		}
	}
}
