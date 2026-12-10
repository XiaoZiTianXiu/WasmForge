// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Collections.ObjectModel;
using Avalonia.Media;
using CommunityToolkit.Mvvm.ComponentModel;

namespace UnrealToolbox
{
	class SourceOptionItem
	{
		public string Label { get; }
		public IBrush? Brush { get; }
		public bool ShowBadge { get; }

		public SourceOptionItem(string label, IBrush? brush)
		{
			Label = label;
			Brush = brush;
			ShowBadge = brush != null;
		}
	}

	partial class ToolsWindowViewModel : ObservableObject, IDisposable
	{
		record class SourceFilterEntry(string Label, ToolSourceKind? Kind, string? Detail, IBrush? Brush);

		const string AllSourcesLabel = "All";

		static readonly SolidColorBrush s_hordeSourceBrush = new SolidColorBrush(Color.Parse("#2DD4BF"));
		static readonly SolidColorBrush s_ugsSourceBrush = new SolidColorBrush(Color.Parse("#A78BFA"));
		static readonly SolidColorBrush s_githubSourceBrush = new SolidColorBrush(Color.Parse("#FBBF24"));

		readonly IToolCatalog? _catalog;
		readonly Dictionary<IToolCatalogItem, ToolsWindowItemViewModel> _items = new Dictionary<IToolCatalogItem, ToolsWindowItemViewModel>();
		readonly HashSet<IToolCatalogItem> _subscribedItems = new HashSet<IToolCatalogItem>();
		readonly List<SourceFilterEntry> _sourceFilters = new List<SourceFilterEntry>();

		public ObservableCollection<ToolsWindowItemViewModel> FilteredItems { get; } = new ObservableCollection<ToolsWindowItemViewModel>();
		public ObservableCollection<SourceOptionItem> SourceOptions { get; } = new ObservableCollection<SourceOptionItem>();

		[ObservableProperty]
		string _searchText = String.Empty;

		[ObservableProperty]
		int _selectedTab;

		[ObservableProperty]
		bool _showNoResults;

		[ObservableProperty]
		bool _showResults = true;

		[ObservableProperty]
		int _availableCount;

		[ObservableProperty]
		int _shortcutsCount;

		[ObservableProperty]
		int _installedCount;

		[ObservableProperty]
		int _updateCount;

		[ObservableProperty]
		int _selectedSourceIndex;

		[ObservableProperty]
		bool _showSourceFilter;

		[ObservableProperty]
		bool _isGridView;

		[ObservableProperty]
		bool _isListView = true;

		partial void OnIsGridViewChanged(bool value)
		{
			IsListView = !value;
		}

		public ToolsWindowViewModel()
			: this(null!)
		{ }

		public ToolsWindowViewModel(IToolCatalog catalog)
		{
			_catalog = catalog;
			if (_catalog != null)
			{
				_catalog.OnItemsChanged += RefreshItems;
				RefreshItems();
			}
		}

		partial void OnSearchTextChanged(string value)
		{
			ApplyFilter();
		}

		partial void OnSelectedTabChanged(int value)
		{
			ApplyFilter();
		}

		partial void OnSelectedSourceIndexChanged(int value)
		{
			ApplyFilter();
		}

		public void SelectSourceFilter(ToolSourceKind kind)
		{
			for (int idx = 0; idx < _sourceFilters.Count; idx++)
			{
				if (_sourceFilters[idx].Kind == kind)
				{
					SelectedSourceIndex = idx;
					return;
				}
			}
		}

		public void Dispose()
		{
			foreach (ToolsWindowItemViewModel item in _items.Values)
			{
				item.Dispose();
			}
			foreach (IToolCatalogItem item in _subscribedItems)
			{
				item.OnItemChanged -= OnItemSourceMayHaveChanged;
			}
			_subscribedItems.Clear();
			if (_catalog != null)
			{
				_catalog.OnItemsChanged -= RefreshItems;
			}
		}

