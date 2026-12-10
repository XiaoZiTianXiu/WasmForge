// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Runtime.CompilerServices;
using System.Text.Json;
using EpicGames.Horde;
using EpicGames.Horde.Agents.Leases;
using EpicGames.Horde.Compute;
using Microsoft.VisualStudio.TestTools.UnitTesting;
using UBACloud.Leases;

namespace UBACloud.Tests.Leases
{
	[TestClass]
	public class LeaseCryptoTests
	{
		static readonly byte[] s_signingKey = Convert.FromHexString("000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f");
		static readonly Guid s_bootId = Guid.Parse("3f2504e0-4f89-41d3-9a0c-0305e82c3301");
		static readonly DateTimeOffset s_attachBy = DateTimeOffset.FromUnixTimeSeconds(1767225900);

		static string VectorsPath([CallerFilePath] string thisFile = "")
			=> Path.Combine(Path.GetDirectoryName(thisFile)!, "..", "TestData", "lease-crypto-vectors.json");

		static byte[] Secret() => LeaseCrypto.DeriveAgentSecret(s_signingKey, "h1", s_bootId);

		static LeaseId NewLeaseId() => new LeaseId(new BinaryId(System.Security.Cryptography.RandomNumberGenerator.GetBytes(BinaryId.NumBytes)));

		[TestMethod]
		public void Vectors_match_on_derive_and_parse()
		{
			using JsonDocument doc = JsonDocument.Parse(File.ReadAllText(VectorsPath()));
			int count = 0;
			foreach (JsonElement v in doc.RootElement.GetProperty("vectors").EnumerateArray())
			{
				byte[] signingKey = Convert.FromHexString(v.GetProperty("signingKey").GetString()!);
				string instanceId = v.GetProperty("instanceId").GetString()!;
				Guid bootId = Guid.Parse(v.GetProperty("bootId").GetString()!);
				LeaseId leaseId = new LeaseId(new BinaryId(Convert.FromHexString(v.GetProperty("leaseId").GetString()!)));
				DateTimeOffset attachBy = DateTimeOffset.FromUnixTimeSeconds(v.GetProperty("attachBy").GetInt64());
				byte protocol = v.GetProperty("protocol").GetByte();
				string tenantKey = v.GetProperty("tenantKey").GetString()!;

				byte[] secret = LeaseCrypto.DeriveAgentSecret(signingKey, instanceId, bootId);
				Assert.AreEqual(v.GetProperty("agentSecret").GetString(), Convert.ToHexStringLower(secret));

				byte[] nonce = LeaseCrypto.MakeNonce(secret, leaseId, attachBy, protocol, tenantKey);
				Assert.AreEqual(v.GetProperty("nonce").GetString(), Convert.ToHexStringLower(nonce));
				Assert.AreEqual(v.GetProperty("key").GetString(), Convert.ToHexStringLower(LeaseCrypto.DeriveKey(secret, nonce)));

				Assert.IsTrue(LeaseCrypto.TryParseNonce(secret, nonce, attachBy, out LeaseId parsedId, out byte parsedProtocol, out string tenantHex));
				Assert.AreEqual(leaseId, parsedId);
				Assert.AreEqual(protocol, parsedProtocol);
				Assert.AreEqual(v.GetProperty("tenantHex").GetString(), tenantHex);

				JsonElement hbLease = v.GetProperty("hbLeaseId");
				string mac = LeaseCrypto.HeartbeatMac(secret, instanceId, bootId, v.GetProperty("hbState").GetString()!,
					hbLease.ValueKind == JsonValueKind.Null ? null : hbLease.GetString(), v.GetProperty("hbTs").GetInt64());
				Assert.AreEqual(v.GetProperty("heartbeatMac").GetString(), mac);
				count++;
			}
			Assert.AreEqual(2, count);
		}

		[TestMethod]
		public void Tampered_nonce_is_rejected()
		{
			byte[] secret = Secret();
			byte[] nonce = LeaseCrypto.MakeNonce(secret, NewLeaseId(), s_attachBy, 2, "shared");
			for (int i = 0; i < nonce.Length; i++)
			{
				byte[] copy = (byte[])nonce.Clone();
				copy[i] ^= 0x01;
				Assert.IsFalse(LeaseCrypto.TryParseNonce(secret, copy, s_attachBy, out _, out _, out _), $"byte {i}");
			}
			Assert.IsFalse(LeaseCrypto.TryParseNonce(secret, nonce.AsSpan(0, 63), s_attachBy, out _, out _, out _));
			byte[] otherSecret = LeaseCrypto.DeriveAgentSecret(s_signingKey, "h2", s_bootId);
			Assert.IsFalse(LeaseCrypto.TryParseNonce(otherSecret, nonce, s_attachBy, out _, out _, out _));
		}

