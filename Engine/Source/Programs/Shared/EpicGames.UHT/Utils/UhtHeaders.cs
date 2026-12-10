// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Collections.Generic;
using System.Text;
using EpicGames.UHT.Types;

namespace EpicGames.UHT.Utils
{

	/// <summary>
	/// Collection of information about required include files
	/// </summary>
	public class UhtHeaders
	{

		/// <summary>
		/// Number of exported classes
		/// </summary>
		public int ClassCount { get; set; } = 0;

		/// <summary>
		/// Number of exported enums
		/// </summary>
		public int EnumCount { get; set; } = 0;

		/// <summary>
		/// Number of exported partials
		/// </summary>
		public int PartialCount { get; set; } = 0;

		/// <summary>
		/// Number of exported script structs
		/// </summary>
		public int ScriptStructCount { get; set; } = 0;

		/// <summary>
		/// If true, the header contains exported verse classes
		/// </summary>
		public bool HasVerseClass { get; set; } = false;

		/// <summary>
		/// If true, the header contains exported verse enumerations
		/// </summary>
		public bool HasVerseEnum { get; set; } = false;

		/// <summary>
		/// If true, the header contains exported verse script structs
		/// </summary>
		public bool HasVerseScriptStruct { get; set; } = false;

		/// <summary>
		/// If true, RigVM headers are required
		/// </summary>
		public bool RigVM { get; set; } = false;

		/// <summary>
		/// If true, the ArchiveUObjectFromStructuredArchive.h is required
		/// </summary>
		public bool ArchiveSerializer { get; set; } = false;

		/// <summary>
		/// If true, the StructuredArchive.h is required
		/// </summary>
		public bool StructuredArchiveSerializer { get; set; } = false;

		/// <summary>
		/// If true, PushModelMacros.h is required
		/// </summary>
		public bool PushModel { get; set; } = false;

		/// <summary>
		/// If true, FastArraySerializerImplementation.h is required
		/// </summary>
		public bool FastArray { get; set; } = false;

		/// <summary>
		/// If true, CoreNet.h is required
		/// </summary>
		public bool CoreNet { get; set; } = false;

		/// <summary>
		/// If true, the header contains a verse type.  Code generation includes are required
		/// </summary>
		public bool VerseCodeGen { get; set; } = false;

		/// <summary>
		/// If true, VerseField.h is required. This defines TVal
		/// </summary>
		public bool VerseField { get; set; } = false;

		/// <summary>
		/// If true, VersePointer.h is required. This defines TPtr
		/// </summary>
		public bool VersePointer { get; set; } = false;

		/// <summary>
		/// If true, VerseTask.h is required
		/// </summary>
		public bool VerseTask { get; set; } = false;

		/// <summary>
		/// If true, VerseCoroutine.h is required
		/// </summary>
		public bool VerseCoroutine { get; set; } = false;

		/// <summary>
		/// If true, VerseClassProperty.h is required
		/// </summary>
		public bool VerseClassProperty { get; set; } = false;

		/// <summary>
		/// If true, VerseStringProperty.h is required
		/// </summary>
		public bool VerseStringProperty { get; set; } = false;

		/// <summary>
		/// If true, VerseValueProperty.h is required 
		/// </summary>
		public bool VerseValueProperty { get; set; } = false;

		/// <summary>
		/// Collection of referenced headers
		/// </summary>
		public HashSet<UhtHeaderFile> ReferencedHeaders { get; } = [];
	}

	internal static class UhtHeadersExtensions
	{

		/// <summary>
		/// Append the list of includes to the builder
		/// </summary>
		/// <param name="builder">Destination builder</param>
		/// <param name="includes">List of includes in add</param>
		/// <param name="excludeInclude">If specified, exclude this include.  This is used in header files to avoid including ourselves.  (i.e. VerseTask.h)</param>
		/// <returns>Builder</returns>
		public static StringBuilder AppendIncludes(this StringBuilder builder, IEnumerable<string> includes, string? excludeInclude)
		{
			foreach (string include in includes)
			{
				if (excludeInclude == null || !include.Equals(excludeInclude, System.StringComparison.OrdinalIgnoreCase))
				{
					builder.AppendInclude(include);
				}
			}
			return builder;
		}

		/// <summary>
		/// Append the include statement for the given include
		/// </summary>
		/// <param name="builder">Destination builder</param>
		/// <param name="include">Include to be included</param>
		/// <returns>Builder</returns>
		public static StringBuilder AppendInclude(this StringBuilder builder, string include)
		{
			return builder.Append($"#include \"{include}\"\r\n");
		}
	}
}
