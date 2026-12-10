// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using EpicGames.UHT.Types;
using EpicGames.UHT.Utils;

namespace EpicGames.UHT.Exporters.CodeGen
{

	#region Expression structs

	/// <summary>
	/// Utility class for simple expressions such as variable names derived from a type name.
	/// Intended to be used as a return type from factory methods with a more explicit name, e.g. ModuleLinkableObjects
	/// </summary>
	/// <param name="Prefix">Optional prefix e.g. Z_SomeCategory_</param>
	/// <param name="Unique">The part of the string derived from the type/object</param>
	/// <param name="Suffix">Optional suffix if any, e.g. ()</param>
	internal readonly record struct SimpleExpression(string? Prefix, string Unique, string? Suffix = null) : ISpanFormattable
	{
		public string ToString(string? format, IFormatProvider? formatProvider) => $"{this}";

		public bool TryFormat(Span<char> destination, out int charsWritten, ReadOnlySpan<char> format, IFormatProvider? provider)
			=> destination.TryWrite($"{Prefix}{Unique}{Suffix}", out charsWritten);
	}

	#endregion
}
