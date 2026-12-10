// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Buffers.Binary;
using System.Security.Cryptography;
using System.Text;
using EpicGames.Horde;
using EpicGames.Horde.Agents.Leases;
using EpicGames.Horde.Compute;

namespace UBACloud.Leases
{
	/// <summary>
	/// Agent secret, lease nonce, lease key and heartbeat MAC shared by broker and agent.
	/// The byte layout is specified in <c>UBACloud.Tests/TestData/lease-crypto-vectors.json</c>.
	/// </summary>
	public static class LeaseCrypto
	{
		/// <summary>
		/// Length of a lease nonce, as read by the helper's compute listener.
		/// </summary>
		public const int NonceLength = 64;

		const int SignedLength = 32;
		const int AttachByOffset = 12;
		const int ProtocolOffset = 20;
		const int FlagsOffset = 21;
		const int TenantOffset = 22;
		const int TenantLength = 10;

		const string SharedTenantKey = "shared";

		static readonly byte[] s_agentInfo = "agent"u8.ToArray();
		static readonly byte[] s_keyLabel = "aes"u8.ToArray();

		/// <summary>
		/// Derives the secret of one helper boot from the install's signing key.
		/// </summary>
		public static byte[] DeriveAgentSecret(ReadOnlySpan<byte> signingKey, string instanceId, Guid bootId)
		{
			Span<byte> agentKey = stackalloc byte[32];
			HKDF.DeriveKey(HashAlgorithmName.SHA256, signingKey, agentKey, ReadOnlySpan<byte>.Empty, s_agentInfo);
			using MemoryStream message = new MemoryStream();
			WriteField(message, instanceId);
			WriteField(message, FormatBootId(bootId));
			byte[] secret = HMACSHA256.HashData(agentKey, message.ToArray());
			CryptographicOperations.ZeroMemory(agentKey);
			return secret;
		}

		/// <summary>
		/// CAS partition key of a lease for <paramref name="user"/>: <c>"shared"</c>, or the token subject with <see cref="CasPartition.User"/>.
		/// </summary>
		public static string TenantKeyOf(CasPartition partition, string user)
			=> partition == CasPartition.User ? user : SharedTenantKey;

		/// <summary>
		/// Tenant id carried in the nonce for a CAS partition key, as lowercase hex.
		/// </summary>
		public static string TenantHexOf(string tenantKey) => Convert.ToHexStringLower(TenantIdOf(tenantKey));

		/// <summary>
		/// Compute protocol for a lease: the client's request, limited to what this build of Horde speaks.
		/// </summary>
		public static byte ClampProtocol(int requested) => (byte)Math.Clamp(requested, 0, (int)ComputeProtocol.Latest);

		/// <summary>
		/// Builds the 64-byte nonce UBT sends to the helper when it attaches to a lease.
		/// </summary>
		public static byte[] MakeNonce(ReadOnlySpan<byte> agentSecret, LeaseId leaseId, DateTimeOffset attachBy, byte protocol, string tenantKey)
		{
			byte[] nonce = new byte[NonceLength];
			leaseId.Id.ToByteArray(nonce.AsSpan(0, BinaryId.NumBytes));
			BinaryPrimitives.WriteInt64BigEndian(nonce.AsSpan(AttachByOffset), attachBy.ToUnixTimeSeconds());
			nonce[ProtocolOffset] = protocol;
			nonce[FlagsOffset] = 0;
			TenantIdOf(tenantKey).CopyTo(nonce.AsSpan(TenantOffset));
			HMACSHA256.HashData(agentSecret, nonce.AsSpan(0, SignedLength), nonce.AsSpan(SignedLength));
			return nonce;
		}

		/// <summary>
		/// Validates a nonce received by the helper: length, MAC, zero flags and <paramref name="now"/> not after its attach deadline.
		/// </summary>
		public static bool TryParseNonce(ReadOnlySpan<byte> agentSecret, ReadOnlySpan<byte> nonce, DateTimeOffset now, out LeaseId leaseId, out byte protocol, out string tenantHex)
		{
			leaseId = default;
			protocol = 0;
			tenantHex = String.Empty;
			if (nonce.Length != NonceLength)
			{
				return false;
			}

			Span<byte> mac = stackalloc byte[32];
			HMACSHA256.HashData(agentSecret, nonce[..SignedLength], mac);
			if (!CryptographicOperations.FixedTimeEquals(mac, nonce[SignedLength..]))
			{
				return false;
			}
			if (nonce[FlagsOffset] != 0 || now.ToUnixTimeSeconds() > BinaryPrimitives.ReadInt64BigEndian(nonce[AttachByOffset..]))
			{
				return false;
			}

			leaseId = new LeaseId(new BinaryId(nonce[..BinaryId.NumBytes]));
			protocol = nonce[ProtocolOffset];
			tenantHex = Convert.ToHexStringLower(nonce.Slice(TenantOffset, TenantLength));
			return true;
		}

		/// <summary>
		/// Derives the UBA session key of a lease from its nonce.
		/// </summary>
		public static byte[] DeriveKey(ReadOnlySpan<byte> agentSecret, ReadOnlySpan<byte> nonce)
		{
			byte[] message = new byte[s_keyLabel.Length + nonce.Length];
			s_keyLabel.CopyTo(message, 0);
			nonce.CopyTo(message.AsSpan(s_keyLabel.Length));
			return HMACSHA256.HashData(agentSecret, message);
		}

		/// <summary>
		/// MAC over one heartbeat, as lowercase hex.
		/// </summary>
		public static string HeartbeatMac(ReadOnlySpan<byte> agentSecret, string instanceId, Guid bootId, string state, string? leaseId, long unixTs)
		{
			using MemoryStream message = new MemoryStream();
			WriteField(message, instanceId);
			WriteField(message, FormatBootId(bootId));
			WriteField(message, state);
			WriteField(message, leaseId ?? String.Empty);
			Span<byte> ts = stackalloc byte[8];
			BinaryPrimitives.WriteInt64BigEndian(ts, unixTs);
			message.Write(ts);
			return Convert.ToHexStringLower(HMACSHA256.HashData(agentSecret, message.ToArray()));
		}

		static string FormatBootId(Guid bootId) => bootId.ToString("D");

		static ReadOnlySpan<byte> TenantIdOf(string tenantKey) => SHA256.HashData(Encoding.UTF8.GetBytes(tenantKey)).AsSpan(0, TenantLength);

		// Length prefixes keep ("ab","c") and ("a","bc") apart.
		static void WriteField(MemoryStream stream, string value)
		{
			byte[] bytes = Encoding.UTF8.GetBytes(value);
			Span<byte> length = stackalloc byte[4];
			BinaryPrimitives.WriteUInt32BigEndian(length, (uint)bytes.Length);
			stream.Write(length);
			stream.Write(bytes);
		}
	}
}
