// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.IO.Compression;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using EpicGames.Core;
using EpicGames.Horde;
using EpicGames.Horde.Tools;
using Microsoft.Extensions.Logging;
#nullable enable

namespace UnrealToolbox
{
	/// <summary>
	/// <see cref="IToolMarketplace"/> implementation that discovers tools from a GitHub index repository.
	/// The index repo contains per-tool JSON files under a tools/ directory. Each tool points to another
	/// GitHub repo whose latest release provides the installable artifact.
	/// Authentication is resolved via git credential manager or a manually entered PAT.
	/// </summary>
	class GitHubToolMarketplace : IToolMarketplace
	{
		readonly GitHubTokenResolver _tokenResolver;
		readonly JsonConfig<GitHubMarketplaceSettings> _config;
		readonly ILogger _logger;

		static readonly JsonSerializerOptions s_toolEntryJsonOptions = CreateToolEntryJsonOptions();

		/// <inheritdoc/>
		public event Action? OnStateChanged;

		/// <inheritdoc/>
		public bool IsConfigured => Settings.Marketplaces.Count > 0;

		/// <summary>
		/// Current marketplace settings.
		/// </summary>
		public GitHubMarketplaceSettings Settings => _config.Current;

		public GitHubToolMarketplace(GitHubTokenResolver tokenResolver, ILogger<GitHubToolMarketplace> logger)
		{
			_tokenResolver = tokenResolver;
			_logger = logger;
			_config = new JsonConfig<GitHubMarketplaceSettings>(FileReference.Combine(Program.DataDir, "GitHubMarketplace.json"));
			_config.LoadSettings();

			MigrateLegacySettings();
		}

		/// <summary>
		/// Updates the marketplace settings, writes to disk, and fires <see cref="OnStateChanged"/>.
		/// </summary>
		public void UpdateSettings(GitHubMarketplaceSettings settings)
		{
			if (_config.UpdateSettings(settings))
			{
				OnStateChanged?.Invoke();
			}
		}

		public void InvalidateAuth(string? serverUrl)
		{
			_tokenResolver.Invalidate(serverUrl);
		}

		/// <summary>
		/// Migrates legacy single-entry JSON format (with root-level indexRepo/token) to the new list format.
		/// </summary>
		void MigrateLegacySettings()
		{
			FileReference configFile = FileReference.Combine(Program.DataDir, "GitHubMarketplace.json");
			if (!FileReference.Exists(configFile))
			{
				return;
			}

			try
			{
				byte[] data = FileReference.ReadAllBytes(configFile);
				using JsonDocument doc = JsonDocument.Parse(data, new JsonDocumentOptions { AllowTrailingCommas = true, CommentHandling = JsonCommentHandling.Skip });

				JsonElement root = doc.RootElement;
				if (root.TryGetProperty("marketplaces", out _))
				{
					// Already in new format
					return;
				}

				string? indexRepo = null;

				if (root.TryGetProperty("indexRepo", out JsonElement indexRepoEl))
				{
					indexRepo = indexRepoEl.GetString();
				}

				if (!String.IsNullOrEmpty(indexRepo))
				{
					GitHubMarketplaceSettings newSettings = new GitHubMarketplaceSettings();
					GitHubMarketplaceEntry entry = new GitHubMarketplaceEntry();
					entry.Name = indexRepo;
					entry.IndexRepo = indexRepo;
					newSettings.Marketplaces.Add(entry);

					_config.UpdateSettings(newSettings);
					_logger.LogInformation("Migrated legacy GitHub marketplace settings to new format.");
				}
			}
			catch (Exception ex)
			{
				_logger.LogWarning(ex, "Failed to migrate legacy GitHub marketplace settings: {Message}", ex.Message);
			}
		}

		static JsonSerializerOptions CreateToolEntryJsonOptions()
		{
			JsonSerializerOptions options = new JsonSerializerOptions();
			options.PropertyNamingPolicy = JsonNamingPolicy.CamelCase;
			options.PropertyNameCaseInsensitive = true;
			options.AllowTrailingCommas = true;
			return options;
		}

		/// <inheritdoc/>
		public async Task<IReadOnlyList<MarketplaceTool>> GetToolsAsync(CancellationToken cancellationToken)
		{
			if (_config.LoadSettings())
			{
				OnStateChanged?.Invoke();
			}

			GitHubMarketplaceSettings settings = _config.Current;
			if (settings.Marketplaces.Count == 0)
			{
				return Array.Empty<MarketplaceTool>();
			}

			List<MarketplaceTool> result = new List<MarketplaceTool>();
			foreach (GitHubMarketplaceEntry entry in settings.Marketplaces)
			{
				try
				{
					IReadOnlyList<MarketplaceTool> tools = await GetToolsForEntryAsync(entry, cancellationToken);
					result.AddRange(tools);
				}
				catch (Exception ex)
				{
					_logger.LogWarning(ex, "Error fetching tools from marketplace '{Name}' ({IndexRepo}): {Message}", entry.Name, entry.IndexRepo, ex.Message);
				}
			}

			return result;
		}

