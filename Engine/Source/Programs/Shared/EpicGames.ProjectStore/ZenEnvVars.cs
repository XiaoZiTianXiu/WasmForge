// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;

namespace EpicGames.ProjectStore
{
	/// <summary>
	/// Collection of environment variables for overriding zen / cloud ddc interactions
	/// </summary>
	public static class ZenEnvKeys
	{
		/// <summary>
		/// Variable for the host name used to publish cloud artifacts to
		/// </summary>
		public static readonly string CloudPublishHost = OperatingSystem.IsWindows() ? "UE-CloudPublishHost" : "UE_CloudPublishHost";

		/// <summary>
		/// The hostname used in descriptor files for where users should connect to
		/// </summary>
		public static readonly string CloudPublishDescriptorHost = OperatingSystem.IsWindows() ? "UE-CloudPublishDescriptorHost" : "UE_CloudPublishDescriptorHost";

		/// <summary>
		/// Variable for overriding the namespace used when publishing cloud artifacts
		/// </summary>
		public static readonly string CloudPublishNamespace = OperatingSystem.IsWindows() ? "UE-CloudPublishNamespace" : "UE_CloudPublishNamespace";

		/// <summary>
		/// Overrides the http versioning used, mostly relevant for H2C (http2 without SSL)
		/// </summary>
		public static readonly string CloudPublishHttpVersion = OperatingSystem.IsWindows() ? "UE-CloudPublishHttpVersion" : "UE_CloudPublishHttpVersion";

		/// <summary>
		/// The baseline identified - the branch which all other branches derive from. Used as fallback option for fetching previous content for new branches.
		/// </summary>
		public static readonly string CloudPublishBaselineBranch = OperatingSystem.IsWindows() ? "UE-CloudPublishBaselineBranch" : "UE_CloudPublishBaselineBranch";

		/// <summary>
		/// A JWT access token attached to each request for authentication
		/// </summary>
		public static readonly string CloudDataCacheAccessToken = OperatingSystem.IsWindows() ? "UE-CloudDataCacheAccessToken" : "UE_CloudDataCacheAccessToken";
	}

	/// <inheritdoc cref="ZenEnvKeys"/>
	public static class ZenEnvVars
	{
		/// <inheritdoc cref="ZenEnvKeys.CloudPublishHost"/>
		public static string? CloudPublishHost => Environment.GetEnvironmentVariable(ZenEnvKeys.CloudPublishHost);

		/// <inheritdoc cref="ZenEnvKeys.CloudPublishDescriptorHost"/>
		public static string? CloudPublishDescriptorHost => Environment.GetEnvironmentVariable(ZenEnvKeys.CloudPublishDescriptorHost);

		/// <inheritdoc cref="ZenEnvKeys.CloudPublishNamespace"/>
		public static string? CloudPublishNamespace => Environment.GetEnvironmentVariable(ZenEnvKeys.CloudPublishNamespace);

		/// <inheritdoc cref="ZenEnvKeys.CloudPublishHttpVersion"/>
		public static string? CloudPublishHttpVersion => Environment.GetEnvironmentVariable(ZenEnvKeys.CloudPublishHttpVersion);

		/// <inheritdoc cref="ZenEnvKeys.CloudPublishBaselineBranch"/>
		public static string? CloudPublishBaselineBranch => Environment.GetEnvironmentVariable(ZenEnvKeys.CloudPublishBaselineBranch);

		/// <inheritdoc cref="ZenEnvKeys.CloudDataCacheAccessToken"/>
		public static string? CloudDataCacheAccessToken => Environment.GetEnvironmentVariable(ZenEnvKeys.CloudDataCacheAccessToken);
	}
}
