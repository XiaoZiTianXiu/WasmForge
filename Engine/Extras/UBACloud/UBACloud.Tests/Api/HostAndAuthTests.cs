// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Net;
using System.Net.Http.Headers;
using Amazon.AutoScaling;
using Amazon.AutoScaling.Model;
using Amazon.EC2;
using Amazon.EC2.Model;
using Amazon.SecretsManager;
using Amazon.SecretsManager.Model;
using EpicGames.Horde;
using Google.Api.Gax.Grpc;
using Google.Cloud.Compute.V1;
using Google.Cloud.SecretManager.V1;
using Google.Protobuf;
using Microsoft.AspNetCore.Builder;
using Microsoft.AspNetCore.Hosting;
using Microsoft.AspNetCore.Http;
using Microsoft.AspNetCore.Mvc.Testing;
using Microsoft.Extensions.Configuration;
using Microsoft.Extensions.DependencyInjection;
using Microsoft.Extensions.Hosting;
using Microsoft.Extensions.Options;
using Microsoft.VisualStudio.TestTools.UnitTesting;
using Moq;
using UBACloud.Api;
using UBACloud.Commands;
using UBACloud.Leases;
using UBACloud.Providers;
using UBACloud.Providers.Aws;
using UBACloud.Providers.Fake;
using UBACloud.Providers.Gcp;
using UBACloud.Tokens;

namespace UBACloud.Tests.Api
{
	/// <summary>
	/// Hosts <c>serve</c> in memory. Settings are layered over env and <c>--config</c>, and unmatched routes echo the resolved client IP.
	/// </summary>
	sealed class BrokerFactory : WebApplicationFactory<BrokerOptions>
	{
		readonly string[] _args;
		readonly IReadOnlyDictionary<string, string?> _settings;

		public BrokerFactory(IReadOnlyDictionary<string, string?>? settings = null, params string[] args)
		{
			_args = args;
			_settings = settings ?? new Dictionary<string, string?>
			{
				["UBACloud:Cloud"] = "fake",
				["UBACloud:Install"] = "t7",
			};
		}

		/// <summary>
		/// Runs after the broker's registrations, e.g. to replace a cloud secret store.
		/// </summary>
		public Action<IServiceCollection>? ConfigureTestServices { get; init; }

		protected override IHostBuilder CreateHostBuilder() => ServeCommand.CreateHostBuilder(_args);

		protected override void ConfigureWebHost(IWebHostBuilder builder)
		{
			builder.ConfigureAppConfiguration(config => config.AddInMemoryCollection(_settings));
			builder.ConfigureServices(services => services.AddSingleton<IStartupFilter, EchoClientIpFilter>());
			if (ConfigureTestServices != null)
			{
				builder.ConfigureServices(ConfigureTestServices);
			}
		}

		sealed class EchoClientIpFilter : IStartupFilter
		{
			public Action<IApplicationBuilder> Configure(Action<IApplicationBuilder> next) => app =>
			{
				next(app);
				app.Run(context => context.Response.WriteAsync($"ip={ClientIp.Get(context)}"));
			};
		}
	}

	[TestClass]
	public class HostAndAuthTests
	{
		const string AdminSecret = "dev-admin";

		static readonly string[] s_protectedRoutes =
		{
			"GET /api/v1/server/info",
			"GET /api/v1/server/auth",
			"POST /api/v2/compute/_cluster",
			"POST /api/v2/compute/default",
			"POST /api/v2/compute/default/resource-needs",
			"POST /api/v2/compute/default/uba-cache",
			"POST /v1/admin/tokens",
			"GET /v1/admin/status",
			"GET /v1/admin/whoami",
			"POST /v1/admin/tokens/alice/revoke",
			"GET /no/such/route",
			// The sweep skips auth by exact path only.
			"POST /v1/admin/sweep/x",
			"POST /v1/admin/sweepx",
			"POST /v1/admin/Sweep/x",
			"GET /V1/ADMIN/STATUS",
		};

		static HttpRequestMessage Request(string route, string? authorization = null)
		{
			string[] parts = route.Split(' ');
			HttpRequestMessage request = new HttpRequestMessage(new HttpMethod(parts[0]), parts[1]);
			if (authorization != null)
			{
				request.Headers.TryAddWithoutValidation("Authorization", authorization);
			}
			return request;
		}

