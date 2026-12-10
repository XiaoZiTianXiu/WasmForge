// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.ComponentModel.DataAnnotations;

namespace UBACloud.Providers.Aws
{
	/// <summary>
	/// AWS settings, bound from <c>UBACloud:Aws</c> (<c>UBACloud__Aws__*</c>).
	/// </summary>
	public sealed class AwsOptions
	{
		/// <summary>Configuration section name.</summary>
		public const string Section = "UBACloud:Aws";

		/// <summary>Region of the groups and secrets; empty uses the SDK default (<c>AWS_REGION</c>, set by Lambda).</summary>
		public string Region { get; set; } = String.Empty;

		/// <summary>Name of the spot Auto Scaling group.</summary>
		[Required]
		public string SpotAsg { get; set; } = String.Empty;

		/// <summary>Name of the on-demand Auto Scaling group.</summary>
		[Required]
		public string OnDemandAsg { get; set; } = String.Empty;

		/// <summary>Id of the install's helper security group; the broker adds and expires per-client rules there.</summary>
		public string SecurityGroupId { get; set; } = String.Empty;

		/// <summary>Account the helpers run in; identity documents of other accounts are refused. Empty refuses every identity.</summary>
		public string AccountId { get; set; } = String.Empty;

		/// <summary>PEM of the region's instance identity certificate (the <c>rsa2048</c> signature cert). Empty refuses every identity.</summary>
		public string IdentityCertPem { get; set; } = String.Empty;

		/// <summary>Codes used when <see cref="StockoutCodes"/> is empty.</summary>
		public static IReadOnlyList<string> DefaultStockoutCodes { get; } = new[] { "InsufficientInstanceCapacity", "SpotMaxPriceTooLow" };

		/// <summary>Codes that signal a spot stock-out when they appear in a failed scaling activity's message. Empty means <see cref="DefaultStockoutCodes"/>.</summary>
		public List<string> StockoutCodes { get; set; } = new List<string>();
	}
}
