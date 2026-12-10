// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Collections.ObjectModel;
using CommunityToolkit.Mvvm.ComponentModel;
using EpicGames.Horde.Tools;

namespace UnrealToolbox
{
	partial class MigrationWindowViewModel : ObservableObject, IDisposable
	{
		readonly IToolCatalog? _catalog;
		readonly IReadOnlyList<ToolMigrationEntry> _entries;

		public ObservableCollection<MigrationItemViewModel> Items { get; } = new ObservableCollection<MigrationItemViewModel>();

		[ObservableProperty]
		bool _showAllMigrated;

		[ObservableProperty]
		bool _showItems;

		[ObservableProperty]
		bool _canMigrateAll;

		public MigrationWindowViewModel()
			: this(null!, Array.Empty<ToolMigrationEntry>())
		{ }

		public MigrationWindowViewModel(IToolCatalog catalog, IReadOnlyList<ToolMigrationEntry> entries)
		{
			_catalog = catalog;
			_entries = entries;

			if (_catalog != null)
			{
				_catalog.OnItemsChanged += RefreshItems;
				BuildItems();
			}
		}

		public void Dispose()
		{
			if (_catalog != null)
			{
				_catalog.OnItemsChanged -= RefreshItems;
			}

			foreach (MigrationItemViewModel item in Items)
			{
				item.PropertyChanged -= OnItemPropertyChanged;
				item.Dispose();
			}
			Items.Clear();
		}

		void BuildItems()
		{
			foreach (MigrationItemViewModel item in Items)
			{
				item.PropertyChanged -= OnItemPropertyChanged;
				item.Dispose();
			}
			Items.Clear();

			if (_catalog == null)
			{
				return;
			}

			Dictionary<ToolId, IToolCatalogItem> catalogLookup = new Dictionary<ToolId, IToolCatalogItem>();
			foreach (IToolCatalogItem catalogItem in _catalog.Items)
			{
				catalogLookup[catalogItem.Id] = catalogItem;
			}

			foreach (ToolMigrationEntry entry in _entries)
			{
				catalogLookup.TryGetValue(entry.UgsToolId, out IToolCatalogItem? ugsItem);
				catalogLookup.TryGetValue(entry.HordeToolId, out IToolCatalogItem? hordeItem);

				if (ugsItem != null || hordeItem != null)
				{
					MigrationItemViewModel itemVm = new MigrationItemViewModel(entry, ugsItem, hordeItem);
					itemVm.PropertyChanged += OnItemPropertyChanged;
					Items.Add(itemVm);
				}
			}

			UpdateAggregateState();
		}

		void RefreshItems()
		{
			if (_catalog == null)
			{
				return;
			}

			Dictionary<ToolId, IToolCatalogItem> catalogLookup = new Dictionary<ToolId, IToolCatalogItem>();
			foreach (IToolCatalogItem catalogItem in _catalog.Items)
			{
				catalogLookup[catalogItem.Id] = catalogItem;
			}

			foreach (MigrationItemViewModel item in Items)
			{
				catalogLookup.TryGetValue(item.Entry.UgsToolId, out IToolCatalogItem? ugsItem);
				catalogLookup.TryGetValue(item.Entry.HordeToolId, out IToolCatalogItem? hordeItem);
				item.UpdateCatalogItems(ugsItem, hordeItem);
			}

			UpdateAggregateState();
		}

		void OnItemPropertyChanged(object? sender, System.ComponentModel.PropertyChangedEventArgs e)
		{
			if (String.Equals(e.PropertyName, nameof(MigrationItemViewModel.CanMigrate), StringComparison.Ordinal)
				|| String.Equals(e.PropertyName, nameof(MigrationItemViewModel.State), StringComparison.Ordinal))
			{
				UpdateAggregateState();
			}
		}

		void UpdateAggregateState()
		{
			bool anyCanMigrate = false;
			bool allDone = Items.Count > 0;

			foreach (MigrationItemViewModel item in Items)
			{
				if (item.CanMigrate)
				{
					anyCanMigrate = true;
				}
				if (item.State != MigrationItemState.Completed && item.State != MigrationItemState.AlreadyMigrated)
				{
					allDone = false;
				}
			}

			CanMigrateAll = anyCanMigrate;
			ShowAllMigrated = allDone;
			ShowItems = Items.Count > 0;
		}

		public void MigrateAll()
		{
			foreach (MigrationItemViewModel item in Items)
			{
				if (item.CanMigrate)
				{
					item.Migrate();
				}
			}
		}
	}
}
