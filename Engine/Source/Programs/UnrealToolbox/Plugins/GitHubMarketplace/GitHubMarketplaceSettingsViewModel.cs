// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Collections.ObjectModel;
using Avalonia.Controls;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using FluentAvalonia.UI.Controls;

namespace UnrealToolbox.Plugins.GitHubMarketplace
{
	partial class GitHubMarketplaceSettingsViewModel : ObservableObject
	{
		readonly SettingsContext _context;
		readonly GitHubMarketplacePlugin? _plugin;

		internal SettingsContext Context => _context;
		internal GitHubMarketplacePlugin? Plugin => _plugin;

		public ObservableCollection<GitHubMarketplaceEntryViewModel> Marketplaces { get; } = new ObservableCollection<GitHubMarketplaceEntryViewModel>();

		[ObservableProperty]
		bool _hasNoMarketplaces = true;

		public GitHubMarketplaceSettingsViewModel(SettingsContext context, GitHubMarketplacePlugin? plugin)
		{
			_context = context;
			_plugin = plugin;

			if (_plugin != null)
			{
				foreach (GitHubMarketplaceEntry entry in _plugin.Marketplace.Settings.Marketplaces)
				{
					GitHubMarketplaceEntryViewModel entryVm = new GitHubMarketplaceEntryViewModel(this, entry);
					Marketplaces.Add(entryVm);
					_ = entryVm.CheckAccessAsync();
				}
			}

			UpdateHasNoMarketplaces();
		}

		void UpdateHasNoMarketplaces()
		{
			HasNoMarketplaces = Marketplaces.Count == 0;
		}

		[RelayCommand]
		async Task AddMarketplaceAsync()
		{
			TextBox nameTextBox = new TextBox();
			nameTextBox.PlaceholderText = "e.g. Internal Tools";

			TextBox serverUrlTextBox = new TextBox();
			serverUrlTextBox.PlaceholderText = "Leave empty for github.com";
			string defaultServerUrl = _plugin?.DeploySettings.DefaultServerUrl ?? String.Empty;
			if (!String.IsNullOrEmpty(defaultServerUrl))
			{
				serverUrlTextBox.Text = defaultServerUrl;
			}

			TextBox indexRepoTextBox = new TextBox();
			indexRepoTextBox.PlaceholderText = "e.g. myorg/tool-index";

			StackPanel panel = new StackPanel();
			panel.Spacing = 10;
			panel.Children.Add(new TextBlock() { Text = "Name" });
			panel.Children.Add(nameTextBox);
			panel.Children.Add(new TextBlock() { Text = "Server URL (for GitHub Enterprise)" });
			panel.Children.Add(serverUrlTextBox);
			panel.Children.Add(new TextBlock() { Text = "Index Repository (owner/repo)" });
			panel.Children.Add(indexRepoTextBox);

			FAContentDialog dialog = new FAContentDialog()
			{
				Title = "Add GitHub Marketplace",
				Content = panel,
				PrimaryButtonText = "Add",
				CloseButtonText = "Cancel"
			};

			FAContentDialogResult result = await dialog.ShowAsync(_context.SettingsWindow);
			if (result == FAContentDialogResult.None)
			{
				return;
			}

			string? serverUrl = serverUrlTextBox.Text?.Trim();
			string? indexRepo = indexRepoTextBox.Text?.Trim();

			if (String.IsNullOrEmpty(indexRepo))
			{
				return;
			}

			// Add is an explicit retry - bypass any null cached from an earlier cancellation.
			_plugin?.Marketplace.InvalidateAuth(serverUrl);

			StackPanel progressContent = new StackPanel
			{
				Orientation = Avalonia.Layout.Orientation.Horizontal,
				Spacing = 12
			};
			progressContent.Children.Add(new FAProgressRing { Width = 24, Height = 24 });
			progressContent.Children.Add(new TextBlock
			{
				Text = "Checking access...",
				VerticalAlignment = Avalonia.Layout.VerticalAlignment.Center
			});

			FAContentDialog progressDialog = new FAContentDialog()
			{
				Title = "Connecting to GitHub",
				Content = progressContent
			};
			Task<FAContentDialogResult> progressTask = progressDialog.ShowAsync(_context.SettingsWindow);

			string? accessError;
			try
			{
				accessError = _plugin != null ? await _plugin.Marketplace.CheckAccessAsync(serverUrl, indexRepo) : "Plugin not available.";
			}
			catch (Exception ex)
			{
				// CheckAccessAsync's internal try/catch returns string errors for HTTP/repo issues,
				// but earlier resolution steps (token resolver, process I/O) could surface unexpected
				// exceptions. Convert to a visible error so the user isn't left with a silent dismiss.
				accessError = $"Access check failed: {ex.Message}";
			}
			finally
			{
				progressDialog.Hide();
				await progressTask;
			}
			if (accessError != null)
			{
				FAContentDialog errorDialog = new FAContentDialog()
				{
					Title = "Access Check Failed",
					Content = accessError,
					PrimaryButtonText = "Add Anyway",
					CloseButtonText = "Cancel"
				};

				FAContentDialogResult errorResult = await errorDialog.ShowAsync(_context.SettingsWindow);
				if (errorResult == FAContentDialogResult.None)
				{
					return;
				}
			}

			GitHubMarketplaceEntry entry = new GitHubMarketplaceEntry();
			entry.Name = nameTextBox.Text?.Trim();
			entry.ServerUrl = serverUrl;
			entry.IndexRepo = indexRepo;

			GitHubMarketplaceEntryViewModel entryVm = new GitHubMarketplaceEntryViewModel(this, entry);
			Marketplaces.Add(entryVm);
			UpdateHasNoMarketplaces();
			SaveSettings();

			_ = entryVm.CheckAccessAsync();
		}

