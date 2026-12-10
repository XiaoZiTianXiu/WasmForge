// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.ComponentModel.DataAnnotations;

namespace UBACloud.Providers.Azure
{
	/// <summary>
	/// Azure settings, bound from <c>UBACloud:Azure</c> (<c>UBACloud__Azure__*</c>).
	/// </summary>
	public sealed class AzureOptions
	{
		/// <summary>
		/// Configuration section.
		/// </summary>
		public const string Section = "UBACloud:Azure";

		/// <summary>
		/// Allocation failure codes that mean "no spot capacity", matched against the last segment of an instance-view status code.
		/// </summary>
		public static readonly IReadOnlyList<string> DefaultStockoutCodes = new[] { "SkuNotAvailable", "AllocationFailed", "ZonalAllocationFailed", "OverconstrainedAllocationRequest" };

		/// <summary>
		/// Subscription that holds the install.
		/// </summary>
		[Required]
		public string SubscriptionId { get; set; } = "";

		/// <summary>
		/// Resource group of both scale sets, their VMs, NICs and public IPs.
		/// </summary>
		[Required]
		public string ResourceGroup { get; set; } = "";

		/// <summary>
		/// Name of the spot VMSS Flex.
		/// </summary>
		[Required]
		public string SpotScaleSet { get; set; } = "";

		/// <summary>
		/// Name of the on-demand VMSS Flex.
		/// </summary>
		[Required]
		public string OnDemandScaleSet { get; set; } = String.Empty;

		/// <summary>
		/// Key Vault holding <c>ubacloud-&lt;install&gt;-*</c>, e.g. <c>https://name.vault.azure.net/</c>.
		/// </summary>
		[Required]
		[Url]
		public string KeyVaultUri { get; set; } = "";

		/// <summary>
		/// Stock-out codes; empty means <see cref="DefaultStockoutCodes"/>.
		/// </summary>
		public List<string> StockoutCodes { get; set; } = new List<string>();

		/// <summary>
		/// Name of the helper subnet NSG in <see cref="ResourceGroup"/> that receives the per-client-IP rules; empty means every
		/// <c>AllowIpAsync</c> fails (assign returns 503).
		/// </summary>
		public string NetworkSecurityGroup { get; set; } = "";

		/// <summary>
		/// PEM trust anchors for the attested document's signer chain (the Microsoft root); empty means the system roots.
		/// </summary>
		public string IdentityRootsPem { get; set; } = "";

		/// <summary>
		/// PEM intermediates for the signer chain; IMDS embeds only the signer certificate.
		/// </summary>
		public string IdentityIntermediatesPem { get; set; } = "";
	}
}
