// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;
using System.Linq;
using EpicGames.Core;
using EpicGames.UHT.Types;

namespace EpicGames.UHT.Utils;

/// <summary>
/// Resolves a target's type deny list against the code the generator registers.
///
/// The generator (UhtHeaderCodeGeneratorCppFile) leaves a listed enum, native script struct or non-intrinsic class unregistered,
/// by name. Registered code that constructs such a type would reach an object that never registers, and start-up fails. The
/// resolver therefore keeps every listed type that registered code reaches. Its invariants:
/// 1. Roots are everything the generator registers, from the two lists it registers from: every header's exported fields
///    (AppendExportedField: types, partials and delegate signatures at any depth) and every header's package
///    singletons (the package's SingletonFuncArray: delegate signatures and no-export structs), except the deniable kinds whose
///    name is listed.
/// 2. The walk visits objects, not names. The generator decides by name, so keeping a name keeps every deniable exported type
///    with that name, and each of them becomes a root.
/// 3. Edges are what a registered object's generated registration constructs, for every struct kind alike (class, script struct,
///    partial, function): its super, its bases, its properties (through UhtProperty.CollectReferences) and its child functions
///    (all of them for a partial, which generates them without the keep list; the ones that keep their reflection data
///    otherwise) and child partials. A class adds its within class, Verse interfaces and sparse data structs; a partial its
///    owner class; a function its registration outer.
/// 4. Every referenced object is mapped to what registers it before the name test: a function to the type that declares it, a
///    partial to its owner class, a native IInterface to its UInterface class.
/// 5. The result does not depend on define scopes: every reference counts, whatever #if block it is in, because the
///    configurations of a target share one generated-code folder. Like the list itself, it depends on the modules UHT parses
///    for the target.
/// </summary>
public static class UhtTypeDenyListResolver
{
	/// <summary>
	/// Resolves a deny list
	/// </summary>
	/// <param name="session">The session whose headers have been parsed and whose references have been collected</param>
	/// <param name="denyList">The names read from the target's list</param>
	/// <param name="keepsReflectionData">Whether a class function keeps its reflection data (the target's function keep list)</param>
	/// <returns>The denied names and the listed names that stay registered</returns>
	public static UhtTypeDenyListResolution Resolve(UhtSession session, IReadOnlySet<string> denyList, Func<UhtFunction, bool> keepsReflectionData)
	{
		Dictionary<string, List<UhtType>> deniableByName = new(StringComparer.Ordinal);
		Walker walker = new(denyList, deniableByName, keepsReflectionData, session);
		HashSet<UhtField> roots = [];
		foreach (UhtHeaderFile headerFile in session.HeaderFiles)
		{
			foreach (UhtField field in headerFile.References.ExportTypes.Concat(headerFile.References.Singletons))
			{
				if (!roots.Add(field))
				{
					continue;
				}
				if (IsDeniableType(field) && denyList.Contains(field.SourceName))
				{
					if (!deniableByName.TryGetValue(field.SourceName, out List<UhtType>? types))
					{
						types = [];
						deniableByName.Add(field.SourceName, types);
					}
					types.Add(field);
				}
				else
				{
					walker.Enqueue(field);
				}
			}
		}
		walker.Run();

		HashSet<string> denied = new(denyList, StringComparer.Ordinal);
		denied.ExceptWith(walker.Kept.Keys);
		List<(string Type, string Field)> kept = [.. walker.Kept.OrderBy(x => x.Key, StringComparer.Ordinal).Select(x => (x.Key, x.Value))];
		return new UhtTypeDenyListResolution(denied, kept);
	}

	/// <summary>
	/// Whether the generator can leave a type unregistered for the deny list: the kinds AppendExportedField checks by name (an enum,
	/// a native script struct, a class that is not intrinsic)
	/// </summary>
	/// <param name="type">An exported field</param>
	/// <returns>True when the deny list can leave the type unregistered</returns>
	public static bool IsDeniableType(UhtType type) => type switch
	{
		UhtEnum => true,
		UhtScriptStruct scriptStruct => scriptStruct.ScriptStructFlags.HasAnyFlags(EStructFlags.Native),
		UhtClass classObj => !classObj.ClassFlags.HasAnyFlags(EClassFlags.Intrinsic),
		_ => false,
	};

	/// <summary>
	/// The object whose registration constructs a referenced object (invariant 4)
	/// </summary>
	/// <param name="obj">The referenced object</param>
	/// <returns>The registering class, struct or enum, or null for an object that is not one (a package)</returns>
	internal static UhtObject? RegisteredBy(UhtObject obj)
	{
		UhtObject current = obj;
		while (current is UhtFunction && current.Outer is UhtObject outerObj)
		{
			current = outerObj;
		}
		return current switch
		{
			UhtPartial partial => partial.OwnerClass,
			UhtClass classObj => classObj.SelfOrInterface,
			UhtScriptStruct or UhtEnum => current,
			_ => null,
		};
	}