		static async Task AssertEmpty401Async(HttpClient client, HttpRequestMessage request)
		{
			HttpResponseMessage response = await client.SendAsync(request);
			string body = await response.Content.ReadAsStringAsync();
			Assert.AreEqual(HttpStatusCode.Unauthorized, response.StatusCode, request.RequestUri?.ToString());
			Assert.AreEqual("", body, request.RequestUri?.ToString());
		}

		static async Task<string> ResolvedIpAsync(BrokerFactory factory, Action<HttpRequestMessage> decorate)
		{
			HttpClient client = factory.CreateClient();
			HttpRequestMessage request = Request("GET /echo-ip", "Bearer " + AdminSecret);
			decorate(request);
			HttpResponseMessage response = await client.SendAsync(request);
			Assert.AreEqual(HttpStatusCode.OK, response.StatusCode);
			return await response.Content.ReadAsStringAsync();
		}

		[TestMethod]
		public async Task Fake_cloud_serves_health_ready()
		{
			using BrokerFactory factory = new BrokerFactory();
			HttpClient client = factory.CreateClient();

			HttpResponseMessage ready = await client.GetAsync("/health/ready");
			HttpResponseMessage live = await client.GetAsync("/health/live");

			Assert.AreEqual(HttpStatusCode.OK, ready.StatusCode);
			Assert.AreEqual(HttpStatusCode.OK, live.StatusCode);
			Assert.IsInstanceOfType<FakeProvider>(factory.Services.GetRequiredService<IHelperProvider>());
			Assert.IsInstanceOfType<FakeSecretStore>(factory.Services.GetRequiredService<ISecretStore>());
		}

		[TestMethod]
		public async Task Options_bind_from_UBACloud_env_and_json_file()
		{
			string path = Path.Combine(Path.GetTempPath(), $"ubacloud-{Guid.NewGuid():N}.json");
			await File.WriteAllTextAsync(path, """{ "UBACloud": { "Install": "fromjson", "CasPartition": "User", "Limits": { "CoresPerHelper": 16, "MaxHelpers": 3 } } }""");
			Environment.SetEnvironmentVariable("UBACloud__Cloud", "fake");
			Environment.SetEnvironmentVariable("UBACloud__ClientIpSource", "ForwardedFor");
			Environment.SetEnvironmentVariable("UBACloud__ForwardedForFromEnd", "2");
			Environment.SetEnvironmentVariable("UBACloud__StaticHelpers", "true");
			try
			{
				using BrokerFactory factory = new BrokerFactory(new Dictionary<string, string?>(), "--config", path);

				BrokerOptions options = factory.Services.GetRequiredService<IOptions<BrokerOptions>>().Value;

				Assert.AreEqual("fake", options.Cloud);
				Assert.AreEqual("fromjson", options.Install);
				Assert.AreEqual(ClientIpSource.ForwardedFor, options.ClientIpSource);
				Assert.AreEqual(2, options.ForwardedForFromEnd);
				Assert.AreEqual(CasPartition.User, options.CasPartition);
				Assert.AreEqual(16, options.Limits.CoresPerHelper);
				Assert.AreEqual(3, options.Limits.MaxHelpers);
				Assert.IsTrue(factory.Services.GetRequiredService<FakeProvider>().StaticHelpers);
			}
			finally
			{
				Environment.SetEnvironmentVariable("UBACloud__Cloud", null);
				Environment.SetEnvironmentVariable("UBACloud__ClientIpSource", null);
				Environment.SetEnvironmentVariable("UBACloud__ForwardedForFromEnd", null);
				Environment.SetEnvironmentVariable("UBACloud__StaticHelpers", null);
				File.Delete(path);
			}
		}

