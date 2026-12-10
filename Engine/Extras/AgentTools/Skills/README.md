# Agent skills (UE 5.9)

Markdown agent skills: a `SKILL.md` (front matter `name` and `description`, then instructions) in its own folder,
with the scripts only that skill uses in `scripts/` beside it.

```
<root>/Skills/<name>/SKILL.md
<root>/Skills/<name>/scripts/...
```

The Toolset Registry's Markdown skill loader (5.9 only) lists these through AgentSkillToolset (`ListSkills`,
`GetSkills`), so any agent on the editor's MCP server can find them. It scans:

| Root | Skill key |
|---|---|
| `<Plugin>/Skills/` of every enabled plugin | `/Skills/<Plugin>/<name>` |
| `Engine/Platforms/<Platform>/Skills/` | `/Skills/Platforms/<Platform>/<name>` |
| `Engine/Extras/AgentTools/Skills/` (this folder) | `/Skills/Engine/<name>` |
| `<Project>/Skills/` | `/Skills/Project/<name>` |

Where a skill goes:

- **Engine-wide skills** (builds, logs, headless runs, size, UBA cloud): here.
- **Skills about one plugin's features**: that plugin's `Skills/` folder, so they come and go with the plugin.
- **Skills about one platform**: `Engine/Platforms/<Platform>/Skills/`, so platforms stay separable.
- **Guidance tied to a toolset's tools inside the editor**: a UAgentSkill class (`@agent_skill`) in that toolset's
  plugin.

Scripts used by several skills (`ue_log_digest.py`, `ue_crash_triage.py`, `ue_instances.py`, `uc_client.py`, `run/`,
`look/`) stay in `Engine/Extras/AgentTools/`; each `SKILL.md` names the scripts it uses. Don't create a plugin only to
carry a skill.
