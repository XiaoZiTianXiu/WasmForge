// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Horde;
using Microsoft.Extensions.DependencyInjection.Extensions;
using Microsoft.Extensions.Options;
using UBACloud.Api;
using UBACloud.Leases;
using UBACloud.Providers;
using UBACloud.Providers.Azure;
using UBACloud.Providers.Aws;
using UBACloud.Providers.Fake;
using UBACloud.Providers.Gcp;
using UBACloud.Tokens;

namespace UBACloud.Commands
{
	/// <summary>
	/// <c>ubacloud serve [--config file.json]</c>: the broker host. Settings come from the <c>UBACloud</c> section
	/// (<c>UBACloud__*</c> environment variables override the optional JSON file), secrets from the provider's secret store.
	/// </summary>
	public static class ServeCommand
	{
		const string Usage = "usage: ubacloud serve [--config <file.json>]";

		/// <summary>
		/// Runs the broker until shutdown; prints usage and returns 2 on bad arguments.
		/// </summary>
		public static async Task<int> RunAsync(string[] args, TextWriter error)
		{
			IHostBuilder builder;
			try
			{
				builder = CreateHostBuilder(args);
			}
			catch (ArgumentException ex)
			{
				await error.WriteLineAsync(ex.Message);
				await error.WriteLineAsync(Usage);
				return 2;
			}

			using IHost host = builder.Build();
			await host.RunAsync();
			return 0;
		}

		/// <summary>
		/// Builds the broker host; throws <see cref="ArgumentException"/> on bad arguments.
		/// </summary>
		public static IHostBuilder CreateHostBuilder(string[] args)
		{
			string? configPath = ParseConfigPath(args);
			return new HostBuilder()
				.ConfigureAppConfiguration(config =>
				{
					if (configPath != null)
					{
						config.AddJsonFile(Path.GetFullPath(configPath), optional: false, reloadOnChange: false);
					}
					config.AddEnvironmentVariables();
				})
				.ConfigureLogging(logging => logging.AddConsole())
				// Before the web host, so the secrets are loaded before the server takes requests.
				.ConfigureServices((context, services) => ConfigureServices(services, context.Configuration))
				.ConfigureWebHostDefaults(web => web.Configure(Configure));
		}

		static string? ParseConfigPath(string[] args)
		{
			string? configPath = null;
			for (int idx = 0; idx < args.Length; idx++)
			{
				if (args[idx] == "--config" && idx + 1 < args.Length)
				{
					configPath = args[++idx];
				}
				else if (args[idx].StartsWith("--config=", StringComparison.Ordinal))
				{
					configPath = args[idx].Substring("--config=".Length);
				}
				else
				{
					throw new ArgumentException($"ubacloud serve: unexpected argument '{args[idx]}'");
				}
			}
			return configPath;
		}

		static void ConfigureServices(IServiceCollection services, IConfiguration configuration)
		{
			services.AddOptions<BrokerOptions>()
				.Bind(configuration.GetSection(BrokerOptions.Section))
				.ValidateDataAnnotations()
				.ValidateOnStart();
			services.ConfigureHttpJsonOptions(options => HordeHttpRequest.ConfigureJsonSerializer(options.SerializerOptions));
			services.AddRouting();
			services.TryAddSingleton(TimeProvider.System);

			string? cloud = configuration[$"{BrokerOptions.Section}:Cloud"];
			switch (cloud)
			{
				case "fake":
					services.AddSingleton(sp => new FakeProvider(sp.GetRequiredService<TimeProvider>()) { StaticHelpers = Options(sp).StaticHelpers });
					services.AddSingleton<IHelperProvider>(sp => sp.GetRequiredService<FakeProvider>());
					services.AddSingleton<ISecretStore, FakeSecretStore>();
					break;
				case "azure":
					AzureRegistration.AddAzureProvider(services, configuration);
					break;
				case "aws":
					AwsRegistration.AddAwsProvider(services, configuration);
					break;
				case "gcp":
					GcpRegistration.AddGcpProvider(services, configuration);
					break;
				case null:
				case "":
					// Reported by options validation on start.
					break;
				default:
					throw new NotSupportedException($"UBACloud:Cloud '{cloud}' is not supported by this build.");
			}

			services.AddSingleton<SecretsLoader>();
			services.AddHostedService(sp => sp.GetRequiredService<SecretsLoader>());
			services.AddSingleton(sp => sp.GetRequiredService<SecretsLoader>().Tokens);

			services.AddSingleton(sp => new LeaseBook(sp.GetRequiredService<TokenService>().SigningKey, Options(sp).CasPartition, sp.GetRequiredService<ILogger<LeaseBook>>()));
			services.AddSingleton<Sizer>();
			services.AddSingleton<Reconciler>();
			services.AddSingleton(sp => new LeaseService(
				sp.GetRequiredService<IHelperProvider>(),
				sp.GetRequiredService<LeaseBook>(),
				sp.GetRequiredService<Sizer>(),
				sp.GetRequiredService<Reconciler>(),
				sp.GetRequiredService<IOptions<BrokerOptions>>(),
				sp.GetRequiredService<TokenService>().SigningKey,
				sp.GetRequiredService<TimeProvider>(),
				sp.GetRequiredService<ILogger<LeaseService>>()));
		}

		static BrokerOptions Options(IServiceProvider services) => services.GetRequiredService<IOptions<BrokerOptions>>().Value;

		static void Configure(IApplicationBuilder app)
		{
			app.UseRouting();
			app.UseMiddleware<ClientIp>();
			app.UseMiddleware<BearerAuth>();
			app.UseEndpoints(MapEndpoints);
		}

		static void MapEndpoints(IEndpointRouteBuilder endpoints)
		{
			endpoints.MapGet("/health/live", () => Results.Ok());
			endpoints.MapGet("/health/ready", context =>
			{
				context.Response.StatusCode = context.RequestServices.GetRequiredService<SecretsLoader>().Loaded ? StatusCodes.Status200OK : StatusCodes.Status503ServiceUnavailable;
				return Task.CompletedTask;
			});
			HordeEndpoints.Map(endpoints);
			AgentEndpoints.Map(endpoints);
			AdminEndpoints.Map(endpoints);
		}

		/// <summary>
		/// Loads, or on a fresh install creates, the install's static secrets once at start; secret store calls are async, DI factories are not.
		/// </summary>
		sealed class SecretsLoader : IHostedService
		{
			readonly ISecretStore _secrets;
			readonly BrokerOptions _options;
			readonly TimeProvider _time;
			readonly ILogger<TokenService> _logger;
			TokenService? _tokens;

			public SecretsLoader(ISecretStore secrets, IOptions<BrokerOptions> options, TimeProvider time, ILogger<TokenService> logger)
			{
				_secrets = secrets;
				_options = options.Value;
				_time = time;
				_logger = logger;
			}

			public bool Loaded => _tokens != null;

			public TokenService Tokens => _tokens ?? throw new InvalidOperationException("Secrets are not loaded yet.");

			public async Task StartAsync(CancellationToken cancellationToken)
				=> _tokens = await TokenService.CreateAsync(_secrets, _options.Install, _time, _logger, cancellationToken);

			public Task StopAsync(CancellationToken cancellationToken) => Task.CompletedTask;
		}
	}
}