		[TestMethod]
		public void Azure_cloud_resolves_AzureProvider_from_env()
		{
			Dictionary<string, string> env = new Dictionary<string, string>
			{
				["UBACloud__Cloud"] = "azure",
				["UBACloud__Install"] = "t27",
				["UBACloud__Azure__SubscriptionId"] = "00000000-0000-0000-0000-000000000027",
				["UBACloud__Azure__ResourceGroup"] = "ubacloud-t27",
				["UBACloud__Azure__SpotScaleSet"] = "ubacloud-t27-spot",
				["UBACloud__Azure__OnDemandScaleSet"] = "ubacloud-t27-ondemand",
				["UBACloud__Azure__KeyVaultUri"] = "https://ubacloud-t27.vault.azure.net/",
			};
			foreach (KeyValuePair<string, string> pair in env)
			{
				Environment.SetEnvironmentVariable(pair.Key, pair.Value);
			}
			try
			{
				// The Key Vault store would reach the network on start; the fake keeps the host offline.
				using BrokerFactory factory = new BrokerFactory(new Dictionary<string, string?>())
				{
					ConfigureTestServices = services => services.AddSingleton<ISecretStore, FakeSecretStore>(),
				};

				Assert.IsInstanceOfType<UBACloud.Providers.Azure.AzureProvider>(factory.Services.GetRequiredService<IHelperProvider>());
				UBACloud.Providers.Azure.AzureOptions options = factory.Services.GetRequiredService<IOptions<UBACloud.Providers.Azure.AzureOptions>>().Value;
				Assert.AreEqual("ubacloud-t27-spot", options.SpotScaleSet);
				Assert.AreEqual("ubacloud-t27-ondemand", options.OnDemandScaleSet);
			}
			finally
			{
				foreach (string key in env.Keys)
				{
					Environment.SetEnvironmentVariable(key, null);
				}
			}
		}

		[TestMethod]
		public async Task Aws_cloud_resolves_AwsProvider_from_env()
		{
			Dictionary<string, string> env = new Dictionary<string, string>
			{
				["UBACloud__Cloud"] = "aws",
				["UBACloud__Install"] = "t23",
				["UBACloud__Aws__Region"] = "eu-west-1",
				["UBACloud__Aws__SpotAsg"] = "ubacloud-t23-spot",
				["UBACloud__Aws__OnDemandAsg"] = "ubacloud-t23-ondemand",
				["UBACloud__Aws__StockoutCodes__0"] = "CustomCapacityCode",
			};
			Dictionary<string, string> secrets = new Dictionary<string, string>
			{
				["ubacloud-t23-signing"] = Convert.ToBase64String(new byte[32]),
				["ubacloud-t23-admin"] = AdminSecret,
				["ubacloud-t23-users"] = "{}",
			};
			Mock<IAmazonSecretsManager> secretClient = new Mock<IAmazonSecretsManager>();
			secretClient.Setup(x => x.GetSecretValueAsync(It.IsAny<GetSecretValueRequest>(), It.IsAny<CancellationToken>()))
				.Returns<GetSecretValueRequest, CancellationToken>((r, _) => Task.FromResult(new GetSecretValueResponse { SecretString = secrets[r.SecretId] }));
			Mock<IAmazonAutoScaling> autoScaling = new Mock<IAmazonAutoScaling>();
			autoScaling.Setup(x => x.DescribeAutoScalingGroupsAsync(It.IsAny<DescribeAutoScalingGroupsRequest>(), It.IsAny<CancellationToken>()))
				.ReturnsAsync(new DescribeAutoScalingGroupsResponse { AutoScalingGroups = new List<AutoScalingGroup> { new AutoScalingGroup { AutoScalingGroupName = "ubacloud-t23-spot" }, new AutoScalingGroup { AutoScalingGroupName = "ubacloud-t23-ondemand" } } });
			autoScaling.Setup(x => x.DescribeScalingActivitiesAsync(It.IsAny<DescribeScalingActivitiesRequest>(), It.IsAny<CancellationToken>()))
				.ReturnsAsync(new DescribeScalingActivitiesResponse());
			Mock<IAmazonEC2> ec2 = new Mock<IAmazonEC2>();
			ec2.Setup(x => x.DescribeInstancesAsync(It.IsAny<DescribeInstancesRequest>(), It.IsAny<CancellationToken>()))
				.ReturnsAsync(new DescribeInstancesResponse());
			foreach (KeyValuePair<string, string> pair in env)
			{
				Environment.SetEnvironmentVariable(pair.Key, pair.Value);
			}
			try
			{
				using BrokerFactory factory = new BrokerFactory(new Dictionary<string, string?>())
				{
					ConfigureTestServices = services =>
					{
						services.AddSingleton(autoScaling.Object);
						services.AddSingleton(ec2.Object);
						services.AddSingleton(secretClient.Object);
					},
				};
				HttpClient client = factory.CreateClient();

				HttpResponseMessage ready = await client.GetAsync("/health/ready");

				Assert.AreEqual(HttpStatusCode.OK, ready.StatusCode);
				Assert.IsInstanceOfType<AwsProvider>(factory.Services.GetRequiredService<IHelperProvider>());
				Assert.IsInstanceOfType<AwsSecretStore>(factory.Services.GetRequiredService<ISecretStore>());
				AwsOptions options = factory.Services.GetRequiredService<AwsOptions>();
				Assert.AreEqual("eu-west-1", options.Region);
				Assert.AreEqual("ubacloud-t23-spot", options.SpotAsg);
				Assert.AreEqual("ubacloud-t23-ondemand", options.OnDemandAsg);
				CollectionAssert.AreEqual(new[] { "CustomCapacityCode" }, options.StockoutCodes, "configured codes replace the defaults");
				await factory.Services.GetRequiredService<IHelperProvider>().ListAsync(CancellationToken.None);
				ec2.Verify(x => x.DescribeInstancesAsync(It.Is<DescribeInstancesRequest>(r => r.Filters.Any(f => f.Name == "tag:ubacloud-install" && f.Values.SequenceEqual(new[] { "t23" }))), It.IsAny<CancellationToken>()), "the install is UBACloud__Install");
			}
			finally
			{
				foreach (string key in env.Keys)
				{
					Environment.SetEnvironmentVariable(key, null);
				}
			}
		}

