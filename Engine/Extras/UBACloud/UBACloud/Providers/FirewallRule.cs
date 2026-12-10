// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Globalization;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;

namespace UBACloud.Providers
{
	/// <summary>
	/// Name and description of a broker-created per-client firewall rule, the same on every cloud. A rule is the broker's
	/// only when its description is exactly <c>ubacloud until=&lt;unix seconds&gt;</c> and, where rules have names, the name
	/// matches <see cref="NamePattern"/>; baseline rules written by Terraform must match neither.
	/// </summary>
	public static class FirewallRule
	{
		const string DescriptionPrefix = "ubacloud until=";

		static readonly long s_maxUnixSeconds = DateTimeOffset.MaxValue.ToUnixTimeSeconds();

		/// <summary>
		/// Rule name for a client address: <c>ubacloud-&lt;install&gt;-</c> and 10 hex digits of its SHA-1, legal on GCP and Azure.
		/// </summary>
		public static string Name(string install, string cidr)
			=> $"ubacloud-{install}-{Convert.ToHexStringLower(SHA1.HashData(Encoding.UTF8.GetBytes(cidr)))[..10]}";

		/// <summary>
		/// Regular expression (RE2 and .NET) that matches a whole rule name written by <see cref="Name"/>; unanchored.
		/// </summary>
		public static string NamePattern(string install) => $"ubacloud-{Regex.Escape(install)}-[0-9a-f]{{10}}";

		/// <summary>
		/// True when <paramref name="name"/> is a rule name of <paramref name="install"/>.
		/// </summary>
		public static bool IsOwnedName(string install, string? name)
			=> name != null && Regex.IsMatch(name, $"^{NamePattern(install)}$", RegexOptions.CultureInvariant);

		/// <summary>
		/// Description that carries the rule's expiry.
		/// </summary>
		public static string Describe(DateTimeOffset until)
			=> DescriptionPrefix + until.ToUnixTimeSeconds().ToString(CultureInfo.InvariantCulture);

		/// <summary>
		/// Reads the expiry from a description written by <see cref="Describe"/>; false for any other text.
		/// </summary>
		public static bool TryParseExpiry(string? description, out DateTimeOffset until)
		{
			until = default;
			if (description == null || !description.StartsWith(DescriptionPrefix, StringComparison.Ordinal)
				|| !Int64.TryParse(description.AsSpan(DescriptionPrefix.Length), NumberStyles.None, CultureInfo.InvariantCulture, out long seconds)
				|| seconds > s_maxUnixSeconds)
			{
				return false;
			}
			until = DateTimeOffset.FromUnixTimeSeconds(seconds);
			return true;
		}
	}
}
