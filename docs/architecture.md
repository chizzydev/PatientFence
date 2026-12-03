# Architecture

The browser renders native observations; it never creates patient authority. `src/adapter.ts` validates/project states and `src/components.ts` renders the identity rail, Authority Spine, recovery dimensions and receipt. `src/app.ts` submits allowlisted actions and closes stale proof when a new demo UUID is observed.

`server.mjs` binds loopback only. Host capability cookie, expiring session cookie, Origin/Host checks and CSRF protect local browser operations. The cookie does not replace native QNX authorization. `native.mjs` uses a fixed SSH command vocabulary to the owned disposable QNX target. `host-control.mjs` exposes separately authenticated host-only reset/fault operations over a Windows named pipe; there is no HTTP crash endpoint.

`native/src/patientfence_r5_server.c`, `pf5a_r2_control.inc` and `r4_gate.h` implement the native resource-manager boundary. Registrar and meter types are separate. A successful admission captures patient/session/acquisition identity; revocation closes old admissions before durable new activation. Completion preserves the captured binding. Historical protocol filenames are retained to avoid changing accepted native semantics.

`pf4_r22_ledger_evidence.c` preserves a CRC/sequence-chained clinical ledger. `pf4_r25_epoch_anchored.c` and `pf4_r25_witness.c` use a separate trusted host witness to detect stale local epoch state. `tools/witness.py` owns fresh private local state. This is not TPM storage or protection from a compromised host. `ledger.mjs` and `evidence/ledger_verify.py` independently reconcile the native records before a verified receipt is presented.

`ham_register.c` and `native/secpollaunch-patientfence_ham_t.cfg` configure one constrained HAM restart. Recovery preserves committed clinical truth, marks interrupted work for reacquisition, and deliberately returns patient authority to UNASSIGNED. A new registrar assignment is required before fresh patient-bound work. No native C source, policy or launch configuration was simplified for this public packaging.

Client request IDs are host-allocated identifiers. QNX provides actual native epochs, patient sessions and acquisition identities. `demo-state.mjs` persists observation metadata and request allocation locally; this journal never grants native patient authority. Reset preserves the ledger and live epoch, performs a genuine registrar assignment and clears only the consumed volatile observation barrier. Reset is rejected after the scoped HAM experiment; use a fresh disposable runtime then.
