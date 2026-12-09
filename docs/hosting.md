# Hosted verified-QNX experience

The public web service is an interactive replay of one previously verified PatientFence execution on real QNX 8. Railway runs a read-only Node.js web server; it does not run QNX or grant patient authority. Replay controls only select immutable recorded observations in each visitor's browser. They do not submit native actions.

## Two explicit modes

`npm start` defaults to the existing local native mode. That path requires the approved local target and authenticated host launcher. A failed native connection never falls back to replay.

`npm run start:hosted` explicitly selects `PATIENTFENCE_MODE=hosted-replay`; the same environment variable selects hosted mode through `npm start`. Unknown modes refuse startup. Hosted mode binds `0.0.0.0` and respects `PORT` (default 3000 locally).

```powershell
npm ci
npm run build
npm test
npm run start:hosted
# In another terminal, open http://localhost:3000
# Browser acceptance (installed Chrome): node tests/hosted.browser.mjs
```

The health route is `GET /healthz`, returning only status and mode. The server serves an explicit static-asset allowlist and `GET /session.json`. Other methods are rejected. It exposes no native API, shell, SSH, host-control pipe, upload, registrar, crash or witness-mutation endpoint. Replay progress/reset is browser-local; clients do not mutate shared evidence or each other's progress.

## Recorded source

`data/verified-qnx-session.json` is a curated immutable representation of final-video session `8582b068-a0e0-435a-a661-0ae7424e6a69`, recorded run `PF-F5C-R4-3-SECURE-20261203-170543`. Fourteen observations preserve actual native patient/session/acquisition values, event order and outcomes. Patient measurements 64677 / 64678 / 64679 show preserved Maya work, refused transition work and committed Jordan work. The recorded recovery shows one scoped HAM restart, UNASSIGNED authority, reacquisition of interrupted work, a new authenticated Maya assignment, and further committed patient measurements. The final recorded ledger has 24 records.

Raw command logs, host topology, SSH details, witness/HMAC material, private paths, actual process identifiers and measurement payloads are excluded. Non-numeric process aliases are presentation metadata, not fabricated native PIDs. The hosted receipt reports reconciliation performed during the recorded QNX run; Railway does not re-execute that experiment or independently verify a running QNX target. Host observation timestamps are not native event timestamps or recovery-time measurements.

`hosted/evidence.mjs` pins the curated file's SHA-256, validates the declared source and freezes the parsed graph. Missing, changed or invalid evidence returns an unavailable health/replay response; the UI shows **Verified session unavailable**, with no substitute success. This digest guards accidental file drift. It is not signed attestation or protection against a compromised hosting account.

## Deployment boundary

The multi-stage Dockerfile builds with locked npm dependencies, then copies only the hosted dispatcher, read-only hosted modules, curated dataset and necessary clinical browser assets into the runtime image. The runtime contains no native transport/control modules, QNX source, SDK files, native binaries, SSH material, test fixtures or node_modules. It runs as the unprivileged Node user. Native QNX implementation, policy, HAM configuration, ledger, witness and accepted fixtures remain unchanged in source.

Railway's dedicated PatientFence service uses Docker startup and an HTTP health check on `/healthz`. Current Railway configuration is versioned in `.railway/railway.ts`; `railway` is a pinned development-only IaC SDK, absent from the runtime container. Preview configuration with `railway config plan` before applying it. On Windows, ensure the installed native `railway.exe` directory is on PATH so the SDK can execute the CLI version check; a PowerShell-only shim is insufficient for that subprocess check. No secret values are stored in IaC. The project declares only this service and leaves service variables unmanaged.

The production service follows the public repository's intended `main` branch after hosted acceptance. No database, queue, native VM, private-network bridge or authentication system is required for the replay. See the native reproduction documentation for real QNX execution. The native video remains https://youtu.be/joc9TKMxueM.

## Verification and limits

The original public tests remain intact. Additional tests cover immutable load, explicit mode dispatch, unavailable evidence, read-only routes, excluded native/control files, proof interactions, complete replay/reset, direct routes, reload, mobile behavior and accessibility. A minimal-runtime test starts hosted mode with native modules physically absent. The public browser journey is also run against the actual HTTPS deployment.

This is a controlled prototype with fictional patients and synthetic patient measurements. It is not a certified medical device, a production-safety guarantee, an unlimited HAM recovery claim or a new authority experiment. The original QNX enforcement and the hosted replay remain distinct throughout the interface.