		async Task<IReadOnlyList<MarketplaceTool>> GetToolsForEntryAsync(GitHubMarketplaceEntry entry, CancellationToken cancellationToken)
		{
			if (String.IsNullOrEmpty(entry.IndexRepo))
			{
				return Array.Empty<MarketplaceTool>();
			}

			string? token = await _tokenResolver.ResolveTokenAsync(entry.ServerUrl, cancellationToken);
			if (String.IsNullOrEmpty(token))
			{
				_logger.LogWarning("No authentication token available for marketplace '{Name}'. Configure authentication in Settings.", entry.Name);
				return Array.Empty<MarketplaceTool>();
			}

			string[] repoParts = entry.IndexRepo.Split('/');
			if (repoParts.Length != 2)
			{
				_logger.LogWarning("Invalid indexRepo format '{IndexRepo}'. Expected 'owner/repo'.", entry.IndexRepo);
				return Array.Empty<MarketplaceTool>();
			}

			string indexOwner = repoParts[0];
			string indexRepo = repoParts[1];

			using GitHubApiClient client = new GitHubApiClient(entry.ServerUrl, token);

			// Read the tools/ directory from the index repo
			List<GitHubContentItem> contents;
			try
			{
				contents = await client.GetDirectoryContentsAsync(indexOwner, indexRepo, "tools", cancellationToken);
			}
			catch (GitHubNotFoundException)
			{
				_logger.LogWarning("Index repo '{IndexRepo}' has no tools/ directory.", entry.IndexRepo);
				return Array.Empty<MarketplaceTool>();
			}
			catch (GitHubUnauthorizedException)
			{
				_logger.LogWarning("Authentication invalidated for marketplace '{Name}'. Will re-resolve on next poll.", entry.Name);
				_tokenResolver.Invalidate(entry.ServerUrl);
				return Array.Empty<MarketplaceTool>();
			}

			List<MarketplaceTool> result = new List<MarketplaceTool>();
			foreach (GitHubContentItem content in contents)
			{
				if (content.Type != "file" || !content.Name.EndsWith(".json", StringComparison.OrdinalIgnoreCase))
				{
					continue;
				}

				try
				{
					MarketplaceTool? tool = await ProcessToolEntryAsync(client, indexOwner, indexRepo, content, entry, token, cancellationToken);
					if (tool != null)
					{
						result.Add(tool);
					}
				}
				catch (Exception ex)
				{
					_logger.LogWarning(ex, "Error processing tool entry '{FileName}': {Message}", content.Name, ex.Message);
				}
			}

			return result;
		}

		async Task<MarketplaceTool?> ProcessToolEntryAsync(GitHubApiClient client, string indexOwner, string indexRepo, GitHubContentItem content, GitHubMarketplaceEntry entry, string token, CancellationToken cancellationToken)
		{
			cancellationToken.ThrowIfCancellationRequested();

			// Derive tool ID from filename (minus .json extension)
			string toolIdStr = Path.GetFileNameWithoutExtension(content.Name);
			ToolId toolId;
			try
			{
				toolId = new ToolId(toolIdStr);
			}
			catch
			{
				_logger.LogWarning("Skipping tool entry '{FileName}': invalid tool ID.", content.Name);
				return null;
			}

			// Fetch the file content
			string jsonContent;
			if (!String.IsNullOrEmpty(content.Content))
			{
				jsonContent = content.Content;
			}
			else
			{
				byte[] rawContent = await client.GetRawContentAsync(indexOwner, indexRepo, content.Path, cancellationToken);
				jsonContent = Encoding.UTF8.GetString(rawContent);
			}

			GitHubToolEntry? toolEntry = JsonSerializer.Deserialize<GitHubToolEntry>(jsonContent, s_toolEntryJsonOptions);
			if (toolEntry == null || String.IsNullOrEmpty(toolEntry.Name) || String.IsNullOrEmpty(toolEntry.Repo))
			{
				_logger.LogWarning("Skipping tool entry '{FileName}': missing required fields.", content.Name);
				return null;
			}

			// Platform filtering
			if (toolEntry.Platforms != null && !toolEntry.Platforms.Any(x => PlatformRidHelper.HostPlatformRids.Contains(x)))
			{
				return null;
			}

			// Split the tool repo
			string[] toolRepoParts = toolEntry.Repo.Split('/');
			if (toolRepoParts.Length != 2)
			{
				_logger.LogWarning("Skipping tool entry '{FileName}': invalid repo format '{Repo}'.", content.Name, toolEntry.Repo);
				return null;
			}

			string toolOwner = toolRepoParts[0];
			string toolRepo = toolRepoParts[1];

			string sourceDetail = !String.IsNullOrEmpty(entry.Name) ? $"{entry.Name} ({entry.IndexRepo})" : entry.IndexRepo ?? "GitHub";
			ToolSourceInfo source = new ToolSourceInfo(ToolSourceKind.GitHub, sourceDetail);

			// Get the latest release
			GitHubRelease release;
			try
			{
				release = await client.GetLatestReleaseAsync(toolOwner, toolRepo, cancellationToken);
			}
			catch (GitHubNotFoundException)
			{
				_logger.LogInformation("No releases found for tool '{ToolId}' in repo '{Repo}'.", toolIdStr, toolEntry.Repo);
				return new MarketplaceTool(toolId, toolEntry.Name, toolEntry.Description, toolEntry.MsiProductId, null, source);
			}

			// Match the asset
			GitHubReleaseAsset? matchedAsset = MatchReleaseAsset(release, toolEntry);
			if (matchedAsset == null)
			{
				_logger.LogInformation("No matching asset found in release '{Tag}' for tool '{ToolId}'.", release.TagName, toolIdStr);
				return new MarketplaceTool(toolId, toolEntry.Name, toolEntry.Description, toolEntry.MsiProductId, null, source);
			}

			ToolDeploymentId deploymentId = SynthesizeDeploymentId(toolEntry.Repo, release.TagName);

			// Capture values for the closure
			int capturedAssetId = matchedAsset.Id;
			string? capturedServerUrl = entry.ServerUrl;
			string capturedToken = token;

			MarketplaceToolDeployment deployment = new MarketplaceToolDeployment(deploymentId, release.TagName)
			{
				ExtractAsync = async (DirectoryInfo targetDir, CancellationToken ct) =>
				{
					await DownloadAndExtractAssetAsync(capturedServerUrl, capturedToken, toolOwner, toolRepo, capturedAssetId, targetDir, ct);
				}
			};

			return new MarketplaceTool(toolId, toolEntry.Name, toolEntry.Description, toolEntry.MsiProductId, deployment, source);
		}

