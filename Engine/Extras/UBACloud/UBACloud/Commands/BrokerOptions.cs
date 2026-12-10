// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.ComponentModel.DataAnnotations;
using UBACloud.Leases;

namespace UBACloud.Commands
{
	/// <summary>
	/// Where the broker reads the developer's public IP from.
	/// </summary>
	public enum ClientIpSource
	{
		/// <summary>The TCP peer address; for a broker without a proxy in front, and tests.</summary>
		SourceAddress,
		/// <summary>The <c>X-Forwarded-For</c> entry at <see cref="BrokerOptions.ForwardedForFromEnd"/> counted from the end (Cloud Run, Container Apps).</summary>
		ForwardedFor,
		/// <summary><c>sourceIp</c> of the <c>x-amzn-request-context</c> header set by the Lambda Web Adapter.</summary>
		LambdaRequestContext,
	}

	/// <summary>
	/// Sizing and recycling limits, bound from <c>UBACloud:Limits</c>.
	/// </summary>
	public sealed class BrokerLimits
	{
		/// <summary>Most helpers the install runs at once.</summary>
		[Range(0, 10000)]
		public int MaxHelpers { get; set; } = 8;

		/// <summary>Logical cores of one helper VM.</summary>
		[Range(1, 1024)]
		public int CoresPerHelper { get; set; } = 32;

		/// <summary>Minutes a helper stays idle before it is deleted.</summary>
		[Range(1, 1440)]
		public int WarmMinutes { get; set; } = 5;

		/// <summary>Hours after creation a helper is recycled.</summary>
		[Range(1, 168)]
		public int MaxLifetimeHours { get; set; } = 12;

		/// <summary>Leases after which a helper is recycled.</summary>
		[Range(1, 100000)]
		public int MaxLeasesPerHelper { get; set; } = 100;
	}

	/// <summary>
	/// Broker settings, bound from the <c>UBACloud</c> section (<c>UBACloud__*</c> environment variables or the <c>--config</c> JSON file).
	/// </summary>
	public sealed class BrokerOptions : IValidatableObject
	{
		/// <summary>Configuration section name.</summary>
		public const string Section = "UBACloud";

		/// <summary>Provider: <c>fake</c>, <c>gcp</c>, <c>aws</c> or <c>azure</c>.</summary>
		[Required]
		[RegularExpression("^(fake|gcp|aws|azure)$")]
		public string Cloud { get; set; } = String.Empty;

		/// <summary>Install name; secrets are <c>ubacloud-&lt;install&gt;-*</c>.</summary>
		[Required]
		[RegularExpression("^[a-z0-9][a-z0-9-]*$")]
		public string Install { get; set; } = String.Empty;

		/// <summary>Where the client IP comes from.</summary>
		public ClientIpSource ClientIpSource { get; set; } = ClientIpSource.SourceAddress;

		/// <summary>1-based index from the end of <c>X-Forwarded-For</c>; 1 is the entry the trusted proxy appended.</summary>
		[Range(1, 32)]
		public int ForwardedForFromEnd { get; set; } = 1;

		/// <summary>CAS partition key of each lease.</summary>
		public CasPartition CasPartition { get; set; } = CasPartition.Shared;

		/// <summary>Treat spot as stocked out (live tests of the on-demand fallback).</summary>
		public bool ForceSpotStockout { get; set; }

		/// <summary>Fake cloud only: registered helpers join the inventory permanently and targets are ignored.</summary>
		public bool StaticHelpers { get; set; }

		/// <summary>Sizing and recycling limits.</summary>
		public BrokerLimits Limits { get; set; } = new BrokerLimits();

		/// <inheritdoc/>
		public IEnumerable<ValidationResult> Validate(ValidationContext validationContext)
		{
			// Data annotations do not recurse into nested objects.
			List<ValidationResult> results = new List<ValidationResult>();
			Validator.TryValidateObject(Limits, new ValidationContext(Limits), results, validateAllProperties: true);
			return results.Select(x => new ValidationResult($"Limits: {x.ErrorMessage}", x.MemberNames.Select(m => $"Limits.{m}")));
		}
	}
}
