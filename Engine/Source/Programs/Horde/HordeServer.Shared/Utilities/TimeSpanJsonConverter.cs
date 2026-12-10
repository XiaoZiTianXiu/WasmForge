// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Globalization;
using System.Text.Json;
using System.Text.Json.Serialization;

namespace HordeServer.Utilities
{
	/// <summary>
	/// Converter for <see cref="TimeSpan"/> types to Json
	/// </summary>
	public class TimeSpanJsonConverter : JsonConverter<TimeSpan>
	{
		/// <inheritdoc/>
		public override TimeSpan Read(ref Utf8JsonReader reader, Type typeToConvert, JsonSerializerOptions options)
		{
			string? str = reader.GetString();
			if (str == null)
			{
				throw new InvalidDataException("Unable to parse TimeSpan");
			}
			return TimeSpan.Parse(str, CultureInfo.CurrentCulture);
		}

		/// <inheritdoc/>
		public override void Write(Utf8JsonWriter writer, TimeSpan timeSpan, JsonSerializerOptions options)
		{
			writer.WriteStringValue(timeSpan.ToString("c"));
		}
	}
}
