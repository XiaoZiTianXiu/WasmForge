// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Collections.Concurrent;
using System.Diagnostics;
using System.Text;
using Microsoft.Extensions.Logging;
#nullable enable

namespace UnrealToolbox
{
	/// <summary>
	/// Resolves a GitHub authentication token, preferring cached GCM credentials, then a
	/// DPAPI-encrypted PAT, then an interactive GCM OAuth prompt as a last resort.
	/// </summary>
	class GitHubTokenResolver
	{
		readonly GitHubTokenStore _tokenStore;
		readonly ILogger _logger;
		readonly ConcurrentDictionary<string, string?> _tokenCache = new(StringComparer.OrdinalIgnoreCase);
		readonly ConcurrentDictionary<string, Lazy<Task<string?>>> _inFlight = new(StringComparer.OrdinalIgnoreCase);

		public GitHubTokenResolver(GitHubTokenStore tokenStore, ILogger<GitHubTokenResolver> logger)
		{
			_tokenStore = tokenStore;
			_logger = logger;
		}

		/// <summary>
		/// Resolves a token for the given server URL. Returns null if no token could be found.
		/// </summary>
		public async Task<string?> ResolveTokenAsync(string? serverUrl, CancellationToken cancellationToken)
		{
			string hostname = GetHostname(serverUrl);

			// Null is cached intentionally so a cancelled prompt doesn't re-trigger on every poll.
			if (_tokenCache.TryGetValue(hostname, out string? cached))
			{
				return cached;
			}

			// Dedup concurrent callers per host to prevent N parallel GCM popups.
			Lazy<Task<string?>> lazy = _inFlight.GetOrAdd(
				hostname,
				h => new Lazy<Task<string?>>(() => ResolveTokenCoreAsync(h, cancellationToken), LazyThreadSafetyMode.ExecutionAndPublication));

			Task<string?> task = lazy.Value;
			try
			{
				string? token = await task;
				_tokenCache[hostname] = token;
				return token;
			}
			finally
			{
				_inFlight.TryRemove(new KeyValuePair<string, Lazy<Task<string?>>>(hostname, lazy));
			}
		}

		/// <summary>
		/// Clears the cached resolution for the given server URL so the next resolve runs fresh.
		/// </summary>
		public void Invalidate(string? serverUrl)
		{
			_tokenCache.TryRemove(GetHostname(serverUrl), out _);
		}

		async Task<string?> ResolveTokenCoreAsync(string hostname, CancellationToken cancellationToken)
		{
			// 3s probe is enough for cached creds; longer waits almost always fall through anyway.
			string? gitToken = await RunGitCredentialFillAsync(hostname, interactive: false, TimeSpan.FromSeconds(3), cancellationToken);
			if (!String.IsNullOrEmpty(gitToken))
			{
				return gitToken;
			}

			if (_tokenStore.TryGetToken(hostname, out string storedToken))
			{
				return storedToken;
			}

			return await RunGitCredentialFillAsync(hostname, interactive: true, timeout: null, cancellationToken);
		}

