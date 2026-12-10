// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using EpicGames.Core;
using Microsoft.Extensions.Logging;
#nullable enable

namespace UnrealToolbox
{
	/// <summary>
	/// DPAPI-backed per-hostname token store for GitHub personal access tokens.
	/// Tokens are encrypted with <see cref="ProtectedData"/> (CurrentUser scope) and
	/// persisted as a JSON file with base64-encoded ciphertext keyed by hostname.
	/// </summary>
	class GitHubTokenStore
	{
		readonly FileReference _storeFile;
		readonly ILogger _logger;

		static readonly JsonSerializerOptions s_jsonOptions = new JsonSerializerOptions { WriteIndented = true };

		public GitHubTokenStore(ILogger<GitHubTokenStore> logger)
		{
			_logger = logger;
			_storeFile = FileReference.Combine(Program.DataDir, "GitHubTokens.dat");
		}

		/// <summary>
		/// Attempts to retrieve a decrypted token for the given hostname.
		/// </summary>
		public bool TryGetToken(string hostname, out string token)
		{
			token = String.Empty;

			try
			{
				using Mutex mutex = new Mutex(false, "UnrealToolbox-GitHubTokenStore");
				if (!TryAcquireMutex(mutex, hostname))
				{
					return false;
				}

				try
				{
					Dictionary<string, string> entries = ReadStore();
					if (entries.TryGetValue(hostname, out string? encoded))
					{
						byte[] cipherText = Convert.FromBase64String(encoded);
						byte[] entropy = GetEntropy(hostname);
						byte[] plainText = ProtectedData.Unprotect(cipherText, entropy, DataProtectionScope.CurrentUser);
						token = Encoding.UTF8.GetString(plainText);
						return !String.IsNullOrEmpty(token);
					}
				}
				finally
				{
					mutex.ReleaseMutex();
				}
			}
			catch (Exception ex)
			{
				_logger.LogWarning(ex, "Failed to read token for hostname '{Hostname}': {Message}", hostname, ex.Message);
			}

			return false;
		}

		/// <summary>
		/// Encrypts and saves a token for the given hostname.
		/// </summary>
		public void SaveToken(string hostname, string token)
		{
			try
			{
				using Mutex mutex = new Mutex(false, "UnrealToolbox-GitHubTokenStore");
				if (!TryAcquireMutex(mutex, hostname))
				{
					return;
				}

				try
				{
					Dictionary<string, string> entries = ReadStore();

					byte[] plainText = Encoding.UTF8.GetBytes(token);
					byte[] entropy = GetEntropy(hostname);
					byte[] cipherText = ProtectedData.Protect(plainText, entropy, DataProtectionScope.CurrentUser);
					entries[hostname] = Convert.ToBase64String(cipherText);

					WriteStore(entries);
				}
				finally
				{
					mutex.ReleaseMutex();
				}
			}
			catch (Exception ex)
			{
				_logger.LogWarning(ex, "Failed to save token for hostname '{Hostname}': {Message}", hostname, ex.Message);
			}
		}

		/// <summary>
		/// Removes the stored token for the given hostname.
		/// </summary>
		public void RemoveToken(string hostname)
		{
			try
			{
				using Mutex mutex = new Mutex(false, "UnrealToolbox-GitHubTokenStore");
				if (!TryAcquireMutex(mutex, hostname))
				{
					return;
				}

				try
				{
					Dictionary<string, string> entries = ReadStore();
					if (entries.Remove(hostname))
					{
						WriteStore(entries);
					}
				}
				finally
				{
					mutex.ReleaseMutex();
				}
			}
			catch (Exception ex)
			{
				_logger.LogWarning(ex, "Failed to remove token for hostname '{Hostname}': {Message}", hostname, ex.Message);
			}
		}

		// Bounded wait; a local-file mutex should never be held longer than a brief write, so
		// 5s is generous. AbandonedMutexException means the prior holder died - we still own
		// the mutex and can proceed.
		bool TryAcquireMutex(Mutex mutex, string hostname)
		{
			try
			{
				if (mutex.WaitOne(TimeSpan.FromSeconds(5)))
				{
					return true;
				}
			}
			catch (AbandonedMutexException)
			{
				return true;
			}

			_logger.LogWarning("Timed out waiting for GitHubTokenStore mutex (hostname '{Hostname}').", hostname);
			return false;
		}

		static byte[] GetEntropy(string hostname)
		{
			return Encoding.UTF8.GetBytes("UnrealToolbox-GitHubToken-" + hostname);
		}

		Dictionary<string, string> ReadStore()
		{
			if (!FileReference.Exists(_storeFile))
			{
				return new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
			}

			byte[] data = FileReference.ReadAllBytes(_storeFile);

			Dictionary<string, string>? entries;
			try
			{
				entries = JsonSerializer.Deserialize<Dictionary<string, string>>(data);
			}
			catch (JsonException ex)
			{
				// Corrupt store would otherwise brick every subsequent read/write. Move it aside
				// so the next write starts fresh; user loses cached tokens (one-time re-entry)
				// but the store recovers automatically.
				string backupPath = _storeFile.FullName + ".corrupt";
				_logger.LogWarning(ex, "GitHubTokens.dat is unreadable ({Message}); moving to {Backup} and starting fresh.", ex.Message, backupPath);
				try
				{
					File.Move(_storeFile.FullName, backupPath, overwrite: true);
				}
				catch
				{
					// Best-effort: if move fails, the next WriteStore will atomically overwrite via temp+rename.
				}
				return new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
			}

			if (entries == null)
			{
				return new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
			}

			return new Dictionary<string, string>(entries, StringComparer.OrdinalIgnoreCase);
		}

		void WriteStore(Dictionary<string, string> entries)
		{
			DirectoryReference.CreateDirectory(_storeFile.Directory);

			string tempPath = _storeFile.FullName + ".tmp";
			byte[] data = JsonSerializer.SerializeToUtf8Bytes(entries, s_jsonOptions);
			try
			{
				File.WriteAllBytes(tempPath, data);
				File.Move(tempPath, _storeFile.FullName, overwrite: true);
			}
			catch
			{
				try
				{
					File.Delete(tempPath);
				}
				catch
				{
				}
				throw;
			}
		}
	}
}
