// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Horde.Tools;

#nullable enable

namespace UnrealToolbox
{
	partial class ToolCatalog
	{
		class JsonState
		{
			public bool AutoUpdate { get; set; }
			public List<JsonItemState> Items { get; set; } = new List<JsonItemState>();
		}

		class JsonItemState
		{
			public ToolId Id { get; set; }
			public string Name { get; set; }
			public string Description { get; set; }
			public string? MsiProductId { get; set; }
			public JsonDeploymentState? Current { get; set; }
			public ToolSourceKind? SourceKind { get; set; }
			public string? SourceDetail { get; set; }
			public bool IsPinned { get; set; }
			public int PinOrder { get; set; }

			public JsonItemState()
			{
				Name = String.Empty;
				Description = String.Empty;
			}

			public JsonItemState(ToolId id, ItemState state)
			{
				Id = id;
				Name = state.Name;
				Description = state.Description;
				MsiProductId = state.MsiProductId;
				Current = (state.Current == null) ? null : new JsonDeploymentState(state.Current);
				SourceKind = state.MarketplaceSource?.Kind;
				SourceDetail = state.MarketplaceSource?.Detail;
				IsPinned = state.IsPinned;
				PinOrder = state.PinOrder;
			}
		}

		class JsonDeploymentState
		{
			public ToolDeploymentId Id { get; set; }
			public string Version { get; set; }

			public JsonDeploymentState()
			{
				Version = String.Empty;
			}

			public JsonDeploymentState(ToolDeploymentInfo current)
			{
				Id = current.Id;
				Version = current.Version;
			}

			public ToolDeploymentInfo ToToolDeploymentInfo()
				=> new ToolDeploymentInfo(Id, Version);
		}
	}
}