		/// <summary>
		/// Attempts to obtain a token via <c>git credential fill</c>.
		/// </summary>
		async Task<string?> RunGitCredentialFillAsync(string hostname, bool interactive, TimeSpan? timeout, CancellationToken cancellationToken)
		{
			string arguments = interactive
				? "credential fill"
				: "-c credential.interactive=never -c credential.guiPrompt=false credential fill";

			_logger.LogDebug("Running git {Arguments} for hostname '{Hostname}'", arguments, hostname);

			Process? process = null;
			try
			{
				ProcessStartInfo startInfo = new ProcessStartInfo("git", arguments);
				startInfo.RedirectStandardInput = true;
				startInfo.RedirectStandardOutput = true;
				startInfo.RedirectStandardError = true;
				startInfo.UseShellExecute = false;
				startInfo.CreateNoWindow = true;

				process = Process.Start(startInfo);
				if (process == null)
				{
					return null;
				}

				// Set up the timeout BEFORE the stdin write so the full operation (write +
				// read + exit) is bounded by the timeout. A hung stdin write would otherwise
				// be uncancellable.
				CancellationTokenSource? timeoutCts = timeout.HasValue ? new CancellationTokenSource(timeout.Value) : null;
				CancellationTokenSource? linkedCts = timeoutCts != null
					? CancellationTokenSource.CreateLinkedTokenSource(cancellationToken, timeoutCts.Token)
					: null;
				CancellationToken effectiveToken = linkedCts?.Token ?? cancellationToken;

				try
				{
					// Write the credential query to stdin
					await process.StandardInput.WriteAsync($"protocol=https\nhost={hostname}\n\n".AsMemory(), effectiveToken);
					process.StandardInput.Close();

					// Read stdout
					StringBuilder output = new StringBuilder();
					char[] buffer = new char[1024];
					int charsRead;
					while ((charsRead = await process.StandardOutput.ReadAsync(buffer, effectiveToken)) > 0)
					{
						output.Append(buffer, 0, charsRead);
					}

					await process.WaitForExitAsync(effectiveToken);

					if (process.ExitCode != 0)
					{
						return null;
					}

					// Parse "username=..." / "password=<token>" from the output
					string? username = null;
					string? password = null;
					foreach (string line in output.ToString().Split('\n'))
					{
						string trimmed = line.Trim();
						if (trimmed.StartsWith("password=", StringComparison.Ordinal))
						{
							password = trimmed.Substring("password=".Length);
						}
						else if (trimmed.StartsWith("username=", StringComparison.Ordinal))
						{
							username = trimmed.Substring("username=".Length);
						}
					}

					if (!String.IsNullOrEmpty(password))
					{
						// `fill` doesn't persist; only `approve` writes to GCM. Without this, every
						// Toolbox restart re-prompts. Phase 1 (non-interactive) skips this because
						// the creds were already in GCM if it returned them.
						if (interactive)
						{
							await ApproveCredentialAsync(hostname, username, password, cancellationToken);
						}
						return password;
					}
				}
				finally
				{
					linkedCts?.Dispose();
					timeoutCts?.Dispose();
				}
			}
			catch (OperationCanceledException)
			{
				_logger.LogDebug("git credential fill cancelled for hostname '{Hostname}' (interactive={Interactive}).", hostname, interactive);
			}
			catch (Exception ex)
			{
				_logger.LogDebug(ex, "git credential fill failed for hostname '{Hostname}' (interactive={Interactive}): {Message}", hostname, interactive, ex.Message);
			}
			finally
			{
				// Process.Dispose alone releases the handle but doesn't kill the OS process;
				// without an explicit Kill, a timed-out or cancelled git/GCM lingers.
				if (process != null)
				{
					try
					{
						if (!process.HasExited)
						{
							process.Kill(entireProcessTree: true);
						}
					}
					catch
					{
					}
					process.Dispose();
				}
			}

			return null;
		}

		async Task ApproveCredentialAsync(string hostname, string? username, string password, CancellationToken cancellationToken)
		{
			Process? process = null;
			try
			{
				ProcessStartInfo startInfo = new ProcessStartInfo("git", "credential approve");
				startInfo.RedirectStandardInput = true;
				startInfo.UseShellExecute = false;
				startInfo.CreateNoWindow = true;

				process = Process.Start(startInfo);
				if (process == null)
				{
					return;
				}

				StringBuilder payload = new StringBuilder();
				payload.Append("protocol=https\n");
				payload.Append($"host={hostname}\n");
				if (!String.IsNullOrEmpty(username))
				{
					payload.Append($"username={username}\n");
				}
				payload.Append($"password={password}\n\n");

				// Bound the full write+wait by a timeout so a misconfigured/hung credential
				// helper can't wedge the approve call indefinitely.
				using CancellationTokenSource timeoutCts = new CancellationTokenSource(TimeSpan.FromSeconds(5));
				using CancellationTokenSource linkedCts = CancellationTokenSource.CreateLinkedTokenSource(cancellationToken, timeoutCts.Token);

				await process.StandardInput.WriteAsync(payload.ToString().AsMemory(), linkedCts.Token);
				process.StandardInput.Close();

				await process.WaitForExitAsync(linkedCts.Token);
			}
			catch (Exception ex)
			{
				_logger.LogDebug(ex, "git credential approve failed for hostname '{Hostname}': {Message}", hostname, ex.Message);
			}
			finally
			{
				if (process != null)
				{
					try
					{
						if (!process.HasExited)
						{
							process.Kill(entireProcessTree: true);
						}
					}
					catch
					{
					}
					process.Dispose();
				}
			}
		}

		/// <summary>
		/// Extracts the hostname from a server URL. Bare hostnames (no scheme) are accepted.
		/// Single source of truth for both this resolver and the Settings UI so a stored token
		/// is always looked up under the same key.
		/// </summary>
		internal static string GetHostname(string? serverUrl)
		{
			if (String.IsNullOrEmpty(serverUrl))
			{
				return "github.com";
			}

			string toParse = serverUrl.Contains("://", StringComparison.Ordinal) ? serverUrl : $"https://{serverUrl}";
			try
			{
				return new Uri(toParse).Host;
			}
			catch
			{
				// Raw-input fallback keeps store-side and resolver-side keys aligned, but
				// reject characters that would break the git-credential line protocol
				// (newline, CR, '=') - defaulting to github.com is safer than emitting
				// a host= line that could be reparsed as multiple protocol fields.
				if (serverUrl.IndexOfAny(new[] { '\n', '\r', '=' }) >= 0)
				{
					return "github.com";
				}
				return serverUrl;
			}
		}
	}
}
