// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace EpicGames.BuildGraph.Expressions;

/// <summary>
/// Specification for a annotation
/// </summary>
public class BgAnnotation : BgExpr
{
	/// <summary>
	/// Name, or key, of the annotation
	/// </summary>
	public BgString Name { get; }

	/// <summary>
	/// Value to be paired with the annotation name
	/// </summary>
	public BgString Value { get; }

	/// <inheritdoc/>
	public BgAnnotation(BgString name, BgString value)
		: base(BgExprFlags.ForceFragment)
	{
		Name = name;
		Value = value;
	}

	/// <inheritdoc/>
	public override void Write(BgBytecodeWriter writer)
	{
		BgObject<BgAnnotationDef> obj = BgObject<BgAnnotationDef>.Empty;
		obj = obj.Set(x => x.Name, Name);
		obj = obj.Set(x => x.Value, Value);
		writer.WriteExpr(obj);
	}

	/// <inheritdoc/>
	public override BgString ToBgString() => "{Annotation}";
}