		public async Task EditEntryAsync(GitHubMarketplaceEntryViewModel entryVm)
		{
			TextBox nameTextBox = new TextBox();
			nameTextBox.Text = entryVm.Name;

			TextBox serverUrlTextBox = new TextBox();
			serverUrlTextBox.Text = entryVm.ServerUrl;
			serverUrlTextBox.PlaceholderText = "Leave empty for github.com";

			TextBox indexRepoTextBox = new TextBox();
			indexRepoTextBox.Text = entryVm.IndexRepo;

			StackPanel panel = new StackPanel();
			panel.Spacing = 10;
			panel.Children.Add(new TextBlock() { Text = "Name" });
			panel.Children.Add(nameTextBox);
			panel.Children.Add(new TextBlock() { Text = "Server URL (for GitHub Enterprise)" });
			panel.Children.Add(serverUrlTextBox);
			panel.Children.Add(new TextBlock() { Text = "Index Repository (owner/repo)" });
			panel.Children.Add(indexRepoTextBox);

			FAContentDialog dialog = new FAContentDialog()
			{
				Title = "Edit GitHub Marketplace",
				Content = panel,
				PrimaryButtonText = "Save",
				CloseButtonText = "Cancel"
			};

			FAContentDialogResult result = await dialog.ShowAsync(_context.SettingsWindow);
			if (result == FAContentDialogResult.None)
			{
				return;
			}

			GitHubMarketplaceEntry updatedEntry = new GitHubMarketplaceEntry();
			updatedEntry.Name = nameTextBox.Text?.Trim();
			updatedEntry.ServerUrl = serverUrlTextBox.Text?.Trim();
			updatedEntry.IndexRepo = indexRepoTextBox.Text?.Trim();

			entryVm.UpdateFrom(updatedEntry);
			SaveSettings();

			// Server URL may have changed; invalidate so we re-resolve against the new host.
			_plugin?.Marketplace.InvalidateAuth(updatedEntry.ServerUrl);
			_ = entryVm.CheckAccessAsync();
		}

		public void DeleteEntry(GitHubMarketplaceEntryViewModel entryVm)
		{
			Marketplaces.Remove(entryVm);
			UpdateHasNoMarketplaces();
			SaveSettings();
		}

		void SaveSettings()
		{
			if (_plugin == null)
			{
				return;
			}

			GitHubMarketplaceSettings settings = new GitHubMarketplaceSettings();
			foreach (GitHubMarketplaceEntryViewModel entryVm in Marketplaces)
			{
				GitHubMarketplaceEntry entry = new GitHubMarketplaceEntry();
				entry.Name = entryVm.Name;
				entry.ServerUrl = entryVm.ServerUrl;
				entry.IndexRepo = entryVm.IndexRepo;
				settings.Marketplaces.Add(entry);
			}

			_plugin.Marketplace.UpdateSettings(settings);
		}
	}

	partial class GitHubMarketplaceEntryViewModel : ObservableObject
	{
		readonly GitHubMarketplaceSettingsViewModel _parent;

		[ObservableProperty]
		string _name = String.Empty;

		[ObservableProperty]
		string _indexRepo = String.Empty;

		[ObservableProperty]
		string _accessStatus = "Checking...";

		[ObservableProperty]
		bool _accessOk;

		[ObservableProperty]
		string _authStatus = String.Empty;

		[ObservableProperty]
		bool _isAuthenticated;

		public string ServerUrl { get; set; } = String.Empty;

		public GitHubMarketplaceEntryViewModel(GitHubMarketplaceSettingsViewModel parent, GitHubMarketplaceEntry entry)
		{
			_parent = parent;
			_name = entry.Name ?? String.Empty;
			_indexRepo = entry.IndexRepo ?? String.Empty;
			ServerUrl = entry.ServerUrl ?? String.Empty;
		}

