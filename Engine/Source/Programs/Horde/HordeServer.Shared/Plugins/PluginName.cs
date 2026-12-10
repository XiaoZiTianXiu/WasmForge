// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.ComponentModel;
using EpicGames.Core;
using EpicGames.Horde;

namespace HordeServer.Plugins
{
	/// <summary>
	/// Name of a plugin
	/// </summary>
	/// <param name="Id"></param>
	[LogValueType]
	[JsonSchemaString]
	[TypeConverter(typeof(StringIdTypeConverter<PluginName, PluginNameStringIdConverter>))]
	[StringIdConverter(typeof(PluginNameStringIdConverter))]
	public record struct PluginName(StringId Id)
	{
		/// <summary>
		/// Constructor
		/// </summary>
		/// <param name="name"></param>
		public PluginName(string name)
			: this(new StringId(name))
		{ }

		/// <inheritdoc/>
		public override string ToString() => Id.ToString();
	}

	/// <summary>
	/// Converter from PluginName objects to regular StringId types
	/// </summary>
	class PluginNameStringIdConverter : StringIdConverter<PluginName>
	{
		/// <inheritdoc/>
		public override PluginName FromStringId(StringId id)
			=> new PluginName(id);

		/// <inheritdoc/>
		public override StringId ToStringId(PluginName value)
			=> value.Id;
	}
}
