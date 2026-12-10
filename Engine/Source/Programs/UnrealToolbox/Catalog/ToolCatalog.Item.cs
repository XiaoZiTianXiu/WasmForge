// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Diagnostics;
using EpicGames.Horde.Tools;

#nullable enable

namespace UnrealToolbox
{
	partial class ToolCatalog
	{
		record class ItemState(string Name, string Description, string? MsiProductId, CurrentToolDeploymentInfo? Current, PendingToolDeploymentInfo? Pending, MarketplaceToolDeployment? LatestMarketplace = null, ToolSourceInfo? MarketplaceSource = null, bool IsPinned = false, int PinOrder = 0, IReadOnlyList<string>? DependencyNames = null, IReadOnlyList<ToolId>? DependencyIds = null);

		[DebuggerDisplay("{Id}")]
		class Item : IToolCatalogItem
		{
			public ToolId Id { get; }

			readonly ToolCatalog _catalog;

			// Keep a separate copy of the state on the main thread; we will update it explicitly. This prevents tearing of updates on UI threads.
			public ItemState _mainThreadState;
			public ToolDeploymentInfo? _mainThreadLatest;
			public ToolSourceInfo? _mainThreadSource;
			public bool _mainThreadIsPinned;
			public int _mainThreadPinOrder;
			public IReadOnlyList<string> _mainThreadDependencyNames = Array.Empty<string>();
			public IReadOnlyList<string> _mainThreadRequiredByNames = Array.Empty<string>();

			// Public properties only expose main thread data
			string IToolCatalogItem.Name => _mainThreadState.Name;
			string IToolCatalogItem.Description => _mainThreadState.Description;
			ToolDeploymentInfo? IToolCatalogItem.Latest => _mainThreadLatest;
			CurrentToolDeploymentInfo? IToolCatalogItem.Current => _mainThreadState.Current;
			PendingToolDeploymentInfo? IToolCatalogItem.Pending => _mainThreadState.Pending;
			ToolSourceInfo? IToolCatalogItem.Source => _mainThreadSource;
			IReadOnlyList<string> IToolCatalogItem.DependencyNames => _mainThreadDependencyNames;
			IReadOnlyList<string> IToolCatalogItem.RequiredByNames => _mainThreadRequiredByNames;
			bool IToolCatalogItem.IsPinned => _mainThreadIsPinned;
			int IToolCatalogItem.PinOrder => _mainThreadPinOrder;

			public ItemState _state;
			public DeploymentTask? _deploymentTask;
			public event Action? OnItemChanged;

			public Item(ToolCatalog catalog, ToolId id, ItemState state)
			{
				_catalog = catalog;
				Id = id;
				_state = state;

				_mainThreadState = null!;
				UpdateMainThreadState();
			}

			public void UpdateMainThreadState()
			{
				_mainThreadState = _state;
				if (_state.LatestMarketplace != null)
				{
					_mainThreadLatest = new ToolDeploymentInfo(_state.LatestMarketplace.Id, _state.LatestMarketplace.Version);
				}
				else
				{
					_mainThreadLatest = null;
				}
				_mainThreadSource = _state.MarketplaceSource;
				_mainThreadIsPinned = _state.IsPinned;
				_mainThreadPinOrder = _state.PinOrder;
				_mainThreadDependencyNames = _state.DependencyNames ?? Array.Empty<string>();
			}

			public void NotifyChanged()
			{
				OnItemChanged?.Invoke();
			}

			public void Cancel()
				=> _catalog.CancelDeployment(this, _mainThreadState.Pending?.Deployment);

			// Installing or uninstalling changes the pending task state immediately, and anyone copying the pending state will always see the value of that state.
			// UI things may wait on that state, and will get notified from that state.
			// So we should basically post a notice to the main thread to say we've queued up the next state.

			public void Install()
			{
				if (_mainThreadState.LatestMarketplace != null)
				{
					_catalog.UpdateMarketplaceDeployment(this, _mainThreadState.LatestMarketplace);
				}
			}

			public void Uninstall()
				=> _catalog.QueueUninstall(this);

			public void Run()
				=> _catalog.RunTool(this);
		}
	}
}
