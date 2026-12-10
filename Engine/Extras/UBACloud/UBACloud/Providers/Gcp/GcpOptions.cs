// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.ComponentModel.DataAnnotations;

namespace UBACloud.Providers.Gcp
{
	/// <summary>
	/// GCP settings, bound from <c>UBACloud:Gcp</c> (<c>UBACloud__Gcp__*</c>).
	/// </summary>
	public sealed class GcpOptions
	{
		/// <summary>Configuration section name.</summary>
		public const string Section = "UBACloud:Gcp";

		/// <summary>Project id of the helpers and secrets.</summary>
		[Required]
		public string Project { get; set; } = String.Empty;

		/// <summary>Zone of both managed instance groups.</summary>
		[Required]
		public string Zone { get; set; } = String.Empty;

		/// <summary>Name of the spot managed instance group.</summary>
		[Required]
		public string SpotMig { get; set; } = String.Empty;

		/// <summary>Name of the on-demand managed instance group.</summary>
		[Required]
		public string OnDemandMig { get; set; } = String.Empty;

		/// <summary>Broker URL; the audience of helper identity tokens.</summary>
		public string BrokerUrl { get; set; } = String.Empty;

		/// <summary>Codes used when <see cref="StockoutCodes"/> is empty.</summary>
		public static IReadOnlyList<string> DefaultStockoutCodes { get; } = new[] { "ZONE_RESOURCE_POOL_EXHAUSTED*", "QUOTA_EXCEEDED" };

		/// <summary>Spot MIG error codes that signal a stock-out; a trailing <c>*</c> matches a prefix. Empty means <see cref="DefaultStockoutCodes"/>.</summary>
		public List<string> StockoutCodes { get; set; } = new List<string>();
	}
}
