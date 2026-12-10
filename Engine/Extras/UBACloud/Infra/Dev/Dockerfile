# Dev-only UBACloud helper and broker image; shipped helpers are VMs baked by Packer.
# Build context is the repository root (compose.yaml sets it); Dockerfile.dockerignore keeps the
# context to the bundled .NET SDK, the root props and the two source folders the build needs.
#   docker compose -f Engine/Extras/UBACloud/Infra/Dev/compose.yaml build

# --- publish: self-contained linux-x64 UBACloud with the engine's bundled SDK ---
FROM ubuntu:24.04 AS publish
RUN apt-get update \
	&& apt-get install -y --no-install-recommends ca-certificates libicu74 \
	&& rm -rf /var/lib/apt/lists/*
ENV DOTNET_CLI_TELEMETRY_OPTOUT=1 DOTNET_NOLOGO=1 DOTNET_SKIP_FIRST_TIME_EXPERIENCE=1
COPY Engine/Binaries/ThirdParty/DotNet/10.0/linux-x64 /dotnet
WORKDIR /src
COPY Directory.Build.props Directory.Build.targets Directory.Packages.props ./
COPY Engine/Source/Programs/Shared Engine/Source/Programs/Shared
COPY Engine/Extras/UBACloud/.editorconfig Engine/Extras/UBACloud/Directory.Build.props Engine/Extras/UBACloud/Directory.Packages.props Engine/Extras/UBACloud/
COPY Engine/Extras/UBACloud/UBACloud Engine/Extras/UBACloud/UBACloud
RUN /dotnet/dotnet publish Engine/Extras/UBACloud/UBACloud/UBACloud.csproj \
	-c Development -r linux-x64 --self-contained true -o /publish

# --- helper: bake.sh in container mode (no systemd units, fstab or iptables) ---
FROM ubuntu:24.04
ARG WINE_VERSION=10.0.0.0~noble-1
COPY --from=publish /publish /tmp/ubacloud-publish
COPY Engine/Extras/UBACloud/Infra/Image /tmp/ubacloud-image
RUN UBACLOUD_CONTAINER=1 WINE_VERSION=$WINE_VERSION /tmp/ubacloud-image/bake.sh /tmp/ubacloud-publish \
	&& rm -rf /tmp/ubacloud-publish /tmp/ubacloud-image /var/lib/apt/lists/*
USER ubashim
ENTRYPOINT ["/opt/ubacloud/UBACloud"]
