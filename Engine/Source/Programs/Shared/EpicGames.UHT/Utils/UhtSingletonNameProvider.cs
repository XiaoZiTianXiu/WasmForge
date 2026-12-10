// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Runtime.CompilerServices;
using EpicGames.UHT.Types;

namespace EpicGames.UHT.Utils
{
	/// <summary>
	/// Type of singleton to retrieve a name or declaration for
	/// </summary>
	public enum UhtSingletonType
	{
		/// <summary>
		/// Function that returns a fully constructed object - the distinction between this and Unregistered is only important for classes.
		/// </summary>
		Registered = 0,

		/// <summary>
		/// Function that returns a partially constructed object
		/// </summary>
		Unregistered = 1,

		/// <summary>
		/// Constinit variable (C++20 feature)
		/// </summary>
		ConstInit = 2,

		/// <summary>
		/// Struct containing initialization data for the object 
		/// </summary>
		Statics = 3,
	}

	/// <summary>
	/// Helper extensions for UhtSingletonType
	/// </summary>
	public static class UhtSingletonTypeExtensions
	{

		/// <summary>
		/// Convert a singleton type to a singleton flag
		/// </summary>
		/// <param name="type">Type to be converted</param>
		/// <returns>The singleton flag</returns>
		public static UhtSingletonTypeFlag ToFlag(this UhtSingletonType type)
		{
			return (UhtSingletonTypeFlag)(1 << (int)type);
		}
	}

	/// <summary>
	/// Mirror of UhtSingletonType as flags for storing sets of singleton types
	/// </summary>
	[Flags]
	public enum UhtSingletonTypeFlag
	{
		/// <summary>
		/// Flag matching nothing
		/// </summary>
		None = 0,

		/// <summary>
		/// Flag for UhtSingletonType.Registered
		/// </summary>
		Registered = 1 << UhtSingletonType.Registered,

		/// <summary>
		/// Flag for UhtSingletonType.Unregistered
		/// </summary>
		Unregistered = 1 << UhtSingletonType.Unregistered,

		/// <summary>
		/// Flag for UhtSingletonType.ConstInit
		/// </summary>
		ConstInit = 1 << UhtSingletonType.ConstInit,

		/// <summary>
		/// Flag for UhtSingletonType.Statics
		/// </summary>
		Statics = 1 << UhtSingletonType.Statics,
	}

	/// <summary>
	/// Collection of helper methods for singleton type flags
	/// </summary>
	public static class UhtSingletonTypeFlagExtensions
	{

		/// <summary>
		/// Convert a single flag to a singleton type
		/// </summary>
		/// <param name="flag">The singleton flag to be converted.  One and only one flag must be set.</param>
		/// <returns>The type associated with the flag</returns>
		public static UhtSingletonType ToType(this UhtSingletonTypeFlag flag) => flag switch
		{
			UhtSingletonTypeFlag.Registered => UhtSingletonType.Registered,
			UhtSingletonTypeFlag.Unregistered => UhtSingletonType.Unregistered,
			UhtSingletonTypeFlag.ConstInit => UhtSingletonType.ConstInit,
			UhtSingletonTypeFlag.Statics => UhtSingletonType.Statics,
			_ => throw new UhtIceException("flag should be single valued")
		};
	}

	/// <summary>
	/// Interface to provide singleton names during code generation. 
	/// </summary>
	public interface IUhtSingletonNameProvider
	{
		/// <summary>
		/// Return the singleton name for the given object
		/// </summary>
		/// <param name="obj">Object in question - may be a struct, function, class etc or a package</param>
		/// <param name="type">Type of declaration to get</param>
		/// <returns>Singleton function name</returns>
		public string GetSingletonName(UhtObject? obj, UhtSingletonType type);
	}
}
