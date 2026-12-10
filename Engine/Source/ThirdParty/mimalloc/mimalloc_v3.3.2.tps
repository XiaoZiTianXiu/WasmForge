TPS
"<?xml version=""1.0"" encoding=""utf-8""?>
<TpsData xmlns:xsd=""http://www.w3.org/2001/XMLSchema"" xmlns:xsi=""http://www.w3.org/2001/XMLSchema-instance"">
  <Name>Mimalloc v3</Name>
  <!-- Software Name and Version  -->
<!-- Software Name: Mimalloc v3
    Download Link: https://github.com/microsoft/mimalloc
    Version: 3.3.2
    Notes: This is an upgrade to a library that is already in use. UBA team also requested a TPS for v3.3.1 previously which was approved here https://epicgames.slack.com/archives/C044ELS5NQ0/p1777568543632949?thread_ts=1777488976.647799&cid=C044ELS5NQ0

(The v3.3.2 version contains bug fixes but no new functionality afaik)
        -->
<Location>//Fortnite/Main/Engine/Source/ThirdParty/mimalloc/3.3.2/</Location>
<Function>The library acts as a memory allocator which manages memory allocations in the Core Unreal library. We use an older version currently (v2.0.0) to achieve the same thing</Function>
<Eula>https://github.com/microsoft/mimalloc/blob/main/LICENSE</Eula>
  <RedistributeTo>
<EndUserGroup></EndUserGroup>
    <EndUserGroup>P4</EndUserGroup>
    <EndUserGroup>Git</EndUserGroup>
  </RedistributeTo>
  <LicenseFolder>/Engine/Source/ThirdParty/Licenses</LicenseFolder>
</TpsData>
 "