		[TestMethod]
		public async Task Gcp_cloud_resolves_GcpProvider_from_env()
		{
			Dictionary<string, string> env = new Dictionary<string, string>
			{
				["UBACloud__Cloud"] = "gcp",
				["UBACloud__Install"] = "t17",
				["UBACloud__Gcp__Project"] = "proj",
				["UBACloud__Gcp__Zone"] = "europe-west4-a",
				["UBACloud__Gcp__SpotMig"] = "ubacloud-t17-spot",
				["UBACloud__Gcp__OnDemandMig"] = "ubacloud-t17-ondemand",
				["UBACloud__Gcp__BrokerUrl"] = "https://broker.example",
				["UBACloud__Gcp__StockoutCodes__0"] = "CUSTOM_CODE",
			};
			Dictionary<string, string> secrets = new Dictionary<string, string>
			{
				["projects/proj/secrets/ubacloud-t17-signing/versions/latest"] = Convert.ToBase64String(new byte[32]),
				["projects/proj/secrets/ubacloud-t17-admin/versions/latest"] = AdminSecret,
				["projects/proj/secrets/ubacloud-t17-users/versions/latest"] = "{}",
			};
			Mock<SecretManagerServiceClient> secretClient = new Mock<SecretManagerServiceClient>();
			secretClient.Setup(x => x.AccessSecretVersionAsync(It.IsAny<AccessSecretVersionRequest>(), It.IsAny<CallSettings>()))
				.Returns<AccessSecretVersionRequest, CallSettings>((r, _) => Task.FromResult(new AccessSecretVersionResponse { Payload = new SecretPayload { Data = ByteString.CopyFromUtf8(secrets[r.Name]) } }));
			foreach (KeyValuePair<string, string> pair in env)
			{
				Environment.SetEnvironmentVariable(pair.Key, pair.Value);
			}
			try
			{
				using BrokerFactory factory = new BrokerFactory(new Dictionary<string, string?>())
				{
					ConfigureTestServices = services =>
					{
						services.AddSingleton(new Mock<InstanceGroupManagersClient>().Object);
						services.AddSingleton(new Mock<InstancesClient>().Object);
						services.AddSingleton(secretClient.Object);
					},
				};
				HttpClient client = factory.CreateClient();

				HttpResponseMessage ready = await client.GetAsync("/health/ready");

				Assert.AreEqual(HttpStatusCode.OK, ready.StatusCode);
				Assert.IsInstanceOfType<GcpProvider>(factory.Services.GetRequiredService<IHelperProvider>());
				Assert.IsInstanceOfType<GcpSecretStore>(factory.Services.GetRequiredService<ISecretStore>());
				GcpOptions options = factory.Services.GetRequiredService<GcpOptions>();
				Assert.AreEqual("proj", options.Project);
				Assert.AreEqual("europe-west4-a", options.Zone);
				Assert.AreEqual("ubacloud-t17-spot", options.SpotMig);
				Assert.AreEqual("ubacloud-t17-ondemand", options.OnDemandMig);
				Assert.AreEqual("https://broker.example", options.BrokerUrl);
				CollectionAssert.AreEqual(new[] { "CUSTOM_CODE" }, options.StockoutCodes, "configured codes replace the defaults");
			}
			finally
			{
				foreach (string key in env.Keys)
				{
					Environment.SetEnvironmentVariable(key, null);
				}
			}
		}

