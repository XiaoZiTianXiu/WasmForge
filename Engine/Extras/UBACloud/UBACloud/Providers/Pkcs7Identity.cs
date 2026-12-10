// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Security.Cryptography;
using System.Security.Cryptography.Pkcs;
using System.Security.Cryptography.X509Certificates;

namespace UBACloud.Providers
{
	/// <summary>
	/// Verifies cloud-signed PKCS7 identity documents (AWS <c>rsa2048</c>, Azure attested data).
	/// </summary>
	public static class Pkcs7Identity
	{
		/// <summary>
		/// Decodes a base64 PKCS7 with attached content and returns the content when every signature verifies against one of
		/// <paramref name="trustedCerts"/>, otherwise null. A document embedding any other certificate is refused.
		/// </summary>
		public static byte[]? Verify(string base64, X509Certificate2Collection trustedCerts)
		{
			try
			{
				SignedCms cms = new SignedCms();
				cms.Decode(Convert.FromBase64String(base64));
				if (cms.Detached || cms.SignerInfos.Count == 0)
				{
					return null;
				}
				// CheckSignature also picks signer certificates from the document, so a pinned signer must not be able to bring its own.
				if (cms.Certificates.Cast<X509Certificate2>().Any(embedded => !trustedCerts.Cast<X509Certificate2>().Any(trusted => trusted.RawData.AsSpan().SequenceEqual(embedded.RawData))))
				{
					return null;
				}
				cms.CheckSignature(trustedCerts, verifySignatureOnly: true);
				return cms.ContentInfo.Content;
			}
			catch (Exception ex) when (ex is FormatException or CryptographicException)
			{
				return null;
			}
		}

		/// <summary>
		/// Decodes a base64 PKCS7 with attached content and embedded signer certificates; returns the content and the signers when
		/// every signature verifies and every signer chains to <paramref name="roots"/> (the system roots when empty) at
		/// <paramref name="at"/>, with <paramref name="intermediates"/> as extra chain elements. Otherwise null.
		/// </summary>
		public static (byte[] Content, IReadOnlyList<X509Certificate2> Signers)? VerifyChain(string base64, X509Certificate2Collection roots, X509Certificate2Collection intermediates, DateTimeOffset at)
		{
			try
			{
				SignedCms cms = new SignedCms();
				cms.Decode(Convert.FromBase64String(base64));
				if (cms.Detached || cms.SignerInfos.Count == 0)
				{
					return null;
				}
				cms.CheckSignature(verifySignatureOnly: true);

				List<X509Certificate2> signers = new List<X509Certificate2>();
				foreach (SignerInfo signer in cms.SignerInfos)
				{
					if (signer.Certificate == null)
					{
						return null;
					}
					using X509Chain chain = new X509Chain();
					chain.ChainPolicy.VerificationTime = at.UtcDateTime;
					chain.ChainPolicy.RevocationMode = X509RevocationMode.NoCheck;
					chain.ChainPolicy.ExtraStore.AddRange(intermediates);
					chain.ChainPolicy.ExtraStore.AddRange(cms.Certificates);
					if (roots.Count > 0)
					{
						chain.ChainPolicy.TrustMode = X509ChainTrustMode.CustomRootTrust;
						chain.ChainPolicy.CustomTrustStore.AddRange(roots);
					}
					if (!chain.Build(signer.Certificate))
					{
						return null;
					}
					signers.Add(signer.Certificate);
				}
				return (cms.ContentInfo.Content, signers);
			}
			catch (Exception ex) when (ex is FormatException or CryptographicException)
			{
				return null;
			}
		}
	}
}
