# PatientFence

## A patient measurement may arrive late. It cannot change patients.

**PatientFence is a QNX 8 prototype that keeps patient measurements tied to the correct patient while that work is still running.**

Built for the **QNX Global Hackathon 2026 — Robotics & Medical** category.

## Try PatientFence

**Live interactive demo:** [Open PatientFence](https://patientfence-production.up.railway.app)

**Interactive replay of a verified real-QNX session.** Railway hosts the replay, not QNX. Explore the recorded patient boundary, recovery and Truth Receipt without installing the native environment.

**Native demo video:** https://youtu.be/1XNr2DelVJO

See [hosted mode and deployment](docs/hosting.md) for the explicit native/replay boundary.


---

## The problem

Imagine this:

A device starts a patient measurement for **Maya**.

Before that patient measurement finishes, the clinician switches the device to **Jordan**.

A few seconds later, Maya's patient measurement finally arrives.

Who owns it?

If software simply looks at the patient who is selected **now**, Maya's late patient measurement can be attached to Jordan.

The patient measurement itself may be correct.

The patient can still be wrong.

PatientFence is built around one rule:

> **No patient measurement crosses the patient boundary.**

If work started for Maya, changing the current patient to Jordan does not rewrite that work.

---

## What PatientFence does

PatientFence makes the patient switch a real boundary enforced by QNX.

In the core demonstration:

| Event | PatientFence result |
|---|---|
| A patient measurement starts while Maya is active | It stays tied to Maya |
| A new patient measurement arrives while the patient is changing | It is refused instead of guessed |
| Jordan becomes active | Only after QNX confirms the change |
| Maya's earlier patient measurement finishes late | It still belongs to Maya |
| Fresh work starts after Jordan is active | It belongs to Jordan |

The result is simple:

**Preserved. Refused. Committed.**

Three different outcomes.

One patient boundary.

![PatientFence Authority Room showing the Maya-to-Jordan patient boundary and preserved, refused and committed patient measurements.](assets/authority-boundary.png)

---

## Watch the demo

**Demo video:** [Watch the PatientFence demonstration](https://youtu.be/1XNr2DelVJO)

The demonstration uses fictional patients and synthetic patient measurements.

It shows real QNX-backed behavior from the prototype, including a patient switch, late work, refusal during the switch, process failure, QNX recovery, and a new authorized patient assignment.

---

# The first important idea

## The patient who is selected now is not automatically the owner of old work.

PatientFence does not wait until a patient measurement finishes and then ask:

> "Which patient is currently selected?"

Instead, work receives its patient ownership when PatientFence accepts that work.

That ownership stays with the work.

So this can happen:

```text
Maya active

        Patient measurement starts for Maya
                  |
                  v

Patient changes to Jordan

                  |
                  v

        Maya's patient measurement finishes late
                  |
                  v

             Still Maya
```

The patient changed.

The patient measurement did not.

---

# What happens during a patient switch?

PatientFence does not instantly replace Maya with Jordan.

There is a boundary between them.

First, new work under Maya is closed.

Then the patient change is completed.

Only after QNX confirms the new state does Jordan become active.

During that short transition, PatientFence refuses new work instead of guessing which patient should own it.

That gives us three important outcomes:

### 1. Work that already belonged to Maya stays Maya's

Even if it finishes after Jordan becomes active.

### 2. Work that arrives during the unsafe transition is refused

PatientFence would rather say **no** than silently choose the wrong patient.

### 3. New work begins under Jordan only after Jordan is truly active

The interface does not decide that by itself.

It follows the native QNX result.

---

# The second important idea

## Restarting the program does not mean restoring the patient.

This is one of the most important parts of PatientFence.

During the demonstration, we deliberately crash the PatientFence process.

QNX HAM brings the process back.

But PatientFence does **not** automatically assume that the old patient should become active again.

The result is:

> **PROCESS RESTORED**

while at the same time:

> **PATIENT AUTHORITY UNASSIGNED**

The software is running.

No patient is trusted yet.

Previously saved work is still available.

Interrupted work must be started again where required.

New patient work remains blocked.

Only a new authorized patient assignment can establish patient authority again.

In one sentence:

> **QNX HAM restores the process, not the patient.**

![PatientFence Recovery Room showing PROCESS RESTORED while PATIENT AUTHORITY remains UNASSIGNED.](assets/recovery-unassigned.png)

---

# Why this matters

Recovery systems normally care about getting software running again.

For PatientFence, that is not enough.

A medical process can be healthy while its patient context is unsafe or uncertain.

PatientFence separates these two questions:

**Is the program running?**

and:

**Which patient is the program currently allowed to act for?**

They are not the same thing.

That distinction is intentional.

---

# Why QNX?

PatientFence is not a web interface with a QNX logo attached to it.

The important decisions happen in the native QNX system.

The web interface shows those decisions.

It does not create them.

QNX gives PatientFence the building blocks needed to make the patient boundary part of the running system rather than just application state.

| QNX capability | How PatientFence uses it |
|---|---|
| **Native message passing** | Clinical work and authority operations travel through native QNX communication paths |
| **Resource manager** | PatientFence exposes its authority through a native QNX service rather than a browser variable |
| **QNX security policy** | Patient-changing operations are separated from ordinary patient measurement traffic |
| **Separate control and data paths** | Changing the patient is isolated from normal work |
| **QNX scheduling and synchronization** | Patient switches and concurrent work are ordered without silently changing ownership |
| **QNX HAM** | The process can be restarted while patient authority remains deliberately unassigned |
| **Secure launch path** | Recovery does not require weakening the existing security model |

The frontend exists to make these native decisions understandable.

The native system remains the source of truth.

---

# The authority boundary

Internally, PatientFence models patient switching using three important moments.

```text
B  — work successfully receives patient ownership

R  — the old patient's admission boundary closes

A  — the new patient becomes active
```

The names are technical.

The rule is simple:

```text
If B happens before R:
    the work keeps the old patient.

If R happens before B:
    that work cannot enter under the old patient.

A happens only after the new patient has been established.
```

This is why a request being sent earlier is not enough.

Its place in a queue is not enough.

Its completion time is not enough.

What matters is whether PatientFence actually accepted that work before the old patient boundary closed.

---

# The demo in plain English

The championship demonstration follows this story:

### Maya is active

PatientFence confirms that Maya is the current patient.

### A patient measurement begins for Maya

The native system accepts it while Maya is still active.

### The patient starts changing to Jordan

PatientFence closes Maya's door to new work.

### Another patient measurement arrives during the switch

PatientFence refuses it.

It does not guess.

### Jordan becomes active

Only after the native transition succeeds.

### Maya's earlier patient measurement finally finishes

Jordan is now current.

The patient measurement still belongs to Maya.

### Fresh work begins

It belongs to Jordan.

### The PatientFence process is deliberately crashed

QNX HAM restarts it.

### The program comes back without a patient

Patient authority is **UNASSIGNED**.

### Saved work remains available

Interrupted work is handled explicitly instead of silently continued under an assumed patient.

### A new authorized assignment selects Maya

This is a new assignment.

It is not recovered patient context.

### Fresh work succeeds again

The system continues normally under the newly established patient.

---

# Truth Receipt

PatientFence ends the demonstration with a **Truth Receipt**.

The goal is not to show another dashboard.

The receipt answers the important questions:

- Which patient owned the work?
- Which work was preserved?
- Which work was refused?
- Which work committed successfully?
- Was the process restarted?
- Was patient authority restored automatically?
- Was a new authorized assignment required?
- Does the saved record agree with what the interface showed?

The demonstration reconciles the visible outcomes against the native saved record.

The browser is not treated as proof by itself.

![PatientFence Truth Receipt reconciling the native patient-boundary outcomes.](assets/truth-receipt.png)

---

# Repeatability

The championship sequence was also tested repeatedly with fresh native identifiers.

The second run did not depend on the patient measurement numbers, process IDs, session IDs, or browser state from the first run.

The important thing stayed the same:

> **Different run. Different IDs. Same patient-boundary behavior.**

The documented reset preserves the saved record and advances the native session instead of rewriting source code or manually repairing internal state.

This matters because PatientFence is meant to be demonstrable on demand, not merely captured once in a lucky experiment.

---

# Architecture

At a high level:

```text
┌─────────────────────────────┐
│        Clinical UI          │
│                             │
│ Authority Room              │
│ Recovery Room               │
│ Truth Receipt               │
└──────────────┬──────────────┘
               │
               │ native-backed adapter
               ▼
┌─────────────────────────────┐
│            QNX              │
│                             │
│  PatientFence resource      │
│  manager                    │
│                             │
│  ┌───────────────────────┐  │
│  │ Data path             │  │
│  │ patient-bound work   │  │
│  └───────────────────────┘  │
│                             │
│  ┌───────────────────────┐  │
│  │ Control path          │  │
│  │ patient assignment    │  │
│  └───────────────────────┘  │
│                             │
│  patient authority state    │
│  durable clinical record    │
└──────────────┬──────────────┘
               │
               │ process lifecycle
               ▼
┌─────────────────────────────┐
│          QNX HAM            │
│                             │
│ restart process             │
│ ≠ restore patient           │
└─────────────────────────────┘
```

There is one important design rule throughout this architecture:

> **The interface may display authority. It may never invent authority.**

If native authority is unavailable, the product fails closed and says so.

---

# Security model

PatientFence separates normal clinical work from patient-changing authority.

Ordinary patient measurement traffic cannot simply promote itself into a patient-control operation.

The patient-changing path requires the approved control authority.

The frontend also does not contain a fake "operator token" that substitutes for the QNX security boundary.

The clinical interface asks the native system what is true and reacts to that result.

During recovery, process availability is also kept separate from patient authority.

That is why a restarted process returns with no trusted patient instead of silently restoring one.

---

# Durability and recovery

PatientFence has been tested beyond the happy path.

The engineering program exercised situations including:

- delayed work;
- concurrent work;
- patient changes while work is still running;
- lost acknowledgements;
- repeated requests;
- process crashes;
- restart and recovery;
- interrupted work;
- older valid local state;
- independent rollback detection;
- QNX HAM process restart.

Those experiments exist to answer one question:

> **Can old or ambiguous work silently become the new patient's work?**

Within the tested prototype scenarios, the answer remained **no**.

---

# What PatientFence is not

PatientFence is a research prototype.

It is **not**:

- a certified medical device;
- a claim of production clinical safety;
- a replacement for established device-patient association standards;
- proof that every possible concurrency schedule has been solved;
- proof against every storage or hardware failure;
- protection against a fully compromised host;
- a distributed multi-machine patient-authority system.

The patients shown in the demo are fictional.

The patient measurements are synthetic.

The goal of the project is narrower and more specific:

> **Explore whether patient identity can be enforced as a QNX execution-time boundary instead of remaining mutable application context.**

---

# Relationship to existing patient association

PatientFence does not claim to invent patient association.

Clinical systems already have ways to identify and associate patients with devices and observations.

PatientFence explores a different question:

> **Once work begins for a patient, can the operating system help preserve that patient ownership for the full lifetime of the work?**

That is the frontier this prototype investigates.

---

# Building and running PatientFence

## Requirements

The verified prototype uses:

- **QNX SDP 8.0**, tested with QNX 8.0.0 x86_64, qcc / GCC 12.2.0
- QNX native x86_64 target environment
- QNX security policy support
- Official **QNX SDP 8.0 High Availability Manager GA8.0.2**, installed separately
- the host-side tooling included in this repository

QNX SDP itself is **not** redistributed by this repository.

Install and license the required QNX tooling through the official QNX distribution before building the native components.

## Verified build and run commands

```powershell
# Windows 11 x64 / PowerShell 7, from the extracted repository root.
# Set this to your officially installed, licensed QNX SDP 8.0 directory.
$env:PF_QNX_SDK = Join-Path $env:USERPROFILE 'qnx806'
npm ci
npm run build
npm test

# Compile all eight PatientFence native executables from this repository.
./build_native.ps1 -SdkRoot $env:PF_QNX_SDK

# Create a fresh local secure-policy QNX x86_64 VirtualBox target.
./prepare_image.ps1 -SdkRoot $env:PF_QNX_SDK

# Start native PatientFence, its local bridge, and the clinical interface.
./start_demo.ps1 -SdkRoot $env:PF_QNX_SDK
```

The supported host also needs Node.js 24, Python 3, Windows OpenSSH, installed Google Chrome, VirtualBox 7 with a working host-only DHCP adapter, and at least 8 GiB free disk space. The scripts do not install or update QNX packages. The tested host used Node.js 24.13.0, Python 3.12.10 and VirtualBox 7.2.22. `qnx806` is an example installation folder name, not an SDP product version.

The ordinary demonstration does not crash the process. In the authenticated browser, enter the live session and use the buttons to assign Maya, begin her patient measurement, revoke Maya authority, attempt the transition patient measurement, allow durable activation, complete Maya’s earlier patient measurement, and create Jordan’s patient measurement. Inspect the Authority Room evidence points and Truth Receipt. Type `reset` in the host terminal to initialize a new demonstration while preserving its ledger. Type `close` to stop and clean up this disposable target.

The optional controlled recovery experiment runs only after a complete cutover. In the host terminal, type `prepare`, inspect the real in-flight work in Recovery Room, then type `fail` to invoke the one-shot process crash. Inspect PROCESS RESTORED / PATIENT AUTHORITY UNASSIGNED. Use the browser to establish a new Maya assignment and admit fresh work. This crash path is explicit and is never required for the ordinary demonstration.

For automated verification instead of the interactive browser:

```powershell
# After preparing a fresh image: two cutovers and a ledger-preserving reset.
# No deliberate process crash in this command.
./start_demo.ps1 -Verify -SdkRoot $env:PF_QNX_SDK
./cleanup_check.ps1

# Optional: rebuild the owned image after the previous run was cleaned up.
./rebuild_image.ps1
./start_demo.ps1 -Verify -Recovery -SdkRoot $env:PF_QNX_SDK
./cleanup_check.ps1

# Browser-only negative check; no target and no fake authority required.
node tests/unavailable.browser.mjs
```

The launcher provisions and starts the native service before opening the bridge/UI. On exit it removes only its own disposable VM; private keys and runtime journals stay local and ignored. Reports are written directly to the current user’s Downloads folder. See [reproduction](docs/reproduction.md) for lifecycle, trust assumptions and cleanup details.

These commands use the included public-release scripts.

The supported steps are:

1. building the native QNX components;
2. preparing the supported QNX test target;
3. starting PatientFence;
4. starting the clinical interface;
5. running the normal patient-switch demonstration;
6. optionally running the controlled recovery experiment.

The controlled process-failure path is a **lab demonstration**, not a normal clinical control.

---

# Project structure

The public repository is organized around three concerns:

```text
native QNX authority
        +
clinical product interface
        +
tests / reproducible evidence
```

The audited source tree uses:

- `native/`: QNX authority, client sources, security policy and HAM launch configuration.
- `src/` and `public/`: the clinical interface source and static assets; `public/dist/` is generated locally.
- Root `.mjs` files: native-backed adapter, loopback bridge, host control, run identity and receipt projection.
- Root `.ps1` files and `tools/`: supported build/target lifecycle and independent host witness.
- `tests/`: stable unit/security/UX tests, native repeatability verification and unavailable-authority check.
- `evidence/ledger_verify.py`: independent native ledger reconciliation, required by the live receipt.
- `docs/`: [architecture](docs/architecture.md), [reproduction](docs/reproduction.md), [verification](docs/verification.md), and [limitations](docs/limitations.md).
- `assets/`: three selected final-product views: [Authority Room](assets/authority-boundary.png), [Recovery Room](assets/recovery-unassigned.png), and [Truth Receipt](assets/truth-receipt.png).

Historical experiment packages are not required to understand the product.

The repository should keep the main path clear:

> **build → run → see the boundary → inspect the proof**

---

# Evidence

The project keeps the visible product and the technical evidence separate on purpose.

A judge should be able to understand PatientFence without reading raw logs.

A technical reviewer should still be able to inspect the proof behind the interface.

Evidence produced during the engineering campaign includes native execution receipts, saved clinical records, reconciliation results, security-policy checks, recovery evidence, repeatability runs, and integrity manifests.

The final public release includes only evidence that is appropriate to publish.

Private keys, witness secrets, proprietary QNX components, and unrelated development artifacts are excluded.

---

# Design philosophy

PatientFence uses a design language called **Warm Clinical Proof**.

The interface avoids turning the project into a generic dashboard.

Its four main experiences are:

### Clinical Thesis

Understand the problem.

### Authority Room

See the patient boundary hold.

### Recovery Room

See that restoring the process does not restore the patient.

### Truth Receipt

See what actually happened and how the result was checked.

The product is intentionally calm.

The important moments should feel serious because of what happened—not because the screen is covered in alarms, charts, or effects.

---

# The two sentences to remember

If you remember only two things about PatientFence, remember these:

> **A patient measurement may arrive late. It cannot change patients.**

and:

> **QNX HAM restores the process, not the patient.**

Everything else in the project exists to make those two statements real, visible, and testable.

---

# License

PatientFence is released under the **MIT License**.

See [`LICENSE`](./LICENSE).

---

## Final note

PatientFence is a controlled QNX 8 prototype using fictional patients and synthetic patient measurements.

It does not claim medical certification.

It demonstrates a narrower idea:

> **Patient identity can be treated as something the running system must enforce—not simply a label the application can change.**

**No patient measurement crosses the demonstrated patient boundary.**