		void RefreshItems()
		{
			if (_catalog != null)
			{
				HashSet<IToolCatalogItem> newItemSet = new HashSet<IToolCatalogItem>(_catalog.Items);
				foreach ((IToolCatalogItem item, ToolsWindowItemViewModel itemViewModel) in _items.ToArray())
				{
					if (!newItemSet.Contains(item))
					{
						_items.Remove(item);
						itemViewModel.Dispose();
						if (_subscribedItems.Remove(item))
						{
							item.OnItemChanged -= OnItemSourceMayHaveChanged;
						}
					}
				}

				foreach (IToolCatalogItem item in _catalog.Items)
				{
					if (!_items.ContainsKey(item))
					{
						_items.Add(item, new ToolsWindowItemViewModel(item, _catalog));
					}
					if (_subscribedItems.Add(item))
					{
						item.OnItemChanged += OnItemSourceMayHaveChanged;
					}
				}

				RebuildSourceOptions();
				ApplyFilter();
			}
		}

		void OnItemSourceMayHaveChanged()
		{
			RebuildSourceOptions();
			ApplyFilter();
		}

		void RebuildSourceOptions()
		{
			if (_catalog == null)
			{
				return;
			}

			// Remember current selection label so we can restore it after rebuild
			string? previousLabel = (SelectedSourceIndex >= 0 && SelectedSourceIndex < _sourceFilters.Count)
				? _sourceFilters[SelectedSourceIndex].Label
				: null;

			bool hasHorde = false;
			SortedSet<string> githubDetails = new SortedSet<string>(StringComparer.OrdinalIgnoreCase);
			SortedSet<string> ugsDetails = new SortedSet<string>(StringComparer.OrdinalIgnoreCase);

			foreach (IToolCatalogItem item in _catalog.Items)
			{
				ToolSourceInfo? source = item.Source;
				if (source != null)
				{
					if (source.Kind == ToolSourceKind.Horde)
					{
						hasHorde = true;
					}
					else if (source.Kind == ToolSourceKind.GitHub)
					{
						githubDetails.Add(source.Detail);
					}
					else if (source.Kind == ToolSourceKind.UnrealGameSync)
					{
						ugsDetails.Add(source.Detail);
					}
				}
			}

			_sourceFilters.Clear();
			SourceOptions.Clear();

			_sourceFilters.Add(new SourceFilterEntry(AllSourcesLabel, null, null, null));
			SourceOptions.Add(new SourceOptionItem(AllSourcesLabel, null));

			if (hasHorde)
			{
				_sourceFilters.Add(new SourceFilterEntry("Horde", ToolSourceKind.Horde, null, s_hordeSourceBrush));
				SourceOptions.Add(new SourceOptionItem("Horde", s_hordeSourceBrush));
			}

			foreach (string detail in githubDetails)
			{
				_sourceFilters.Add(new SourceFilterEntry(detail, ToolSourceKind.GitHub, detail, s_githubSourceBrush));
				SourceOptions.Add(new SourceOptionItem(detail, s_githubSourceBrush));
			}

			if (ugsDetails.Count > 0)
			{
				_sourceFilters.Add(new SourceFilterEntry("UnrealGameSync", ToolSourceKind.UnrealGameSync, null, s_ugsSourceBrush));
				SourceOptions.Add(new SourceOptionItem("UnrealGameSync", s_ugsSourceBrush));
			}

			// Show the filter when there is at least one real source besides "All"
			ShowSourceFilter = _sourceFilters.Count > 1;

			// Restore previous selection if it still exists
			int restoredIndex = 0;
			if (previousLabel != null)
			{
				for (int idx = 0; idx < _sourceFilters.Count; idx++)
				{
					if (String.Equals(_sourceFilters[idx].Label, previousLabel, StringComparison.Ordinal))
					{
						restoredIndex = idx;
						break;
					}
				}
			}
			SelectedSourceIndex = restoredIndex;
		}

