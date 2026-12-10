// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.ComponentModel;
using EpicGames.Core;
using EpicGames.Serialization;

namespace EpicGames.Horde.Agents.Pools
{
	/// <summary>
	/// Identifier for a pool
	/// </summary>
	/// <param name="Id">Id to construct from</param>
	[LogValueType]
	[JsonSchemaString]
	[TypeConverter(typeof(StringIdTypeConverter<PoolId, PoolIdConverter>))]
	[StringIdConverter(typeof(PoolIdConverter))]
	[CbConverter(typeof(StringIdCbConverter<PoolId, PoolIdConverter>))]
	public readonly record struct PoolId(StringId Id)
	{
		/// <summary>
		/// Constructor
		/// </summary>
		public PoolId(string id) : this(new StringId(id))
		{
		}

		/// <inheritdoc cref="StringId.IsEmpty"/>
		public bool IsEmpty => Id.IsEmpty;

		/// <inheritdoc/>
		public override string ToString() => Id.ToString();
	}

	/// <summary>
	/// Converter to and from <see cref="StringId"/> instances.
	/// </summary>
	class PoolIdConverter : StringIdConverter<PoolId>
	{
		/// <inheritdoc/>
		public override PoolId FromStringId(StringId id) => new(id);

		/// <inheritdoc/>
		public override StringId ToStringId(PoolId value) => value.Id;
	}
}
