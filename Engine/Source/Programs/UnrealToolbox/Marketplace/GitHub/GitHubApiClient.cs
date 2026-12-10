// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Net;
using System.Net.Http.Headers;
using System.Text.Json;
using System.Text.Json.Serialization;

#nullable enable

namespace UnrealToolbox
{
	/// <summary>
	/// Lightweight GitHub REST API client using <see cref="HttpClient"/> directly.
	/// Supports both github.com and GitHub Enterprise Server.
	/// </summary>
	sealed class GitHubApiClient : IDisposable
	{
		readonly HttpClient _httpClient;

		static readonly JsonSerializerOptions s_jsonOptions = new JsonSerializerOptions
		{
			PropertyNameCaseInsensitive = true
		};

		public GitHubApiClient(string? serverUrl, string token)
		{
			string baseUrl;
			if (String.IsNullOrEmpty(serverUrl))
			{
				baseUrl = "https://api.github.com";
			}
			else
			{
				baseUrl = serverUrl.TrimEnd('/') + "/api/v3";
			}

			_httpClient = new HttpClient();
			_httpClient.BaseAddress = new Uri(baseUrl.TrimEnd('/') + "/");
			_httpClient.DefaultRequestHeaders.UserAgent.Add(new ProductInfoHeaderValue("UnrealToolbox", "1.0"));
			_httpClient.DefaultRequestHeaders.Authorization = new AuthenticationHeaderValue("token", token);
			_httpClient.DefaultRequestHeaders.Accept.Add(new MediaTypeWithQualityHeaderValue("application/json"));
		}

		/// <summary>
		/// Lists the contents of a directory in a repository.
		/// </summary>
		public async Task<List<GitHubContentItem>> GetDirectoryContentsAsync(string owner, string repo, string path, CancellationToken cancellationToken)
		{
			return await SendAsync<List<GitHubContentItem>>($"repos/{owner}/{repo}/contents/{path}", "application/json", cancellationToken);
		}

		/// <summary>
		/// Gets the raw content of a file in a repository.
		/// </summary>
		public async Task<byte[]> GetRawContentAsync(string owner, string repo, string path, CancellationToken cancellationToken)
		{
			string requestPath = $"repos/{owner}/{repo}/contents/{path}";

			using HttpRequestMessage request = new HttpRequestMessage(HttpMethod.Get, requestPath);
			request.Headers.Accept.Clear();
			request.Headers.Accept.Add(new MediaTypeWithQualityHeaderValue("application/vnd.github.v3.raw"));

			using HttpResponseMessage response = await _httpClient.SendAsync(request, cancellationToken);
			if (response.StatusCode == HttpStatusCode.NotFound)
			{
				throw new GitHubNotFoundException($"Not found: {requestPath}");
			}
			if (response.StatusCode == HttpStatusCode.Unauthorized)
			{
				throw new GitHubUnauthorizedException($"Unauthorized: {requestPath}");
			}
			response.EnsureSuccessStatusCode();

			return await response.Content.ReadAsByteArrayAsync(cancellationToken);
		}

		/// <summary>
		/// Gets the latest release for a repository.
		/// </summary>
		public async Task<GitHubRelease> GetLatestReleaseAsync(string owner, string repo, CancellationToken cancellationToken)
		{
			return await SendAsync<GitHubRelease>($"repos/{owner}/{repo}/releases/latest", "application/json", cancellationToken);
		}

		/// <summary>
		/// Downloads a release asset to a file on disk.
		/// </summary>
		public async Task DownloadReleaseAssetAsync(string owner, string repo, int assetId, string targetPath, CancellationToken cancellationToken)
		{
			string requestPath = $"repos/{owner}/{repo}/releases/assets/{assetId}";

			using HttpRequestMessage request = new HttpRequestMessage(HttpMethod.Get, requestPath);
			request.Headers.Accept.Clear();
			request.Headers.Accept.Add(new MediaTypeWithQualityHeaderValue("application/octet-stream"));

			using HttpResponseMessage response = await _httpClient.SendAsync(request, cancellationToken);
			if (response.StatusCode == HttpStatusCode.NotFound)
			{
				throw new GitHubNotFoundException($"Not found: {requestPath}");
			}
			if (response.StatusCode == HttpStatusCode.Unauthorized)
			{
				throw new GitHubUnauthorizedException($"Unauthorized: {requestPath}");
			}
			response.EnsureSuccessStatusCode();

			byte[] bytes = await response.Content.ReadAsByteArrayAsync(cancellationToken);
			await File.WriteAllBytesAsync(targetPath, bytes, cancellationToken);
		}

		async Task<T> SendAsync<T>(string path, string accept, CancellationToken cancellationToken)
		{
			using HttpRequestMessage request = new HttpRequestMessage(HttpMethod.Get, path);
			request.Headers.Accept.Clear();
			request.Headers.Accept.Add(new MediaTypeWithQualityHeaderValue(accept));

			using HttpResponseMessage response = await _httpClient.SendAsync(request, cancellationToken);
			if (response.StatusCode == HttpStatusCode.NotFound)
			{
				throw new GitHubNotFoundException($"Not found: {path}");
			}
			if (response.StatusCode == HttpStatusCode.Unauthorized)
			{
				throw new GitHubUnauthorizedException($"Unauthorized: {path}");
			}
			response.EnsureSuccessStatusCode();

			string json = await response.Content.ReadAsStringAsync(cancellationToken);
			return JsonSerializer.Deserialize<T>(json, s_jsonOptions) ?? throw new InvalidOperationException($"Failed to deserialize response from {path}");
		}

		public void Dispose()
		{
			_httpClient.Dispose();
		}
	}

	/// <summary>
	/// Exception thrown when a GitHub API request returns 404 Not Found.
	/// </summary>
	class GitHubNotFoundException : Exception
	{
		public GitHubNotFoundException(string message) : base(message)
		{
		}
	}

	/// <summary>
	/// Exception thrown when a GitHub API request returns 401 Unauthorized.
	/// The server did not accept the supplied credential.
	/// </summary>
	class GitHubUnauthorizedException : Exception
	{
		public GitHubUnauthorizedException(string message) : base(message)
		{
		}
	}

	/// <summary>
	/// Represents an item returned by the GitHub repository contents API.
	/// </summary>
	class GitHubContentItem
	{
		[JsonPropertyName("name")]
		public string Name { get; set; } = String.Empty;

		[JsonPropertyName("path")]
		public string Path { get; set; } = String.Empty;

		[JsonPropertyName("content")]
		public string? Content { get; set; }

		[JsonPropertyName("type")]
		public string Type { get; set; } = String.Empty;
	}

	/// <summary>
	/// Represents a GitHub release.
	/// </summary>
	class GitHubRelease
	{
		[JsonPropertyName("tag_name")]
		public string TagName { get; set; } = String.Empty;

		[JsonPropertyName("assets")]
		public List<GitHubReleaseAsset> Assets { get; set; } = new List<GitHubReleaseAsset>();
	}

	/// <summary>
	/// Represents an asset attached to a GitHub release.
	/// </summary>
	class GitHubReleaseAsset
	{
		[JsonPropertyName("id")]
		public int Id { get; set; }

		[JsonPropertyName("name")]
		public string Name { get; set; } = String.Empty;

		[JsonPropertyName("url")]
		public string Url { get; set; } = String.Empty;
	}
}