		public void UpdateFrom(GitHubMarketplaceEntry entry)
		{
			Name = entry.Name ?? String.Empty;
			IndexRepo = entry.IndexRepo ?? String.Empty;
			ServerUrl = entry.ServerUrl ?? String.Empty;
			AccessStatus = "Checking...";
			AccessOk = false;
		}

		public async Task CheckAccessAsync()
		{
			AccessStatus = "Checking...";
			AccessOk = false;

			if (_parent.Plugin == null)
			{
				AccessStatus = "Plugin not available.";
				return;
			}

			string? serverUrl = String.IsNullOrEmpty(ServerUrl) ? null : ServerUrl;
			string? error = await _parent.Plugin.Marketplace.CheckAccessAsync(serverUrl, IndexRepo);

			if (error == null)
			{
				AccessStatus = "Connected";
				AccessOk = true;
				AuthStatus = "Authenticated";
				IsAuthenticated = true;
			}
			else
			{
				AccessStatus = error;
				AccessOk = false;
				UpdateAuthStatus();
			}
		}

		void UpdateAuthStatus()
		{
			GitHubTokenStore? tokenStore = _parent.Plugin?.TokenStore;
			if (tokenStore != null)
			{
				string hostname = GitHubTokenResolver.GetHostname(ServerUrl);

				if (tokenStore.TryGetToken(hostname, out _))
				{
					AuthStatus = "Token stored";
					IsAuthenticated = true;
					return;
				}
			}

			AuthStatus = String.Empty;
			IsAuthenticated = false;
		}

		[RelayCommand]
		async Task EnterTokenAsync()
		{
			GitHubTokenStore? tokenStore = _parent.Plugin?.TokenStore;
			if (tokenStore == null)
			{
				return;
			}

			TextBox tokenTextBox = new TextBox();
			tokenTextBox.PlaceholderText = "ghp_...";
			tokenTextBox.PasswordChar = '\u2022';

			StackPanel panel = new StackPanel();
			panel.Spacing = 10;
			panel.Children.Add(new TextBlock() { Text = "Enter a GitHub Personal Access Token (PAT) for this marketplace.", TextWrapping = Avalonia.Media.TextWrapping.Wrap });
			panel.Children.Add(tokenTextBox);

			FAContentDialog dialog = new FAContentDialog()
			{
				Title = "Enter Token",
				Content = panel,
				PrimaryButtonText = "Save",
				CloseButtonText = "Cancel"
			};

			FAContentDialogResult result = await dialog.ShowAsync(_parent.Context.SettingsWindow);
			if (result == FAContentDialogResult.None)
			{
				return;
			}

			string? token = tokenTextBox.Text?.Trim();
			if (String.IsNullOrEmpty(token))
			{
				return;
			}

			// Reject obvious copy/paste damage - internal whitespace or control characters mean
			// the user pasted something that isn't a clean token. Don't enforce a format pattern
			// because GHE deployments (especially older versions / SSO setups) issue tokens that
			// don't match github.com's gh*_ prefixes.
			string? validationError = ValidateTokenShape(token);
			if (validationError != null)
			{
				FAContentDialog invalidDialog = new FAContentDialog()
				{
					Title = "Invalid Token",
					Content = validationError,
					CloseButtonText = "OK"
				};
				await invalidDialog.ShowAsync(_parent.Context.SettingsWindow);
				return;
			}

			string hostname = GitHubTokenResolver.GetHostname(ServerUrl);

			tokenStore.SaveToken(hostname, token);
			_parent.Plugin?.Marketplace.InvalidateAuth(ServerUrl);
			_ = CheckAccessAsync();
		}

		static string? ValidateTokenShape(string token)
		{
			foreach (char c in token)
			{
				if (Char.IsWhiteSpace(c))
				{
					return "Token contains whitespace. Re-copy the token without surrounding text.";
				}
				if (Char.IsControl(c))
				{
					return "Token contains a control character. Re-copy the token cleanly.";
				}
			}
			return null;
		}

		[RelayCommand]
		void ClearToken()
		{
			GitHubTokenStore? tokenStore = _parent.Plugin?.TokenStore;
			if (tokenStore == null)
			{
				return;
			}

			string hostname = GitHubTokenResolver.GetHostname(ServerUrl);

			tokenStore.RemoveToken(hostname);
			_parent.Plugin?.Marketplace.InvalidateAuth(ServerUrl);
			AuthStatus = String.Empty;
			IsAuthenticated = false;
			_ = CheckAccessAsync();
		}

		[RelayCommand]
		async Task EditAsync()
		{
			await _parent.EditEntryAsync(this);
		}

		[RelayCommand]
		void Delete()
		{
			_parent.DeleteEntry(this);
		}
	}
}
