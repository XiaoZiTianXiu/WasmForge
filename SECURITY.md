# **Security Policy**

## **Reporting a Vulnerability**

**Do not open a public GitHub Issue, Discussion, or pull request to report a security vulnerability.**

Public disclosure before a fix is available puts all Unreal Engine users at risk.

Report vulnerabilities through Epic Games' security channels:

**Primary \- Epic Games HackerOne bug bounty program:** [https\://hackerone.com/epicgames](https://hackerone.com/epicgames)

HackerOne is Epic's primary intake channel for external security reports. Submissions are triaged by a dedicated team and routed to the Unreal Engine maintainers. 

**Alternative \- Epic Games Vulnerability Disclosure Program (no bounty):** [https\://hackerone.com/epicgames-vdp](https://hackerone.com/epicgames-vdp)

The Vulnerability Disclosure Program (VDP) is intended for researchers who want to responsibly disclose a vulnerability **without seeking a bounty**. Reports submitted through the VDP receive the same private triage and may also seek coordinated disclosure.

**Questions or problems submitting:** [security@epicgames.com](mailto:security@epicgames.com)

## **Safe Harbor**

Epic doesn't pursue legal action against researchers acting in good faith under this policy.

## **What to Include in Your Report**

Include as much of the following as you can:

* A description of the vulnerability and how it can be exploited  
* Step-by-step reproduction instructions, or a minimal reproduction project  
* The Unreal Engine version(s) affected (shown in **Help \> About Unreal Editor**, or in Engine/Build/Build.version for source builds), including the changelist or commit if you built from source  
* Your operating system, CPU architecture, and target platform (if the issue affects a packaged project)  
* An assessment of the impact \- what can an attacker do if this is exploited?  
* Your name and affiliation (for convenience \- anonymity is also fine; just say so)  
* Your preferred embargo duration, if you have one

## **Response Timeline**

Response timeline targets are defined on Epic's HackerOne program pages. Review the timeline targets for the [bug bounty program](https://hackerone.com/epicgames) or the [Vulnerability Disclosure Program](https://hackerone.com/epicgames-vdp), depending on which program you submit through.

If you do not receive an acknowledgement within the target timeline then please follow up in your HackerOne submission.

## **Disclosure Policy**

Epic coordinates public disclosure according to the disclosure policy of the HackerOne program you submit through. Review the disclosure terms for the [bug bounty program](https://hackerone.com/epicgames) or the [Vulnerability Disclosure Program](https://hackerone.com/epicgames-vdp) before submitting.

## **Scope**

The following are in scope for Unreal Engine security reports:

* Unreal Engine runtime code, including code that ships in packaged projects  
* Unreal Editor  
* Engine networking, replication, and online subsystems  
* Engine-provided servers and services, such as Pixel Streaming and dedicated server builds  
* Build and deployment tooling distributed with the engine (for example, UnrealBuildTool and Unreal Automation Tool)  
* Plugins and modules distributed by Epic as part of the engine

The following are generally out of scope:

* Vulnerabilities in third-party dependencies \- report these to the upstream project; we coordinate patches but credit goes upstream  
* Vulnerabilities in third-party projects, plugins, or Marketplace/Fab content not distributed by Epic as part of the engine  
* Vulnerabilities introduced by a licensee's own modifications to engine source  
* Issues already publicly disclosed in GitHub Issues  
* Denial-of-service attacks that require direct privileged access to the server

**Note:** This list is subject to change. Review the scope of Epic's [HackerOne program](https://hackerone.com/epicgames) for full details on what is in and out of scope.

## **Bug Bounty**

Epic maintains a public bug bounty program on [HackerOne](https://hackerone.com/epicgames). Unreal Engine is included in the program scope. Bounty amounts are defined on the HackerOne program page and depend on severity and impact.  
If you want to disclose a vulnerability without a bounty, use the [Vulnerability Disclosure Program](https://hackerone.com/epicgames-vdp) instead.
