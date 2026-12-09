# Third-party components

PatientFence-authored source is MIT licensed. This grants no rights to QNX software or trademarks.

The lockfile pins development/build tools: TypeScript 5.9.3; @playwright/test, playwright and playwright-core 1.65.2 (Apache-2.0); @axe-core/playwright and axe-core 4.14.1 (MPL-2.0). npm installs their original packages, licenses and notices. They are not vendored in this source archive. The browser UI has no third-party runtime JavaScript dependency. Preserve upstream licenses/notices if redistributing dependencies or changing their source. MPL-covered files remain under MPL; this project's MIT license does not relicense those files.

QNX SDP 8.0, High Availability Manager GA8.0.2, qcc, mkqnximage, the target OS, headers and libraries require separate official installation and the user's applicable entitlement. None is included. Build scripts copy installed HAM binaries into an ignored LOCAL experimental image only; this is not permission to distribute that image. VirtualBox, Windows, Python, Node.js, OpenSSH and Chrome are separately installed tools under their own licenses.

The security policy is project lab configuration learned for this particular image and target. It is not a universal security policy. Native source retains its original protocol/round names for provenance. No QNX SDK header is vendored. Synthetic patient names and patient measurements are demonstration data, not patient records. Tests use a compact synthetic PatientFence ledger fixture; it contains no real patient data or executable code. AI assistance was used in engineering and documentation; no clinical validation follows from that use.

Hosted deployment adds development-only Railway IaC SDK `railway` 3.20.3, GraphQL 16.15.0 and @graphql-typed-document-node/core 3.2.0 (MIT). They are installed from locked upstream packages for infrastructure configuration, are not vendored, and are absent from the hosted runtime image. Node.js 24 Alpine is the separately licensed container base. The hosted clinical browser continues to use project-authored JavaScript with no third-party runtime JavaScript dependency.
