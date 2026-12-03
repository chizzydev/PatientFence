if(process.env.PATIENTFENCE_MODE&&process.env.PATIENTFENCE_MODE!=='hosted-replay')throw Error('The hosted start command requires hosted-replay mode.');
process.env.PATIENTFENCE_MODE='hosted-replay';
await import('../server.mjs');
