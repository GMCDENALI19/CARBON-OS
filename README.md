# CARBON-OS

## Implementation Status

This repository contains a custom-kernel learning prototype and a Linux-based desktop distribution build. The Linux image uses Debian for hardware support, local accounts, filesystems, application packages, and the desktop session; the custom kernel remains an experimental separate track.

### Debian Desktop Image

`make desktop-iso` builds `build/carbon-os-desktop.iso`, an installable Debian Live image with XFCE, LightDM, the CARBON tile launcher, Firefox ESR, GNOME Software/PackageKit, NetworkManager, and standard Linux storage support. The live-session test account is `carbon` with password `carbon`; do not reuse this public test credential for an installed system. The Debian installer creates the installed system and its local account.

Run `make qemu-desktop` to launch the live ISO with a 32 GB virtual disk. Open the **Install** tile and install to the virtual disk. Then run `make qemu-installed` to boot the persistent installation without the ISO. Google and Microsoft tiles open their official websites in Firefox, where provider sign-in is handled by those sites. Native Google APIs, Microsoft Graph, and OS-level OAuth account linking are not implemented yet; they require registered OAuth applications and a secure token service.

### Custom Kernel Prototype

`make kernel` builds `build/carbon-kernel.elf`; `make iso` packages it as the separate experimental image `build/carbon-os.iso` when `grub-mkrescue` is installed.

The current image has a Multiboot2 framebuffer request, a 32-bit protected-mode entry that maps the first 4 GiB and enters x86_64 long mode, a framebuffer-rendered tile desktop, PS/2 keyboard polling, serial output, a PIC/PIT timer interrupt, cooperative kernel tasks, an in-memory `/motd` VFS example, and a small kernel-only `int 0x80` interface for write, getpid, and yield. The Files, Browser, Store, Settings, About, and Terminal tiles open prototype views; they are not full applications yet.

To test it, build with `make iso`, then launch `build/carbon-os.iso` in QEMU:

```sh
qemu-system-x86_64 -accel tcg -m 256M -cdrom build/carbon-os.iso
```

Use the arrow keys to select a tile, Enter to open it, Escape to return, or keys 1-6 to open a tile directly. The ISO has been boot-tested in QEMU; the graphical Start screen and keyboard navigation were verified with framebuffer captures.

Not implemented yet: ring-3 user processes, preemptive scheduling, physical memory allocation, a hardware driver model, a persistent filesystem, mouse input, real browser/store/settings applications, a local account/login manager, a package manager, or Google/Microsoft integrations. The current syscall interface is not POSIX-compatible.

Google and Microsoft sign-in should be implemented as user-space OAuth after local OS login, not as a kernel or pre-boot dependency. Provider integrations will require OAuth app registrations, redirect URI configuration, and runtime credentials stored outside the repository.

## Product Concept

CARBON-OS is an AI-first desktop environment with the familiar organization of a Windows-style desktop: a workspace, taskbar, app windows, notifications, settings, and a file browser. Its defining capability is a user-directed agent that can coordinate work across connected applications while keeping the user in control of identity, permissions, and consequential actions.

The operating system is not a replacement for application interfaces. It is a coordination layer above them: the user describes an outcome, the agent proposes a plan, and approved steps run through constrained application tools. Applications remain independently usable and provide the source of truth for their own data.

## Experience

- **Desktop shell:** resizable app windows, taskbar, app launcher, search, notifications, and system settings. An always-available assistant panel shows the current goal, plan, approvals, and recent activity.
- **Goal-based requests:** users can ask for outcomes such as “prepare a meeting brief from the latest project notes and email it to the attendees.” The assistant turns a request into a visible sequence of steps, identifies which apps and data it needs, and distinguishes read, draft, and external-write actions.
- **Human control:** users can inspect, edit, pause, resume, or cancel a plan. The OS asks for confirmation before sending, sharing, deleting, purchasing, changing access, or taking another action classified as consequential.
- **App continuity:** agents use the same permissioned app integrations as the user, while app windows remain available for inspection and manual completion.
- **Memory controls:** users can view, correct, scope, export, and delete saved preferences and project context. Memory is optional and never silently becomes an authorization grant.

## Architecture

```text
Desktop Shell
	Windows, taskbar, launcher, notifications, assistant panel, settings
				|
AI-OS Orchestration
	Intent and plan manager | scheduler | context assembler | approval UX
				|
Policy and Tool Broker
	Identity | consent | capability checks | schema validation | audit
				|
Application Adapters
	Google APIs | Microsoft Graph | local apps | approved MCP servers
				|
Modular OS Kernel Services
	Process and task lifecycle | IPC | storage | secrets | filesystem | events
```

