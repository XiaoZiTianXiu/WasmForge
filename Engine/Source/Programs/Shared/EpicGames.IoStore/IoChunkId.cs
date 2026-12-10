// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Serialization;
using System;
using System.Buffers.Binary;
using System.Diagnostics.CodeAnalysis;
using System.Linq;

namespace EpicGames.IoStore
{
	[SuppressMessage("Design", "CA1028:Enum Storage should be Int32", Justification = "Interop: Match the original cpp enum")]
	public enum IoChunkType : byte
	{
		Invalid					= 0,
		ExportBundleData		= 1,
		BulkData				= 2,
		OptionalBulkData		= 3,
		MemoryMappedBulkData	= 4,
		ScriptObjects			= 5,
		ContainerHeader			= 6,
		ExternalFile			= 7,
		ShaderCodeLibrary		= 8,
		ShaderCode				= 9,
		PackageStoreEntry		= 10,
		DerivedData				= 11,
		EditorDerivedData		= 12,
		PackageResource			= 13,

		MAX = PackageResource
	};

	public record BulkDataIoChunkId(PackageId PackageId, bool MultiOutputIndexEnabled, BulkDataCookedIndex BulkDataCookedIndex, IoChunkType IoChunkType)
	{

	}

	public record PackageDataChunkId(PackageId PackageId)
	{

	}

	/// <summary>
	/// 
	/// </summary>
	public sealed class IoChunkId
	{
		public IoChunkId()
		{

		}

		public IoChunkId(CbObjectId objectId)
		{
			if (objectId == CbObjectId.Zero)
			{
				return;
			}

			Byte[] dataArray = objectId.ToByteArray();
			if (dataArray.Length != 12)
			{
				throw new ArgumentException("Invalid object ID", nameof(objectId));
			}

			Data = dataArray;
		}

		public IoChunkId(CbField field)
			: this(field.AsObjectId())
		{

		}

		private IoChunkId(Byte[] data)
		{
			if (data.Length != 12)
			{
				throw new ArgumentException("Invalid chunk ID data", nameof(data));
			}

			Data = data;
		}

		/// <summary>
		/// Creates a package data I/O chunk ID for the specified package ID.
		/// </summary>
		public static IoChunkId CreatePackageDataChunkId(PackageId packageId)
		{
			Byte[] data = new Byte[12];
			BinaryPrimitives.WriteUInt64LittleEndian(data, packageId.Value);
			data[11] = (byte)IoChunkType.ExportBundleData;
			return new IoChunkId(data);
		}

		/// <summary>
		/// Creates an I/O chunk ID that references a bulk data chunk.
		/// </summary>
		/// <param name="chunkId">The package ID.</param>
		/// <param name="multiOutputIndexEnabled">Whether the multi-output index is enabled.</param>
		/// <param name="chunkGroup">The bulk data cooked index.</param>
		/// <param name="ioChunkType">The chunk type. Must be a bulk data type.</param>
		public static IoChunkId CreateBulkDataIoChunkId(ulong chunkId, bool multiOutputIndexEnabled, byte chunkGroup, IoChunkType ioChunkType)
		{
			Byte[] data = new Byte[12];
			BinaryPrimitives.WriteUInt64LittleEndian(data, chunkId);
			data[9] = multiOutputIndexEnabled ? (byte)1 : (byte)0;
			data[10] = chunkGroup;
			data[11] = (byte)ioChunkType;
			return new IoChunkId(data);
		}

		/// <summary>
		/// Creates an I/O chunk ID from a 24-character hexadecimal string.
		/// </summary>
		/// <returns>The corresponding I/O chunk ID, or an invalid ID if the input is not in the correct format.</returns>
		public static IoChunkId FromString(string hex)
		{
			if (hex == null || hex.Length != 24)
			{
				return new IoChunkId();
			}
			try
			{
				return new IoChunkId(Convert.FromHexString(hex));
			}
			catch (FormatException)
			{
				return new IoChunkId();
			}
		}

		[MemberNotNullWhen(true, nameof(Data))]
		public bool IsValid()
		{
			return Data != null && Data.Any(b => b != 0);
		}

		/// <summary>
		/// Returns the chunk ID as a 24-character uppercase hexadecimal string.
		/// </summary>
		public override string ToString()
		{
			return Data != null ? Convert.ToHexString(Data).ToUpperInvariant() : new string('0', 24);
		}

		public BulkDataIoChunkId AsBulkData => new BulkDataIoChunkId(PackageId, MultiOutputIndexEnabled, BulkDataCookedIndex, IoChunkType);

		public PackageDataChunkId AsPackage => new PackageDataChunkId(PackageId);

		public CbObjectId AsObjectId =>
			IsValid()
				? new CbObjectId(Data)
				: CbObjectId.Zero;

		private PackageId PackageId =>
			IsValid()
				? new PackageId(BitConverter.ToUInt64(Data, 0))
				: new PackageId();

		private bool MultiOutputIndexEnabled => IsValid() && (Data[9] & 0x01) != 0;

		private BulkDataCookedIndex BulkDataCookedIndex =>
			IsValid()
				? new BulkDataCookedIndex(Data[10])
				: new BulkDataCookedIndex((byte)0);

		private IoChunkType IoChunkType =>
			IsValid() && Data[11] <= (byte)IoChunkType.MAX
				? (IoChunkType)Data[11]
				: IoChunkType.Invalid;

		private readonly Byte[]? Data;
	}
}
