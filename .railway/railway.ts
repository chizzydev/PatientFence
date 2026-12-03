import { defineRailway, project, service } from "railway/iac";

export default defineRailway(() => {
  const PatientFence = service("PatientFence", {
    build: { builder: "DOCKERFILE", dockerfilePath: "Dockerfile" },
    deploy: {
      startCommand: "node server.mjs",
      healthcheckPath: "/healthz",
      healthcheckTimeout: 60,
      restartPolicyType: "ON_FAILURE",
      restartPolicyMaxRetries: 3,
    },
    replicas: { "us-west2": 1 },
    networking: { privateNetworkEndpoint: "patientfence" },
  });

  return project("PatientFence", {
    variables: { managed: false },
    resources: [PatientFence],
  });
});
