// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;

namespace EpicGames.IoStore
{
	/// <summary>
	/// A C# representation of the bulkdata flags enum EBulkDataFlags which is declared in
	/// Engine\Source\Runtime\CoreUObject\Public\Serialization\BulkData.h
	/// </summary>
	[Flags]
	[System.Diagnostics.CodeAnalysis.SuppressMessage("Design", "CA1028:Enum Storage should be Int32", Justification = "Interop: Match the original cpp enum")]
	public enum BulkDataFlags : uint
	{
		None							= 0,
		PayloadAtEndOfFile				= 1u << 0,
		SerializeCompressedZLIB			= 1u << 1,
		ForceSingleElementSerialization = 1u << 2,
		SingleUse						= 1u << 3,
		ForceInlinePayload				= 1u << 6,
		PayloadInSeparateFile			= 1u << 8,
		ForceNOTInlinePayload			= 1u << 10,
		OptionalPayload					= 1u << 11,
		MemoryMappedPayload				= 1u << 12,
		Size64Bit						= 1u << 13,
		DuplicateNonOptionalPayload		= 1u << 14,
		NoOffsetFixUp					= 1u << 16,
		WorkspaceDomainPayload			= 1u << 17,
		LazyLoadable					= 1u << 18,
		AlwaysAllowDiscard				= 1u << 28,
		DataIsMemoryMapped				= 1u << 30,
		UsesIoDispatcher				= 1u << 31,
	}
}