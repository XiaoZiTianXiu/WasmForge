// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using EpicGames.UHT.Types;

namespace EpicGames.UHT.Utils
{
	/// <summary>
	/// Interface to link objects together in generated code by initialization expressions such as
	/// address-of or initializing encoded pointers for runtime linking
	/// </summary>
	public interface IUhtObjectLinker : IUhtSingletonNameProvider
	{
		/// <summary>
		/// Used by code generation to determine how a reference should be linked, i.e. by direct pointer or by encoded pointer requiring runtime fix up.
		/// </summary>
		/// <param name="obj"></param>
		/// <returns>True if the object should be linked as a cross-module reference</returns>
		public bool IsCrossModuleRef(UhtObject obj);

		/// <summary>
		/// 
		/// </summary>
		/// <param name="obj"></param>
		/// <returns></returns>
		public int GetModuleIndex(UhtModule obj);

		/// <summary>
		/// 
		/// </summary>
		/// <param name="obj"></param>
		/// <returns></returns>
		public int GetObjectIndex(UhtObject obj);
	}

	/// <summary>
	/// Extension methods for IUhtObjectLinker
	/// </summary>
	public static class UhtObjectLinkerExtensions
	{
		/// <summary>
		/// Returns a structure that will format a references to a given singleton name for an object.
		/// </summary>
		/// <param name="linker">Linker interface</param>
		/// <param name="obj">The object in question, can be null</param>
		/// <param name="type">The singleton type</param>
		/// <returns>The structure that will format the reference</returns>
		public static UhtSingletonRef GetSingletonRef(this IUhtObjectLinker linker, UhtObject? obj, UhtSingletonType type)
			=> new(linker, obj, type);

		/// <summary>
		/// Return a structure that will format a const init reference to a given singleton name for an object.
		/// </summary>
		/// <param name="linker">Linker interface</param>
		/// <param name="obj"></param>
		/// <returns>The structure that will format the reference</returns>
		public static UhtSingletonRef ConstInitSingletonRef(this IUhtObjectLinker linker, UhtObject? obj)
			=> linker.GetSingletonRef(obj, UhtSingletonType.ConstInit);
	}

	/// <summary>
	/// A structure that will format a references to a given singleton name for an object.
	/// </summary>
	/// <param name="Linker">The linker object used to query information about the singleton and object</param>
	/// <param name="Obj">The object in question, can be null</param>
	/// <param name="Type">The singleton type</param>
	public readonly record struct UhtSingletonRef(IUhtObjectLinker Linker, UhtObject? Obj, UhtSingletonType Type) : ISpanFormattable
	{
		/// <inheritdoc/>
		public string ToString(string? format, IFormatProvider? formatProvider) => $"{this}";

		/// <inheritdoc/>
		public bool TryFormat(Span<char> destination, out int charsWritten, ReadOnlySpan<char> format, IFormatProvider? provider)
		{
			if (Obj == null)
			{
				return destination.TryWrite($"nullptr", out charsWritten);
			}
			if (Type == UhtSingletonType.ConstInit && Linker.IsCrossModuleRef(Obj))
			{
				return destination.TryWrite($"UHT_LINK_{Obj.Module.ShortName}({Linker.GetModuleIndex(Obj.Module)}, {Linker.GetObjectIndex(Obj)}, &{Linker.GetSingletonName(Obj, Type)})", out charsWritten);
			}
			return destination.TryWrite($"&{Linker.GetSingletonName(Obj, Type)}", out charsWritten);
		}
	}
}