		void ApplyFilter()
		{
			FilteredItems.Clear();

			if (_catalog == null)
			{
				return;
			}

			List<ToolsWindowItemViewModel> matched = new List<ToolsWindowItemViewModel>();
			int availableCount = 0;
			int shortcutsCount = 0;
			int installedCount = 0;
			int updateCount = 0;

			foreach (IToolCatalogItem item in _catalog.Items)
			{
				if (_items.TryGetValue(item, out ToolsWindowItemViewModel? itemViewModel))
				{
					if (MatchesSearch(itemViewModel) && MatchesSource(item))
					{
						if (itemViewModel.ShowRun)
						{
							shortcutsCount++;
						}
						if (itemViewModel.Category == ToolItemCategory.Installed)
						{
							installedCount++;
						}
						else if (itemViewModel.Category == ToolItemCategory.UpdateAvailable)
						{
							installedCount++;
							updateCount++;
						}
						if (itemViewModel.Category == ToolItemCategory.Available)
						{
							availableCount++;
						}

						itemViewModel.IsTabDimmed = !MatchesTab(itemViewModel);
						matched.Add(itemViewModel);
					}
				}
			}

			matched.Sort((a, b) =>
			{
				// Active (matching tab) items first, dimmed items last
				int dimCompare = a.IsTabDimmed.CompareTo(b.IsTabDimmed);
				if (dimCompare != 0)
				{
					return dimCompare;
				}
				if (a.IsPinned != b.IsPinned)
				{
					return b.IsPinned.CompareTo(a.IsPinned);
				}
				if (a.IsPinned)
				{
					return a.PinOrder.CompareTo(b.PinOrder);
				}
				return a.Category.CompareTo(b.Category);
			});

			foreach (ToolsWindowItemViewModel itemViewModel in matched)
			{
				FilteredItems.Add(itemViewModel);
			}

			AvailableCount = availableCount;
			ShortcutsCount = shortcutsCount;
			InstalledCount = installedCount;
			UpdateCount = updateCount;

			ShowResults = FilteredItems.Count > 0;
			ShowNoResults = FilteredItems.Count == 0;
		}

		bool MatchesSearch(ToolsWindowItemViewModel item)
		{
			if (String.IsNullOrWhiteSpace(SearchText))
			{
				return true;
			}
			if (item.Name.Contains(SearchText, StringComparison.OrdinalIgnoreCase))
			{
				return true;
			}
			if (item.Name.Replace(" ", "", StringComparison.Ordinal).Contains(SearchText.Replace(" ", "", StringComparison.Ordinal), StringComparison.OrdinalIgnoreCase))
			{
				return true;
			}
			if (item.Description.Contains(SearchText, StringComparison.OrdinalIgnoreCase))
			{
				return true;
			}
			return false;
		}

		bool MatchesSource(IToolCatalogItem item)
		{
			if (SelectedSourceIndex <= 0 || SelectedSourceIndex >= _sourceFilters.Count)
			{
				return true;
			}

			SourceFilterEntry filter = _sourceFilters[SelectedSourceIndex];
			ToolSourceInfo? source = item.Source;
			if (source == null)
			{
				return false;
			}
			if (source.Kind != filter.Kind)
			{
				return false;
			}
			if (filter.Detail != null && !String.Equals(source.Detail, filter.Detail, StringComparison.OrdinalIgnoreCase))
			{
				return false;
			}
			return true;
		}

		bool MatchesTab(ToolsWindowItemViewModel item)
		{
			if (SelectedTab == 0)
			{
				return item.ShowRun;
			}
			if (SelectedTab == 1)
			{
				return item.Category == ToolItemCategory.Installed || item.Category == ToolItemCategory.UpdateAvailable;
			}
			if (SelectedTab == 2)
			{
				return item.Category == ToolItemCategory.Available;
			}
			if (SelectedTab == 3)
			{
				return item.Category == ToolItemCategory.UpdateAvailable;
			}
			return true;
		}
	}
}