		[TestMethod]
		public void Missing_install_fails_on_start()
		{
			using BrokerFactory factory = new BrokerFactory(new Dictionary<string, string?> { ["UBACloud:Cloud"] = "fake" });

			Assert.ThrowsExactly<OptionsValidationException>(() => factory.CreateClient());
		}

		[TestMethod]
		public async Task Serve_with_unknown_argument_prints_usage_and_exits_2()
		{
			StringWriter error = new StringWriter();

			int exitCode = await ServeCommand.RunAsync(new[] { "--bogus" }, error);

			Assert.AreEqual(2, exitCode);
			StringAssert.Contains(error.ToString(), "--config");
		}

		[TestMethod]
		public void Lease_services_are_shared_singletons_with_defaults()
		{
			using BrokerFactory factory = new BrokerFactory();
			IServiceProvider services = factory.Services;

			Assert.AreSame(services.GetRequiredService<FakeProvider>(), services.GetRequiredService<IHelperProvider>());
			Assert.AreSame(services.GetRequiredService<LeaseBook>(), services.GetRequiredService<LeaseBook>());
			Assert.AreSame(services.GetRequiredService<Sizer>(), services.GetRequiredService<Sizer>());
			Assert.AreSame(services.GetRequiredService<Reconciler>(), services.GetRequiredService<Reconciler>());
			Assert.AreSame(services.GetRequiredService<LeaseService>(), services.GetRequiredService<LeaseService>());
			Assert.AreSame(services.GetRequiredService<TokenService>(), services.GetRequiredService<TokenService>());
			BrokerLimits limits = services.GetRequiredService<IOptions<BrokerOptions>>().Value.Limits;
			Assert.AreEqual((5, 12, 100, 32, 8), (limits.WarmMinutes, limits.MaxLifetimeHours, limits.MaxLeasesPerHelper, limits.CoresPerHelper, limits.MaxHelpers));
		}

		[TestMethod]
		public void Json_options_use_horde_serializer()
		{
			using BrokerFactory factory = new BrokerFactory();

			Microsoft.AspNetCore.Http.Json.JsonOptions options = factory.Services.GetRequiredService<IOptions<Microsoft.AspNetCore.Http.Json.JsonOptions>>().Value;

			Assert.IsTrue(options.SerializerOptions.Converters.Any(x => x is BinaryIdJsonConverterFactory));
		}

		[TestMethod]
		public async Task Missing_token_is_401_on_every_endpoint()
		{
			using BrokerFactory factory = new BrokerFactory();
			HttpClient client = factory.CreateClient();

			foreach (string route in s_protectedRoutes)
			{
				await AssertEmpty401Async(client, Request(route));
			}
			HttpResponseMessage agent = await client.SendAsync(Request("POST /v1/agent/register"));
			Assert.AreNotEqual(HttpStatusCode.Unauthorized, agent.StatusCode);
			HttpResponseMessage sweep = await client.SendAsync(Request("POST /v1/admin/sweep"));
			Assert.AreEqual(HttpStatusCode.OK, sweep.StatusCode, "the scheduler's sweep carries no secret");
		}

		[TestMethod]
		public async Task Malformed_token_is_401()
		{
			using BrokerFactory factory = new BrokerFactory();
			HttpClient client = factory.CreateClient();

			foreach (string authorization in new[] { "Bearer garbage", "Bearer ", "Bearer", "Basic " + AdminSecret, AdminSecret, "Bearer a.b.c" })
			{
				await AssertEmpty401Async(client, Request("GET /v1/admin/status", authorization));
			}
			HttpResponseMessage valid = await client.SendAsync(Request("GET /no/such/route", "Bearer " + AdminSecret));
			Assert.AreEqual(HttpStatusCode.OK, valid.StatusCode, "a valid bearer passes auth and reaches the pipeline end");
		}

