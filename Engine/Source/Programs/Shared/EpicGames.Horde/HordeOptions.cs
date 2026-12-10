// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Runtime.Versioning;
using System.Text.Json;
using System.Text.Json.Nodes;
using EpicGames.Core;
using EpicGames.Horde.Storage.Bundles;
using Microsoft.Win32;

namespace EpicGames.Horde
{
	using JsonObject = System.Text.Json.Nodes.JsonObject;

	/// <summary>
	/// Options for configuring the Horde connection
	/// </summary>
	public class HordeOptions
	{
		/// <summary>
		/// Address of the Horde server
		/// </summary>
		public Uri? ServerUrl { get; set; }

		/// <summary>
		/// Access token to use for connecting to the server
		/// </summary>
		public string? AccessToken { get; set; }

		/// <summary>
		/// Whether to allow opening a browser window to prompt for authentication
		/// </summary>
		public bool AllowAuthPrompt { get; set; } = true;

		/// <summary>
		/// Options for creating new bundles
		/// </summary>
		public BundleOptions Bundle { get; } = new BundleOptions();

		/// <summary>
		/// Options for caching bundles 
		/// </summary>
		public BundleCacheOptions BundleCache { get; } = new BundleCacheOptions();

		/// <summary>
		/// Options for the storage backend cache
		/// </summary>
		public StorageBackendCacheOptions BackendCache { get; } = new StorageBackendCacheOptions();

		/// <summary>
		/// Gets the configured server URL, or the default value
		/// </summary>
		public Uri? GetServerUrlOrDefault()
			=> ServerUrl ?? GetServerUrlFromEnvironmentOrDefault();

		/// <summary>
		/// Resolves the server URL the same way <see cref="GetServerUrlOrDefault"/> would when no
		/// <see cref="ServerUrl"/> override has been set: the <c>UE_HORDE_URL</c> environment variable
		/// first, then the per-user registry/config file. Returns null if neither is configured.
		/// </summary>
		public static Uri? GetServerUrlFromEnvironmentOrDefault()
			=> GetServerUrlFromEnvironment() ?? GetDefaultServerUrl();

		/// <summary>
		/// Reads the server URL from the environment
		/// </summary>
		public static Uri? GetServerUrlFromEnvironment()
		{
			string? hordeUrlEnvVar = Environment.GetEnvironmentVariable(HordeHttpClient.HordeUrlEnvVarName);
			if (String.IsNullOrEmpty(hordeUrlEnvVar))
			{
				return null;
			}
			return new Uri(hordeUrlEnvVar);
		}

		/// <summary>
		/// Gets the default server URL for the current user
		/// </summary>
		/// <returns>Default URL</returns>
		public static Uri? GetDefaultServerUrl()
		{
			if (RuntimeInformation.IsOSPlatform(OSPlatform.Windows))
			{
				string? url =
					(Registry.GetValue(@"HKEY_CURRENT_USER\SOFTWARE\Epic Games\Horde", "Url", null) as string) ??
					(Registry.GetValue(@"HKEY_LOCAL_MACHINE\SOFTWARE\Epic Games\Horde", "Url", null) as string);

				if (!String.IsNullOrEmpty(url))
				{
					try
					{
						return new Uri(url);
					}
					catch (UriFormatException)
					{
					}
				}
			}
			else
			{
				FileReference? configFile = GetConfigFile();
				if (configFile != null && FileReference.Exists(configFile))
				{
					byte[] data = FileReference.ReadAllBytes(configFile);

					JsonObject? root = JsonNode.Parse(data, new JsonNodeOptions { PropertyNameCaseInsensitive = true }, new JsonDocumentOptions { AllowTrailingCommas = true }) as JsonObject;
					root ??= [];

					JsonNode? value;
					if (root.TryGetPropertyValue("server", out value))
					{
						string? stringValue = (string?)value;
						if (stringValue != null)
						{
							try
							{
								return new Uri(stringValue);
							}
							catch (UriFormatException)
							{
							}
						}
					}
				}
			}
			return null;
		}