		[TestMethod]
		public void Expired_nonce_is_rejected()
		{
			byte[] secret = Secret();
			byte[] nonce = LeaseCrypto.MakeNonce(secret, NewLeaseId(), s_attachBy, 2, "shared");

			Assert.IsTrue(LeaseCrypto.TryParseNonce(secret, nonce, s_attachBy, out _, out _, out _));
			Assert.IsFalse(LeaseCrypto.TryParseNonce(secret, nonce, s_attachBy.AddSeconds(1), out _, out _, out _));
		}

		[TestMethod]
		public void Nonzero_flags_rejected()
		{
			byte[] secret = Secret();
			byte[] nonce = LeaseCrypto.MakeNonce(secret, NewLeaseId(), s_attachBy, 2, "shared");
			nonce[21] = 1;
			// Re-sign so only the flags byte makes it invalid.
			System.Security.Cryptography.HMACSHA256.HashData(secret, nonce.AsSpan(0, 32)).CopyTo(nonce.AsSpan(32));

			Assert.IsFalse(LeaseCrypto.TryParseNonce(secret, nonce, s_attachBy, out _, out _, out _));
		}

		[TestMethod]
		public void Shifted_instance_and_boot_ids_give_different_secrets()
		{
			Guid bootA = Guid.Parse("00000000-0000-4000-8000-000000000001");
			Guid bootB = Guid.Parse("00000000-0000-4000-8000-000000000002");

			CollectionAssert.AreNotEqual(LeaseCrypto.DeriveAgentSecret(s_signingKey, "h1", bootA), LeaseCrypto.DeriveAgentSecret(s_signingKey, "h1", bootB));
			CollectionAssert.AreNotEqual(LeaseCrypto.DeriveAgentSecret(s_signingKey, "h1", bootA), LeaseCrypto.DeriveAgentSecret(s_signingKey, "h2", bootA));
			CollectionAssert.AreNotEqual(LeaseCrypto.DeriveAgentSecret(s_signingKey, "h", bootA), LeaseCrypto.DeriveAgentSecret(s_signingKey, "h1", bootA));
		}

		[TestMethod]
		public void Tenant_key_follows_partition_and_nonce_carries_its_hex()
		{
			byte[] secret = Secret();

			Assert.AreEqual("shared", LeaseCrypto.TenantKeyOf(CasPartition.Shared, "alice"));
			Assert.AreEqual("alice", LeaseCrypto.TenantKeyOf(CasPartition.User, "alice"));
			foreach (string tenantKey in new[] { "shared", "alice" })
			{
				byte[] nonce = LeaseCrypto.MakeNonce(secret, NewLeaseId(), s_attachBy, 2, tenantKey);
				Assert.IsTrue(LeaseCrypto.TryParseNonce(secret, nonce, s_attachBy, out _, out _, out string tenantHex));
				Assert.AreEqual(LeaseCrypto.TenantHexOf(tenantKey), tenantHex);
			}
		}

		[TestMethod]
		public void Protocol_clamps_to_horde_latest()
		{
			Assert.AreEqual((byte)ComputeProtocol.Latest, LeaseCrypto.ClampProtocol(9));
			Assert.AreEqual((byte)ComputeProtocol.Latest, LeaseCrypto.ClampProtocol((int)ComputeProtocol.Latest));
			Assert.AreEqual((byte)0, LeaseCrypto.ClampProtocol(-1));
		}

		[TestMethod]
		public void Two_leases_get_distinct_nonce_and_key()
		{
			byte[] secret = Secret();
			byte[] a = LeaseCrypto.MakeNonce(secret, NewLeaseId(), s_attachBy, 2, "shared");
			byte[] b = LeaseCrypto.MakeNonce(secret, NewLeaseId(), s_attachBy, 2, "shared");

			Assert.HasCount(64, a);
			CollectionAssert.AreNotEqual(a, b);
			CollectionAssert.AreNotEqual(LeaseCrypto.DeriveKey(secret, a), LeaseCrypto.DeriveKey(secret, b));
		}
	}
}