		[TestMethod]
		public async Task Server_auth_is_401()
		{
			using BrokerFactory factory = new BrokerFactory();
			HttpClient client = factory.CreateClient();
			string developer = await factory.Services.GetRequiredService<TokenService>().MintForUserAsync("dev", 4, null, CancellationToken.None);

			await AssertEmpty401Async(client, Request("GET /api/v1/server/auth"));
			await AssertEmpty401Async(client, Request("GET /api/v1/server/auth", "Bearer " + developer));
			await AssertEmpty401Async(client, Request("GET /api/v1/server/auth", "Bearer " + AdminSecret));
		}

		[TestMethod]
		public async Task Developer_token_passes_auth()
		{
			using BrokerFactory factory = new BrokerFactory();
			string developer = await factory.Services.GetRequiredService<TokenService>().MintForUserAsync("dev", 4, null, CancellationToken.None);
			HttpClient client = factory.CreateClient();
			client.DefaultRequestHeaders.Authorization = new AuthenticationHeaderValue("Bearer", developer);

			HttpResponseMessage response = await client.GetAsync("/no/such/route");

			Assert.AreEqual(HttpStatusCode.OK, response.StatusCode);
		}

		[TestMethod]
		public async Task Forwarded_for_from_end_wins_over_spoofed_prefix()
		{
			Dictionary<string, string?> settings = new Dictionary<string, string?>
			{
				["UBACloud:Cloud"] = "fake",
				["UBACloud:Install"] = "t7",
				["UBACloud:ClientIpSource"] = "ForwardedFor",
				["UBACloud:ForwardedForFromEnd"] = "1",
			};
			using BrokerFactory factory = new BrokerFactory(settings);

			string single = await ResolvedIpAsync(factory, r => r.Headers.Add("X-Forwarded-For", "1.1.1.1, 198.51.100.7"));
			string split = await ResolvedIpAsync(factory, r =>
			{
				r.Headers.Add("X-Forwarded-For", "1.1.1.1");
				r.Headers.Add("X-Forwarded-For", "198.51.100.8:4711");
			});
			string mapped = await ResolvedIpAsync(factory, r => r.Headers.Add("X-Forwarded-For", "::ffff:198.51.100.9"));
			string missing = await ResolvedIpAsync(factory, r => { });

			Assert.AreEqual("ip=198.51.100.7", single);
			Assert.AreEqual("ip=198.51.100.8", split);
			Assert.AreEqual("ip=198.51.100.9", mapped);
			Assert.AreEqual("ip=", missing);
		}

		[TestMethod]
		public async Task Forwarded_for_shorter_than_index_is_unresolved()
		{
			Dictionary<string, string?> settings = new Dictionary<string, string?>
			{
				["UBACloud:Cloud"] = "fake",
				["UBACloud:Install"] = "t7",
				["UBACloud:ClientIpSource"] = "ForwardedFor",
				["UBACloud:ForwardedForFromEnd"] = "2",
			};
			using BrokerFactory factory = new BrokerFactory(settings);

			string two = await ResolvedIpAsync(factory, r => r.Headers.Add("X-Forwarded-For", "203.0.113.1, 10.0.0.1"));
			string one = await ResolvedIpAsync(factory, r => r.Headers.Add("X-Forwarded-For", "10.0.0.1"));

			Assert.AreEqual("ip=203.0.113.1", two);
			Assert.AreEqual("ip=", one);
		}

		[TestMethod]
		public async Task Lambda_request_context_source_ip()
		{
			Dictionary<string, string?> settings = new Dictionary<string, string?>
			{
				["UBACloud:Cloud"] = "fake",
				["UBACloud:Install"] = "t7",
				["UBACloud:ClientIpSource"] = "LambdaRequestContext",
			};
			using BrokerFactory factory = new BrokerFactory(settings);

			string http = await ResolvedIpAsync(factory, r =>
			{
				r.Headers.Add("X-Forwarded-For", "1.1.1.1");
				r.Headers.Add("x-amzn-request-context", """{"http":{"method":"POST","sourceIp":"203.0.113.9"}}""");
			});
			string rest = await ResolvedIpAsync(factory, r => r.Headers.Add("x-amzn-request-context", """{"identity":{"sourceIp":"2001:db8::5"}}"""));
			string garbage = await ResolvedIpAsync(factory, r => r.Headers.Add("x-amzn-request-context", "not json"));

			Assert.AreEqual("ip=203.0.113.9", http);
			Assert.AreEqual("ip=2001:db8::5", rest);
			Assert.AreEqual("ip=", garbage);
		}
	}
}
