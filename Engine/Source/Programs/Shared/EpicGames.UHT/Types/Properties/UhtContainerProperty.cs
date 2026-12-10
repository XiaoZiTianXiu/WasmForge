// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Collections.Generic;
using System.Diagnostics.CodeAnalysis;
using EpicGames.Core;
using EpicGames.UHT.Utils;

namespace EpicGames.UHT.Types
{

	/// <summary>
	/// Common base class for containers with a value
	/// </summary>
	public abstract class UhtContainerBaseProperty : UhtProperty
	{

		/// <inheritdoc/>
		public UhtProperty ValueProperty { get; set; }

		/// <summary>
		/// Construct a new property
		/// </summary>
		/// <param name="propertySettings">Property settings</param>
		/// <param name="value">Value property</param>
		protected UhtContainerBaseProperty(UhtPropertySettings propertySettings, UhtProperty value) : base(propertySettings)
		{
			ValueProperty = value;
			PropertyCaps = (PropertyCaps & ~(UhtPropertyCaps.CanBeInstanced | UhtPropertyCaps.CanHaveConfig)) |
				(ValueProperty.PropertyCaps & (UhtPropertyCaps.CanBeInstanced | UhtPropertyCaps.CanHaveConfig));
		}

		/// <summary>
		/// Construct a type from the cache
		/// </summary>
		/// <param name="reader">Reader</param>
		/// <param name="outer">Outer type</param>
		protected UhtContainerBaseProperty(UhtInputCacheReader reader, UhtType outer) : base(reader, outer)
		{
			ValueProperty = (reader.ReadType() as UhtProperty)!;
		}

		/// <summary>
		/// Write the output type
		/// </summary>
		/// <param name="writer"></param>
		public override void Write(UhtInputCacheWriter writer)
		{
			base.Write(writer);
			writer.WriteType(ValueProperty);
		}

		/// <inheritdoc/>
		public override void CollectReferencesInternal(IUhtReferenceCollector collector, bool addForwardDeclarations, bool isTemplateProperty)
		{
			base.CollectReferencesInternal(collector, addForwardDeclarations, isTemplateProperty);
			ValueProperty.CollectReferencesInternal(collector, addForwardDeclarations, true);
		}

		/// <inheritdoc/>
		public override void CollectHeaders(UhtHeaders headers, UhtPropertyHeaderMode mode)
		{
			base.CollectHeaders(headers, mode);
			ValueProperty.CollectHeaders(headers, mode);
		}

		/// <inheritdoc/>
		protected override bool NeedsGCBarrierWhenPassedToFunctionInternal()
		{
			return ValueProperty.NeedsGCBarrierWhenPassedToFunction();
		}

		/// <inheritdoc/>
		public override void Validate(UhtStruct outerStruct, UhtProperty outermostProperty, UhtValidationOptions options)
		{
			base.Validate(outerStruct, outermostProperty, options);
			ValueProperty.Validate(outerStruct, outermostProperty, options | UhtValidationOptions.IsValue);
		}

		/// <summary>
		/// Propagate flags and meta data to/from child properties
		/// </summary>
		/// <param name="container">Container property</param>
		/// <param name="metaData">Meta data</param>
		/// <param name="inner">Inner property</param>
		protected static void PropagateFlagsFromInnerAndHandlePersistentInstanceMetadata(UhtProperty container, UhtMetaData? metaData, UhtProperty inner)
		{
			// Copy some of the property flags to the container property.
			if (inner.PropertyFlags.HasAnyFlags(EPropertyFlags.ContainsInstancedReference | EPropertyFlags.InstancedReference))
			{
				container.PropertyFlags |= EPropertyFlags.ContainsInstancedReference;
				container.PropertyFlags &= ~(EPropertyFlags.InstancedReference | EPropertyFlags.PersistentInstance); //this was propagated to the inner

				if (metaData != null && inner.PropertyFlags.HasAnyFlags(EPropertyFlags.PersistentInstance))
				{
					inner.MetaData.Add(metaData);
				}
			}
		}

		/// <summary>
		/// Propagate an inner property's metadata (usually the value property).  
		/// This is needed in some cases such as Verse class types where they add
		/// metadata to the value property.  This also handles conversion of 
		/// NativeConst to NativeConstTemplateArg.
		/// </summary>
		/// <param name="inner">Inner property</param>
		/// <param name="propagateNativeConst">If set, perform NativeConst propagation</param>
		protected void PropagateMetaDataFromInner(UhtProperty inner, bool propagateNativeConst)
		{
			foreach (KeyValuePair<UhtMetaDataKey, string> kvp in inner.MetaData.Dictionary)
			{
				if (kvp.Key == new UhtMetaDataKey(UhtNames.NativeConst))
				{
					if (propagateNativeConst)
					{
						MetaData.Add(UhtNames.NativeConstTemplateArg, "");
					}
				}
				else if (kvp.Key == new UhtMetaDataKey(UhtNames.NativeConstTemplateArg))
				{
					// Don't propagate
				}
				else
				{
					MetaData.Add(kvp.Key.Name, kvp.Key.Index, kvp.Value);
				}
			}
		}

		/// <summary>
		/// Resolve the child and return any new flags
		/// </summary>
		/// <param name="child">Child to resolve</param>
		/// <param name="phase">Resolve phase</param>
		/// <returns>And new flags</returns>
		protected static EPropertyFlags ResolveAndReturnNewFlags(UhtProperty child, UhtResolvePhase phase)
		{
			EPropertyFlags oldFlags = child.PropertyFlags;
			child.Resolve(phase);
			EPropertyFlags newFlags = child.PropertyFlags;
			return newFlags & ~oldFlags;
		}

		/// <inheritdoc/>
		public override bool ScanForInstancedReferenced(bool deepScan)
		{
			return ValueProperty.ScanForInstancedReferenced(deepScan);
		}

		///<inheritdoc/>
		public override bool IsAllowedInOptionalClass([NotNullWhen(false)] out string? propPath)
		{
			return ValueProperty.IsAllowedInOptionalClass(out propPath);
		}
	}
}