	/// <summary>
	/// The walk over registration edges, and the collector that receives the references of properties
	/// </summary>
	private sealed class Walker(IReadOnlySet<string> denyList, Dictionary<string, List<UhtType>> deniableByName, Func<UhtFunction, bool> keepsReflectionData, UhtSession session) : IUhtReferenceCollector
	{
		private readonly Queue<UhtType> _pending = new();
		private readonly HashSet<UhtType> _visited = [];
		private UhtType? _referencer = null;

		/// <summary>Listed names that stay registered, with the field that first referenced each</summary>
		public Dictionary<string, string> Kept { get; } = new(StringComparer.Ordinal);

		/// <summary>
		/// Queues a registered object for the walk
		/// </summary>
		/// <param name="type">The object</param>
		public void Enqueue(UhtType type)
		{
			if (_visited.Add(type))
			{
				_pending.Enqueue(type);
			}
		}

		/// <summary>
		/// Walks until no registered object is left
		/// </summary>
		public void Run()
		{
			while (_pending.TryDequeue(out UhtType? type))
			{
				CollectEdges(type);
			}
		}

		/// <summary>
		/// Follows the registration edges of one registered object (invariant 3)
		/// </summary>
		/// <param name="type">The registered object</param>
		private void CollectEdges(UhtType type)
		{
			if (type is not UhtStruct structObj || (type is UhtClass intrinsic && intrinsic.ClassFlags.HasAnyFlags(EClassFlags.Intrinsic)))
			{
				return;
			}
			_referencer = type;
			AddObjectReference(structObj.Super, UhtSingletonType.Registered);
			foreach (UhtStruct baseObj in structObj.Bases)
			{
				AddObjectReference(baseObj, UhtSingletonType.Unregistered);
			}
			switch (type)
			{
				case UhtClass classObj:
					AddObjectReference(classObj.ClassWithin, UhtSingletonType.Registered);
					foreach (UhtClass verseInterface in classObj.FlattenedVerseInterfaces)
					{
						AddObjectReference(verseInterface, UhtSingletonType.Unregistered);
					}
					foreach (string sparseDataType in classObj.SparseClassDataTypes)
					{
						AddObjectReference(session.FindType(null, UhtFindOptions.EngineName | UhtFindOptions.ScriptStruct, sparseDataType) as UhtScriptStruct, UhtSingletonType.Registered);
					}
					break;
				case UhtPartial partial:
					AddObjectReference(partial.OwnerClass, UhtSingletonType.Registered);
					break;
				case UhtFunction function:
					AddObjectReference(function.Outer as UhtObject, UhtSingletonType.Registered);
					break;
			}
			foreach (UhtType child in type.Children)
			{
				switch (child)
				{
					case UhtProperty property:
						_referencer = property;
						property.CollectReferences(this);
						break;
					case UhtFunction function when type is UhtPartial || keepsReflectionData(function):
						Enqueue(function);
						break;
					case UhtPartial childPartial:
						Enqueue(childPartial);
						break;
				}
			}
		}

		/// <inheritdoc/>
		public void AddObjectReference(UhtObject? obj, UhtSingletonType type)
		{
			if (obj == null || type == UhtSingletonType.ConstInit)
			{
				return;
			}
			UhtObject? registered = RegisteredBy(obj);
			if (registered == null || !denyList.Contains(registered.SourceName) || !IsDeniableType(registered))
			{
				if (registered != null)
				{
					Enqueue(registered);
				}
				return;
			}
			if (Kept.TryAdd(registered.SourceName, Describe(_referencer)))
			{
				// The generator decides by name: every deniable type with this name is registered now (invariant 2)
				Enqueue(registered);
				if (deniableByName.TryGetValue(registered.SourceName, out List<UhtType>? sameName))
				{
					foreach (UhtType other in sameName)
					{
						Enqueue(other);
					}
				}
			}
		}

		/// <summary>
		/// Names the field that references a kept type, for the log
		/// </summary>
		/// <param name="referencer">The type or property being walked</param>
		/// <returns>Outer::Name, or the name of a top-level type</returns>
		private static string Describe(UhtType? referencer)
		{
			if (referencer == null)
			{
				return "?";
			}
			return referencer.Outer is UhtType outer && outer is not UhtPackage ? $"{outer.SourceName}::{referencer.SourceName}" : referencer.SourceName;
		}

		/// <inheritdoc/>
		public void AddDeclaration(UhtObject obj, UhtSingletonType type)
		{
		}

		/// <inheritdoc/>
		public void AddSingleton(UhtField field)
		{
		}

		/// <inheritdoc/>
		public void AddExportType(UhtField field)
		{
		}

		/// <inheritdoc/>
		public void AddForwardDeclaration(UhtField field)
		{
		}

		/// <inheritdoc/>
		public void AddForwardDeclaration(UhtNamespace? namespaceObj, string? declaration)
		{
		}
	}
}