		static GitHubReleaseAsset? MatchReleaseAsset(GitHubRelease release, GitHubToolEntry entry)
		{
			if (entry.Assets != null)
			{
				// Look up the host platform RID in the assets map
				foreach (string rid in PlatformRidHelper.HostPlatformRids)
				{
					if (entry.Assets.TryGetValue(rid, out string? assetFileName))
					{
						return release.Assets.FirstOrDefault(a => String.Equals(a.Name, assetFileName, StringComparison.OrdinalIgnoreCase));
					}
				}
			}
			else if (!String.IsNullOrEmpty(entry.AssetPattern))
			{
				return release.Assets.FirstOrDefault(a => String.Equals(a.Name, entry.AssetPattern, StringComparison.OrdinalIgnoreCase));
			}

			return null;
		}

		static ToolDeploymentId SynthesizeDeploymentId(string repo, string tagName)
		{
			byte[] input = Encoding.UTF8.GetBytes($"{repo}\n{tagName}");
#pragma warning disable CA5351 // MD5 is used here for ID synthesis, not for security
			byte[] hash = MD5.HashData(input);
#pragma warning restore CA5351
			return new ToolDeploymentId(new BinaryId(hash.AsSpan(0, BinaryId.NumBytes)));
		}

		static async Task DownloadAndExtractAssetAsync(string? serverUrl, string token, string owner, string repo, int assetId, DirectoryInfo targetDir, CancellationToken cancellationToken)
		{
			string tempFile = Path.Combine(Path.GetTempPath(), $"toolbox-gh-{Guid.NewGuid():N}.zip");
			try
			{
				using (GitHubApiClient client = new GitHubApiClient(serverUrl, token))
				{
					await client.DownloadReleaseAssetAsync(owner, repo, assetId, tempFile, cancellationToken);
				}

				await ZipFile.ExtractToDirectoryAsync(tempFile, targetDir.FullName, overwriteFiles: true, cancellationToken);
			}
			finally
			{
				if (File.Exists(tempFile))
				{
					try
					{
						File.Delete(tempFile);
					}
					catch
					{
						// Best-effort cleanup
					}
				}
			}
		}

		/// <summary>
		/// Checks whether the current authentication can access the given index repo on the given server.
		/// Returns null on success, or an error message on failure.
		/// </summary>
		public async Task<string?> CheckAccessAsync(string? serverUrl, string indexRepo)
		{
			string? token = await _tokenResolver.ResolveTokenAsync(serverUrl, CancellationToken.None);
			if (String.IsNullOrEmpty(token))
			{
				return "Not authenticated. Configure authentication in Settings.";
			}

			string[] repoParts = indexRepo.Split('/');
			if (repoParts.Length != 2)
			{
				return "Invalid repository format. Expected 'owner/repo'.";
			}

			try
			{
				using GitHubApiClient client = new GitHubApiClient(serverUrl, token);
				await client.GetDirectoryContentsAsync(repoParts[0], repoParts[1], "tools", CancellationToken.None);
				return null;
			}
			catch (GitHubNotFoundException)
			{
				return "Repository not found or no 'tools/' directory. Check the repo path and your permissions.";
			}
			catch (GitHubUnauthorizedException)
			{
				_tokenResolver.Invalidate(serverUrl);
				return "Authentication failed. Re-enter your token in Settings or re-authenticate via the OAuth prompt.";
			}
			catch (Exception ex)
			{
				return $"Access check failed: {ex.Message}";
			}
		}
	}
}