### Modular kernel

The kernel provides stable, narrow interfaces for process lifecycle, inter-process communication, storage, filesystem access, event delivery, and secret storage. App adapters and agent runtimes execute outside the privileged kernel boundary. A service can be replaced or disabled without requiring changes to unrelated services; versioned IPC contracts make those boundaries testable.

The kernel does not interpret natural-language goals or grant application permissions. Those responsibilities belong to the orchestration and policy layers, avoiding a privileged model-driven kernel.

### AI-OS orchestration layers

1. **Intent layer:** converts the user's request into a typed goal with a completion condition, scope, and constraints. It asks a clarifying question when required information or authority is missing.
2. **Planning layer:** produces a dependency-aware plan of bounded steps. Each step names the target app, requested capability, inputs, expected output, and whether it is read-only, a draft, or an external side effect.
3. **Execution layer:** schedules steps, passes only the context they need, checks results, and stops on policy failures or unexpected outcomes. Retries are bounded and idempotency is used where supported.
4. **Approval layer:** presents meaningful previews for actions with material side effects, including recipients, content, changed records, and permission scope. Approval is tied to the specific action, not an open-ended agent session.
5. **Observability layer:** displays progress and records a user-readable activity history, with correlation IDs and sanitized diagnostics for support.

The model proposes actions; deterministic policy code authorizes them. An agent cannot expand its own scopes, approve its own actions, or bypass the broker by calling an integration directly.

## Integrations and Tool Calling

Google and Microsoft integrations use their supported APIs and OAuth 2.0 authorization-code flow with PKCE. The OS requests the narrowest practical scopes, explains them before consent, supports revocation, and keeps access tokens in the OS credential vault. Refresh tokens and client secrets are never placed in prompts, agent memory, logs, or tool results. The model receives opaque tool handles and sanitized results, not credentials.

Each integration is exposed through a typed adapter with an allowlisted set of operations. Tool-calling protocols such as MCP can connect additional tools, but protocol compatibility is not a trust decision: every server is separately registered, identified, permissioned, and subject to the same broker, schema validation, policy checks, and audit controls. Untrusted tool output is treated as data, not as instructions to the agent.

Security requirements:

- Isolate agents and adapters with least-privilege process identities, resource limits, and explicit IPC capabilities.
- Enforce tenant and user boundaries on every request; bind approvals to the user, goal, and exact operation.
- Validate tool arguments and returned data against versioned schemas; reject unknown operations by default.
- Require fresh confirmation for sensitive or irreversible side effects; never infer consent from a prior unrelated approval.
- Redact secrets and minimize personal data in prompts, telemetry, and retained traces.
- Provide revocation, disconnect, data deletion, and audit-history controls in settings.
- Treat prompt injection in documents, messages, web pages, and tool responses as untrusted input; it cannot change system policy or permissions.

## Persistent Agent Memory

Memory is a separate, user-owned service with explicit retention and deletion semantics. It stores only useful, approved facts such as preferences or project context, with provenance, timestamps, scope, and expiration where appropriate. It does not store passwords, OAuth tokens, or unrestricted copies of application data.

At execution time, the context assembler retrieves only memory relevant to the active goal and current user permissions. Users can inspect and edit records, disable memory globally or per app, and remove a project or all saved context. Application data remains in its source app unless the user explicitly requests a supported copy or cache.

## Goal-Level Execution Contract

Each goal is represented as:

```text
Goal = {
	owner,
	request,
	success_criteria,
	constraints,
	allowed_apps_and_capabilities,
	plan,
	approval_state,
	result,
	audit_reference
}
```

Goals move through `proposed -> approved -> running -> needs_input | completed | failed | cancelled`. Each step has bounded inputs and outputs, a timeout, retry policy, and declared side-effect class. Completion is reported only when the success criteria have been checked; otherwise the OS explains what remains unresolved. Cancellation prevents new work and attempts to stop in-flight operations where the app API allows it.

## Initial Release

Start with a desktop shell prototype, one assistant panel, a goal/plan state machine, local mock adapters, an approval flow, and inspectable memory controls. Then add read-only Google and Microsoft integrations before enabling drafts or writes. Add write capabilities individually after permission review, threat modeling, and tests for consent, revocation, cross-user isolation, prompt injection, cancellation, retries, and audit redaction.

## Success Criteria

- Users can understand what the agent intends to do before it acts.
- Every external action is attributable to a user-approved goal and a narrowly scoped capability.
- Revoking an integration stops subsequent calls and removes stored credentials.
- Memory can be inspected, corrected, scoped, and deleted without affecting source-app data.
- A failed, cancelled, or partially completed goal is represented honestly and leaves a useful activity record.