		/// <summary>
		/// Tests whether two URLs identify the same Horde server. Compares scheme, host (case-insensitive)
		/// and port; path/query/fragment and userinfo are ignored. Different schemes (http vs https) are
		/// treated as different servers to block downgrade attacks. Null on either side returns false,
		/// and Unicode/Punycode host forms are not normalized to each other.
		/// </summary>
		public static bool IsSameServer(Uri? a, Uri? b)
		{
			if (a is null || b is null)
			{
				return false;
			}
			return Uri.Compare(
				a, b,
				UriComponents.SchemeAndServer,
				UriFormat.SafeUnescaped,
				StringComparison.OrdinalIgnoreCase) == 0;
		}

		/// <summary>
		/// Sets the default server url for the current user
		/// </summary>
		/// <param name="serverUrl">Horde server URL to use</param>
		public static void SetDefaultServerUrl(Uri serverUrl)
		{
			if (!serverUrl.OriginalString.EndsWith('/'))
			{
				serverUrl = new Uri(serverUrl.OriginalString + "/");
			}

			if (RuntimeInformation.IsOSPlatform(OSPlatform.Windows))
			{
				string? newServerUrl = serverUrl.ToString();
				string? defaultServerUrl = Registry.GetValue(@"HKEY_LOCAL_MACHINE\SOFTWARE\Epic Games\Horde", "Url", null) as string;

				if (String.Equals(newServerUrl, defaultServerUrl, StringComparison.Ordinal))
				{
					using RegistryKey key = Registry.CurrentUser.CreateSubKey("SOFTWARE\\Epic Games\\Horde");
					DeleteRegistryKey(key, "Url");
				}
				else
				{
					Registry.SetValue(@"HKEY_CURRENT_USER\SOFTWARE\Epic Games\Horde", "Url", serverUrl.ToString());
				}
			}
			else
			{
				FileReference? configFile = GetConfigFile();
				if (configFile != null)
				{
					JsonObject? root = null;
					if (FileReference.Exists(configFile))
					{
						byte[] data = FileReference.ReadAllBytes(configFile);
						root = JsonNode.Parse(data, new JsonNodeOptions { PropertyNameCaseInsensitive = true }, new JsonDocumentOptions { AllowTrailingCommas = true }) as JsonObject;
					}

					root ??= [];
					root["server"] = serverUrl.ToString();

					using (FileStream stream = FileReference.Open(configFile, FileMode.Create, FileAccess.ReadWrite, FileShare.Read))
					{
						using Utf8JsonWriter writer = new(stream, new JsonWriterOptions { Indented = true });
						root.WriteTo(writer);
					}
				}
			}
		}

		static FileReference? GetConfigFile()
		{
			DirectoryReference? userFolder = DirectoryReference.GetSpecialFolder(Environment.SpecialFolder.UserProfile);
			userFolder ??= DirectoryReference.GetSpecialFolder(Environment.SpecialFolder.LocalApplicationData);
			userFolder ??= DirectoryReference.GetCurrentDirectory();
			return FileReference.Combine(userFolder, ".horde.json");
		}

		[SupportedOSPlatform("windows")]
		static void DeleteRegistryKey(RegistryKey key, string name)
		{
			string[] valueNames = key.GetValueNames();
			if (valueNames.Any(x => String.Equals(x, name, StringComparison.OrdinalIgnoreCase)))
			{
				try
				{
					key.DeleteValue(name);
				}
				catch
				{
				}
			}
		}
	}

	/// <summary>
	/// Options for the storage backend cache
	/// </summary>
	public class StorageBackendCacheOptions
	{
		/// <summary>
		/// Directory to store cached data
		/// </summary>
		public string? CacheDir { get; set; }

		/// <summary>
		/// Maximum size of the cache, in bytes
		/// </summary>
		public long MaxSize { get; set; }
	}
}
